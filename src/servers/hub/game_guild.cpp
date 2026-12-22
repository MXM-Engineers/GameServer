#include "game.h"
#include "coordinator.h"
#include <mxm/game_content.h>
#include <common/gm_command.h>
#include <EASTL/shared_ptr.h>
#include <time.h>

struct GuildCreateResult
{
	ErrorType result = ErrorType::GUILD_DB_ERROR;
	u32 guildId = 0;
};

GuildHistoryEntry GuildManagementEntry(GuildHistoryEvent eventType, const WideString& nickname, i64 at)
{
	return MakeGuildHistory(eventType, at, nickname, WideString(), 0, 0);
}

void RefreshGuildMemberSnapshot(GuildMember* member, const Account& account)
{
	member->nickname = account.nickname;
	member->peer = PeerOf(account);
	member->masterCount = (i32)account.profile.masters.size();
}

GuildProfileWire HubGame::MakeGuildProfileWire(const GuildRow& guild)
{
	const GuildRules& rules = GetGuildRules();
	const GuildMember* owner = guild.FindMember(guild.ownerUID);
	ASSERT(owner);

	const i64 day = rules.ServerDay((i64)time(nullptr));
	const bool today = guild.dailyDay == day;
	GuildProfileWire wire;
	wire.level = (u8)guild.level;
	wire.memberMax = (u8)rules.MemberMax(guild);
	wire.ownerNickname = owner->nickname;
	wire.curDailyStageGuildPoint = today ? guild.dailyStagePoint : 0;
	wire.maxDailyStageGuildPoint = rules.DailyStageMax(guild, day);
	wire.curDailyArenaGuildPoint = today ? guild.dailyArenaPoint : 0;
	wire.maxDailyArenaGuildPoint = rules.DailyArenaMax(guild, day);
	wire.todayRollCallCount = today ? (u8)eastl::min(guild.dailyRollCallCount, 0xFF) : 0;
	wire.rpRankNo = GuildRpRankNo(guild);
	return wire;
}

GuildMemberWire HubGame::MakeGuildMemberWire(const GuildMember& member)
{
	GuildMemberWire wire;
	wire.nickname = member.nickname;
	wire.membershipId = member.classId;
	wire.contributedGuildPoint = (i32)member.contributedPoint;
	wire.contributedGuildFund = (i32)member.contributedFund;
	wire.guildPvpWin = (u16)member.pvpWin;
	wire.guildPvpPlay = (u16)member.pvpPlay;

	const Account* online = FindOnlineAccount(member.accountUID, nullptr);
	if(online) {
		wire.level = (u16)online->profile.accountLevel;
		wire.leaderClassType = (u16)online->profile.leaderClass;
		wire.masterCount = (u16)online->profile.masters.size();
		wire.lastLogoutDate = 0;
	}
	else {
		wire.level = (u16)member.peer.accountLevel;
		wire.leaderClassType = member.peer.leaderClass == ClassType::NONE ? 0 : (u16)member.peer.leaderClass;
		wire.masterCount = (u16)member.masterCount;
		wire.lastLogoutDate = FriendWireTime(member.peer.lastLogoutAt);
	}
	return wire;
}

void HubGame::SetPlayerGuildTag(AccountUID accountUID, const WideString& tag)
{
	ClientHandle clientHd;
	Account* account = FindOnlineAccount(accountUID, &clientHd);
	if(!account) return;
	account->guildTag = tag;

	const i32 userID = plidMap->Get(clientHd);
	if(playerActorUID[userID] == ActorUID::INVALID) return;
	const WorldHub::ActorPlayer* actor = world.FindPlayerActor(playerActorUID[userID]);
	ASSERT(actor);
	LOG("[client%x] HubGame :: guild tag of %ls is now '%ls', respawning the leader", (u32)clientHd, account->nickname.data(), tag.data());
	SpawnLeader(clientHd, actor->classType, actor->skinIndex);
}

static GuildPresence PresenceFn(HubGame* game)
{
	return [game](AccountUID accountUID) { return game->PresenceOf(accountUID); };
}

GuildLoginWire HubGame::GuildOnConnect(Account& account)
{
	GuildLoginWire wire;
	GuildRow* guild = guilds.GuildOf(account.UID);
	if(!guild) {
		account.guildTag.clear();
		return wire;
	}

	GuildMember* member = guild->FindMember(account.UID);
	ASSERT(member);
	RefreshGuildMemberSnapshot(member, account);
	account.guildTag = guild->tag;
	wire.inGuild = true;
	wire.tag = guild->tag;
	wire.dissolutionDate = FriendWireTime(guild->dissolveAt);
	wire.firstTodayRollCall = GuildRollCallDue(*guild, account.UID, (i64)time(nullptr));
	GuildStatusRows(*guild, PresenceFn(this), &wire.statuses);
	LOG("HubGame :: account %u is in guild %u '%ls' [%ls]", (u32)account.UID, guild->guildId, guild->name.data(), guild->tag.data());
	return wire;
}

void HubGame::GuildAfterConnect(Account& account)
{
	const GuildRow* guild = guilds.GuildOf(account.UID);
	if(!guild) return;
	const u8 status = PresenceOf(account.UID);
	foreach_const(it, guild->members) {
		if(it->accountUID == account.UID) continue;
		ClientHandle memberHd;
		if(!FindOnlineAccount(it->accountUID, &memberHd)) continue;
		replication.SendGuildChannelEnter(memberHd, guild->name, account.nickname, status);
	}
	GuildRollCall(account);
}

void HubGame::GuildOnDisconnect(Account& account)
{
	foreach(g, guilds.guilds) {
		foreach(it, g->joinRequests) {
			if(it->candidateUID != account.UID) continue;
			it->peer = PeerOf(account);
			it->peer.lastLogoutAt = (i64)time(nullptr);
			it->masterCount = (i32)account.profile.masters.size();
		}
	}
	GuildRow* guild = guilds.GuildOf(account.UID);
	if(!guild) return;
	GuildMember* member = guild->FindMember(account.UID);
	ASSERT(member);
	RefreshGuildMemberSnapshot(member, account);
	member->peer.lastLogoutAt = (i64)time(nullptr);
	foreach_const(it, guild->members) {
		if(it->accountUID == account.UID) continue;
		ClientHandle memberHd;
		if(!FindOnlineAccount(it->accountUID, &memberHd)) continue;
		replication.SendGuildChannelLeave(memberHd, guild->name, account.nickname);
	}
}

Account* HubGame::GuildActor(ClientHandle clientHd)
{
	const i32 userID = plidMap->Get(clientHd);
	Account* account = playerAccountData[userID];
	ASSERT(account);
	return account;
}

void HubGame::SendToGuild(const GuildRow& guild, AccountUID except, const eastl::function<void(ClientHandle)>& send)
{
	foreach_const(it, guild.members) {
		if(it->accountUID == except) continue;
		ClientHandle memberHd;
		if(FindOnlineAccount(it->accountUID, &memberHd)) send(memberHd);
	}
}

void HubGame::BroadcastGuildStatus(const GuildRow& guild)
{
	eastl::vector<GuildStatusRow> rows;
	GuildStatusRows(guild, PresenceFn(this), &rows);
	SendToGuild(guild, AccountUID::INVALID, [this, &rows](ClientHandle hd) { replication.SendGuildMemberStatus(hd, rows); });
}

void HubGame::OnPlayerGuildCreate(ClientHandle clientHd, const wchar* name, i32 nameLen, const wchar* tag, i32 tagLen)
{
	Account* account = GuildActor(clientHd);
	PlayerProfile& profile = account->profile;
	const WideString typedName(name, nameLen);
	const WideString typedTag(tag, tagLen);
	const GuildRules& rules = GetGuildRules();

	ErrorType result = guilds.CheckCreate(rules, account->UID, profile.accountLevel, profile.gold, name, nameLen, tag, tagLen);
	if(result == ErrorType::SUCCESS && !account->profileStored) result = ErrorType::GUILD_DB_ERROR;
	if(result != ErrorType::SUCCESS) {
		LOG("[client%x] HubGame :: guild create refused (account=%u name='%ls' tag='%ls' level=%d gold=%lld result=%u)", (u32)clientHd, (u32)account->UID, typedName.data(), typedTag.data(), profile.accountLevel, (long long)profile.gold, (u32)result);
		replication.SendGuildCreateResult(clientHd, result, typedName, typedTag);
		return;
	}

	GuildCreation creation;
	creation.name = typedName;
	creation.nameKey = GuildNameKey(name, nameLen);
	creation.tag = typedTag;
	creation.emblemIndex = rules.DefaultEmblem();
	creation.regularClass = rules.RegularClass();
	creation.cost = rules.creationGold;
	creation.at = (i64)time(nullptr);

	ASSERT(profile.CanSpend(Currency::GOLD, creation.cost));
	profile.Spend(Currency::GOLD, creation.cost);
	guilds.BeginCreate(account->UID, creation.nameKey);

	const AccountUID master = account->UID;
	const WideString masterNickname = account->nickname;
	eastl::shared_ptr<GuildCreateResult> r = eastl::make_shared<GuildCreateResult>();

	GetGameStore().QueueTask("CreateGuild", [master, masterNickname, creation, r](GameStoreBackend& b, AccountDirectory&) {
		if(!b.CreateGuild(master, creation, &r->guildId, &r->result)) return false;
		if(r->result != ErrorType::SUCCESS) return true;
		return b.AddGuildHistory(r->guildId, GuildManagementEntry(GuildHistoryEvent::JOIN, masterNickname, creation.at), GetGuildRules().historyMax);
	}, [this, master, masterNickname, creation, r](bool ok, u64 seq) {
		guilds.EndCreate(master, creation.nameKey);
		if(!ok) r->result = ErrorType::GUILD_DB_ERROR;

		ClientHandle hd;
		Account* online = FindOnlineAccount(master, &hd);
		LOG("HubGame :: guild create (account=%u name='%ls' tag='%ls' guild=%u result=%u%s)", (u32)master, creation.name.data(), creation.tag.data(), r->guildId, (u32)r->result, online ? "" : " creator offline");

		if(r->result != ErrorType::SUCCESS) {
			if(online) {
				if(online->profile.storeSeq < seq) online->profile.Grant(Currency::GOLD, creation.cost);
				replication.SendGuildCreateResult(hd, r->result, creation.name, creation.tag);
			}
			return;
		}

		GuildRow guild;
		guild.guildId = r->guildId;
		guild.name = creation.name;
		guild.tag = creation.tag;
		guild.emblemIndex = creation.emblemIndex;
		guild.ownerUID = master;
		guild.createdAt = creation.at;
		guild.classes.push_back(creation.regularClass);
		GuildMember member;
		member.accountUID = master;
		member.nickname = masterNickname;
		member.classId = GUILD_MASTER_CLASS_ID;
		member.joinedAt = creation.at;
		if(online) RefreshGuildMemberSnapshot(&member, *online);
		guild.members.push_back(member);
		guilds.RemoveApplicationsOf(master);
		guilds.Add(guild);

		if(!online) return;
		replication.SendMoney(hd, online->profile.gold, AssetChangeReason::GUILD_CREATION);
		replication.SendGuildCreateResult(hd, ErrorType::SUCCESS, creation.name, creation.tag);
		SetPlayerGuildTag(master, creation.tag);
	});
}

void HubGame::OnPlayerGuildSetEmblem(ClientHandle clientHd, i32 emblemIndex)
{
	Account* account = GuildActor(clientHd);
	const ErrorType result = guilds.CheckSetEmblem(GetGuildRules(), account->UID, emblemIndex);
	if(result != ErrorType::SUCCESS) {
		LOG("[client%x] HubGame :: guild emblem refused (account=%u emblem=%d result=%u)", (u32)clientHd, (u32)account->UID, emblemIndex, (u32)result);
		replication.SendGuildEmblemResult(clientHd, result, emblemIndex);
		return;
	}

	GuildRow* guild = guilds.GuildOf(account->UID);
	guild->emblemIndex = emblemIndex;
	const u32 guildId = guild->guildId;
	GetGameStore().QueueWrite("SetGuildEmblem", [guildId, emblemIndex](GameStoreBackend& b) {
		return b.SetGuildEmblem(guildId, emblemIndex);
	});

	LOG("[client%x] HubGame :: guild %u emblem set to %d by account %u", (u32)clientHd, guildId, emblemIndex, (u32)account->UID);
	replication.SendGuildEmblemResult(clientHd, ErrorType::SUCCESS, emblemIndex);
	foreach_const(it, guild->members) {
		if(it->accountUID == account->UID) continue;
		ClientHandle memberHd;
		if(FindOnlineAccount(it->accountUID, &memberHd)) replication.SendGuildEmblemChanged(memberHd, emblemIndex);
	}
}

void HubGame::OnPlayerGuildGetProfile(ClientHandle clientHd)
{
	Account* account = GuildActor(clientHd);
	const GuildRow* guild = guilds.GuildOf(account->UID);
	if(!guild) {
		replication.SendGuildProfile(clientHd, ErrorType::GUILD_NOT_JOINED_GUILDUSER, nullptr, GuildProfileWire());
		return;
	}
	replication.SendGuildProfile(clientHd, ErrorType::SUCCESS, guild, MakeGuildProfileWire(*guild));
	SendGuildEmblemList(clientHd, *guild);
}

void HubGame::OnPlayerGuildGetMemberList(ClientHandle clientHd)
{
	Account* account = GuildActor(clientHd);
	eastl::vector<GuildMemberWire> wires;
	const GuildRow* guild = guilds.GuildOf(account->UID);
	if(!guild) {
		replication.SendGuildMemberList(clientHd, ErrorType::GUILD_NOT_JOINED_GUILDUSER, wires);
		return;
	}
	foreach_const(it, guild->members) {
		wires.push_back(MakeGuildMemberWire(*it));
	}
	replication.SendGuildMemberList(clientHd, ErrorType::SUCCESS, wires);
}

void HubGame::OnPlayerGuildGetMemberStatus(ClientHandle clientHd)
{
	Account* account = GuildActor(clientHd);
	eastl::vector<GuildStatusRow> rows;
	const GuildRow* guild = guilds.GuildOf(account->UID);
	if(guild) GuildStatusRows(*guild, PresenceFn(this), &rows);
	replication.SendGuildMemberStatus(clientHd, rows);
}

void HubGame::OnPlayerGuildGetPublicProfile(ClientHandle clientHd, const wchar* name, i32 len)
{
	const GuildRow* guild = guilds.FindByName(name, len);
	if(!guild) {
		replication.SendGuildPublicProfile(clientHd, ErrorType::GUILD_NOT_FOUND_GUILD, nullptr, GuildProfileWire());
		return;
	}
	replication.SendGuildPublicProfile(clientHd, ErrorType::SUCCESS, guild, MakeGuildProfileWire(*guild));
}

void HubGame::OnPlayerGuildGetPublicProfileFromUser(ClientHandle clientHd, const wchar* nickname, i32 len)
{
	const WideString typed(nickname, len);
	foreach_const(it, guilds.guilds) {
		const GuildMember* member = it->FindMemberByNickname(nickname, len);
		if(!member) continue;
		replication.SendGuildPublicProfileFromUser(clientHd, ErrorType::SUCCESS, &*it, MakeGuildProfileWire(*it), member->nickname);
		return;
	}
	replication.SendGuildPublicProfileFromUser(clientHd, ErrorType::GUILD_NOT_JOINED_GUILDUSER, nullptr, GuildProfileWire(), typed);
}

void HubGame::OnPlayerGuildGetHistory(ClientHandle clientHd)
{
	Account* account = GuildActor(clientHd);
	const GuildRow* guild = guilds.GuildOf(account->UID);
	if(!guild) {
		replication.SendGuildHistoryList(clientHd, ErrorType::GUILD_NOT_JOINED_GUILDUSER, eastl::vector<GuildHistoryEntry>());
		return;
	}

	const u32 guildId = guild->guildId;
	const AccountUID requester = account->UID;
	eastl::shared_ptr<eastl::vector<GuildHistoryEntry>> entries = eastl::make_shared<eastl::vector<GuildHistoryEntry>>();
	GetGameStore().QueueTask("LoadGuildHistory", [guildId, entries](GameStoreBackend& b, AccountDirectory&) {
		return b.LoadGuildHistory(guildId, GetGuildRules().historyMax, entries.get());
	}, [this, requester, entries](bool ok, u64) {
		ClientHandle hd;
		if(!FindOnlineAccount(requester, &hd)) return;
		if(!ok) entries->clear();
		replication.SendGuildHistoryList(hd, ok ? ErrorType::SUCCESS : ErrorType::GUILD_DB_ERROR, *entries);
	});
}

void HubGame::OnPlayerGuildQuit(ClientHandle clientHd)
{
	Account* account = GuildActor(clientHd);
	const ErrorType result = guilds.CheckLeave(account->UID);
	if(result != ErrorType::SUCCESS) {
		LOG("[client%x] HubGame :: guild quit refused (account=%u result=%u)", (u32)clientHd, (u32)account->UID, (u32)result);
		replication.SendGuildQuitResult(clientHd, result);
		return;
	}

	GuildRow* guild = guilds.GuildOf(account->UID);
	const u32 guildId = guild->guildId;
	if(guild->ownerUID == account->UID) {
		ASSERT(guild->members.size() == 1);
		replication.SendGuildQuitResult(clientHd, ErrorType::SUCCESS);
		DissolveGuildNow(guildId, account->UID, "its master left it alone");
		return;
	}

	const AccountUID leaver = account->UID;
	const WideString nickname = account->nickname;
	const i64 now = (i64)time(nullptr);
	guild->RemoveMember(leaver);
	GetGameStore().QueueWrite("LeaveGuild", [guildId, leaver, nickname, now](GameStoreBackend& b) {
		ErrorType stored = ErrorType::GUILD_DB_ERROR;
		if(!b.LeaveGuild(guildId, leaver, now, &stored) || stored != ErrorType::SUCCESS) return false;
		return b.AddGuildHistory(guildId, GuildManagementEntry(GuildHistoryEvent::QUIT, nickname, now), GetGuildRules().historyMax);
	});

	LOG("[client%x] HubGame :: account %u left guild %u", (u32)clientHd, (u32)leaver, guildId);
	replication.SendGuildQuitResult(clientHd, ErrorType::SUCCESS);
	foreach_const(it, guild->members) {
		ClientHandle memberHd;
		if(FindOnlineAccount(it->accountUID, &memberHd)) replication.SendGuildMemberQuit(memberHd, nickname, false);
	}
	BroadcastGuildStatus(*guild);
	SetPlayerGuildTag(leaver, WideString());
}

void HubGame::OnPlayerGuildDissolve(ClientHandle clientHd)
{
	Account* account = GuildActor(clientHd);
	const ErrorType result = guilds.CheckDissolve(account->UID);
	if(result != ErrorType::SUCCESS) {
		LOG("[client%x] HubGame :: guild dissolve refused (account=%u result=%u)", (u32)clientHd, (u32)account->UID, (u32)result);
		replication.SendGuildDissolveResult(clientHd, result, 0);
		return;
	}

	GuildRow* guild = guilds.GuildOf(account->UID);
	const u32 guildId = guild->guildId;
	const i64 dissolveAt = (i64)time(nullptr) + GetGuildRules().dissolutionDelaySec;
	guild->dissolveAt = dissolveAt;
	GetGameStore().QueueWrite("SetGuildDissolution", [guildId, dissolveAt](GameStoreBackend& b) {
		return b.SetGuildDissolution(guildId, dissolveAt);
	});

	LOG("[client%x] HubGame :: guild %u will be dissolved at %lld (in %lld s)", (u32)clientHd, guildId, (long long)dissolveAt, (long long)GetGuildRules().dissolutionDelaySec);
	replication.SendGuildDissolveResult(clientHd, ErrorType::SUCCESS, FriendWireTime(dissolveAt));
}

void HubGame::OnPlayerGuildCancelDissolve(ClientHandle clientHd)
{
	Account* account = GuildActor(clientHd);
	const ErrorType result = guilds.CheckCancelDissolve(account->UID);
	if(result != ErrorType::SUCCESS) {
		LOG("[client%x] HubGame :: guild dissolution cancel refused (account=%u result=%u)", (u32)clientHd, (u32)account->UID, (u32)result);
		replication.SendGuildCancelDissolutionResult(clientHd, result);
		return;
	}

	GuildRow* guild = guilds.GuildOf(account->UID);
	const u32 guildId = guild->guildId;
	guild->dissolveAt = 0;
	GetGameStore().QueueWrite("SetGuildDissolution", [guildId](GameStoreBackend& b) {
		return b.SetGuildDissolution(guildId, 0);
	});

	LOG("[client%x] HubGame :: guild %u dissolution cancelled", (u32)clientHd, guildId);
	replication.SendGuildCancelDissolutionResult(clientHd, ErrorType::SUCCESS);
}

void HubGame::DissolveGuildNow(u32 guildId, AccountUID quitter, const char* why)
{
	GuildRow* guild = guilds.Find(guildId);
	ASSERT(guild);
	const i64 now = (i64)time(nullptr);
	LOG("HubGame :: guild %u '%ls' [%ls] dissolved (%s, %d member(s))", guildId, guild->name.data(), guild->tag.data(), why, (i32)guild->members.size());

	const eastl::vector<GuildMember> members = guild->members;
	guilds.Remove(guildId);
	GetGameStore().QueueWrite("DissolveGuild", [guildId, now](GameStoreBackend& b) {
		return b.DissolveGuild(guildId, now);
	});

	foreach_const(it, members) {
		ClientHandle memberHd;
		if(!FindOnlineAccount(it->accountUID, &memberHd)) continue;
		if(it->accountUID != quitter) replication.SendGuildMemberQuit(memberHd, it->nickname, false);
		SetPlayerGuildTag(it->accountUID, WideString());
	}
}

void HubGame::SweepGuildDissolutions(i64 now)
{
	eastl::vector<u32> due;
	guilds.DueDissolutions(now, &due);
	foreach_const(it, due) {
		DissolveGuildNow(*it, AccountUID::INVALID, "dissolution date passed");
	}
}

void HubGame::RunGuildGmCommand(ClientHandle clientHd, const GmCommand& cmd)
{
	Account* account = GuildActor(clientHd);
	GuildRow* guild = guilds.GuildOf(account->UID);
	const bool dissolveNow = cmd.args.size() == 1 && cmd.args[0] == 1;
	const bool grantEmblem = cmd.args.size() == 2 && cmd.args[0] == 2 && cmd.args[1] > 0 && cmd.args[1] <= 0x7FFFFFFF;
	const bool historySamples = cmd.args.size() == 1 && cmd.args[0] == 3;
	const bool growthAmount = cmd.args.size() == 2 && (cmd.args[0] == 4 || cmd.args[0] == 5) && cmd.args[1] > 0 && cmd.args[1] <= GUILD_POINT_MAX;
	const bool growthNow = cmd.args.size() == 1 && (cmd.args[0] == 6 || cmd.args[0] == 7);
	const bool closeSeason = (cmd.args.size() == 1 || cmd.args.size() == 2) && cmd.args[0] == 8;
	const bool pvpResult = cmd.args.size() == 2 && cmd.args[0] == 9;
	if(!cmd.args.empty() && !dissolveNow && !grantEmblem && !historySamples && !growthAmount && !growthNow && !closeSeason && !pvpResult) {
		SendDbgMsg(clientHd, L"Usage: #guild (show your guild), #guild 1 (dissolve your disbanding guild now), #guild 2 <emblem> (grant an event emblem), #guild 3 (add one history entry of each kind), "
			L"#guild 4 <points> (add guild points), #guild 5 <fund> (add guild fund), #guild 6 (expire the limited skills now), #guild 7 (forget your roll call of today), "
			L"#guild 8 [ranking type] (close the current ranking season now, type 1 guild points, 2 guild battle), #guild 9 <1-4> (record a test guild battle win, draw, loss or no game)");
		return;
	}
	if(pvpResult) {
		RunGuildPvpGmCommand(clientHd, cmd.args[1]);
		return;
	}
	if(closeSeason) {
		RunGuildRankGmCommand(clientHd, cmd.args.size() == 2 ? cmd.args[1] : (i64)GuildRankingType::GUILDPOINT);
		return;
	}
	if(growthAmount || growthNow) {
		RunGuildGrowthGmCommand(clientHd, cmd.args[0], growthAmount ? cmd.args[1] : 0);
		return;
	}
	if(grantEmblem) {
		GrantGuildEmblem(clientHd, (i32)cmd.args[1]);
		return;
	}
	if(historySamples) {
		AddGuildHistorySamples(clientHd);
		return;
	}
	if(!guild) {
		SendDbgMsg(clientHd, LFMT(L"You are not in a guild. %d guild(s) on this server.", (i32)guilds.guilds.size()));
		return;
	}

	const i64 now = (i64)time(nullptr);
	if(cmd.args.size() == 1) {
		if(guild->dissolveAt == 0) {
			SendDbgMsg(clientHd, L"Your guild is not disbanding. Disband it from the guild window first.");
			return;
		}
		guild->dissolveAt = now;
		SweepGuildDissolutions(now);
		return;
	}

	const GuildMember* owner = guild->FindMember(guild->ownerUID);
	ASSERT(owner);
	const i64 left = guild->dissolveAt == 0 ? -1 : guild->dissolveAt - now;
	SendDbgMsg(clientHd, LFMT(L"Guild %u '%ls' [%ls] master %ls, %d/%d member(s), emblem %d, level %d, %lld points (%lld this season), %lld fund, %d skill(s), dissolves in %lld s (-1 = not disbanding)",
		guild->guildId, guild->name.data(), guild->tag.data(), owner->nickname.data(), (i32)guild->members.size(), GetGuildRules().MemberMax(*guild), guild->emblemIndex,
		guild->level, (long long)guild->guildPoint, (long long)guild->seasonPoint, (long long)guild->fund, (i32)guild->skills.size(), (long long)left));
}
