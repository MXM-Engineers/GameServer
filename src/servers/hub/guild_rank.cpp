#include "guild_rank.h"
#include <common/utils.h>
#include <tinyxml2.h>
#include <EASTL/sort.h>
#include <EASTL/algorithm.h>
#include <string.h>

using namespace tinyxml2;

static bool RewardTypeFromName(const char* name, GuildRewardType* out)
{
	static const struct { const char* name; GuildRewardType type; } table[] = {
		{ "REWARD_TYPE_GOLD", GuildRewardType::GOLD },
		{ "REWARD_TYPE_EXP", GuildRewardType::EXP },
		{ "REWARD_TYPE_CCOIN", GuildRewardType::CCOIN },
		{ "REWARD_TYPE_GUILDFUND", GuildRewardType::GUILDFUND }
	};
	for(i32 i = 0; i < (i32)ARRAY_COUNT(table); i++) {
		if(strcmp(table[i].name, name) == 0) {
			*out = table[i].type;
			return true;
		}
	}
	return false;
}

static i64 RewardAmountMax(GuildRewardType type)
{
	switch(type) {
		case GuildRewardType::GOLD: return CURRENCY_MAX;
		case GuildRewardType::CCOIN: return CURRENCY_MAX;
		case GuildRewardType::EXP: return 0x7FFFFFFF;
		case GuildRewardType::GUILDFUND: return GUILD_FUND_MAX;
		default: return 0;
	}
}

static bool LoadRewardTable(const XMLElement* info, const char* tableName, eastl::vector<GuildRankRewardBand>* out)
{
	out->clear();
	const XMLElement* table = info->FirstChildElement(tableName);
	if(!table) {
		LOG("ERROR(GuildRules): ST_SERVICEREWARD has no %s", tableName);
		return false;
	}
	for(const XMLElement* band = table->FirstChildElement("_RankingReward"); band; band = band->NextSiblingElement("_RankingReward")) {
		GuildRankRewardBand row;
		if(band->QueryIntAttribute("_FirstRanking", &row.firstRank) != XML_SUCCESS || band->QueryIntAttribute("_LastRanking", &row.lastRank) != XML_SUCCESS ||
			row.firstRank < 1 || row.lastRank < row.firstRank || (!out->empty() && row.firstRank != out->back().lastRank + 1)) {
			LOG("ERROR(GuildRules): %s band %d has bad or overlapping ranks", tableName, (i32)out->size() + 1);
			return false;
		}
		for(const XMLElement* item = band->FirstChildElement("_RankingRewardItem"); item; item = item->NextSiblingElement("_RankingRewardItem")) {
			GuildRankRewardItem reward;
			const char* type = item->Attribute("_Type");
			if(!type || !RewardTypeFromName(type, &reward.type) || item->QueryUnsignedAttribute("_ItemIndex", &reward.itemIndex) != XML_SUCCESS ||
				item->QueryInt64Attribute("_Amount", &reward.amount) != XML_SUCCESS || reward.itemIndex != 0 || reward.amount < 1 || reward.amount > RewardAmountMax(reward.type)) {
				LOG("ERROR(GuildRules): %s band %d-%d has an unsupported or bad reward '%s'", tableName, row.firstRank, row.lastRank, type ? type : "");
				return false;
			}
			foreach_const(it, row.items) {
				if(it->type == reward.type) {
					LOG("ERROR(GuildRules): %s band %d-%d repeats reward '%s'", tableName, row.firstRank, row.lastRank, type);
					return false;
				}
			}
			row.items.push_back(reward);
		}
		if(row.items.empty()) {
			LOG("ERROR(GuildRules): %s band %d-%d has no reward", tableName, row.firstRank, row.lastRank);
			return false;
		}
		out->push_back(row);
	}
	if(out->empty() || out->front().firstRank != 1) {
		LOG("ERROR(GuildRules): %s must start at rank 1", tableName);
		return false;
	}
	return true;
}

bool GuildRules::LoadRankRewards(const wchar* clientDataDir)
{
	Path filePath = clientDataDir;
	PathAppend(filePath, L"/Design/GAMEINFO/ServiceReward.xml");

	i32 fileSize;
	u8* fileData = FileOpenAndReadAll(filePath.data(), &fileSize);
	if(!fileData) {
		LOG("ERROR(GuildRules): failed to open '%ls'", filePath.data());
		return false;
	}
	defer(memFree(fileData));

	XMLDocument doc;
	if(doc.Parse((char*)fileData, fileSize) != XML_SUCCESS) {
		LOG("ERROR(GuildRules): error parsing '%ls' > '%s'", filePath.data(), doc.ErrorStr());
		return false;
	}
	const XMLElement* root = doc.FirstChildElement("SERVICEREWARD_FILE");
	const XMLElement* info = root ? root->FirstChildElement("ST_SERVICEREWARD") : nullptr;
	if(!info) {
		LOG("ERROR(GuildRules): '%ls' has no SERVICEREWARD_FILE/ST_SERVICEREWARD", filePath.data());
		return false;
	}
	if(!LoadRewardTable(info, "_GuildPointRankingReward", &pointRankRewards)) return false;
	if(!LoadRewardTable(info, "_GuildRpRankingReward", &rpRankRewards)) return false;
	foreach_const(band, rpRankRewards) {
		foreach_const(it, band->items) {
			if(it->type == GuildRewardType::GUILDFUND || it->type == GuildRewardType::EXP) {
				LOG("ERROR(GuildRules): _GuildRpRankingReward only takes gold and CCoin");
				return false;
			}
		}
	}
	return true;
}

const eastl::vector<GuildRankRewardBand>& GuildRules::RankRewards(GuildRankingType type) const
{
	ASSERT(GuildRankingTypeValid((u8)type));
	return type == GuildRankingType::GUILDPOINT ? pointRankRewards : rpRankRewards;
}

const GuildRankRewardBand* GuildRules::RankRewardFor(GuildRankingType type, i32 rankNo) const
{
	foreach_const(it, RankRewards(type)) {
		if(rankNo >= it->firstRank && rankNo <= it->lastRank) return &*it;
	}
	return nullptr;
}

i64 GuildRules::SeasonSec(GuildRankingType type) const
{
	ASSERT(GuildRankingTypeValid((u8)type));
	return type == GuildRankingType::GUILDPOINT ? pointSeasonSec : rpSeasonSec;
}

bool GuildRules::LoadPvp(const XMLElement* info)
{
	static const struct { const char* key; GuildPvpResultType result; } table[] = {
		{ "WIN", GuildPvpResultType::WIN },
		{ "DRAW", GuildPvpResultType::DRAW },
		{ "LOSE", GuildPvpResultType::LOSE },
		{ "NOGAME", GuildPvpResultType::NOGAME }
	};
	pvpRpGain.fill(0);
	eastl::array<bool,5> seen = {{ false, false, false, false, false }};
	const XMLElement* pvp = info->FirstChildElement("_GuildPvp");
	for(const XMLElement* reward = pvp ? pvp->FirstChildElement("_Reward") : nullptr; reward; reward = reward->NextSiblingElement("_Reward")) {
		const char* key = reward->Attribute("DATAKEY");
		i32 gain = 0;
		i32 found = -1;
		for(i32 i = 0; key && i < (i32)ARRAY_COUNT(table); i++) {
			if(strcmp(table[i].key, key) == 0) found = (i32)table[i].result;
		}
		if(found < 0 || seen[found] || reward->QueryIntAttribute("_RpGain", &gain) != XML_SUCCESS || gain < -1000 || gain > 1000) {
			LOG("ERROR(GuildRules): _GuildPvp _Reward '%s' is unknown, repeated or has a bad _RpGain", key ? key : "");
			return false;
		}
		seen[found] = true;
		pvpRpGain[found] = gain;
	}
	for(i32 i = 1; i < (i32)seen.size(); i++) {
		if(!seen[i]) {
			LOG("ERROR(GuildRules): _GuildPvp needs a _Reward for WIN, DRAW, LOSE and NOGAME");
			return false;
		}
	}
	if(pvpRpGain[(i32)GuildPvpResultType::NOGAME] != 0) {
		LOG("ERROR(GuildRules): _GuildPvp NOGAME must give 0 RP");
		return false;
	}
	return true;
}

i32 GuildRules::PvpRpGain(GuildPvpResultType result) const
{
	ASSERT(result >= GuildPvpResultType::WIN && result <= GuildPvpResultType::NOGAME);
	return pvpRpGain[(i32)result];
}

void GuildRankBook::Load(eastl::vector<GuildRankSeason>* rows)
{
	seasons.clear();
	seasons.swap(*rows);
}

GuildRankSeason* GuildRankBook::Current(GuildRankingType type)
{
	foreach(it, seasons) {
		if(it->type == type && !it->closed) return &*it;
	}
	return nullptr;
}

const GuildRankSeason* GuildRankBook::Current(GuildRankingType type) const
{
	foreach_const(it, seasons) {
		if(it->type == type && !it->closed) return &*it;
	}
	return nullptr;
}

const GuildRankSeason* GuildRankBook::Find(GuildRankingType type, i32 seasonNo) const
{
	foreach_const(it, seasons) {
		if(it->type == type && it->seasonNo == seasonNo) return &*it;
	}
	return nullptr;
}

const GuildRankSeason* GuildRankBook::LastClosed(GuildRankingType type) const
{
	const GuildRankSeason* last = nullptr;
	foreach_const(it, seasons) {
		if(it->type == type && it->closed && (!last || it->seasonNo > last->seasonNo)) last = &*it;
	}
	return last;
}

void GuildRankBook::Recent(GuildRankingType type, i32 maxCount, eastl::vector<const GuildRankSeason*>* out) const
{
	out->clear();
	foreach_const(it, seasons) {
		if(it->type == type) out->push_back(&*it);
	}
	eastl::sort(out->begin(), out->end(), [](const GuildRankSeason* a, const GuildRankSeason* b) { return a->seasonNo > b->seasonNo; });
	if((i32)out->size() > maxCount) out->resize(maxCount);
}

void GuildRankBook::Close(GuildRankingType type, i64 now, i64 lengthSec, const eastl::vector<GuildRankEntry>& entries, GuildRankSeason* outClosed, GuildRankSeason* outNext)
{
	GuildRankSeason* current = Current(type);
	ASSERT(current);
	ASSERT(current->seasonNo < GUILD_RANK_SEASON_NO_MAX);
	ASSERT(lengthSec > 0);
	current->closed = true;
	current->endAt = eastl::max(now, current->beginAt);
	current->entries = entries;
	*outClosed = *current;

	GuildRankSeason next;
	next.type = type;
	next.seasonNo = outClosed->seasonNo + 1;
	next.beginAt = outClosed->endAt;
	next.endAt = next.beginAt + lengthSec;
	seasons.push_back(next);
	*outNext = next;
}

GuildRankSeason GuildFirstSeason(GuildRankingType type, i64 now, i64 lengthSec)
{
	ASSERT(lengthSec > 0 && now > 0);
	GuildRankSeason season;
	season.type = type;
	season.seasonNo = 1;
	season.beginAt = now;
	season.endAt = now + lengthSec;
	return season;
}

i64 GuildRankValue(const GuildRow& guild, GuildRankingType type)
{
	ASSERT(GuildRankingTypeValid((u8)type));
	return type == GuildRankingType::GUILDPOINT ? guild.seasonPoint : (i64)guild.rp;
}

const GuildRankEntry* GuildRankEntryOf(const eastl::vector<GuildRankEntry>& entries, u32 guildId)
{
	foreach_const(it, entries) {
		if(it->guildId == guildId) return &*it;
	}
	return nullptr;
}

void GuildBuildRanking(const GuildRegistry& registry, GuildRankingType type, const GuildRankSeason* previous, eastl::vector<GuildRankEntry>* out)
{
	out->clear();
	foreach_const(g, registry.guilds) {
		const i64 value = GuildRankValue(*g, type);
		if(value <= 0) continue;
		const GuildMember* owner = g->FindMember(g->ownerUID);
		ASSERT(owner);
		GuildRankEntry entry;
		entry.guildId = g->guildId;
		entry.tag = g->tag;
		entry.name = g->name;
		entry.ownerNickname = owner->nickname;
		entry.value = value;
		out->push_back(entry);
	}
	eastl::sort(out->begin(), out->end(), [](const GuildRankEntry& a, const GuildRankEntry& b) {
		if(a.value != b.value) return a.value > b.value;
		return a.guildId < b.guildId;
	});
	for(i32 i = 0; i < (i32)out->size(); i++) {
		GuildRankEntry& entry = (*out)[i];
		entry.rankNo = i + 1;
		const GuildRankEntry* before = previous ? GuildRankEntryOf(previous->entries, entry.guildId) : nullptr;
		entry.prevRankNo = before ? before->rankNo : 0;
	}
}

GuildPage GuildPageOf(i32 total, i32 pageNo, i32 rowsPerPage)
{
	ASSERT(total >= 0 && rowsPerPage >= 1);
	GuildPage page;
	page.maxPage = eastl::max((total + rowsPerPage - 1) / rowsPerPage, 1);
	page.pageNo = eastl::clamp(pageNo, 1, page.maxPage);
	page.first = (page.pageNo - 1) * rowsPerPage;
	page.count = eastl::min(rowsPerPage, total - page.first);
	if(page.count < 0) page.count = 0;
	return page;
}

static void TrimSpaces(const wchar*& text, i32& len)
{
	while(len > 0 && text[0] == L' ') {
		text++;
		len--;
	}
	while(len > 0 && text[len - 1] == L' ') len--;
}

ErrorType GuildSearchQueryFrom(const wchar* word, i32 len, u8 useLevel, u8 useInterest, u8 minLevel, u8 maxLevel, const u8* interestBytes, GuildSearchQuery* out)
{
	*out = GuildSearchQuery();
	TrimSpaces(word, len);
	if(len < GUILD_SEARCH_WORD_MIN_LEN || len > GUILD_SEARCH_WORD_MAX_LEN) return ErrorType::GUILD_PARAMETER_ERROR;
	for(i32 i = 0; i < len; i++) {
		if(word[i] < 0x20 || word[i] == 0x7F) return ErrorType::GUILD_PARAMETER_ERROR;
	}
	if(useLevel > 1 || useInterest > 1) return ErrorType::GUILD_PARAMETER_ERROR;
	if(!GuildInterestFromBytes(interestBytes, &out->interest)) return ErrorType::GUILD_PARAMETER_ERROR;
	if(useLevel && (minLevel < 1 || maxLevel < minLevel)) return ErrorType::GUILD_PARAMETER_ERROR;
	out->word = GuildNameKey(word, len);
	out->useLevel = useLevel != 0;
	out->useInterest = useInterest != 0 && out->interest != 0;
	out->minLevel = minLevel;
	out->maxLevel = maxLevel;
	return ErrorType::SUCCESS;
}

static bool KeyContains(const WideString& text, const WideString& word)
{
	const WideString key = GuildNameKey(text.data(), (i32)text.size());
	return key.find(word) != WideString::npos;
}

static bool SearchOrder(const GuildRow* a, const GuildRow* b)
{
	if(a->level != b->level) return a->level > b->level;
	if(a->members.size() != b->members.size()) return a->members.size() > b->members.size();
	return a->guildId < b->guildId;
}

void GuildSearch(const GuildRegistry& registry, const GuildSearchQuery& query, eastl::vector<const GuildRow*>* out)
{
	out->clear();
	ASSERT(!query.word.empty());
	foreach_const(g, registry.guilds) {
		if(g->dissolveAt != 0) continue;
		if(!KeyContains(g->name, query.word) && !KeyContains(g->tag, query.word)) continue;
		if(query.useLevel && (g->level < query.minLevel || g->level > query.maxLevel)) continue;
		if(query.useInterest && (g->interest & query.interest) == 0) continue;
		out->push_back(&*g);
	}
	eastl::sort(out->begin(), out->end(), SearchOrder);
}

void GuildRecommend(const GuildRules& rules, const GuildRegistry& registry, AccountUID requester, i32 count, eastl::vector<const GuildRow*>* out)
{
	out->clear();
	const GuildRow* own = registry.GuildOf(requester);
	foreach_const(g, registry.guilds) {
		if(&*g == own || g->dissolveAt != 0 || g->joinType == GuildJoinType::PRIVATE) continue;
		if((i32)g->members.size() >= rules.MemberMax(*g)) continue;
		out->push_back(&*g);
	}
	eastl::sort(out->begin(), out->end(), [](const GuildRow* a, const GuildRow* b) {
		if(a->joinType != b->joinType) return a->joinType == GuildJoinType::PUBLIC;
		return SearchOrder(a, b);
	});
	const i32 keep = eastl::clamp(count, 0, (i32)GUILD_RECOMMEND_MAX);
	if((i32)out->size() > keep) out->resize(keep);
}

void GuildRankRewardMails(const GuildRules& rules, const GuildRankSeason& closed, const GuildRegistry& registry, eastl::vector<GuildRankRewardMail>* out)
{
	out->clear();
	ASSERT(closed.closed);
	const wchar* rankingName = closed.type == GuildRankingType::GUILDPOINT ? L"guild score" : L"guild battle";
	foreach_const(entry, closed.entries) {
		const GuildRankRewardBand* band = rules.RankRewardFor(closed.type, entry->rankNo);
		const GuildRow* guild = registry.Find(entry->guildId);
		if(!band || !guild) continue;
		foreach_const(member, guild->members) {
			const bool master = member->accountUID == guild->ownerUID;
			GuildRankRewardMail reward;
			reward.nickname = member->nickname;
			ProfileMail& mail = reward.mail;
			mail.gm = true;
			mail.fromNickname = L"System";
			mail.subject = L"Guild ranking reward has arrived!";
			mail.content = WideString(LFMT(L"Congratulations!\n[%ls] reached rank %d in the %ls ranking of season %d.\nPlease accept this ranking reward.%ls",
				guild->name.data(), entry->rankNo, rankingName, closed.seasonNo, master ? L"\nAs Guild Master you also receive the guild funds." : L""));
			foreach_const(it, band->items) {
				switch(it->type) {
					case GuildRewardType::GOLD: mail.money += it->amount; break;
					case GuildRewardType::CCOIN: mail.ccoin += it->amount; break;
					case GuildRewardType::EXP: mail.exp += it->amount; break;
					case GuildRewardType::GUILDFUND: if(master) mail.guildFund += (i32)it->amount; break;
					default: ASSERT_MSG(0, "unsupported guild ranking reward type");
				}
			}
			if(!mail.HasAttachment()) continue;
			out->push_back(reward);
		}
	}
}
