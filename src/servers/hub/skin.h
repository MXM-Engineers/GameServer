#pragma once
#include <common/base.h>
#include <common/protocol.h>
#include <storage/game_store.h>
#include "master_unlock.h"
#include <EASTL/vector.h>

struct SkinInfo
{
	eastl::fixed_string<char,64,false> key;
	ClassType classType = ClassType::NONE;
	SkinIndex skinIndex = SkinIndex::DEFAULT;
	bool purchase = false;
	i32 ncoinPrice = 0;
	ItemDocIndex chipItem = ItemDocIndex::INVALID;
	i32 chipPrice = 0;
};

struct SkinRules
{
	eastl::vector<SkinInfo> skins;

	bool Load(const wchar* clientDataDir, const char* clientLocale, const eastl::vector<MasterDoc>& masters);
	const SkinInfo* Find(ClassType classType, SkinIndex skinIndex) const;
};

struct SkinUnlockPlan
{
	ClassType classType = ClassType::NONE;
	SkinIndex skinIndex = SkinIndex::DEFAULT;
	ItemDocIndex chipItem = ItemDocIndex::INVALID;
	i32 cost = 0;
	bool payCCoin = false;
	eastl::vector<ProfileItem> spent;
	eastl::vector<i32> taken;
};

ErrorType CheckSkinSelect(const SkinRules& rules, const PlayerProfile& profile, ClassType classType, SkinIndex skinIndex);
ErrorType PlanSkinUnlock(const SkinRules& rules, const PlayerProfile& profile, ClassType classType, SkinIndex skinIndex, SkinUnlockPlan* out);
void ApplySkinUnlock(PlayerProfile* profile, const SkinUnlockPlan& plan);
bool WriteSkinUnlock(GameStoreBackend& backend, AccountUID accountUID, const SkinUnlockPlan& plan, i64 at);
void ApplySkinSelect(PlayerProfile* profile, ClassType classType, SkinIndex skinIndex);

bool SkinRulesLoad(const wchar* clientDataDir, const char* clientLocale, const eastl::vector<MasterDoc>& masters);
const SkinRules& GetSkinRules();
