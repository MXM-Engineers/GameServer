#include "game.h"
#include "coordinator.h"
#include "skin.h"
#include <time.h>

void HubGame::OnPlayerSelectSkin(ClientHandle clientHd, ClassType classType, SkinIndex skinIndex)
{
	const i32 userID = plidMap->Get(clientHd);
	Account* account = playerAccountData[userID];
	ASSERT(account);
	PlayerProfile& profile = account->profile;

	const ErrorType result = CheckSkinSelect(GetSkinRules(), profile, classType, skinIndex);
	if(result != ErrorType::SUCCESS) {
		WARN("[client%x] HubGame :: skin select refused (account=%u class=%d skin=%d result=%u)", (u32)clientHd, (u32)account->UID, (i32)classType, (i32)skinIndex, (u32)result);
		replication.SendCharacterSkinSelectResult(clientHd, result, classType, skinIndex);
		return;
	}

	const bool leader = profile.leaderClass == classType;
	const bool changed = profile.FindMaster(classType)->skinIndex != skinIndex || (leader && profile.leaderSkin != skinIndex);
	ApplySkinSelect(&profile, classType, skinIndex);
	LOG("[client%x] HubGame :: skin select (account=%u class=%d skin=%d leader=%d changed=%d stored=%d)", (u32)clientHd, (u32)account->UID, (i32)classType, (i32)skinIndex, leader, changed, account->profileStored);

	if(changed && account->profileStored) {
		const AccountUID accountUID = account->UID;
		GetGameStore().QueueWrite("SkinSelect", [accountUID, classType, skinIndex](GameStoreBackend& b) {
			return b.SetMasterSkin(accountUID, classType, skinIndex);
		});
	}
	replication.SendCharacterSkinSelectResult(clientHd, ErrorType::SUCCESS, classType, skinIndex);

	if(changed && leader && playerActorUID[userID] != ActorUID::INVALID) {
		LOG("[client%x] HubGame :: leader skin changed, respawning the leader", (u32)clientHd);
		SpawnLeader(clientHd, classType, skinIndex);
	}
}

void HubGame::OnPlayerSkinUnlock(ClientHandle clientHd, ClassType classType, SkinIndex skinIndex)
{
	const i32 userID = plidMap->Get(clientHd);
	Account* account = playerAccountData[userID];
	ASSERT(account);
	PlayerProfile& profile = account->profile;

	SkinUnlockPlan plan;
	const ErrorType result = PlanSkinUnlock(GetSkinRules(), profile, classType, skinIndex, &plan);
	if(result != ErrorType::SUCCESS) {
		WARN("[client%x] HubGame :: skin unlock refused (account=%u class=%d skin=%d result=%u)", (u32)clientHd, (u32)account->UID, (i32)classType, (i32)skinIndex, (u32)result);
		replication.SendCharacterSkinUnlock(clientHd, result, classType, skinIndex);
		return;
	}

	ApplySkinUnlock(&profile, plan);
	LOG("[client%x] HubGame :: skin unlock (account=%u class=%d skin=%d cost=%d %s item=%u stacks=%d stored=%d)", (u32)clientHd, (u32)account->UID, (i32)classType, (i32)skinIndex,
		plan.cost, plan.payCCoin ? "ccoin" : plan.spent.empty() ? "free" : "chips", (u32)plan.chipItem, (i32)plan.spent.size(), account->profileStored);

	if(account->profileStored) {
		const AccountUID accountUID = account->UID;
		const i64 at = (i64)time(nullptr);
		GetGameStore().QueueWrite("SkinUnlock", [accountUID, plan, at](GameStoreBackend& b) {
			return WriteSkinUnlock(b, accountUID, plan, at);
		});
	}

	if(plan.payCCoin) replication.SendCCoin(clientHd, profile.ccoin, AssetChangeReason::SKIN_UNLOCK);
	else if(!plan.spent.empty()) replication.SendItemUpdate(clientHd, plan.spent.data(), (i32)plan.spent.size(), 0);
	replication.SendCharacterSkinUnlock(clientHd, ErrorType::SUCCESS, classType, skinIndex);
}

void HubGame::OnPlayerNpSkinUnlock(ClientHandle clientHd, ClassType classType, SkinIndex skinIndex)
{
	LOG("[client%x] HubGame :: skin unlock from an NP record (class=%d skin=%d), paid from the stored X-Coin", (u32)clientHd, (i32)classType, (i32)skinIndex);
	OnPlayerSkinUnlock(clientHd, classType, skinIndex);
}
