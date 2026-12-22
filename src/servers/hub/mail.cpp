#include "mail.h"

ErrorType CheckMailText(i32 nicknameLen, i32 subjectLen, i32 contentLen)
{
	if(nicknameLen <= 0) return ErrorType::MAIL_EMPTY_NICKNAME;
	if(subjectLen <= 0) return ErrorType::MAIL_EMPTY_SUBJECT;
	if(contentLen <= 0) return ErrorType::MAIL_EMPTY_CONTENTS;
	if(nicknameLen > MAIL_NICKNAME_MAX_LEN) return ErrorType::MAIL_EXCESS_NICKNAME;
	if(subjectLen > MAIL_SUBJECT_MAX_LEN) return ErrorType::MAIL_EXCESS_SUBJECT;
	if(contentLen > MAIL_CONTENT_MAX_LEN) return ErrorType::MAIL_EXCESS_CONTENTS;
	return ErrorType::SUCCESS;
}

bool StoreMailSend(GameStoreBackend& backend, AccountDirectory& directory, AccountUID sender, const WideString& recipient, const ProfileMail& draft, i32 inboxCapacity, i64 expireSec, i64 now, MailSendResult* out)
{
	out->result = ErrorType::SUCCESS;
	const DirectoryLookup found = directory.FindByNickname(recipient.data(), (i32)recipient.size(), &out->targetUID, &out->targetNickname);
	if(found == DirectoryLookup::FAILED) return false;
	if(found == DirectoryLookup::NOT_FOUND) {
		out->result = ErrorType::MAIL_WRITE_INVALID_NICKNAME;
		return true;
	}
	if(sender != AccountUID::INVALID) {
		bool blocked = false;
		if(!backend.IsBlocked(out->targetUID, sender, &blocked)) return false;
		if(blocked) {
			out->result = ErrorType::MAIL_WRITE_BLOCKED;
			return true;
		}
	}
	out->mail = draft;
	out->mail.expireAt = expireSec > 0 ? now + expireSec : 0;
	return backend.InsertMail(out->targetUID, inboxCapacity, now, &out->mail, &out->result);
}

bool CheckSystemMailItems(const ItemCatalogue& catalogue, const eastl::vector<MailItem>& items)
{
	if((i32)items.size() > MAIL_MAX_ITEMS) return false;
	foreach_const(it, items) {
		const ItemInfo* info = catalogue.FindItem(it->docIndex);
		if(!info || info->inventoryTab < 0) return false;
		if(it->count <= 0 || it->count > info->maxStack * INVENTORY_MAX_LINES * INVENTORY_SLOTS_PER_LINE) return false;
	}
	return true;
}

ErrorType PlanMailTake(const ItemCatalogue& catalogue, const PlayerProfile& profile, u64 mailId, const MailTakeGuild& guild, ItemUIDAllocator& uids, MailTakePlan* out)
{
	*out = MailTakePlan();
	out->mailId = mailId;

	const ProfileMail* mail = profile.FindMail(mailId);
	if(!mail || !mail->HasAttachment()) return ErrorType::MAIL_GET_ATTACHMENT_NO_ATTACHMENT;
	if((mail->exp > 0 || mail->guildFund > 0) && mail->kind != MailKind::SYSTEM) return ErrorType::MAIL_GET_ATTACHMENT_NO_ATTACHMENT;
	if(mail->guildFund > 0) {
		if(guild.guildId == 0) return ErrorType::GUILD_REWARDMAIL_GUILDID_CHECK_ERROR;
		if(guild.fund < 0 || guild.fund + mail->guildFund > GUILD_FUND_MAX) return ErrorType::GUILD_PARAMETER_ERROR;
		out->guildFund = mail->guildFund;
		out->guildId = guild.guildId;
	}
	if(mail->exp > 0) out->exp = mail->exp;

	if(mail->money > 0 && profile.CanGrant(Currency::GOLD, mail->money)) out->money = mail->money;
	if(mail->ccoin > 0 && profile.CanGrant(Currency::CCOIN, mail->ccoin)) out->ccoin = mail->ccoin;

	PlayerProfile placed = profile;
	eastl::vector<ProfileItem> added;
	eastl::vector<ItemStackGrow> grown;
	foreach_const(it, mail->items) {
		if(it->taken) continue;
		const ErrorType result = it->count > 0 ? PlanItemGrant(catalogue, placed, it->docIndex, (u32)it->count, uids, &added, &grown) : ErrorType::ITEM_BUY_INVALID_ITEM;
		if(result != ErrorType::SUCCESS) {
			if(result != ErrorType::ITEM_BUY_INVEN_FULL) WARN("HubGame :: mail %llu item %u cannot go into an inventory tab, left on the mail", (unsigned long long)mailId, (u32)it->docIndex);
			out->remain.push_back(MailItemWire{ it->docIndex, it->count });
			continue;
		}
		ApplyItemGrant(&placed, added, grown);
		out->items.insert(out->items.end(), added.begin(), added.end());
		foreach_const(grow, grown) {
			auto same = eastl::find_if(out->grown.begin(), out->grown.end(), [&](const ItemStackGrow& g) { return g.uid == grow->uid; });
			if(same != out->grown.end()) same->count += grow->count;
			else out->grown.push_back(*grow);
		}
		out->slots.push_back(it->slot);
		out->taken.push_back(MailItemWire{ it->docIndex, it->count });
	}

	if(out->slots.empty() && out->money == 0 && out->ccoin == 0 && out->exp == 0 && out->guildFund == 0) return ErrorType::MAIL_GET_ATTACHMENT_NOT_ENOUGH_INVENTORY;
	return ErrorType::SUCCESS;
}

void ApplyMailTake(PlayerProfile* profile, const MailTakePlan& plan)
{
	ProfileMail* mail = profile->FindMail(plan.mailId);
	ASSERT(mail);
	ASSERT(mail->money >= plan.money && mail->ccoin >= plan.ccoin && mail->exp >= plan.exp && mail->guildFund >= plan.guildFund);

	if(plan.money > 0) profile->Grant(Currency::GOLD, plan.money);
	if(plan.ccoin > 0) profile->Grant(Currency::CCOIN, plan.ccoin);
	mail->money -= plan.money;
	mail->ccoin -= plan.ccoin;
	mail->exp -= plan.exp;
	mail->guildFund -= (i32)plan.guildFund;

	foreach_const(slot, plan.slots) {
		bool found = false;
		foreach(it, mail->items) {
			if(it->slot != *slot) continue;
			ASSERT(!it->taken);
			it->taken = true;
			found = true;
		}
		ASSERT(found);
	}

	ApplyItemGrant(profile, plan.items, plan.grown);
}

bool WriteMailTake(GameStoreBackend& backend, AccountUID accountUID, const MailTakePlan& plan, i64 at)
{
	if(!backend.TakeMailAttachments(accountUID, plan.mailId, plan.slots.data(), (i32)plan.slots.size(), plan.money, plan.ccoin, plan.exp, plan.guildFund)) return false;

	LedgerNote note;
	note.reason = AssetChangeReason::MAIL_ATTACHMENT;
	note.at = at;
	if(plan.money > 0 && !backend.GrantCurrency(accountUID, Currency::GOLD, plan.money, note)) return false;
	if(plan.ccoin > 0 && !backend.GrantCurrency(accountUID, Currency::CCOIN, plan.ccoin, note)) return false;
	if(plan.guildFund > 0 && !backend.ChangeGuildFund(plan.guildId, plan.guildFund, AssetChangeReason::MAIL_ATTACHMENT, accountUID, at)) return false;

	return WriteItemGrant(backend, accountUID, plan.items, plan.grown, AssetChangeReason::MAIL_ATTACHMENT, at);
}

ErrorType PlanMailMove(const PlayerProfile& profile, MailMoveType moveType, const u64* mailIds, i32 count, i32 archiveCapacity, eastl::vector<u64>* outMoved)
{
	outMoved->clear();
	for(i32 i = 0; i < count; i++) {
		const u64 mailId = mailIds[i];
		if(eastl::find(outMoved->begin(), outMoved->end(), mailId) != outMoved->end()) continue;
		const ProfileMail* mail = profile.FindMail(mailId);
		if(!mail) {
			WARN("HubGame :: mail move (account=%u) names mail %llu which is not in the inbox or archive, skipped", (u32)profile.accountUID, (unsigned long long)mailId);
			continue;
		}
		if(moveType == MailMoveType::KEEP && mail->mailbox == MailBox::MAILBOX_ARCHIVE) return ErrorType::MAIL_MOVE_ARCHIVE_FAIL_ALREADY_ARCHIVED;
		if(moveType == MailMoveType::DISCARD && mail->HasAttachment()) return ErrorType::MAIL_MOVE_DELETE_FAIL_HAS_ITEM;
		outMoved->push_back(mailId);
	}

	if(moveType == MailMoveType::KEEP && profile.MailboxCount(MailBox::MAILBOX_ARCHIVE) + (i32)outMoved->size() > archiveCapacity) {
		outMoved->clear();
		return ErrorType::MAIL_MOVE_ARCHIVE_FAIL_ARCHIVE_FULL;
	}
	return ErrorType::SUCCESS;
}

void ApplyMailMove(PlayerProfile* profile, MailMoveType moveType, const eastl::vector<u64>& mailIds)
{
	foreach_const(it, mailIds) {
		ProfileMail* mail = profile->FindMail(*it);
		ASSERT(mail);
		if(moveType == MailMoveType::KEEP) {
			ASSERT(mail->mailbox == MailBox::MAILBOX_INBOX);
			mail->mailbox = MailBox::MAILBOX_ARCHIVE;
			mail->expireAt = 0;
		}
		else {
			const bool removed = profile->RemoveMail(*it);
			ASSERT(removed);
		}
	}
}

bool WriteMailMove(GameStoreBackend& backend, AccountUID accountUID, MailMoveType moveType, const eastl::vector<u64>& mailIds, i64 at)
{
	const MailBox to = moveType == MailMoveType::KEEP ? MailBox::MAILBOX_ARCHIVE : MailBox::MAILBOX_DELETED;
	foreach_const(it, mailIds) {
		if(!backend.MoveMail(accountUID, *it, to, at)) return false;
	}
	return true;
}

void CollectExpiredMail(const PlayerProfile& profile, i64 now, eastl::vector<u64>* out)
{
	out->clear();
	foreach_const(it, profile.mails) {
		if(it->mailbox == MailBox::MAILBOX_INBOX && it->expireAt > 0 && it->expireAt <= now) out->push_back(it->mailId);
	}
}
