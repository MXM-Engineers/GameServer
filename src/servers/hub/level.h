#pragma once
#include "shop.h"
#include <EASTL/vector.h>

enum {
	EXP_GRANT_MAX = 0x7FFFFFFF
};

enum class LevelRewardType: u8
{
	ITEM = 0,
	GOLD = 1
};

struct LevelReward
{
	LevelRewardType type = LevelRewardType::ITEM;
	ItemDocIndex docIndex = ItemDocIndex::INVALID;
	i32 amount = 0;
};

struct LevelInfo
{
	i32 level = 0;
	i64 requiredExp = 0;
	bool broadcast = false;
	eastl::vector<LevelReward> rewards;
};

struct ExpTable
{
	eastl::vector<LevelInfo> levels;

	bool Load(const wchar* dataDir);
	bool Validate(const ItemCatalogue& catalogue) const;

	i32 MinLevel() const;
	i32 MaxLevel() const;
	const LevelInfo* Find(i32 level) const;
	bool IsValidState(i32 level, i64 exp) const;
};

struct LevelRewardItem
{
	ItemDocIndex docIndex = ItemDocIndex::INVALID;
	i32 count = 0;
};

struct ExpGrantPlan
{
	i32 levelBefore = 0;
	i64 expBefore = 0;
	i32 levelAfter = 0;
	i64 expAfter = 0;
	i64 granted = 0;
	i64 gold = 0;
	eastl::vector<LevelRewardItem> rewardItems;
	eastl::vector<ProfileItem> added;
	eastl::vector<ItemStackGrow> grown;
	i64 mailGold = 0;
	eastl::vector<LevelRewardItem> mailItems;

	bool LeveledUp() const { return levelAfter > levelBefore; }
};

bool PlanExpGrant(const ExpTable& table, const ItemCatalogue& catalogue, const PlayerProfile& profile, i64 amount, ItemUIDAllocator& uids, ExpGrantPlan* out);
bool PlanSetLevel(const ExpTable& table, const PlayerProfile& profile, i32 level, i64 exp, ExpGrantPlan* out);
void ApplyExpGrant(PlayerProfile* profile, const ExpGrantPlan& plan);
bool WriteExpGrant(GameStoreBackend& backend, AccountUID accountUID, const ExpGrantPlan& plan, i64 at);
void LevelRewardMails(const ExpGrantPlan& plan, eastl::vector<ProfileMail>* out);

bool ExpTableLoad(const wchar* dataDir, const ItemCatalogue& catalogue);
const ExpTable& GetExpTable();
