#pragma once
#include "guild.h"

enum {
	GUILD_RANK_SEASON_LIST_MAX = 20,
	GUILD_RANK_ROWS_MAX = 20,
	GUILD_SEARCH_WORD_MIN_LEN = 2,
	GUILD_SEARCH_WORD_MAX_LEN = 32,
	GUILD_RECOMMEND_MAX = 20
};

struct GuildSearchRequest
{
	const wchar* word = nullptr;
	i32 wordLen = 0;
	u8 useLevel = 0;
	u8 useMember = 0;
	u8 useInterest = 0;
	u8 minLevel = 0;
	u8 maxLevel = 0;
	u8 memberFilter = 0;
	const u8* interest = nullptr;
	u32 pageNo = 0;
	u8 rowsPerPage = 0;
};

struct GuildLiveRanking
{
	i64 builtAt = 0;
	i32 seasonNo = 0;
	eastl::vector<GuildRankEntry> entries;
};

struct GuildRankBook
{
	eastl::vector<GuildRankSeason> seasons;

	void Load(eastl::vector<GuildRankSeason>* rows);
	GuildRankSeason* Current(GuildRankingType type);
	const GuildRankSeason* Current(GuildRankingType type) const;
	const GuildRankSeason* Find(GuildRankingType type, i32 seasonNo) const;
	const GuildRankSeason* LastClosed(GuildRankingType type) const;
	void Recent(GuildRankingType type, i32 maxCount, eastl::vector<const GuildRankSeason*>* out) const;
	void Close(GuildRankingType type, i64 now, i64 lengthSec, const eastl::vector<GuildRankEntry>& entries, GuildRankSeason* outClosed, GuildRankSeason* outNext);
};

GuildRankSeason GuildFirstSeason(GuildRankingType type, i64 now, i64 lengthSec);
i64 GuildRankValue(const GuildRow& guild, GuildRankingType type);
void GuildBuildRanking(const GuildRegistry& registry, GuildRankingType type, const GuildRankSeason* previous, eastl::vector<GuildRankEntry>* out);
const GuildRankEntry* GuildRankEntryOf(const eastl::vector<GuildRankEntry>& entries, u32 guildId);

struct GuildPage
{
	i32 pageNo = 1;
	i32 maxPage = 1;
	i32 first = 0;
	i32 count = 0;
};

GuildPage GuildPageOf(i32 total, i32 pageNo, i32 rowsPerPage);

struct GuildSearchQuery
{
	WideString word;
	bool useLevel = false;
	bool useInterest = false;
	i32 minLevel = 1;
	i32 maxLevel = GUILD_LEVEL_MAX;
	u8 interest = 0;
};

ErrorType GuildSearchQueryFrom(const wchar* word, i32 len, u8 useLevel, u8 useInterest, u8 minLevel, u8 maxLevel, const u8* interestBytes, GuildSearchQuery* out);
void GuildSearch(const GuildRegistry& registry, const GuildSearchQuery& query, eastl::vector<const GuildRow*>* out);
void GuildRecommend(const GuildRules& rules, const GuildRegistry& registry, AccountUID requester, i32 count, eastl::vector<const GuildRow*>* out);

struct GuildRankRewardMail
{
	WideString nickname;
	ProfileMail mail;
};

void GuildRankRewardMails(const GuildRules& rules, const GuildRankSeason& closed, const GuildRegistry& registry, eastl::vector<GuildRankRewardMail>* out);
