#include "game.h"
#include "coordinator.h"
#include "level.h"
#include <mxm/game_content.h>
#include <common/gm_command.h>
#include <EAStdC/EAString.h>
#include <time.h>

static Account* LevelActor(const ClientLocalMapping* plidMap, const eastl::array<Account*,HubGame::MAX_PLAYERS>& accounts, ClientHandle clientHd)
{
	const i32 userID = plidMap->Get(clientHd);
	Account* account = accounts[userID];
	ASSERT(account);
	return account;
}

void HubGame::SendOwnAccountLevel(ClientHandle clientHd, bool isLevelUp)
{
	const i32 userID = plidMap->Get(clientHd);
	const Account* account = playerAccountData[userID];
	ASSERT(account);
	WorldHub::ActorPlayer* actor = world.FindPlayerActor(playerActorUID[userID]);
	if(!actor) return;
	actor->accountLevel = account->profile.accountLevel;
	actor->accountExp = account->profile.accountExp;

	const LocalActorID leaderCSN = (LocalActorID)((u32)LocalActorID::FIRST_SELF_MASTER + (i32)actor->classType);
	ASSERT(leaderCSN >= LocalActorID::FIRST_SELF_MASTER && leaderCSN < LocalActorID::LAST_SELF_MASTER);
	replication.SendExp(clientHd, leaderCSN, account->nickname, isLevelUp, account->profile.accountLevel, account->profile.accountExp);
	LOG("[client%x] HubGame :: SN_Exp sent (account=%u leaderCSN=%u level=%d exp=%lld isLevelUp=%d)", (u32)clientHd, (u32)account->UID, (u32)leaderCSN, account->profile.accountLevel, (long long)account->profile.accountExp, isLevelUp);
}

void HubGame::BroadcastAccountLevel(const Account& account)
{
	foreach_const(it, account.profile.friends) {
		ClientHandle friendHd;
		Account* online = FindOnlineAccount(it->accountUID, &friendHd);
		if(!online) continue;
		ProfileFriend* me = online->profile.FindFriend(account.UID);
		if(me) me->peer.accountLevel = account.profile.accountLevel;
		const i32 friendID = plidMap->Get(friendHd);
		if(!me || playerActorUID[friendID] == ActorUID::INVALID) continue;
		replication.SendExp(friendHd, (LocalActorID)0, account.nickname, false, account.profile.accountLevel, 0);
	}
}

void HubGame::ApplyAccountLevelPlan(ClientHandle clientHd, const ExpGrantPlan& plan, const char* source)
{
	Account* account = LevelActor(plidMap, playerAccountData, clientHd);
	PlayerProfile& profile = account->profile;

	ApplyExpGrant(&profile, plan);
	if(account->profileStored) {
		const AccountUID accountUID = account->UID;
		const i64 at = (i64)time(nullptr);
		GetGameStore().QueueWrite("AccountLevel", [accountUID, plan, at](GameStoreBackend& b) {
			return WriteExpGrant(b, accountUID, plan, at);
		});
	}
	NotifyAccountLevelPlan(clientHd, plan, source);
}

void HubGame::NotifyAccountLevelPlan(ClientHandle clientHd, const ExpGrantPlan& plan, const char* source)
{
	Account* account = LevelActor(plidMap, playerAccountData, clientHd);
	PlayerProfile& profile = account->profile;

	LOG("[client%x] HubGame :: account level %s (account=%u level %d->%d exp %lld->%lld granted=%lld gold=%lld items=%d added=%d grown=%d mailGold=%lld mailItems=%d stored=%d)",
		(u32)clientHd, source, (u32)account->UID, plan.levelBefore, plan.levelAfter, (long long)plan.expBefore, (long long)plan.expAfter, (long long)plan.granted,
		(long long)plan.gold, (i32)plan.rewardItems.size(), (i32)plan.added.size(), (i32)plan.grown.size(), (long long)plan.mailGold, (i32)plan.mailItems.size(), account->profileStored);

	if(plan.gold > 0) replication.SendMoney(clientHd, profile.gold, AssetChangeReason::LEVEL_UP_REWARD);
	if(!plan.added.empty() || !plan.grown.empty()) {
		eastl::vector<ProfileItem> notices;
		ItemGrantNotices(profile, plan.added, plan.grown, &notices);
		replication.SendItemUpdate(clientHd, notices.data(), (i32)notices.size(), 0);
	}

	eastl::vector<ProfileMail> mails;
	LevelRewardMails(plan, &mails);
	foreach_const(it, mails) {
		const bool queued = SendSystemMail(account->nickname, *it, AccountUID::INVALID);
		ASSERT(queued);
	}

	if(plan.granted > 0) replication.SendExpGain(clientHd, plan.granted);
	SendOwnAccountLevel(clientHd, plan.LeveledUp());
	if(plan.levelAfter != plan.levelBefore) BroadcastAccountLevel(*account);
}

void HubGame::GrantAccountExp(ClientHandle clientHd, i64 amount, const char* source)
{
	Account* account = LevelActor(plidMap, playerAccountData, clientHd);
	const ExpTable& table = GetExpTable();

	if(!table.IsValidState(account->profile.accountLevel, account->profile.accountExp)) {
		WARN("[client%x] HubGame :: exp grant refused, stored account level is not in ExpInfo.xml (account=%u level=%d exp=%lld)", (u32)clientHd, (u32)account->UID, account->profile.accountLevel, (long long)account->profile.accountExp);
		SendDbgMsg(clientHd, LFMT(L"Your stored level %d with %lld exp does not fit ExpInfo.xml. Fix it with #setlevel first.", account->profile.accountLevel, (long long)account->profile.accountExp));
		return;
	}

	ExpGrantPlan plan;
	if(!PlanExpGrant(table, GetGameXmlContent().itemCatalogue, account->profile, amount, GetGameStore().ItemUIDs(), &plan)) {
		SendDbgMsg(clientHd, LFMT(L"Cannot grant %lld exp: the amount must be 1 to %d", (long long)amount, (i32)EXP_GRANT_MAX));
		return;
	}
	if(plan.granted == 0) {
		SendDbgMsg(clientHd, LFMT(L"Already at the maximum account level %d, no exp granted", table.MaxLevel()));
		return;
	}

	ApplyAccountLevelPlan(clientHd, plan, source);
	if(plan.mailGold > 0 || !plan.mailItems.empty()) {
		SendDbgMsg(clientHd, LFMT(L"Granted %lld exp: level %d (%lld/%lld). Rewards went to your mailbox: the inventory had no room.", (long long)plan.granted, plan.levelAfter, (long long)plan.expAfter, (long long)table.Find(plan.levelAfter)->requiredExp));
	}
	else {
		SendDbgMsg(clientHd, LFMT(L"Granted %lld exp: level %d (%lld/%lld), rewards %lld gold and %d item stack(s)", (long long)plan.granted, plan.levelAfter, (long long)plan.expAfter, (long long)table.Find(plan.levelAfter)->requiredExp, (long long)plan.gold, (i32)plan.rewardItems.size()));
	}
}

void HubGame::SetAccountLevel(ClientHandle clientHd, i64 level, i64 exp, const char* source)
{
	Account* account = LevelActor(plidMap, playerAccountData, clientHd);
	const ExpTable& table = GetExpTable();

	ExpGrantPlan plan;
	if(level < table.MinLevel() || level > table.MaxLevel() || !PlanSetLevel(table, account->profile, (i32)level, exp, &plan)) {
		const LevelInfo* info = table.Find((i32)level);
		if(info && level < table.MaxLevel()) SendDbgMsg(clientHd, LFMT(L"Cannot set level %lld with %lld exp: exp must be 0 to %lld", (long long)level, (long long)exp, (long long)info->requiredExp - 1));
		else SendDbgMsg(clientHd, LFMT(L"Cannot set level %lld with %lld exp: the level must be %d to %d, exp 0 at the maximum level", (long long)level, (long long)exp, table.MinLevel(), table.MaxLevel()));
		return;
	}

	ApplyAccountLevelPlan(clientHd, plan, source);
	SendDbgMsg(clientHd, LFMT(L"Account level set to %d with %lld exp (no rewards granted)", plan.levelAfter, (long long)plan.expAfter));
}

static bool ParseLevelArgs(const wchar* cursor, const wchar* end, i64* out, i32 maxCount, i32* outCount)
{
	*outCount = 0;
	while(true) {
		while(cursor < end && *cursor == L' ') cursor++;
		if(cursor >= end || *cursor == 0) return *outCount > 0;
		if(*outCount >= maxCount || *cursor < L'0' || *cursor > L'9') return false;
		i64 value = 0;
		while(cursor < end && *cursor >= L'0' && *cursor <= L'9') {
			value = value * 10 + (*cursor++ - L'0');
			if(value > 0xFFFFFFFFll) return false;
		}
		if(cursor < end && *cursor != 0 && *cursor != L' ') return false;
		out[(*outCount)++] = value;
	}
}

static bool CommandIs(const wchar* msg, i32 len, const wchar* name, i32 nameLen)
{
	return len >= nameLen && EA::StdC::Strncmp(msg, name, nameLen) == 0 && (len == nameLen || msg[nameLen] == L' ' || msg[nameLen] == 0);
}

bool HubGame::ParseLevelDevCommand(ClientHandle clientHd, const wchar* msg, i32 len)
{
	i64 args[2];
	i32 count = 0;
	if(CommandIs(msg, len, L"exp", 3)) {
		if(!ParseLevelArgs(msg + 3, msg + len, args, 1, &count)) SendDbgMsg(clientHd, L"Usage: !exp <amount>");
		else GrantAccountExp(clientHd, args[0], "dev !exp");
		return true;
	}
	if(CommandIs(msg, len, L"setlevel", 8)) {
		if(!ParseLevelArgs(msg + 8, msg + len, args, 2, &count)) SendDbgMsg(clientHd, L"Usage: !setlevel <level> [exp]");
		else SetAccountLevel(clientHd, args[0], count > 1 ? args[1] : 0, "dev !setlevel");
		return true;
	}
	return false;
}

void HubGame::RunLevelGmCommand(ClientHandle clientHd, const GmCommand& cmd)
{
	if(cmd.name == L"exp") {
		if(cmd.args.size() != 1) SendDbgMsg(clientHd, L"Usage: #exp <amount>");
		else GrantAccountExp(clientHd, cmd.args[0], "GM #exp");
		return;
	}
	ASSERT(cmd.name == L"setlevel");
	if(cmd.args.size() < 1 || cmd.args.size() > 2) SendDbgMsg(clientHd, L"Usage: #setlevel <level> [exp]");
	else SetAccountLevel(clientHd, cmd.args[0], cmd.args.size() > 1 ? cmd.args[1] : 0, "GM #setlevel");
}
