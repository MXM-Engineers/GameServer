#pragma once
#include <common/base.h>
#include <common/protocol.h>
#include <common/utils.h>
#include <storage/game_store.h>
#include <EASTL/vector.h>
#include <EASTL/fixed_string.h>

enum class MasterUnlockPay: u8
{
	LEVELUP_COIN = 0,
	CCOIN = 1
};

struct MasterDoc
{
	u32 docIndex = 0;
	ClassType classType = ClassType::NONE;
	eastl::fixed_string<char,64,false> className;
};

struct MasterPrice
{
	u32 docIndex = 0;
	ClassType classType = ClassType::NONE;
	i32 levelUpCoinCost = 0;
	i32 ccoinCost = 0;
};

struct MasterUnlockRules
{
	ItemDocIndex levelUpCoin = ItemDocIndex::INVALID;
	eastl::vector<MasterPrice> prices;

	bool Load(const wchar* dataDir, const wchar* clientDataDir, const char* clientLocale, const eastl::vector<MasterDoc>& masters);
	const MasterPrice* Find(u32 docIndex) const;
};

struct MasterUnlockPlan
{
	u32 docIndex = 0;
	ClassType classType = ClassType::NONE;
	MasterUnlockPay pay = MasterUnlockPay::LEVELUP_COIN;
	i32 cost = 0;
	eastl::vector<ProfileItem> spent;
	eastl::vector<i32> taken;
};

ErrorType PlanMasterUnlock(const MasterUnlockRules& rules, const PlayerProfile& profile, u32 docIndex, u8 payType, MasterUnlockPlan* out);
void ApplyMasterUnlock(PlayerProfile* profile, const MasterUnlockPlan& plan);
bool WriteMasterUnlock(GameStoreBackend& backend, AccountUID accountUID, const MasterUnlockPlan& plan, i64 at);
i32 CountInventoryItems(const PlayerProfile& profile, ItemDocIndex docIndex);
bool PlanItemSpend(const PlayerProfile& profile, ItemDocIndex docIndex, i32 amount, eastl::vector<ProfileItem>* spent, eastl::vector<i32>* taken);

bool FindUniqueEtcItem(const wchar* dataDir, const char* etcType, ItemDocIndex* out);
Path ServicePricePath(const char* clientLocale);
bool MasterUnlockRulesLoad(const wchar* dataDir, const wchar* clientDataDir, const char* clientLocale, const eastl::vector<MasterDoc>& masters);
const MasterUnlockRules& GetMasterUnlockRules();
