#include "game.h"
#include "coordinator.h"
#include "master_unlock.h"
#include <time.h>

void HubGame::OnPlayerCharacterUnlock(ClientHandle clientHd, u32 characterDocIndex, u8 payType)
{
	const i32 userID = plidMap->Get(clientHd);
	Account* account = playerAccountData[userID];
	ASSERT(account);
	PlayerProfile& profile = account->profile;

	MasterUnlockPlan plan;
	const ErrorType result = PlanMasterUnlock(GetMasterUnlockRules(), profile, characterDocIndex, payType, &plan);
	if(result != ErrorType::SUCCESS) {
		WARN("[client%x] HubGame :: master unlock refused (account=%u doc=%u payType=%u owned=%d sol=%d ccoin=%lld result=%u)", (u32)clientHd, (u32)account->UID, characterDocIndex, (u32)payType,
			(i32)profile.masters.size(), CountInventoryItems(profile, GetMasterUnlockRules().levelUpCoin), (long long)profile.ccoin, (u32)result);
		replication.SendCharacterUnlockResult(clientHd, result, characterDocIndex);
		return;
	}

	ApplyMasterUnlock(&profile, plan);
	LOG("[client%x] HubGame :: master unlock (account=%u doc=%u class=%d cost=%d %s stacks=%d masters=%d stored=%d)", (u32)clientHd, (u32)account->UID, characterDocIndex, (i32)plan.classType,
		plan.cost, plan.pay == MasterUnlockPay::CCOIN ? "ccoin" : "sol", (i32)plan.spent.size(), (i32)profile.masters.size(), account->profileStored);

	if(account->profileStored) {
		const AccountUID accountUID = account->UID;
		const i64 at = (i64)time(nullptr);
		GetGameStore().QueueWrite("MasterUnlock", [accountUID, plan, at](GameStoreBackend& b) {
			return WriteMasterUnlock(b, accountUID, plan, at);
		});
	}

	if(plan.pay == MasterUnlockPay::CCOIN) replication.SendCCoin(clientHd, profile.ccoin, AssetChangeReason::CHARACTER_UNLOCK);
	else replication.SendItemUpdate(clientHd, plan.spent.data(), (i32)plan.spent.size(), 0);
	replication.SendProfileCharacters(clientHd, profile);
	replication.SendProfileCharacterSkins(clientHd, profile);
	replication.SendCharacterUnlockResult(clientHd, ErrorType::SUCCESS, characterDocIndex);
}

void HubGame::OnPlayerNpCharacterUnlock(ClientHandle clientHd, u32 goodsId, u32 characterDocIndex)
{
	LOG("[client%x] HubGame :: master unlock from an NP record (goods=%u doc=%u), paid from the stored X-Coin", (u32)clientHd, goodsId, characterDocIndex);
	OnPlayerCharacterUnlock(clientHd, characterDocIndex, (u8)MasterUnlockPay::CCOIN);
}
