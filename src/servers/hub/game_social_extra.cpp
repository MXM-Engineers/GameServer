#include "game.h"
#include "coordinator.h"
#include "config.h"
#include "master_unlock.h"
#include <common/gm_command.h>
#include <EASTL/shared_ptr.h>
#include <EASTL/sort.h>
#include <time.h>

static ItemDocIndex g_RenamerItem = ItemDocIndex::INVALID;

bool RenamerItemLoad(const wchar* dataDir)
{
	if(!FindUniqueEtcItem(dataDir, "ETC_TYPE_RENAMER", &g_RenamerItem)) return false;
	LOG("HubGame :: nickname changes use item %u (ETC_TYPE_RENAMER)", (u32)g_RenamerItem);
	return true;
}

ItemDocIndex RenamerItem()
{
	return g_RenamerItem;
}

i64 HubServerDay(i64 now)
{
	return GuildServerDay(now, Config().GuildDayResetHourUtc);
}

void RollComradeDay(PlayerProfile* profile, i64 day)
{
	if(profile->comradeDay == day) return;
	profile->comradeDay = day;
	profile->comradeUsed = 0;
}

void HubGame::SendComradeInfo(ClientHandle clientHd, const PlayerProfile& profile)
{
	const i32 perDay = Config().ServiceRuleComradeCountPerDay;
	replication.SendPveComradeInfo(clientHd, eastl::max(0, perDay - profile.comradeUsed), perDay);
}

bool HubGame::UseComrade(ClientHandle clientHd, const char* source)
{
	const i32 userID = plidMap->Get(clientHd);
	Account* account = playerAccountData[userID];
	ASSERT(account);
	PlayerProfile& profile = account->profile;

	const i64 day = HubServerDay((i64)time(nullptr));
	RollComradeDay(&profile, day);
	if(profile.comradeUsed >= Config().ServiceRuleComradeCountPerDay) return false;
	profile.comradeUsed++;
	LOG("[client%x] HubGame :: comrade used (account=%u source=%s used=%d of %d day=%lld)", (u32)clientHd, (u32)account->UID, source, profile.comradeUsed, Config().ServiceRuleComradeCountPerDay, (long long)day);

	if(account->profileStored) {
		const AccountUID accountUID = account->UID;
		const i32 used = profile.comradeUsed;
		GetGameStore().QueueWrite("ComradeUse", [accountUID, day, used](GameStoreBackend& b) {
			return b.SetComradeUse(accountUID, day, used);
		});
	}
	SendComradeInfo(clientHd, profile);
	return true;
}

void HubGame::SendRecommendedFriends(ClientHandle clientHd)
{
	const i32 userID = plidMap->Get(clientHd);
	const Account* account = playerAccountData[userID];
	ASSERT(account);
	const PlayerProfile& profile = account->profile;

	struct Candidate
	{
		const Account* account;
		i32 levelGap;
	};
	eastl::vector<Candidate> candidates;
	foreach_const(it, accountClientHandleMap) {
		if(it->first == account->UID) continue;
		const Account* other = playerAccountData[plidMap->Get(it->second)];
		if(!other || other->nickname.empty()) continue;
		if(profile.FindFriend(other->UID) || profile.IsBlocking(other->UID) || other->profile.IsBlocking(account->UID)) continue;
		if(profile.HasRequestIn(other->UID) || profile.HasRequestOut(other->UID)) continue;
		candidates.push_back(Candidate{ other, other->profile.accountLevel > profile.accountLevel ? other->profile.accountLevel - profile.accountLevel : profile.accountLevel - other->profile.accountLevel });
	}
	eastl::sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) {
		if(a.levelGap != b.levelGap) return a.levelGap < b.levelGap;
		return (u32)a.account->UID < (u32)b.account->UID;
	});

	eastl::vector<FriendCandidateWire> wire;
	for(i32 i = 0; i < (i32)candidates.size() && i < Config().RecommendedFriendMax; i++) {
		FriendCandidateWire entry;
		entry.nickname = candidates[i].account->nickname;
		entry.leaderCreatureIndex = LeaderCreatureIndex(candidates[i].account->profile.leaderClass);
		wire.push_back(entry);
	}
	LOG("[client%x] HubGame :: recommended friends (account=%u online candidates=%d sent=%d)", (u32)clientHd, (u32)account->UID, (i32)candidates.size(), (i32)wire.size());
	replication.SendRecommendedFriends(clientHd, wire);
}

void HubGame::FriendsOnLeaderChange(const Account& account)
{
	const u32 creatureIndex = LeaderCreatureIndex(account.profile.leaderClass);
	i32 sent = 0;
	foreach_const(it, account.profile.friends) {
		ClientHandle friendHd;
		Account* online = FindOnlineAccount(it->accountUID, &friendHd);
		if(!online) continue;
		ProfileFriend* me = online->profile.FindFriend(account.UID);
		if(!me) continue;
		me->peer.leaderClass = account.profile.leaderClass;
		replication.SendFriendLeaderChanged(friendHd, account.nickname, creatureIndex);
		sent++;
	}
	LOG("HubGame :: leader of %ls is now class %d, told %d online friend(s)", account.nickname.data(), (i32)account.profile.leaderClass, sent);
}

ErrorType HubGame::NicknameChangeAllowed(const Account& account, const wchar* nickname, i32 len) const
{
	if(!account.profileStored) return ErrorType::NICKNAME_SYSTEM_ERROR;
	if(account.profile.renamePending) return ErrorType::NICKNAME_PENDING;
	if(CountInventoryItems(account.profile, RenamerItem()) < 1) return ErrorType::NICKNAME_NO_ITEM;
	if(!IsNicknameWellFormed(nickname, len)) return ErrorType::NICKNAME_USES_INVALID_FORMAT;
	if(SameNickname(account.nickname.data(), (i32)account.nickname.size(), nickname, len)) return ErrorType::NICKNAME_OVERLAP;
	return ErrorType::SUCCESS;
}

void HubGame::OnPlayerCheckNickname(ClientHandle clientHd, const wchar* nickname, i32 len)
{
	const i32 userID = plidMap->Get(clientHd);
	Account* account = playerAccountData[userID];
	ASSERT(account);

	const WideString typed(nickname, eastl::min(len, (i32)NICKNAME_MAX_LEN));
	const ErrorType allowed = NicknameChangeAllowed(*account, nickname, len);
	if(allowed != ErrorType::SUCCESS) {
		replication.SendNicknameCheckResult(clientHd, allowed, typed.data(), (i32)typed.size());
		return;
	}

	const AccountUID me = account->UID;
	eastl::shared_ptr<NicknameResult> r = eastl::make_shared<NicknameResult>(NicknameResult::DATABASE_FAILURE);
	GetGameStore().QueueTask("NicknameCheck", [me, typed, r](GameStoreBackend&, AccountDirectory& d) {
		*r = d.CheckNickname(me, typed.data(), (i32)typed.size(), (i64)time(nullptr));
		return true;
	}, [this, me, typed, r](bool ok, u64) {
		ClientHandle actorHd;
		if(!FindOnlineAccount(me, &actorHd)) return;
		replication.SendNicknameCheckResult(actorHd, NicknameErrorType(ok ? *r : NicknameResult::DATABASE_FAILURE), typed.data(), (i32)typed.size());
	});
}

void HubGame::OnPlayerSetNickname(ClientHandle clientHd, const wchar* nickname, i32 len)
{
	const i32 userID = plidMap->Get(clientHd);
	Account* account = playerAccountData[userID];
	ASSERT(account);

	const WideString typed(nickname, eastl::min(len, (i32)NICKNAME_MAX_LEN));
	const ErrorType allowed = NicknameChangeAllowed(*account, nickname, len);
	if(allowed != ErrorType::SUCCESS) {
		WARN("[client%x] HubGame :: nickname change refused (account=%u result=%u)", (u32)clientHd, (u32)account->UID, (u32)allowed);
		replication.SendNicknameSetResult(clientHd, allowed, typed.data(), (i32)typed.size());
		return;
	}

	eastl::vector<ProfileItem> spent;
	eastl::vector<i32> taken;
	const bool planned = PlanItemSpend(account->profile, RenamerItem(), 1, &spent, &taken);
	ASSERT(planned && spent.size() == 1);
	const ProfileItem item = spent[0];

	const AccountUID me = account->UID;
	const WideString from = account->nickname;
	eastl::shared_ptr<NicknameResult> r = eastl::make_shared<NicknameResult>(NicknameResult::DATABASE_FAILURE);
	GetGameStore().QueueTask("NicknameChange", [me, from, typed, item, r](GameStoreBackend& b, AccountDirectory& d) {
		const i64 now = (i64)time(nullptr);
		*r = d.CheckNickname(me, typed.data(), (i32)typed.size(), now);
		if(*r != NicknameResult::OK) return true;

		bool pendingSet;
		if(!b.SetRenamePending(me, from, &pendingSet)) return false;
		if(!pendingSet) {
			*r = NicknameResult::RESERVED;
			return true;
		}
		*r = d.RenameNickname(me, typed.data(), (i32)typed.size(), now);
		if(*r != NicknameResult::OK) return b.ClearRenamePending(me);

		LedgerNote note;
		note.reason = AssetChangeReason::USE_RENAMER;
		note.docIndex = item.docIndex;
		note.quantity = 1;
		note.at = now;
		return b.RemoveItem(me, item.uid, 1, note);
	}, [this, me, from, typed, item, r](bool ok, u64 seq) {
		const NicknameResult result = !ok && *r == NicknameResult::OK ? NicknameResult::DATABASE_FAILURE : *r;
		LOG("HubGame :: nickname change (account=%u '%ls' -> '%ls' result=%d)", (u32)me, from.data(), typed.data(), (i32)result);
		if(result != NicknameResult::OK) {
			ClientHandle actorHd;
			if(FindOnlineAccount(me, &actorHd)) replication.SendNicknameSetResult(actorHd, NicknameErrorType(result), typed.data(), (i32)typed.size());
			return;
		}

		ApplySocial(seq, me, [item, from](Account& a) {
			if(a.profile.CheckRemoveItem(item.uid, 1) == ItemCheck::OK) a.profile.RemoveItem(item.uid, 1);
			a.profile.renamePending = true;
			a.profile.renameFrom = from;
		}, [this, me, typed, item](Account& a, ClientHandle hd) {
			replication.SendNicknameSetResult(hd, ErrorType::SUCCESS, typed.data(), (i32)typed.size());
			replication.SendItemUpdate(hd, &item, 1, 0);
			a.nickname = typed;
			CompleteNicknameChange(hd, a);
			replication.SendDisconnectReason(hd, Sv::DisconnectReason::BY_NICKNAME_CHANGE);
			pendingKicks.push_back(PendingKick{ me, (i64)time(nullptr) + 1 });
		});
	});
}

void HubGame::ForceNicknameChange(ClientHandle clientHd, const wchar* nickname, i32 len)
{
	const i32 userID = plidMap->Get(clientHd);
	Account* account = playerAccountData[userID];
	ASSERT(account);
	if(!IsNicknameWellFormed(nickname, len)) {
		SendDbgMsg(clientHd, L"Usage: #forcerename <nickname> (the player is logged out and must pick a new nickname at the next login)");
		return;
	}

	struct Forced
	{
		DirectoryLookup found = DirectoryLookup::FAILED;
		AccountUID uid = AccountUID::INVALID;
		WideString nickname;
		bool set = false;
	};
	const AccountUID staff = account->UID;
	const WideString typed(nickname, len);
	eastl::shared_ptr<Forced> r = eastl::make_shared<Forced>();
	GetGameStore().QueueTask("ForceNicknameChange", [typed, r](GameStoreBackend& b, AccountDirectory& d) {
		r->found = d.FindByNickname(typed.data(), (i32)typed.size(), &r->uid, &r->nickname);
		return r->found != DirectoryLookup::FOUND || b.SetRenamePending(r->uid, r->nickname, &r->set);
	}, [this, staff, typed, r](bool ok, u64 seq) {
		const bool forced = ok && r->set;
		LOG("HubGame :: forced nickname change (staff account=%u target='%ls' uid=%u found=%d stored=%d)", (u32)staff, typed.data(), (u32)r->uid, (i32)(r->found == DirectoryLookup::FOUND), forced);

		ClientHandle staffHd;
		if(FindOnlineAccount(staff, &staffHd)) {
			if(forced) SendDbgMsg(staffHd, LFMT(L"%ls must pick a new nickname at the next login.", r->nickname.data()));
			else if(r->found == DirectoryLookup::NOT_FOUND) SendDbgMsg(staffHd, LFMT(L"#forcerename: no player is called %ls.", typed.data()));
			else SendDbgMsg(staffHd, LFMT(L"#forcerename: %ls has a nickname change waiting already, or never entered the game.", typed.data()));
		}
		if(!forced) return;

		const AccountUID target = r->uid;
		const WideString from = r->nickname;
		ApplySocial(seq, target, [from](Account& a) {
			a.profile.renamePending = true;
			a.profile.renameFrom = from;
		}, [this, target](Account&, ClientHandle hd) {
			replication.SendDisconnectReason(hd, Sv::DisconnectReason::BY_NICKNAME_CHANGE);
			pendingKicks.push_back(PendingKick{ target, (i64)time(nullptr) + 1 });
		});
	});
}

void HubGame::RunPendingKicks(i64 now)
{
	for(i32 i = 0; i < (i32)pendingKicks.size();) {
		if(pendingKicks[i].at > now) {
			i++;
			continue;
		}
		ClientHandle clientHd;
		if(FindOnlineAccount(pendingKicks[i].accountUID, &clientHd)) {
			LOG("[client%x] HubGame :: disconnecting account %u for its nickname change", (u32)clientHd, (u32)pendingKicks[i].accountUID);
			replication.server->DisconnectClient(clientHd);
		}
		pendingKicks.erase(pendingKicks.begin() + i);
	}
}

void HubGame::CompleteNicknameChange(ClientHandle clientHd, Account& account)
{
	PlayerProfile& profile = account.profile;
	if(!profile.renamePending) return;
	if(SameNickname(profile.renameFrom.data(), (i32)profile.renameFrom.size(), account.nickname.data(), (i32)account.nickname.size())) {
		WARN("[client%x] HubGame :: account %u still has its old nickname '%ls', the change stays pending", (u32)clientHd, (u32)account.UID, account.nickname.data());
		return;
	}

	const WideString oldNickname = profile.renameFrom;
	const WideString& newNickname = account.nickname;
	profile.renamePending = false;
	profile.renameFrom.clear();
	if(account.profileStored) {
		const AccountUID accountUID = account.UID;
		GetGameStore().QueueWrite("NicknameChanged", [accountUID](GameStoreBackend& b) {
			return b.ClearRenamePending(accountUID);
		});
	}

	i32 toldFriends = 0;
	foreach_const(it, accountClientHandleMap) {
		Account* other = playerAccountData[plidMap->Get(it->second)];
		if(!other || other == &account) continue;
		foreach(f, other->profile.friends) {
			if(f->accountUID != account.UID) continue;
			f->nickname = newNickname;
			replication.SendFriendNicknameChanged(it->second, oldNickname, newNickname);
			toldFriends++;
		}
		foreach(c, other->profile.requestsIn) if(c->accountUID == account.UID) c->nickname = newNickname;
		foreach(c, other->profile.requestsOut) if(c->accountUID == account.UID) c->nickname = newNickname;
		foreach(c, other->profile.blocks) if(c->accountUID == account.UID) c->nickname = newNickname;
	}

	i32 toldMembers = 0;
	GuildRow* guild = guilds.GuildOf(account.UID);
	if(guild) {
		GuildMember* member = guild->FindMember(account.UID);
		ASSERT(member);
		member->nickname = newNickname;
		const u32 guildId = guild->guildId;
		const GuildHistoryEntry entry = MakeGuildHistory(GuildHistoryEvent::NICKCHANGE, (i64)time(nullptr), oldNickname, newNickname, 0, 0);
		GetGameStore().QueueWrite("GuildNicknameHistory", [guildId, entry](GameStoreBackend& b) {
			return b.AddGuildHistory(guildId, entry, GetGuildRules().historyMax);
		});
		SendToGuild(*guild, AccountUID::INVALID, [this, &oldNickname, &newNickname, &toldMembers](ClientHandle hd) {
			replication.SendGuildMemberNicknameChanged(hd, oldNickname, newNickname);
			toldMembers++;
		});
	}
	foreach(g, guilds.guilds) {
		foreach(inv, g->invitations) {
			if(inv->inviteeUID == account.UID) inv->inviteeNickname = newNickname;
			if(inv->inviterUID == account.UID) inv->inviterNickname = newNickname;
		}
		foreach(req, g->joinRequests) {
			if(req->candidateUID == account.UID) req->nickname = newNickname;
		}
	}

	LOG("[client%x] HubGame :: nickname change done (account=%u '%ls' -> '%ls', %d online friend(s) and %d guild member(s) told, guild=%u)", (u32)clientHd, (u32)account.UID,
		oldNickname.data(), newNickname.data(), toldFriends, toldMembers, guild ? guild->guildId : 0);
}

void HubGame::RunSocialGmCommand(ClientHandle clientHd, const GmCommand& cmd)
{
	const i64 count = cmd.args.empty() ? 1 : cmd.args[0];
	if(count < 1 || count > 255) {
		SendDbgMsg(clientHd, L"Usage: #comrade [count 1-255] (use comrade slots of today)");
		return;
	}
	i32 used = 0;
	for(i64 i = 0; i < count; i++) {
		if(!UseComrade(clientHd, "GM")) break;
		used++;
	}
	SendDbgMsg(clientHd, LFMT(L"Used %d comrade slot(s) of today.", used));
}
