#pragma once
#include <common/base.h>
#include <common/protocol.h>
#include <storage/game_store.h>
#include <EASTL/vector.h>

struct TitleStat
{
	i32 statType = -1;
	bool multiply = false;
	f32 value = 0;
};

struct TitleInfo
{
	i32 index = 0;
	bool isGoods = false;
	eastl::vector<TitleStat> stats;
};

struct TitleTable
{
	eastl::vector<TitleInfo> titles;
	eastl::vector<i32> achievementTierPoints;

	bool Load(const wchar* clientDataDir);
	bool LoadAchievementTiers(const wchar* clientDataDir);
	const TitleInfo* Find(i32 titleIndex) const;
	i32 AchievementTierMinPoint(i32 tier) const;
};

constexpr u8 BADGE_SELECT_TAKE_OFF = 0xFF;

ErrorType CheckTitleSelect(const PlayerProfile& profile, i32 displayTitle, i32 statTitle);
bool CheckBadgeSelect(const PlayerProfile& profile, i32 badgeType);
i32 AchievementScoreOf(const PlayerProfile& profile);

bool TitleTableLoad(const wchar* clientDataDir);
const TitleTable& GetTitleTable();
