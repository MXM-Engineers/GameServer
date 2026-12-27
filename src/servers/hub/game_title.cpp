#include "game.h"
#include "coordinator.h"
#include "title.h"
#include <common/gm_command.h>
#include <EASTL/sort.h>
#include <time.h>

void ApplyShownTitle(const PlayerProfile& profile, WorldHub::ActorPlayer* actor)
{
	actor->displayTitle = profile.displayTitle;
	actor->statTitle = profile.statTitle;
	actor->badgeType = profile.badgeType;
	const ProfileBadge* badge = profile.FindBadge(profile.badgeType);
	actor->badgeTierLevel = badge ? badge->tierLevel : 0;
}

void HubGame::UpdateShownTitle(ClientHandle clientHd, const char* why)
{
	const i32 userID = plidMap->Get(clientHd);
	if(playerActorUID[userID] == ActorUID::INVALID) return;
	WorldHub::ActorPlayer* actor = world.FindPlayerActor(playerActorUID[userID]);
	ASSERT(actor);
	ASSERT(playerAccountData[userID]);
	LOG("[client%x] HubGame :: %s changed, updating the leader", (u32)clientHd, why);
	ApplyShownTitle(playerAccountData[userID]->profile, actor);
}

void HubGame::OnPlayerTitleSelect(ClientHandle clientHd, i32 displayTitle, i32 statTitle)
{
	const i32 userID = plidMap->Get(clientHd);
	Account* account = playerAccountData[userID];
	ASSERT(account);
	PlayerProfile& profile = account->profile;

	const ErrorType result = CheckTitleSelect(profile, displayTitle, statTitle);
	if(result != ErrorType::SUCCESS) {
		WARN("[client%x] HubGame :: title select refused (account=%u display=%d stat=%d owned=%d result=%u)", (u32)clientHd, (u32)account->UID, displayTitle, statTitle, (i32)profile.titles.size(), (u32)result);
		replication.SendTitleSelectResult(clientHd, result, profile.displayTitle, profile.statTitle);
		return;
	}

	const bool changed = profile.displayTitle != displayTitle || profile.statTitle != statTitle;
	profile.displayTitle = displayTitle;
	profile.statTitle = statTitle;
	LOG("[client%x] HubGame :: title select (account=%u display=%d stat=%d changed=%d stored=%d)", (u32)clientHd, (u32)account->UID, displayTitle, statTitle, changed, account->profileStored);

	if(changed && account->profileStored) {
		const AccountUID accountUID = account->UID;
		GetGameStore().QueueWrite("TitleSelect", [accountUID, displayTitle, statTitle](GameStoreBackend& b) {
			return b.SetTitles(accountUID, displayTitle, statTitle);
		});
	}
	replication.SendTitleSelectResult(clientHd, ErrorType::SUCCESS, displayTitle, statTitle);
	if(changed) UpdateShownTitle(clientHd, "shown title");
}

void HubGame::OnPlayerTierRecord(ClientHandle clientHd)
{
	const i32 userID = plidMap->Get(clientHd);
	OnPlayerEnterCity(clientHd);
	if(!playerAccountData[userID]) return;
	replication.SendTierRecord(clientHd, playerAccountData[userID]->profile);
}

void HubGame::OnPlayerSelectBadge(ClientHandle clientHd, u8 badgeType)
{
	const i32 userID = plidMap->Get(clientHd);
	Account* account = playerAccountData[userID];
	ASSERT(account);
	PlayerProfile& profile = account->profile;

	if(badgeType == BADGE_SELECT_TAKE_OFF) badgeType = BADGE_TYPE_NONE;

	if(!CheckBadgeSelect(profile, badgeType)) {
		WARN("[client%x] HubGame :: badge select refused (account=%u badge=%u owned=%d), kept %u", (u32)clientHd, (u32)account->UID, (u32)badgeType, (i32)profile.badges.size(), (u32)profile.badgeType);
		replication.SendSelectBadge(clientHd, profile.badgeType);
		return;
	}

	const bool changed = profile.badgeType != badgeType;
	profile.badgeType = badgeType;
	LOG("[client%x] HubGame :: badge select (account=%u badge=%u changed=%d stored=%d)", (u32)clientHd, (u32)account->UID, (u32)badgeType, changed, account->profileStored);

	if(changed && account->profileStored) {
		const AccountUID accountUID = account->UID;
		GetGameStore().QueueWrite("BadgeSelect", [accountUID, badgeType](GameStoreBackend& b) {
			return b.SetBadge(accountUID, badgeType);
		});
	}
	replication.SendSelectBadge(clientHd, badgeType);
	if(changed) UpdateShownTitle(clientHd, "badge");
}

bool HubGame::GrantTitle(ClientHandle clientHd, i32 titleIndex, const char* source)
{
	const i32 userID = plidMap->Get(clientHd);
	Account* account = playerAccountData[userID];
	ASSERT(account);
	PlayerProfile& profile = account->profile;

	if(!GetTitleTable().Find(titleIndex) || profile.OwnsTitle(titleIndex)) return false;

	profile.titles.push_back(titleIndex);
	eastl::sort(profile.titles.begin(), profile.titles.end());
	LOG("[client%x] HubGame :: title %d granted (account=%u source=%s titles=%d stored=%d)", (u32)clientHd, titleIndex, (u32)account->UID, source, (i32)profile.titles.size(), account->profileStored);

	if(account->profileStored) {
		const AccountUID accountUID = account->UID;
		const i64 at = (i64)time(nullptr);
		GetGameStore().QueueWrite("AddTitle", [accountUID, titleIndex, at](GameStoreBackend& b) {
			return b.AddTitle(accountUID, titleIndex, at);
		});
	}
	replication.SendTitleAdd(clientHd, titleIndex);
	return true;
}

bool HubGame::GrantBadge(ClientHandle clientHd, u8 badgeType, u8 tierLevel, const char* source)
{
	const i32 userID = plidMap->Get(clientHd);
	Account* account = playerAccountData[userID];
	ASSERT(account);
	PlayerProfile& profile = account->profile;

	if(!IsBadgeType(badgeType)) return false;

	bool found = false;
	foreach(it, profile.badges) {
		if(it->badgeType != badgeType) continue;
		it->tierLevel = tierLevel;
		found = true;
	}
	if(!found) {
		ProfileBadge badge;
		badge.badgeType = badgeType;
		badge.tierLevel = tierLevel;
		profile.badges.push_back(badge);
		eastl::sort(profile.badges.begin(), profile.badges.end(), [](const ProfileBadge& a, const ProfileBadge& b) { return a.badgeType < b.badgeType; });
	}
	LOG("[client%x] HubGame :: badge %u tier %u granted (account=%u source=%s badges=%d stored=%d)", (u32)clientHd, (u32)badgeType, (u32)tierLevel, (u32)account->UID, source, (i32)profile.badges.size(), account->profileStored);

	if(account->profileStored) {
		const AccountUID accountUID = account->UID;
		const i64 at = (i64)time(nullptr);
		GetGameStore().QueueWrite("AddBadge", [accountUID, badgeType, tierLevel, at](GameStoreBackend& b) {
			return b.AddBadge(accountUID, badgeType, tierLevel, at);
		});
	}
	if(badgeType == BADGE_TYPE_ACHIEVEMENT) replication.SendAchievementScore(clientHd, AchievementScoreOf(profile));
	replication.SendTierRecord(clientHd, profile);
	if(profile.badgeType == badgeType) UpdateShownTitle(clientHd, "badge tier");
	return true;
}

void HubGame::RunTitleGmCommand(ClientHandle clientHd, const GmCommand& cmd)
{
	if(cmd.name == L"title") {
		if(cmd.args.size() != 1) {
			SendDbgMsg(clientHd, L"Usage: #title <title index from TITLE.xml>");
			return;
		}
		const i64 titleIndex = cmd.args[0];
		if(titleIndex <= 0 || titleIndex > 0x7FFFFFFF || !GetTitleTable().Find((i32)titleIndex)) {
			SendDbgMsg(clientHd, LFMT(L"#title: %lld is not a title of TITLE.xml", (long long)titleIndex));
			return;
		}
		if(!GrantTitle(clientHd, (i32)titleIndex, "GM")) {
			SendDbgMsg(clientHd, LFMT(L"#title: you already own title %lld", (long long)titleIndex));
			return;
		}
		SendDbgMsg(clientHd, LFMT(L"Title %lld granted.", (long long)titleIndex));
		return;
	}

	if(cmd.args.empty() || cmd.args.size() > 2) {
		SendDbgMsg(clientHd, L"Usage: #badge <0 none | 1 achievement | 2 Titan Ruins | 3 membership | 5 GM | 6 NCSOFT> [tier 1-7]");
		return;
	}
	const i64 badgeType = cmd.args[0];
	const i64 tier = cmd.args.size() > 1 ? cmd.args[1] : 1;
	if(badgeType == BADGE_TYPE_NONE) {
		OnPlayerSelectBadge(clientHd, BADGE_TYPE_NONE);
		SendDbgMsg(clientHd, L"Badge taken off.");
		return;
	}
	if(!IsBadgeType((i32)badgeType) || badgeType != (i32)badgeType || tier < 1 || tier > 7) {
		SendDbgMsg(clientHd, L"#badge: the type must be 0, 1, 2, 3, 5 or 6 and the tier 1 to 7");
		return;
	}
	GrantBadge(clientHd, (u8)badgeType, (u8)tier, "GM");
	OnPlayerSelectBadge(clientHd, (u8)badgeType);
	SendDbgMsg(clientHd, LFMT(L"Badge %lld (tier %lld) granted and put on.", (long long)badgeType, (long long)tier));
}
