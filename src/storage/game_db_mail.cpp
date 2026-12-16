#include "game_db.h"

static void BindWideOrEmpty(Statement& st, i32 index, const WideString& text)
{
	if(text.empty()) st.BindText(index, "");
	else st.BindWide(index, text.data(), (i32)text.size());
}

static void BindWideOrNull(Statement& st, i32 index, const WideString& text)
{
	if(text.empty()) st.BindNull(index);
	else st.BindWide(index, text.data(), (i32)text.size());
}

static void ReadWide(Statement& st, i32 column, WideString* out)
{
	out->clear();
	if(st.ColumnIsNull(column)) return;
	i32 len = 0;
	const wchar* text = st.ColumnWide(column, &len);
	if(text && len > 0) out->assign(text, len);
}

bool SqliteGameStore::ExpireMail(AccountUID accountUID, i64 now)
{
	i64 forfeited = 0;
	{
		Statement count(db, "SELECT COUNT(*) FROM mails m WHERE m.owner_uid=?1 AND m.mailbox=0 AND m.expire_at IS NOT NULL AND m.expire_at<=?2 "
			"AND (m.money>0 OR m.ccoin>0 OR m.exp>0 OR m.guild_fund>0 OR EXISTS(SELECT 1 FROM mail_items i WHERE i.mail_id=m.mail_id AND i.taken=0))");
		count.BindInt(1, (u32)accountUID);
		count.BindInt(2, now);
		if(count.Step() != StepResult::ROW) return false;
		forfeited = count.ColumnInt(0);
	}

	Statement update(db, "UPDATE mails SET mailbox=2, deleted_at=?2 WHERE owner_uid=?1 AND mailbox=0 AND expire_at IS NOT NULL AND expire_at<=?2");
	update.BindInt(1, (u32)accountUID);
	update.BindInt(2, now);
	if(update.Step() != StepResult::DONE) return false;
	const i32 expired = db.Changes();
	if(expired > 0) {
		LOG("GameStore :: account %u: %d expired mail(s) moved to deleted, %lld of them with untaken attachments (forfeited)", (u32)accountUID, expired, (long long)forfeited);
	}
	return true;
}

bool SqliteGameStore::LoadMail(AccountUID accountUID, PlayerProfile* out)
{
	out->mails.clear();

	{
		Statement select(db, "SELECT mail_id, mailbox, is_read, kind, is_gm, from_uid, from_nickname, subject, content, template_key, template_args, "
			"money, exp, ccoin, guild_fund, sent_at, expire_at FROM mails WHERE owner_uid=?1 AND mailbox IN (0, 1) ORDER BY mail_id");
		select.BindInt(1, (u32)accountUID);
		StepResult r;
		while((r = select.Step()) == StepResult::ROW) {
			ProfileMail mail;
			mail.mailId = (u64)select.ColumnInt(0);
			mail.mailbox = (MailBox)select.ColumnInt(1);
			mail.read = select.ColumnInt(2) != 0;
			const i64 kind = select.ColumnInt(3);
			mail.gm = select.ColumnInt(4) != 0;
			mail.fromUID = select.ColumnIsNull(5) ? AccountUID::INVALID : (AccountUID)(u32)select.ColumnInt(5);
			ReadWide(select, 6, &mail.fromNickname);
			ReadWide(select, 7, &mail.subject);
			ReadWide(select, 8, &mail.content);
			ReadWide(select, 9, &mail.templateKey);
			ReadWide(select, 10, &mail.templateArgs);
			mail.money = select.ColumnInt(11);
			mail.exp = select.ColumnInt(12);
			mail.ccoin = select.ColumnInt(13);
			mail.guildFund = (i32)select.ColumnInt(14);
			mail.sentAt = select.ColumnInt(15);
			mail.expireAt = select.ColumnIsNull(16) ? 0 : select.ColumnInt(16);
			if(kind != (i64)MailKind::PLAYER && kind != (i64)MailKind::SYSTEM) {
				LOG("ERROR(GameStore): account %u has a mail with an unknown kind (mail=%llu kind=%lld)", (u32)accountUID, (unsigned long long)mail.mailId, (long long)kind);
				return false;
			}
			mail.kind = (MailKind)kind;
			out->mails.push_back(mail);
		}
		if(r != StepResult::DONE) return false;
	}

	Statement select(db, "SELECT i.mail_id, i.slot, i.item_index, i.item_count, i.taken FROM mail_items i "
		"JOIN mails m ON m.mail_id=i.mail_id WHERE m.owner_uid=?1 AND m.mailbox IN (0, 1) ORDER BY i.mail_id, i.slot");
	select.BindInt(1, (u32)accountUID);
	StepResult r;
	while((r = select.Step()) == StepResult::ROW) {
		ProfileMail* mail = out->FindMail((u64)select.ColumnInt(0));
		if(!mail) return false;
		MailItem item;
		item.slot = (i32)select.ColumnInt(1);
		item.docIndex = (ItemDocIndex)(u32)select.ColumnInt(2);
		item.count = (i32)select.ColumnInt(3);
		item.taken = select.ColumnInt(4) != 0;
		mail->items.push_back(item);
	}
	return r == StepResult::DONE;
}

bool SqliteGameStore::InsertMail(AccountUID owner, i32 inboxCapacity, i64 now, ProfileMail* mail, ErrorType* out)
{
	ASSERT(owner != AccountUID::INVALID);
	*out = ErrorType::MAIL_WRITE_INVALID_NICKNAME;
	if(mail->money < 0 || mail->exp < 0 || mail->ccoin < 0 || mail->money > CURRENCY_MAX || mail->ccoin > CURRENCY_MAX || mail->guildFund < 0 || mail->guildFund > GUILD_FUND_MAX) return false;
	if((mail->exp > 0 || mail->guildFund > 0) && mail->kind != MailKind::SYSTEM) return false;
	if((i32)mail->items.size() > MAIL_MAX_ITEMS) return false;
	foreach_const(it, mail->items) {
		if(it->docIndex == ItemDocIndex::INVALID || it->count <= 0 || it->taken) return false;
	}

	if(inboxCapacity > 0) {
		Statement count(db, "SELECT COUNT(*) FROM mails WHERE owner_uid=?1 AND mailbox=0 AND (expire_at IS NULL OR expire_at>?2)");
		count.BindInt(1, (u32)owner);
		count.BindInt(2, now);
		if(count.Step() != StepResult::ROW) return false;
		if(count.ColumnInt(0) >= inboxCapacity) {
			*out = ErrorType::MAIL_SEND_ARCHIVE_FAIL_ARCHIVE_FULL;
			return true;
		}
	}

	i64 mailId = 0;
	{
		Statement next(db, "SELECT COALESCE(MAX(mail_id), 0) + 1 FROM mails");
		if(next.Step() != StepResult::ROW) return false;
		mailId = next.ColumnInt(0);
	}

	{
		Statement insert(db, "INSERT INTO mails(mail_id, owner_uid, mailbox, is_read, kind, is_gm, from_uid, from_nickname, subject, content, template_key, template_args, "
			"money, exp, ccoin, guild_fund, sent_at, expire_at) VALUES(?1, ?2, 0, 0, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, ?12, ?13, ?14, ?15, ?16)");
		insert.BindInt(1, mailId);
		insert.BindInt(2, (u32)owner);
		insert.BindInt(3, (i32)mail->kind);
		insert.BindInt(4, mail->gm ? 1 : 0);
		if(mail->fromUID == AccountUID::INVALID) insert.BindNull(5);
		else insert.BindInt(5, (u32)mail->fromUID);
		BindWideOrEmpty(insert, 6, mail->fromNickname);
		BindWideOrEmpty(insert, 7, mail->subject);
		BindWideOrEmpty(insert, 8, mail->content);
		BindWideOrNull(insert, 9, mail->templateKey);
		BindWideOrNull(insert, 10, mail->templateArgs);
		insert.BindInt(11, mail->money);
		insert.BindInt(12, mail->exp);
		insert.BindInt(13, mail->ccoin);
		insert.BindInt(14, mail->guildFund);
		insert.BindInt(15, now);
		if(mail->expireAt > 0) insert.BindInt(16, mail->expireAt);
		else insert.BindNull(16);
		if(insert.Step() != StepResult::DONE) return false;
	}

	for(i32 i = 0; i < (i32)mail->items.size(); i++) {
		MailItem& item = mail->items[i];
		item.slot = i;
		Statement insert(db, "INSERT INTO mail_items(mail_id, slot, item_index, item_count, taken) VALUES(?1, ?2, ?3, ?4, 0)");
		insert.BindInt(1, mailId);
		insert.BindInt(2, i);
		insert.BindInt(3, (u32)item.docIndex);
		insert.BindInt(4, item.count);
		if(insert.Step() != StepResult::DONE) return false;
	}

	mail->mailId = (u64)mailId;
	mail->mailbox = MailBox::MAILBOX_INBOX;
	mail->read = false;
	mail->sentAt = now;
	*out = ErrorType::SUCCESS;
	return true;
}

bool SqliteGameStore::MarkMailRead(AccountUID owner, u64 mailId)
{
	ASSERT(owner != AccountUID::INVALID);
	Statement update(db, "UPDATE mails SET is_read=1 WHERE mail_id=?1 AND owner_uid=?2 AND mailbox IN (0, 1)");
	update.BindInt(1, (i64)mailId);
	update.BindInt(2, (u32)owner);
	return update.Step() == StepResult::DONE && db.Changes() == 1;
}

bool SqliteGameStore::MoveMail(AccountUID owner, u64 mailId, MailBox to, i64 at)
{
	ASSERT(owner != AccountUID::INVALID);
	if(to == MailBox::MAILBOX_ARCHIVE) {
		Statement update(db, "UPDATE mails SET mailbox=1, expire_at=NULL WHERE mail_id=?1 AND owner_uid=?2 AND mailbox=0");
		update.BindInt(1, (i64)mailId);
		update.BindInt(2, (u32)owner);
		return update.Step() == StepResult::DONE && db.Changes() == 1;
	}
	if(to != MailBox::MAILBOX_DELETED) return false;

	Statement update(db, "UPDATE mails SET mailbox=2, deleted_at=?3 WHERE mail_id=?1 AND owner_uid=?2 AND mailbox IN (0, 1)");
	update.BindInt(1, (i64)mailId);
	update.BindInt(2, (u32)owner);
	update.BindInt(3, at);
	return update.Step() == StepResult::DONE && db.Changes() == 1;
}

bool SqliteGameStore::TakeMailAttachments(AccountUID owner, u64 mailId, const i32* itemSlots, i32 itemSlotCount, i64 money, i64 ccoin, i64 exp, i64 guildFund)
{
	ASSERT(owner != AccountUID::INVALID);
	if(money < 0 || ccoin < 0 || exp < 0 || guildFund < 0 || itemSlotCount < 0) return false;

	{
		Statement select(db, "SELECT money, ccoin, exp, guild_fund FROM mails WHERE mail_id=?1 AND owner_uid=?2 AND mailbox IN (0, 1)");
		select.BindInt(1, (i64)mailId);
		select.BindInt(2, (u32)owner);
		if(select.Step() != StepResult::ROW) return false;
		if(select.ColumnInt(0) < money || select.ColumnInt(1) < ccoin || select.ColumnInt(2) < exp || select.ColumnInt(3) < guildFund) return false;
	}

	if(money > 0 || ccoin > 0 || exp > 0 || guildFund > 0) {
		Statement update(db, "UPDATE mails SET money=money-?3, ccoin=ccoin-?4, exp=exp-?5, guild_fund=guild_fund-?6 WHERE mail_id=?1 AND owner_uid=?2");
		update.BindInt(1, (i64)mailId);
		update.BindInt(2, (u32)owner);
		update.BindInt(3, money);
		update.BindInt(4, ccoin);
		update.BindInt(5, exp);
		update.BindInt(6, guildFund);
		if(update.Step() != StepResult::DONE || db.Changes() != 1) return false;
	}

	for(i32 i = 0; i < itemSlotCount; i++) {
		Statement update(db, "UPDATE mail_items SET taken=1 WHERE mail_id=?1 AND slot=?2 AND taken=0");
		update.BindInt(1, (i64)mailId);
		update.BindInt(2, itemSlots[i]);
		if(update.Step() != StepResult::DONE || db.Changes() != 1) return false;
	}
	return true;
}

bool SqliteGameStore::AddMailReport(AccountUID reporter, u64 mailId, i64 at)
{
	ASSERT(reporter != AccountUID::INVALID);
	Statement insert(db, "INSERT INTO mail_reports(reporter_uid, mail_id, created_at) VALUES(?1, ?2, ?3) ON CONFLICT(reporter_uid, mail_id) DO NOTHING");
	insert.BindInt(1, (u32)reporter);
	insert.BindInt(2, (i64)mailId);
	insert.BindInt(3, at);
	return insert.Step() == StepResult::DONE;
}
