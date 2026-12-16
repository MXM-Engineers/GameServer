#include "game.h"
#include "coordinator.h"
#include "mail.h"
#include "level.h"
#include <mxm/game_content.h>
#include <EASTL/shared_ptr.h>
#include <EASTL/sort.h>
#include <time.h>

static const u32 DEV_MAIL_DEFAULT_GOLD = 1000;
static const u32 DEV_MAIL_DEFAULT_ITEM = 132199191;

typedef eastl::shared_ptr<MailSendResult> MailSendResultPtr;

static Account* MailActor(const ClientLocalMapping* plidMap, const eastl::array<Account*,HubGame::MAX_PLAYERS>& accounts, ClientHandle clientHd)
{
	const i32 userID = plidMap->Get(clientHd);
	Account* account = accounts[userID];
	ASSERT(account);
	return account;
}

static void SortNewestFirst(eastl::vector<const ProfileMail*>* list)
{
	eastl::sort(list->begin(), list->end(), [](const ProfileMail* a, const ProfileMail* b) { return a->mailId > b->mailId; });
}

void HubGame::OnPlayerMailShowList(ClientHandle clientHd, u8 mailboxType)
{
	Account* account = MailActor(plidMap, playerAccountData, clientHd);
	Player* player = FindPlayer(clientHd);
	ASSERT(player);

	eastl::vector<const ProfileMail*> list;
	if(mailboxType == (u8)MailBox::MAILBOX_INBOX || mailboxType == (u8)MailBox::MAILBOX_ARCHIVE) {
		foreach_const(it, account->profile.mails) {
			if((u8)it->mailbox == mailboxType) list.push_back(&*it);
		}
	}
	else if(mailboxType != (u8)MailBox::MAILBOX_SHOP) {
		WARN("[client%x] HubGame :: mail list for unknown mailbox %u refused (account=%u)", (u32)clientHd, mailboxType, (u32)account->UID);
		return;
	}

	SortNewestFirst(&list);
	if(mailboxType == (u8)MailBox::MAILBOX_INBOX) {
		foreach_const(it, list) {
			if((*it)->mailId > player->mailListedUpTo) player->mailListedUpTo = (*it)->mailId;
		}
	}
	LOG("[client%x] HubGame :: mail list (account=%u mailbox=%u count=%d)", (u32)clientHd, (u32)account->UID, mailboxType, (i32)list.size());
	replication.SendMailList(clientHd, mailboxType, list);
}

void HubGame::OnPlayerMailGetNewMail(ClientHandle clientHd)
{
	Account* account = MailActor(plidMap, playerAccountData, clientHd);
	Player* player = FindPlayer(clientHd);
	ASSERT(player);

	eastl::vector<const ProfileMail*> list;
	foreach_const(it, account->profile.mails) {
		if(it->mailbox == MailBox::MAILBOX_INBOX && it->mailId > player->mailListedUpTo) list.push_back(&*it);
	}
	SortNewestFirst(&list);
	foreach_const(it, list) {
		if((*it)->mailId > player->mailListedUpTo) player->mailListedUpTo = (*it)->mailId;
	}
	LOG("[client%x] HubGame :: new inbox mail (account=%u count=%d)", (u32)clientHd, (u32)account->UID, (i32)list.size());
	replication.SendMailListNewInbox(clientHd, list);
}

void HubGame::OnPlayerMailRead(ClientHandle clientHd, u64 mailId)
{
	Account* account = MailActor(plidMap, playerAccountData, clientHd);
	ProfileMail* mail = account->profile.FindMail(mailId);
	if(!mail) {
		WARN("[client%x] HubGame :: mail read refused (account=%u mail=%llu not in the inbox or archive)", (u32)clientHd, (u32)account->UID, (unsigned long long)mailId);
		return;
	}

	const bool changed = !mail->read;
	if(changed) {
		mail->read = true;
		if(account->profileStored) {
			const AccountUID accountUID = account->UID;
			GetGameStore().QueueWrite("MailRead", [accountUID, mailId](GameStoreBackend& b) {
				return b.MarkMailRead(accountUID, mailId);
			});
		}
	}

	LOG("[client%x] HubGame :: mail read (account=%u mail=%llu first=%d)", (u32)clientHd, (u32)account->UID, (unsigned long long)mailId, changed);
	replication.SendMailRead(clientHd, *mail);
	if(changed) replication.SendMailUnreadNotice(clientHd, account->profile.CountMail());
}

void HubGame::OnPlayerMailWrite(ClientHandle clientHd, const wchar* nickname, i32 nicknameLen, const wchar* subject, i32 subjectLen, const wchar* content, i32 contentLen)
{
	Account* account = MailActor(plidMap, playerAccountData, clientHd);

	const ErrorType check = CheckMailText(nicknameLen, subjectLen, contentLen);
	if(check != ErrorType::SUCCESS) {
		WARN("[client%x] HubGame :: mail write refused (account=%u result=%u)", (u32)clientHd, (u32)account->UID, (u32)check);
		replication.SendMailWriteResult(clientHd, check);
		return;
	}
	if(!account->profileStored) {
		WARN("[client%x] HubGame :: mail write refused: mail needs a stored profile (RequireLoginSession=1)", (u32)clientHd);
		replication.SendMailWriteResult(clientHd, ErrorType::MAIL_WRITE_INVALID_NICKNAME);
		return;
	}
	if(!IsNicknameWellFormed(nickname, nicknameLen)) {
		replication.SendMailWriteResult(clientHd, ErrorType::MAIL_WRITE_INVALID_NICKNAME);
		return;
	}

	const AccountUID me = account->UID;
	const WideString typed(nickname, nicknameLen);
	ProfileMail draft;
	draft.kind = MailKind::PLAYER;
	draft.fromUID = me;
	draft.fromNickname = account->nickname;
	draft.subject.assign(subject, subjectLen);
	draft.content.assign(content, contentLen);
	const i32 capacity = mailCapacity;
	const i64 expireSec = mailExpireSec;
	MailSendResultPtr r = eastl::make_shared<MailSendResult>();

	GetGameStore().QueueTask("MailWrite", [me, typed, draft, capacity, expireSec, r](GameStoreBackend& b, AccountDirectory& d) {
		return StoreMailSend(b, d, me, typed, draft, capacity, expireSec, (i64)time(nullptr), r.get());
	}, [this, me, typed, r](bool ok, u64 seq) {
		if(!ok) r->result = ErrorType::MAIL_WRITE_INVALID_NICKNAME;
		const WideString shown = r->targetNickname.empty() ? typed : r->targetNickname;
		LOG("HubGame :: mail write (account=%u to='%ls' uid=%u mail=%llu result=%u)", (u32)me, shown.data(), (u32)r->targetUID, (unsigned long long)r->mail.mailId, (u32)r->result);

		ClientHandle actorHd;
		if(FindOnlineAccount(me, &actorHd)) replication.SendMailWriteResult(actorHd, r->result);
		if(r->result != ErrorType::SUCCESS) return;

		const ProfileMail mail = r->mail;
		ApplySocial(seq, r->targetUID, [mail](Account& a) { a.profile.AddMail(mail); }, [this](Account& a, ClientHandle hd) {
			replication.SendMailUnreadNotice(hd, a.profile.CountMail());
		});
	});
}

bool HubGame::SendSystemMail(const WideString& recipientNickname, const ProfileMail& draft, AccountUID replyTo)
{
	if(draft.exp < 0 || draft.exp > EXP_GRANT_MAX || draft.guildFund < 0 || draft.guildFund > GUILD_FUND_MAX) {
		WARN("HubGame :: system mail to '%ls' refused: bad exp %lld or guild fund %d", recipientNickname.data(), (long long)draft.exp, draft.guildFund);
		return false;
	}
	if(draft.money < 0 || draft.money > CURRENCY_MAX || draft.ccoin < 0 || draft.ccoin > CURRENCY_MAX || !CheckSystemMailItems(GetGameXmlContent().itemCatalogue, draft.items)) {
		WARN("HubGame :: system mail to '%ls' refused: bad attachments (money=%lld ccoin=%lld items=%d)", recipientNickname.data(), (long long)draft.money, (long long)draft.ccoin, (i32)draft.items.size());
		return false;
	}

	const i64 expireSec = mailExpireSec;
	MailSendResultPtr r = eastl::make_shared<MailSendResult>();
	ProfileMail mail = draft;
	mail.kind = MailKind::SYSTEM;
	mail.fromUID = AccountUID::INVALID;

	GetGameStore().QueueTask("SystemMail", [recipientNickname, mail, expireSec, r](GameStoreBackend& b, AccountDirectory& d) {
		return StoreMailSend(b, d, AccountUID::INVALID, recipientNickname, mail, 0, expireSec, (i64)time(nullptr), r.get());
	}, [this, recipientNickname, replyTo, r](bool ok, u64 seq) {
		if(!ok) r->result = ErrorType::MAIL_WRITE_INVALID_NICKNAME;
		LOG("HubGame :: system mail (to='%ls' uid=%u mail=%llu money=%lld ccoin=%lld exp=%lld fund=%d items=%d result=%u)", recipientNickname.data(), (u32)r->targetUID,
			(unsigned long long)r->mail.mailId, (long long)r->mail.money, (long long)r->mail.ccoin, (long long)r->mail.exp, r->mail.guildFund, (i32)r->mail.items.size(), (u32)r->result);

		ClientHandle replyHd;
		if(replyTo != AccountUID::INVALID && FindOnlineAccount(replyTo, &replyHd)) {
			if(r->result == ErrorType::SUCCESS) SendDbgMsg(replyHd, LFMT(L"System mail %llu sent to %ls", (unsigned long long)r->mail.mailId, r->targetNickname.data()));
			else SendDbgMsg(replyHd, LFMT(L"System mail not sent: no account named '%ls'", recipientNickname.data()));
		}
		if(r->result != ErrorType::SUCCESS) return;

		const ProfileMail stored = r->mail;
		ApplySocial(seq, r->targetUID, [stored](Account& a) { a.profile.AddMail(stored); }, [this](Account& a, ClientHandle hd) {
			replication.SendMailUnreadNotice(hd, a.profile.CountMail());
		});
	});
	return true;
}

void HubGame::OnPlayerMailGetAttachment(ClientHandle clientHd, const u64* mailIds, i32 count)
{
	Account* account = MailActor(plidMap, playerAccountData, clientHd);
	PlayerProfile& profile = account->profile;

	if(count <= 0 || count > MAIL_MOVE_MAX_IDS) {
		WARN("[client%x] HubGame :: mail take refused (account=%u count=%d)", (u32)clientHd, (u32)account->UID, count);
		return;
	}

	for(i32 i = 0; i < count; i++) {
		const u64 mailId = mailIds[i];
		MailTakeGuild takerGuild;
		const GuildRow* guild = guilds.GuildOf(account->UID);
		if(guild && account->profileStored) {
			takerGuild.guildId = guild->guildId;
			takerGuild.fund = guild->fund;
		}
		MailTakePlan plan;
		const ErrorType result = PlanMailTake(GetGameXmlContent().itemCatalogue, profile, mailId, takerGuild, GetGameStore().ItemUIDs(), &plan);
		const ProfileMail* mail = profile.FindMail(mailId);
		const i64 expireAt = mail ? mail->expireAt : 0;
		if(result != ErrorType::SUCCESS) {
			WARN("[client%x] HubGame :: mail take refused (account=%u mail=%llu result=%u)", (u32)clientHd, (u32)account->UID, (unsigned long long)mailId, (u32)result);
			replication.SendMailGetAttachmentResult(clientHd, result, mailId, expireAt, plan.taken, plan.remain);
			continue;
		}

		ApplyMailTake(&profile, plan);
		const i64 goldAfterMail = profile.gold;
		ExpGrantPlan expPlan;
		bool expGranted = false;
		if(plan.exp > 0) {
			const ExpTable& table = GetExpTable();
			if(!table.IsValidState(profile.accountLevel, profile.accountExp) || !PlanExpGrant(table, GetGameXmlContent().itemCatalogue, profile, plan.exp, GetGameStore().ItemUIDs(), &expPlan)) {
				WARN("[client%x] HubGame :: mail %llu exp %lld dropped: stored level %d with %lld exp does not fit ExpInfo.xml", (u32)clientHd, (unsigned long long)mailId, (long long)plan.exp, profile.accountLevel, (long long)profile.accountExp);
			}
			else if(expPlan.granted < plan.exp) {
				WARN("[client%x] HubGame :: mail %llu exp: %lld of %lld granted, the rest is past the top level", (u32)clientHd, (unsigned long long)mailId, (long long)expPlan.granted, (long long)plan.exp);
			}
			if(expPlan.granted > 0) {
				ApplyExpGrant(&profile, expPlan);
				expGranted = true;
			}
		}
		LOG("[client%x] HubGame :: mail take (account=%u mail=%llu money=%lld ccoin=%lld exp=%lld fund=%lld guild=%u rows=%d grown=%d taken=%d remain=%d gold=%lld)", (u32)clientHd, (u32)account->UID,
			(unsigned long long)mailId, (long long)plan.money, (long long)plan.ccoin, (long long)plan.exp, (long long)plan.guildFund, plan.guildId, (i32)plan.items.size(), (i32)plan.grown.size(),
			(i32)plan.taken.size(), (i32)plan.remain.size(), (long long)profile.gold);

		if(account->profileStored) {
			const AccountUID accountUID = account->UID;
			const i64 at = (i64)time(nullptr);
			GetGameStore().QueueWrite("MailTake", [accountUID, plan, expPlan, expGranted, at](GameStoreBackend& b) {
				return WriteMailTake(b, accountUID, plan, at) && (!expGranted || WriteExpGrant(b, accountUID, expPlan, at));
			});
		}
		if(plan.guildFund > 0) GrantMailGuildFund(clientHd, *account, plan.guildId, plan.guildFund, mailId);

		if(plan.money > 0) replication.SendMoney(clientHd, goldAfterMail, AssetChangeReason::MAIL_ATTACHMENT);
		if(plan.ccoin > 0) replication.SendCCoin(clientHd, profile.ccoin, AssetChangeReason::MAIL_ATTACHMENT);
		if(!plan.items.empty() || !plan.grown.empty()) {
			eastl::vector<ProfileItem> notices;
			ItemGrantNotices(profile, plan.items, plan.grown, &notices);
			replication.SendItemUpdate(clientHd, notices.data(), (i32)notices.size(), 0);
		}
		if(expGranted) NotifyAccountLevelPlan(clientHd, expPlan, "mail");
		replication.SendMailGetAttachmentResult(clientHd, ErrorType::SUCCESS, mailId, expireAt, plan.taken, plan.remain);
	}
}

void HubGame::OnPlayerMailMove(ClientHandle clientHd, u8 moveType, const u64* mailIds, i32 count)
{
	Account* account = MailActor(plidMap, playerAccountData, clientHd);
	PlayerProfile& profile = account->profile;

	if(moveType != (u8)MailMoveType::KEEP && moveType != (u8)MailMoveType::DISCARD) {
		WARN("[client%x] HubGame :: mail move refused (account=%u moveType=%u unknown)", (u32)clientHd, (u32)account->UID, moveType);
		return;
	}
	if(count <= 0 || count > MAIL_MOVE_MAX_IDS) {
		WARN("[client%x] HubGame :: mail move refused (account=%u count=%d)", (u32)clientHd, (u32)account->UID, count);
		return;
	}

	const MailMoveType type = (MailMoveType)moveType;
	eastl::vector<u64> moved;
	const ErrorType result = PlanMailMove(profile, type, mailIds, count, mailCapacity, &moved);
	LOG("[client%x] HubGame :: mail move (account=%u moveType=%u asked=%d moved=%d result=%u)", (u32)clientHd, (u32)account->UID, moveType, count, (i32)moved.size(), (u32)result);
	if(result == ErrorType::SUCCESS && !moved.empty()) {
		ApplyMailMove(&profile, type, moved);
		if(account->profileStored) {
			const AccountUID accountUID = account->UID;
			const i64 at = (i64)time(nullptr);
			GetGameStore().QueueWrite("MailMove", [accountUID, type, moved, at](GameStoreBackend& b) {
				return WriteMailMove(b, accountUID, type, moved, at);
			});
		}
	}

	replication.SendMailMoveResult(clientHd, result);
	if(result == ErrorType::SUCCESS && !moved.empty()) replication.SendMailUnreadNotice(clientHd, profile.CountMail());
}

void HubGame::OnPlayerMailReportSpam(ClientHandle clientHd, const wchar* senderNickname, i32 senderNicknameLen, u64 mailId)
{
	Account* account = MailActor(plidMap, playerAccountData, clientHd);
	const ProfileMail* mail = account->profile.FindMail(mailId);
	const WideString sender(senderNickname, senderNicknameLen);
	LOG("[client%x] HubGame :: mail spam report (account=%u mail=%llu sender='%ls' known=%d from_uid=%u)", (u32)clientHd, (u32)account->UID,
		(unsigned long long)mailId, sender.data(), mail != nullptr, mail ? (u32)mail->fromUID : 0);

	if(mail && account->profileStored) {
		const AccountUID accountUID = account->UID;
		const i64 at = (i64)time(nullptr);
		GetGameStore().QueueWrite("MailReport", [accountUID, mailId, at](GameStoreBackend& b) {
			return b.AddMailReport(accountUID, mailId, at);
		});
	}
	replication.SendMailReportResult(clientHd, ErrorType::SUCCESS);
}

void HubGame::SweepExpiredMail(i64 now)
{
	eastl::vector<u64> expired;
	foreach_const(it, accountClientHandleMap) {
		ClientHandle clientHd;
		Account* account = FindOnlineAccount(it->first, &clientHd);
		if(!account) continue;

		CollectExpiredMail(account->profile, now, &expired);
		if(expired.empty()) continue;

		i32 forfeited = 0;
		foreach_const(id, expired) {
			const ProfileMail* mail = account->profile.FindMail(*id);
			if(mail && mail->HasAttachment()) forfeited++;
		}
		LOG("[client%x] HubGame :: %d expired mail(s) moved to deleted (account=%u, %d with untaken attachments forfeited)", (u32)clientHd, (i32)expired.size(), (u32)account->UID, forfeited);

		ApplyMailMove(&account->profile, MailMoveType::DISCARD, expired);
		if(account->profileStored) {
			const AccountUID accountUID = account->UID;
			const eastl::vector<u64> ids = expired;
			GetGameStore().QueueWrite("MailExpire", [accountUID, ids, now](GameStoreBackend& b) {
				return WriteMailMove(b, accountUID, MailMoveType::DISCARD, ids, now);
			});
		}
		replication.SendMailUnreadNotice(clientHd, account->profile.CountMail());
	}
}

static bool NextToken(const wchar*& cursor, const wchar* end, WideString* out)
{
	while(cursor < end && *cursor == L' ') cursor++;
	if(cursor >= end) return false;
	const wchar* start = cursor;
	while(cursor < end && *cursor != L' ') cursor++;
	out->assign(start, cursor - start);
	return true;
}

static bool ParseU32(const WideString& token, u32* out)
{
	if(token.empty() || token.size() > 10) return false;
	u64 value = 0;
	foreach_const(it, token) {
		if(*it < L'0' || *it > L'9') return false;
		value = value * 10 + (u64)(*it - L'0');
	}
	if(value > 0xFFFFFFFFull) return false;
	*out = (u32)value;
	return true;
}

bool HubGame::ParseMailCommand(ClientHandle clientHd, const wchar* args, i32 len)
{
	Account* account = MailActor(plidMap, playerAccountData, clientHd);
	const wchar* cursor = args;
	const wchar* end = args + MAX(len, 0);

	WideString recipient;
	if(!NextToken(cursor, end, &recipient) || recipient == L".") recipient = account->nickname;

	u32 gold = DEV_MAIL_DEFAULT_GOLD;
	u32 itemIndex = DEV_MAIL_DEFAULT_ITEM;
	u32 itemCount = 1;
	WideString token;
	if(NextToken(cursor, end, &token) && !ParseU32(token, &gold)) {
		SendDbgMsg(clientHd, L"Usage: !mail [nickname|.] [gold] [itemDocIndex|0] [count] [subject...]");
		return true;
	}
	if(NextToken(cursor, end, &token) && !ParseU32(token, &itemIndex)) {
		SendDbgMsg(clientHd, L"Usage: !mail [nickname|.] [gold] [itemDocIndex|0] [count] [subject...]");
		return true;
	}
	if(NextToken(cursor, end, &token) && (!ParseU32(token, &itemCount) || itemCount == 0)) {
		SendDbgMsg(clientHd, L"Usage: !mail [nickname|.] [gold] [itemDocIndex|0] [count] [subject...]");
		return true;
	}
	while(cursor < end && *cursor == L' ') cursor++;
	WideString subject(cursor, end - cursor);
	if(subject.empty()) subject = L"System mail";
	if((i32)subject.size() > MAIL_SUBJECT_MAX_LEN) subject.resize(MAIL_SUBJECT_MAX_LEN);

	ProfileMail draft;
	draft.gm = true;
	draft.fromNickname = L"System";
	draft.subject = subject;
	draft.content = L"Sent with the hub !mail dev command.";
	draft.money = gold;
	if(itemIndex != 0) {
		MailItem item;
		item.docIndex = (ItemDocIndex)itemIndex;
		item.count = (i32)itemCount;
		draft.items.push_back(item);
	}

	LOG("[client%x] HubGame :: dev command !mail (account=%u to='%ls' gold=%u item=%u count=%u)", (u32)clientHd, (u32)account->UID, recipient.data(), gold, itemIndex, itemCount);
	if(!SendSystemMail(recipient, draft, account->UID)) {
		SendDbgMsg(clientHd, LFMT(L"System mail refused: item %u is unknown, has no inventory tab, or the count is too large", itemIndex));
	}
	return true;
}
