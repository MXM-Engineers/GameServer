#include "guild.h"
#include <common/utils.h>
#include <mxm/item_content.h>
#include <tinyxml2.h>
#include <EAStdC/EAString.h>
#include <EAStdC/EASprintf.h>
#include <stdlib.h>

using namespace tinyxml2;

static GuildRules g_GuildRules;

bool GuildLimitsValid(const GuildLimits& limits)
{
	return limits.baseMemberMax >= 1 && limits.baseMemberMax <= 100 && limits.dissolutionDelaySec >= 0 &&
		limits.invitationsPerGuildMax >= 1 && limits.invitationsPerPlayerMax >= 1 && limits.invitationsPerPlayerMax <= 100 &&
		limits.joinRequestsPerGuildMax >= 1 && limits.joinRequestsPerGuildMax <= 100 && limits.joinRequestsPerPlayerMax >= 1 && limits.applicationExpirySec >= 1 &&
		limits.historyMax >= 1 && limits.historyMax <= GUILD_HISTORY_KEEP_MAX &&
		limits.dayResetHour >= 0 && limits.dayResetHour <= 23 && limits.skillExtensionMax >= 0 && limits.skillExtensionMax <= 0xFFFF &&
		limits.pointSeasonSec >= GUILD_SEASON_MIN_SEC && limits.pointSeasonSec <= GUILD_SEASON_MAX_SEC &&
		limits.rpSeasonSec >= GUILD_SEASON_MIN_SEC && limits.rpSeasonSec <= GUILD_SEASON_MAX_SEC;
}

bool GuildRulesLoad(const wchar* dataDir, const wchar* clientDataDir, const GuildLimits& limits)
{
	if(clientDataDir[0] == 0) {
		LOG("ERROR(GuildRules): ClientDataPath is not set in hub.cfg; point it at the retail client's data folder, the one that holds Design/STRING/mbaFilterName.txt");
		return false;
	}
	if(!GuildLimitsValid(limits)) {
		LOG("ERROR(GuildRules): GuildBaseMemberMax must be 1..100, GuildDissolutionDelaySec not negative, the guild invitation and join request caps 1..100 (per guild invitations and per player requests at least 1), GuildApplicationExpirySec at least 1, GuildHistoryMax 1..%d, GuildDayResetHourUtc 0..23, GuildSkillExtensionMax 0..65535, GuildPointSeasonSec and GuildRpSeasonSec %d..%d", (i32)GUILD_HISTORY_KEEP_MAX, (i32)GUILD_SEASON_MIN_SEC, (i32)GUILD_SEASON_MAX_SEC);
		return false;
	}
	if(!g_GuildRules.Load(dataDir, clientDataDir)) return false;
	g_GuildRules.ApplyLimits(limits);
	LOG("GuildRules :: %d members per guild, dissolution after %lld s, invitations %d per guild / %d per player, join requests %d per guild / %d per player, both expire after %lld s",
		limits.baseMemberMax, (long long)limits.dissolutionDelaySec, limits.invitationsPerGuildMax, limits.invitationsPerPlayerMax,
		limits.joinRequestsPerGuildMax, limits.joinRequestsPerPlayerMax, (long long)limits.applicationExpirySec);
	LOG("GuildRules :: %d history entries kept per guild, notice and intro up to %d letters, chat filter of %d words", limits.historyMax, (i32)GUILD_NOTICE_MAX_LEN, g_GuildRules.chatFilter.WordCount());
	LOG("GuildRules :: %d guild levels, %d skills, roll call %lld points, donation %lld gold per fund in units of %lld, tag change %lld fund, medal item %u, server day starts at %02d:00 UTC, %d extensions per limited skill",
		(i32)g_GuildRules.levels.size(), (i32)g_GuildRules.skills.size(), (long long)g_GuildRules.rollCallPoint, (long long)g_GuildRules.donationGoldPerFund, (long long)g_GuildRules.donationUnit,
		(long long)g_GuildRules.tagChangeCost, (u32)g_GuildRules.medalItem, limits.dayResetHour, limits.skillExtensionMax);
	LOG("GuildRules :: guild point seasons of %lld s, guild battle seasons of %lld s, ranking refreshed every %lld s, %d guild point and %d guild battle reward bands",
		(long long)limits.pointSeasonSec, (long long)limits.rpSeasonSec, (long long)g_GuildRules.rankingRefreshSec, (i32)g_GuildRules.pointRankRewards.size(), (i32)g_GuildRules.rpRankRewards.size());
	LOG("GuildRules :: guild battle RP win %d, draw %d, lose %d, no game %d (Guild.xml; the help text says 5/2/-1)", g_GuildRules.PvpRpGain(GuildPvpResultType::WIN),
		g_GuildRules.PvpRpGain(GuildPvpResultType::DRAW), g_GuildRules.PvpRpGain(GuildPvpResultType::LOSE), g_GuildRules.PvpRpGain(GuildPvpResultType::NOGAME));
	return true;
}

void GuildRules::ApplyLimits(const GuildLimits& limits)
{
	ASSERT(GuildLimitsValid(limits));
	baseMemberMax = limits.baseMemberMax;
	dissolutionDelaySec = limits.dissolutionDelaySec;
	invitationsPerGuildMax = limits.invitationsPerGuildMax;
	invitationsPerPlayerMax = limits.invitationsPerPlayerMax;
	joinRequestsPerGuildMax = limits.joinRequestsPerGuildMax;
	joinRequestsPerPlayerMax = limits.joinRequestsPerPlayerMax;
	applicationExpirySec = limits.applicationExpirySec;
	historyMax = limits.historyMax;
	dayResetHour = limits.dayResetHour;
	skillExtensionMax = limits.skillExtensionMax;
	pointSeasonSec = limits.pointSeasonSec;
	rpSeasonSec = limits.rpSeasonSec;
}

i32 GuildRules::MemberMax(const GuildRow& guild) const
{
	return eastl::min(baseMemberMax + guild.memberMaxBonus, (i32)GUILD_MEMBERS_MAX);
}

const GuildRules& GetGuildRules()
{
	return g_GuildRules;
}

static wchar FoldLetter(wchar c)
{
	if(c >= L'A' && c <= L'Z') return (wchar)(c - L'A' + L'a');
	return c;
}

bool GuildNameFilter::LoadFromText(const char* text, i32 size)
{
	nodes.clear();
	rootCount = 0;

	const char* cur = text;
	const char* end = text + size;
	while(cur < end) {
		const char* lineEnd = cur;
		while(lineEnd < end && *lineEnd != '\n') lineEnd++;
		eastl::fixed_string<char,64,true> line(cur, lineEnd);
		cur = lineEnd < end ? lineEnd + 1 : end;
		while(!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
		if(line.empty()) continue;

		u32 c = 0;
		i32 firstChild = 0;
		i32 childCount = 0;
		char kind[16] = {};
		if(EA::StdC::Sscanf(line.data(), "%u %d %d %15s", &c, &firstChild, &childCount, kind) != 4 || c == 0 || c > 0xFFFF || firstChild < 0 || childCount < 0) {
			LOG("ERROR(GuildNameFilter): bad line %d '%s'", (i32)nodes.size() + 1, line.data());
			return false;
		}
		Node node;
		if(EA::StdC::Strcmp(kind, "NONE") == 0) node.kind = Kind::NONE;
		else if(EA::StdC::Strcmp(kind, "ADJACENT") == 0) node.kind = Kind::ADJACENT;
		else if(EA::StdC::Strcmp(kind, "ANY") == 0) node.kind = Kind::ANY;
		else if(EA::StdC::Strcmp(kind, "START") == 0) node.kind = Kind::START;
		else if(EA::StdC::Strcmp(kind, "WORD") == 0) node.kind = Kind::WORD;
		else {
			LOG("ERROR(GuildNameFilter): bad node kind '%s' on line %d", kind, (i32)nodes.size() + 1);
			return false;
		}
		node.c = (wchar)c;
		node.firstChild = firstChild;
		node.childCount = childCount;
		nodes.push_back(node);
	}

	rootCount = (i32)nodes.size();
	foreach_const(it, nodes) {
		if(it->childCount > 0 && it->firstChild < rootCount) rootCount = it->firstChild;
	}
	for(i32 i = 0; i < (i32)nodes.size(); i++) {
		const Node& node = nodes[i];
		if(node.childCount > 0 && (node.firstChild <= i || node.firstChild + node.childCount > (i32)nodes.size())) {
			LOG("ERROR(GuildNameFilter): node %d points outside the list (first=%d count=%d)", i, node.firstChild, node.childCount);
			return false;
		}
	}
	return rootCount > 0;
}

bool GuildNameFilter::Load(const wchar* filePath)
{
	i32 fileSize;
	u8* fileData = FileOpenAndReadAll(filePath, &fileSize);
	if(!fileData) {
		LOG("ERROR(GuildNameFilter): failed to open '%ls'", filePath);
		return false;
	}
	defer(memFree(fileData));
	return LoadFromText((const char*)fileData, fileSize);
}

bool GuildNameFilter::Contains(const wchar* text, i32 len) const
{
	for(i32 start = 0; start < len; start++) {
		if(text[start] == L' ') continue;
		const bool atWordStart = start == 0 || text[start - 1] == L' ';
		bool spaceInside = false;
		i32 first = 0;
		i32 count = rootCount;
		for(i32 i = start; i < len && count > 0; i++) {
			if(text[i] == L' ') {
				spaceInside = true;
				continue;
			}
			const wchar c = FoldLetter(text[i]);
			const Node* next = nullptr;
			for(i32 n = first; n < first + count; n++) {
				if(nodes[n].c == c) {
					next = &nodes[n];
					break;
				}
			}
			if(!next) break;

			const bool atWordEnd = i + 1 == len || text[i + 1] == L' ';
			switch(next->kind) {
				case Kind::NONE: break;
				case Kind::ANY: return true;
				case Kind::ADJACENT: if(!spaceInside) return true; break;
				case Kind::START: if(atWordStart && !spaceInside) return true; break;
				case Kind::WORD: if(atWordStart && atWordEnd && !spaceInside) return true; break;
			}
			first = next->firstChild;
			count = next->childCount;
		}
	}
	return false;
}

i32 GuildNameFilter::WordCount() const
{
	i32 count = 0;
	foreach_const(it, nodes) {
		if(it->kind != Kind::NONE) count++;
	}
	return count;
}

static bool GuildSkillTypeFromName(const char* name, GuildSkillType* out)
{
	static const struct { const char* name; GuildSkillType type; } names[] = {
		{ "GUILD_MEMBER_MAX_UP", GuildSkillType::GUILD_MEMBER_MAX_UP },
		{ "STAGE_POINT_LIMIT_UP", GuildSkillType::STAGE_POINT_LIMIT_UP },
		{ "ARENA_POINT_LIMIT_UP", GuildSkillType::ARENA_POINT_LIMIT_UP },
		{ "GAIN_GOLD_UP", GuildSkillType::GAIN_GOLD_UP },
		{ "GAIN_XP_UP", GuildSkillType::GAIN_XP_UP },
		{ "GUILD_MISSION", GuildSkillType::GUILD_MISSION },
		{ "GUILD_EMBLEM", GuildSkillType::GUILD_EMBLEM },
		{ "LIMITED_REWARD_SLOT_ADD", GuildSkillType::LIMITED_REWARD_SLOT_ADD },
		{ "LIMITED_GAIN_GOLD_UP", GuildSkillType::LIMITED_GAIN_GOLD_UP },
		{ "LIMITED_GAIN_XP_UP", GuildSkillType::LIMITED_GAIN_XP_UP }
	};
	for(i32 i = 0; i < ARRAY_COUNT(names); i++) {
		if(strcmp(names[i].name, name) == 0) {
			*out = names[i].type;
			return true;
		}
	}
	return false;
}

static bool QueryCap(const XMLElement* caps, const char* name, i32* weekday, i32* weekend)
{
	const XMLElement* e = caps ? caps->FirstChildElement(name) : nullptr;
	return e && e->QueryIntAttribute("_Weekday", weekday) == XML_SUCCESS && e->QueryIntAttribute("_Weekend", weekend) == XML_SUCCESS &&
		*weekday >= 0 && *weekday <= 0xFFFF && *weekend >= 0 && *weekend <= 0xFFFF;
}

bool GuildRules::LoadGrowth(const XMLElement* info)
{
	levels.clear();
	skills.clear();

	u32 medal = 0;
	if(info->QueryInt64Attribute("_GuildTagChangeCost", &tagChangeCost) != XML_SUCCESS || tagChangeCost < 0 || tagChangeCost > GUILD_FUND_MAX ||
		info->QueryUnsignedAttribute("_GuildMedalItemDocIndex", &medal) != XML_SUCCESS || medal == 0) {
		LOG("ERROR(GuildRules): ST_GUILDINFO needs _GuildTagChangeCost and _GuildMedalItemDocIndex");
		return false;
	}
	medalItem = (ItemDocIndex)medal;

	const XMLElement* reward = info->FirstChildElement("_GuildPointReward");
	if(!reward || reward->QueryInt64Attribute("_RollcallPoint", &rollCallPoint) != XML_SUCCESS || rollCallPoint < 0 || rollCallPoint > GUILD_POINT_MAX) {
		LOG("ERROR(GuildRules): ST_GUILDINFO needs _GuildPointReward _RollcallPoint");
		return false;
	}

	const XMLElement* donation = info->FirstChildElement("_GuildDonation");
	if(!donation || donation->QueryInt64Attribute("_Unit", &donationUnit) != XML_SUCCESS || donation->QueryInt64Attribute("_ExchangeRateForOneFund", &donationGoldPerFund) != XML_SUCCESS ||
		donationUnit < 1 || donationGoldPerFund < 1 || donationUnit % donationGoldPerFund != 0) {
		LOG("ERROR(GuildRules): ST_GUILDINFO needs _GuildDonation with a positive _Unit that is a multiple of _ExchangeRateForOneFund");
		return false;
	}

	const XMLElement* caps = info->FirstChildElement("_MaxGuildActivityPointPerDay");
	if(!QueryCap(caps, "_Stage", &stageCapWeekday, &stageCapWeekend) || !QueryCap(caps, "_Arena", &arenaCapWeekday, &arenaCapWeekend)) {
		LOG("ERROR(GuildRules): ST_GUILDINFO needs _MaxGuildActivityPointPerDay _Stage and _Arena with _Weekday and _Weekend");
		return false;
	}

	for(const XMLElement* lvl = info->FirstChildElement("_GuildLevel"); lvl; lvl = lvl->NextSiblingElement("_GuildLevel")) {
		i32 key = 0;
		GuildLevelRule rule;
		if(lvl->QueryIntAttribute("DATAKEY", &key) != XML_SUCCESS || key != (i32)levels.size() + 1 ||
			lvl->QueryInt64Attribute("_RequireGuildPoint", &rule.requiredPoint) != XML_SUCCESS || lvl->QueryIntAttribute("_GuildMedalGiftCount", &rule.medalGiftCount) != XML_SUCCESS ||
			rule.medalGiftCount < 0 || rule.requiredPoint < 0 || rule.requiredPoint > GUILD_POINT_MAX || (levels.empty() ? rule.requiredPoint != 0 : rule.requiredPoint <= levels.back().requiredPoint)) {
			LOG("ERROR(GuildRules): _GuildLevel %d is out of order or has bad values", (i32)levels.size() + 1);
			return false;
		}
		levels.push_back(rule);
	}
	if(levels.empty() || (i32)levels.size() > GUILD_LEVEL_MAX) {
		LOG("ERROR(GuildRules): ST_GUILDINFO needs 1..%d _GuildLevel rows", (i32)GUILD_LEVEL_MAX);
		return false;
	}

	const XMLElement* set = info->FirstChildElement("_GuildSkillSet");
	for(const XMLElement* skill = set ? set->FirstChildElement("_GuildSkill") : nullptr; skill; skill = skill->NextSiblingElement("_GuildSkill")) {
		GuildSkillRule rule;
		const char* key = skill->Attribute("DATAKEY");
		if(!key || !GuildSkillTypeFromName(key, &rule.type) || skill->QueryIntAttribute("_LimitedHours", &rule.limitedHours) != XML_SUCCESS ||
			(GuildSkillIsLimited(rule.type) ? (rule.limitedHours < 1 || rule.limitedHours > 0xFFFF) : rule.limitedHours != 0) || FindSkill(rule.type)) {
			LOG("ERROR(GuildRules): _GuildSkill '%s' is unknown, repeated or has a bad _LimitedHours", key ? key : "");
			return false;
		}
		for(const XMLElement* lvl = skill->FirstChildElement("_GuildSkillLevel"); lvl; lvl = lvl->NextSiblingElement("_GuildSkillLevel")) {
			i32 lvlKey = 0;
			GuildSkillLevelRule level;
			if(lvl->QueryIntAttribute("DATAKEY", &lvlKey) != XML_SUCCESS || lvlKey != (i32)rule.levels.size() + 1 ||
				lvl->QueryIntAttribute("_UnlockGuildLevel", &level.unlockGuildLevel) != XML_SUCCESS || lvl->QueryInt64Attribute("_Cost", &level.cost) != XML_SUCCESS ||
				lvl->QueryIntAttribute("_Value", &level.value) != XML_SUCCESS || level.unlockGuildLevel < 1 || level.cost < 1 || level.cost > GUILD_FUND_MAX || level.value < 0 || level.value > 0xFFFF) {
				LOG("ERROR(GuildRules): _GuildSkill '%s' level %d is out of order or has bad values", key, (i32)rule.levels.size() + 1);
				return false;
			}
			rule.levels.push_back(level);
		}
		if(rule.levels.empty() || (i32)rule.levels.size() > GUILD_SKILL_LEVEL_MAX) {
			LOG("ERROR(GuildRules): _GuildSkill '%s' needs 1..%d levels", key, (i32)GUILD_SKILL_LEVEL_MAX);
			return false;
		}
		skills.push_back(rule);
	}
	if(skills.empty()) {
		LOG("ERROR(GuildRules): ST_GUILDINFO lists no _GuildSkill");
		return false;
	}
	return true;
}

bool GuildRules::Load(const wchar* dataDir, const wchar* clientDataDir)
{
	validEmblems.clear();

	Path filePath = dataDir;
	PathAppend(filePath, L"/Design/GAMEINFO/Guild.xml");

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
	const XMLElement* root = doc.FirstChildElement("GAMEINFO_FILE");
	const XMLElement* info = root ? root->FirstChildElement("ST_GUILDINFO") : nullptr;
	if(!info) {
		LOG("ERROR(GuildRules): '%ls' has no GAMEINFO_FILE/ST_GUILDINFO", filePath.data());
		return false;
	}

	if(info->QueryIntAttribute("_RequiredLevelForGuildFoundation", &requiredAccountLevel) != XML_SUCCESS || requiredAccountLevel < ACCOUNT_LEVEL_MIN ||
		info->QueryInt64Attribute("_GuildFoundationGold", &creationGold) != XML_SUCCESS || creationGold < 0 || creationGold > CURRENCY_MAX) {
		LOG("ERROR(GuildRules): ST_GUILDINFO needs _RequiredLevelForGuildFoundation and _GuildFoundationGold");
		return false;
	}

	const XMLElement* membership = info->FirstChildElement("_GuildMembership");
	if(!membership || membership->QueryIntAttribute("_Capacity", &classMax) != XML_SUCCESS || classMax < 1 || classMax > GUILD_CLASS_ID_MAX) {
		LOG("ERROR(GuildRules): ST_GUILDINFO needs _GuildMembership _Capacity in 1..%d", (i32)GUILD_CLASS_ID_MAX);
		return false;
	}

	for(const XMLElement* emblem = info->FirstChildElement("_ValidGuildEmblem"); emblem; emblem = emblem->NextSiblingElement("_ValidGuildEmblem")) {
		i32 index = 0;
		if(emblem->QueryIntAttribute("DATA", &index) != XML_SUCCESS || index <= 0) {
			LOG("ERROR(GuildRules): _ValidGuildEmblem without a positive DATA");
			return false;
		}
		validEmblems.push_back(index);
	}
	if(validEmblems.empty()) {
		LOG("ERROR(GuildRules): '%ls' lists no _ValidGuildEmblem", filePath.data());
		return false;
	}

	if(!LoadGrowth(info)) return false;

	if(info->QueryInt64Attribute("_GuildRankingRefreshTermSec", &rankingRefreshSec) != XML_SUCCESS || rankingRefreshSec < 1 || rankingRefreshSec > GUILD_DAY_SEC) {
		LOG("ERROR(GuildRules): ST_GUILDINFO needs _GuildRankingRefreshTermSec in 1..%d", (i32)GUILD_DAY_SEC);
		return false;
	}
	if(!LoadRankRewards(clientDataDir)) return false;
	if(!LoadPvp(info)) return false;

	Path filterPath = clientDataDir;
	PathAppend(filterPath, L"/Design/STRING/mbaFilterName.txt");
	if(!filter.Load(filterPath.data())) return false;

	Path chatFilterPath = clientDataDir;
	PathAppend(chatFilterPath, L"/Design/STRING/mbaFilterChat.txt");
	if(!chatFilter.Load(chatFilterPath.data())) return false;

	LOG("GuildRules :: create at account level %d for %lld gold, %d emblems, %d classes, name filter of %d words", requiredAccountLevel, (long long)creationGold, (i32)validEmblems.size(), classMax, filter.WordCount());
	return true;
}

bool GuildRules::IsValidEmblem(i32 emblemIndex) const
{
	foreach_const(it, validEmblems) {
		if(*it == emblemIndex) return true;
	}
	return false;
}

i32 GuildEmblemCategory(i32 emblemIndex)
{
	return emblemIndex / GUILD_EMBLEM_CATEGORY_DIVISOR;
}

i32 GuildEmblemLevel(i32 emblemIndex)
{
	return (emblemIndex % GUILD_EMBLEM_CATEGORY_DIVISOR) / GUILD_EMBLEM_LEVEL_DIVISOR;
}

i32 GuildRules::EmblemLevelMax(const GuildRow& guild) const
{
	return SkillLevel(guild, GuildSkillType::GUILD_EMBLEM);
}

bool GuildRules::OwnsEmblem(const GuildRow& guild, i32 emblemIndex) const
{
	if(!IsValidEmblem(emblemIndex)) return false;
	if(GuildEmblemCategory(emblemIndex) == GUILD_EMBLEM_CATEGORY_BASE) return GuildEmblemLevel(emblemIndex) <= EmblemLevelMax(guild);
	return guild.HasAcquiredEmblem(emblemIndex);
}

void GuildRules::OwnedEmblems(const GuildRow& guild, eastl::vector<i32>* out) const
{
	out->clear();
	foreach_const(it, validEmblems) {
		if(OwnsEmblem(guild, *it)) out->push_back(*it);
	}
}

i32 GuildRules::DefaultEmblem() const
{
	ASSERT(!validEmblems.empty());
	return validEmblems.front();
}

GuildClass GuildRules::RegularClass() const
{
	GuildClass c;
	c.classId = GUILD_REGULAR_CLASS_ID;
	c.type = GuildRankType::Default;
	c.iconIndex = GUILD_REGULAR_CLASS_ICON;
	c.name = L"G_MEMBER";
	c.rights = 0;
	return c;
}

static bool HasControlLetter(const wchar* text, i32 len)
{
	for(i32 i = 0; i < len; i++) {
		if(text[i] < 0x20 || text[i] == 0x7F) return true;
	}
	return false;
}

ErrorType CheckGuildName(const GuildRules& rules, const wchar* name, i32 len)
{
	if(len < GUILD_NAME_MIN_LEN || len > GUILD_NAME_MAX_LEN) return ErrorType::GUILD_PARAMETER_ERROR;
	if(HasControlLetter(name, len) || name[0] == L' ' || name[len - 1] == L' ') return ErrorType::GUILD_ILLEGAL_LETTER_IN_NAME;
	if(rules.filter.Contains(name, len)) return ErrorType::GUILD_ILLEGAL_LETTER_IN_NAME;
	return ErrorType::SUCCESS;
}

ErrorType CheckGuildTag(const GuildRules& rules, const wchar* tag, i32 len)
{
	if(len < GUILD_TAG_MIN_LEN || len > GUILD_TAG_MAX_LEN) return ErrorType::GUILD_PARAMETER_ERROR;
	if(HasControlLetter(tag, len)) return ErrorType::GUILD_ILLEGAL_LETTER_IN_TAG;
	for(i32 i = 0; i < len; i++) {
		if(tag[i] == L' ') return ErrorType::GUILD_ILLEGAL_LETTER_IN_TAG;
	}
	if(rules.filter.Contains(tag, len)) return ErrorType::GUILD_ILLEGAL_LETTER_IN_TAG;
	return ErrorType::SUCCESS;
}

ErrorType CheckGuildClassName(const GuildRules& rules, const wchar* name, i32 len)
{
	if(len < 1 || len > GUILD_CLASS_NAME_MAX_LEN) return ErrorType::GUILD_PARAMETER_ERROR;
	if(HasControlLetter(name, len) || name[0] == L' ' || name[len - 1] == L' ') return ErrorType::GUILD_ILLEGAL_LETTER_IN_GUILDCLASSNAME;
	if(rules.filter.Contains(name, len)) return ErrorType::GUILD_ILLEGAL_LETTER_IN_GUILDCLASSNAME;
	return ErrorType::SUCCESS;
}

ErrorType CheckGuildText(const GuildRules& rules, const wchar* text, i32 len, i32 maxLen, ErrorType illegal)
{
	if(len < 0 || len > maxLen) return ErrorType::GUILD_PARAMETER_ERROR;
	for(i32 i = 0; i < len; i++) {
		if(text[i] == L'\n' || text[i] == L'\r') continue;
		if(text[i] < 0x20 || text[i] == 0x7F) return illegal;
	}
	if(rules.chatFilter.Contains(text, len)) return illegal;
	return ErrorType::SUCCESS;
}

bool GuildInterestFromBytes(const u8* bytes, u8* out)
{
	u8 interest = 0;
	for(i32 i = 0; i < GUILD_INTEREST_BITS; i++) {
		if(bytes[i] > 1) return false;
		if(bytes[i]) interest |= (u8)(1 << i);
	}
	*out = interest;
	return true;
}

GuildHistoryEntry MakeGuildHistory(GuildHistoryEvent eventType, i64 at, const WideString& strParam1, const WideString& strParam2, i32 lParam1, i32 lParam2)
{
	GuildHistoryEntry entry;
	const bool known = GuildHistoryTypeOf(eventType, &entry.historyType);
	ASSERT(known);
	entry.eventType = eventType;
	entry.at = at;
	entry.strParam1 = strParam1;
	entry.strParam2 = strParam2;
	entry.lParam1 = lParam1;
	entry.lParam2 = lParam2;
	return entry;
}

bool GuildTextEditCoolingDown(i64 editedMs, i64 nowMs)
{
	return editedMs >= 0 && nowMs - editedMs < GUILD_TEXT_EDIT_COOLDOWN_MS - GUILD_TEXT_EDIT_SLACK_MS;
}

bool GuildRightsFromBytes(const u8* bytes, u16* out)
{
	u16 rights = 0;
	for(i32 i = 0; i < GUILD_RIGHTS_BITS; i++) {
		if(bytes[i] > 1) return false;
		if(bytes[i]) rights |= (u16)(1 << i);
	}
	*out = rights;
	return true;
}

u16 GuildRightsOf(const GuildRow& guild, AccountUID accountUID)
{
	const GuildMember* member = guild.FindMember(accountUID);
	ASSERT(member);
	if(member->classId == GUILD_MASTER_CLASS_ID) {
		ASSERT(guild.ownerUID == accountUID);
		return GUILD_RIGHTS_ALL;
	}
	const GuildClass* c = guild.FindClass(member->classId);
	ASSERT(c);
	return c->rights;
}

i32 GuildFreeClassId(const GuildRow& guild)
{
	for(i32 id = GUILD_REGULAR_CLASS_ID + 1; id <= GUILD_CLASS_ID_MAX; id++) {
		if(!guild.FindClass(id)) return id;
	}
	ASSERT_MSG(0, "no free guild class id");
	return 0;
}

void GuildStatusRows(const GuildRow& guild, const GuildPresence& presence, eastl::vector<GuildStatusRow>* out)
{
	out->clear();
	foreach_const(it, guild.members) {
		GuildStatusRow row;
		row.nickname = it->nickname;
		row.onlineStatus = presence(it->accountUID);
		out->push_back(row);
	}
}

void GuildRegistry::Load(eastl::vector<GuildRow>* rows)
{
	guilds.clear();
	guilds.swap(*rows);
	pendingCreators.clear();
	pendingNameKeys.clear();

	foreach_const(g, guilds) {
		ASSERT(g->guildId != 0);
		ASSERT(g->FindMember(g->ownerUID));
		foreach_const(m, g->members) {
			const GuildRow* other = GuildOf(m->accountUID);
			ASSERT_MSG(other == &*g, "an account is a member of two guilds");
		}
	}
}

GuildRow* GuildRegistry::Find(u32 guildId)
{
	foreach(it, guilds) {
		if(it->guildId == guildId) return &*it;
	}
	return nullptr;
}

const GuildRow* GuildRegistry::Find(u32 guildId) const
{
	foreach_const(it, guilds) {
		if(it->guildId == guildId) return &*it;
	}
	return nullptr;
}

GuildRow* GuildRegistry::FindByName(const wchar* name, i32 len)
{
	const WideString key = GuildNameKey(name, len);
	foreach(it, guilds) {
		if(GuildNameKey(it->name.data(), (i32)it->name.size()) == key) return &*it;
	}
	return nullptr;
}

const GuildRow* GuildRegistry::FindByName(const wchar* name, i32 len) const
{
	const WideString key = GuildNameKey(name, len);
	foreach_const(it, guilds) {
		if(GuildNameKey(it->name.data(), (i32)it->name.size()) == key) return &*it;
	}
	return nullptr;
}

GuildRow* GuildRegistry::GuildOf(AccountUID accountUID)
{
	foreach(it, guilds) {
		if(it->FindMember(accountUID)) return &*it;
	}
	return nullptr;
}

const GuildRow* GuildRegistry::GuildOf(AccountUID accountUID) const
{
	foreach_const(it, guilds) {
		if(it->FindMember(accountUID)) return &*it;
	}
	return nullptr;
}

ErrorType GuildRegistry::CheckCreate(const GuildRules& rules, AccountUID accountUID, i32 accountLevel, i64 gold, const wchar* name, i32 nameLen, const wchar* tag, i32 tagLen) const
{
	if(GuildOf(accountUID)) return ErrorType::GUILD_ALREADY_JOINED;
	foreach_const(it, pendingCreators) {
		if(*it == accountUID) return ErrorType::GUILD_ALREADY_JOINED;
	}
	if(accountLevel < rules.requiredAccountLevel) return ErrorType::GUILD_NOT_ALLOWED_LEVEL_TO_CREATE;

	const ErrorType nameCheck = CheckGuildName(rules, name, nameLen);
	if(nameCheck != ErrorType::SUCCESS) return nameCheck;
	const ErrorType tagCheck = CheckGuildTag(rules, tag, tagLen);
	if(tagCheck != ErrorType::SUCCESS) return tagCheck;

	const WideString key = GuildNameKey(name, nameLen);
	foreach_const(it, guilds) {
		if(GuildNameKey(it->name.data(), (i32)it->name.size()) == key) return ErrorType::GUILD_CREATE_DUPLICATED_NAME;
	}
	foreach_const(it, pendingNameKeys) {
		if(*it == key) return ErrorType::GUILD_CREATE_DUPLICATED_NAME;
	}

	if(gold < rules.creationGold) return ErrorType::GUILD_NOT_ENOUGH_GOLD_TO_CREATE;
	return ErrorType::SUCCESS;
}

void GuildRegistry::BeginCreate(AccountUID accountUID, const WideString& nameKey)
{
	pendingCreators.push_back(accountUID);
	pendingNameKeys.push_back(nameKey);
}

void GuildRegistry::EndCreate(AccountUID accountUID, const WideString& nameKey)
{
	auto creator = eastl::find(pendingCreators.begin(), pendingCreators.end(), accountUID);
	ASSERT(creator != pendingCreators.end());
	pendingCreators.erase(creator);
	auto key = eastl::find(pendingNameKeys.begin(), pendingNameKeys.end(), nameKey);
	ASSERT(key != pendingNameKeys.end());
	pendingNameKeys.erase(key);
}

void GuildRegistry::Add(const GuildRow& guild)
{
	ASSERT(guild.guildId != 0 && !Find(guild.guildId));
	foreach_const(m, guild.members) {
		ASSERT(!GuildOf(m->accountUID));
	}
	guilds.push_back(guild);
}

ErrorType GuildRegistry::CheckSetEmblem(const GuildRules& rules, AccountUID accountUID, i32 emblemIndex) const
{
	const GuildRow* guild = GuildOf(accountUID);
	if(!guild) return ErrorType::GUILD_NOT_JOINED_GUILDUSER;
	if(!(GuildRightsOf(*guild, accountUID) & GUILD_RIGHT_EMBLEM)) return ErrorType::GUILD_NO_PERMISSION_CHGEMBLEM;
	if(!rules.IsValidEmblem(emblemIndex)) return ErrorType::GUILD_PARAMETER_ERROR;
	if(rules.OwnsEmblem(*guild, emblemIndex)) return ErrorType::SUCCESS;
	if(GuildEmblemCategory(emblemIndex) == GUILD_EMBLEM_CATEGORY_BASE) return ErrorType::GUILD_LOCKED_GUILDEMBLEM_LEVEL;
	return ErrorType::GUILD_PARAMETER_ERROR;
}

ErrorType GuildRegistry::CheckLeave(AccountUID accountUID) const
{
	const GuildRow* guild = GuildOf(accountUID);
	if(!guild) return ErrorType::GUILD_NOT_JOINED_GUILDUSER;
	if(guild->ownerUID == accountUID && guild->members.size() > 1) return ErrorType::GUILD_INCORRECT_GUILDMASTER_DELEGATION;
	return ErrorType::SUCCESS;
}

ErrorType GuildRegistry::CheckDissolve(AccountUID accountUID) const
{
	const GuildRow* guild = GuildOf(accountUID);
	if(!guild) return ErrorType::GUILD_NOT_JOINED_GUILDUSER;
	if(guild->ownerUID != accountUID) return ErrorType::GUILD_NO_PERMISSION_DISSOLVE;
	if(guild->members.size() > 1) return ErrorType::GUILD_KICKOUT_OTHERS_BEFORE_DISSOLVE;
	if(guild->dissolveAt != 0) return ErrorType::GUILD_WRONG_DISSOLUTION;
	return ErrorType::SUCCESS;
}

ErrorType GuildRegistry::CheckCancelDissolve(AccountUID accountUID) const
{
	const GuildRow* guild = GuildOf(accountUID);
	if(!guild) return ErrorType::GUILD_NOT_JOINED_GUILDUSER;
	if(guild->ownerUID != accountUID) return ErrorType::GUILD_NO_PERMISSION_DISSOLVE;
	if(guild->dissolveAt == 0) return ErrorType::GUILD_NOT_DISSOLVING;
	return ErrorType::SUCCESS;
}

void GuildRegistry::Remove(u32 guildId)
{
	foreach(it, guilds) {
		if(it->guildId == guildId) {
			guilds.erase(it);
			return;
		}
	}
	ASSERT_MSG(0, "removing an unknown guild");
}

void GuildRegistry::DueDissolutions(i64 now, eastl::vector<u32>* out) const
{
	out->clear();
	foreach_const(it, guilds) {
		if(it->dissolveAt != 0 && it->dissolveAt <= now) out->push_back(it->guildId);
	}
}

i32 GuildRegistry::InvitationCountOf(AccountUID inviteeUID) const
{
	i32 count = 0;
	foreach_const(g, guilds) {
		if(g->FindInvitation(inviteeUID)) count++;
	}
	return count;
}

i32 GuildRegistry::JoinRequestCountOf(AccountUID candidateUID) const
{
	i32 count = 0;
	foreach_const(g, guilds) {
		if(g->FindJoinRequest(candidateUID)) count++;
	}
	return count;
}

void GuildRegistry::RemoveApplicationsOf(AccountUID accountUID)
{
	foreach(g, guilds) {
		g->RemoveInvitation(accountUID);
		g->RemoveJoinRequest(accountUID);
	}
}

i32 GuildRegistry::ExpireApplications(i64 createdUpTo)
{
	i32 count = 0;
	foreach(g, guilds) {
		for(auto it = g->invitations.begin(); it != g->invitations.end();) {
			if(it->at <= createdUpTo) {
				it = g->invitations.erase(it);
				count++;
			}
			else ++it;
		}
		for(auto it = g->joinRequests.begin(); it != g->joinRequests.end();) {
			if(it->at <= createdUpTo) {
				it = g->joinRequests.erase(it);
				count++;
			}
			else ++it;
		}
	}
	return count;
}

static bool IsFull(const GuildRules& rules, const GuildRow& guild)
{
	return (i32)guild.members.size() >= rules.MemberMax(guild);
}

ErrorType GuildRegistry::CheckInvite(const GuildRules& rules, AccountUID inviter) const
{
	const GuildRow* guild = GuildOf(inviter);
	if(!guild) return ErrorType::GUILD_NOT_JOINED_GUILDUSER;
	if(!(GuildRightsOf(*guild, inviter) & GUILD_RIGHT_INVITE)) return ErrorType::GUILD_NO_PERMISSION_INVITE;
	if(guild->dissolveAt != 0) return ErrorType::GUILD_WILL_BE_DISSOLVED;
	if(IsFull(rules, *guild)) return ErrorType::GUILD_NO_ROOM_TO_JOIN;
	if((i32)guild->invitations.size() >= rules.invitationsPerGuildMax) return ErrorType::GUILD_TOO_MANY_JOINREQUEST;
	return ErrorType::SUCCESS;
}

ErrorType GuildRegistry::CheckInviteTarget(const GuildRules& rules, AccountUID inviter, AccountUID invitee) const
{
	const ErrorType sender = CheckInvite(rules, inviter);
	if(sender != ErrorType::SUCCESS) return sender;
	if(GuildOf(invitee)) return ErrorType::GUILD_ALREADY_JOINED;
	foreach_const(it, pendingCreators) {
		if(*it == invitee) return ErrorType::GUILD_ALREADY_JOINED;
	}
	if(GuildOf(inviter)->FindInvitation(invitee)) return ErrorType::GUILD_DUPLICATED_INVITATION;
	if(InvitationCountOf(invitee) >= rules.invitationsPerPlayerMax) return ErrorType::GUILD_TOO_MANY_JOINREQUEST;
	return ErrorType::SUCCESS;
}

ErrorType GuildRegistry::CheckRespondInvitation(const GuildRules& rules, AccountUID invitee, const wchar* guildName, i32 len, bool accept) const
{
	const GuildRow* guild = FindByName(guildName, len);
	if(!guild || !guild->FindInvitation(invitee)) return ErrorType::GUILD_NOT_FOUND_INVITATION;
	if(!accept) return ErrorType::SUCCESS;
	if(GuildOf(invitee)) return ErrorType::GUILD_ALREADY_JOINED;
	foreach_const(it, pendingCreators) {
		if(*it == invitee) return ErrorType::GUILD_ALREADY_JOINED;
	}
	if(guild->dissolveAt != 0) return ErrorType::GUILD_WILL_BE_DISSOLVED;
	if(IsFull(rules, *guild)) return ErrorType::GUILD_NO_ROOM_TO_JOIN;
	return ErrorType::SUCCESS;
}

ErrorType GuildRegistry::CheckJoin(const GuildRules& rules, AccountUID candidate, const wchar* guildName, i32 len) const
{
	if(GuildOf(candidate)) return ErrorType::GUILD_ALREADY_JOINED;
	foreach_const(it, pendingCreators) {
		if(*it == candidate) return ErrorType::GUILD_ALREADY_JOINED;
	}
	const GuildRow* guild = FindByName(guildName, len);
	if(!guild) return ErrorType::GUILD_NOT_FOUND_GUILD;
	if(guild->dissolveAt != 0) return ErrorType::GUILD_WILL_BE_DISSOLVED;
	if(guild->joinType != GuildJoinType::PUBLIC && guild->joinType != GuildJoinType::APPROVAL) return ErrorType::GUILD_INCORRECT_GUILDJOINTYPE;
	if(IsFull(rules, *guild)) return ErrorType::GUILD_NO_ROOM_TO_JOIN;
	if(guild->joinType == GuildJoinType::PUBLIC) return ErrorType::SUCCESS;
	if(guild->FindJoinRequest(candidate)) return ErrorType::GUILD_DUPLICATED_JOINREQUEST;
	if((i32)guild->joinRequests.size() >= rules.joinRequestsPerGuildMax) return ErrorType::GUILD_TOO_MANY_JOINREQUEST;
	if(JoinRequestCountOf(candidate) >= rules.joinRequestsPerPlayerMax) return ErrorType::GUILD_TOO_MANY_JOINREQUEST;
	return ErrorType::SUCCESS;
}

ErrorType GuildRegistry::CheckListJoinRequests(AccountUID actor) const
{
	const GuildRow* guild = GuildOf(actor);
	if(!guild) return ErrorType::GUILD_NOT_JOINED_GUILDUSER;
	if(!(GuildRightsOf(*guild, actor) & GUILD_RIGHT_INVITE)) return ErrorType::GUILD_NO_PERMISSION_APPROVEJOINREQUEST;
	return ErrorType::SUCCESS;
}

ErrorType GuildRegistry::CheckRespondJoinRequest(const GuildRules& rules, AccountUID actor, const wchar* nickname, i32 len, bool accept) const
{
	const ErrorType list = CheckListJoinRequests(actor);
	if(list != ErrorType::SUCCESS) return list;
	const GuildRow* guild = GuildOf(actor);
	const GuildJoinRequest* request = guild->FindJoinRequestByNickname(nickname, len);
	if(!request) return ErrorType::GUILD_NOT_FOUND_JOINREQUEST;
	if(!accept) return ErrorType::SUCCESS;
	if(GuildOf(request->candidateUID)) return ErrorType::GUILD_NOT_FOUND_JOINREQUEST;
	foreach_const(it, pendingCreators) {
		if(*it == request->candidateUID) return ErrorType::GUILD_NOT_FOUND_JOINREQUEST;
	}
	if(guild->dissolveAt != 0) return ErrorType::GUILD_WILL_BE_DISSOLVED;
	if(IsFull(rules, *guild)) return ErrorType::GUILD_NO_ROOM_TO_JOIN;
	return ErrorType::SUCCESS;
}

ErrorType GuildRegistry::CheckKick(AccountUID actor, const wchar* nickname, i32 len) const
{
	const GuildRow* guild = GuildOf(actor);
	if(!guild) return ErrorType::GUILD_NOT_JOINED_GUILDUSER;
	if(!(GuildRightsOf(*guild, actor) & GUILD_RIGHT_KICK)) return ErrorType::GUILD_NO_PERMISSION_KICKOUT;
	const GuildMember* target = guild->FindMemberByNickname(nickname, len);
	if(!target) return ErrorType::GUILD_NOT_JOINED_GUILDUSER;
	if(target->accountUID == actor) return ErrorType::GUILD_PARAMETER_ERROR;
	if(target->accountUID == guild->ownerUID) return ErrorType::GUILD_NO_PERMISSION_KICKOUT;
	return ErrorType::SUCCESS;
}

ErrorType GuildRegistry::CheckSetJoinType(AccountUID actor, u8 joinType) const
{
	const GuildRow* guild = GuildOf(actor);
	if(!guild) return ErrorType::GUILD_NOT_JOINED_GUILDUSER;
	if(!(GuildRightsOf(*guild, actor) & GUILD_RIGHT_JOIN_TYPE)) return ErrorType::GUILD_NO_PERMISSION_CHGJOINTYPE;
	if(joinType < (u8)GuildJoinType::PUBLIC || joinType > (u8)GuildJoinType::PRIVATE) return ErrorType::GUILD_PARAMETER_ERROR;
	return ErrorType::SUCCESS;
}

static bool HandsOutOnlyOwnRights(u16 actorRights, u16 rights)
{
	return (rights & ~actorRights) == 0;
}

static bool ClassNameTaken(const GuildRow& guild, const wchar* name, i32 len, i32 exceptClassId)
{
	if(GuildNameKey(name, len) == GuildNameKey(L"G_MASTER", 8)) return true;
	const GuildClass* same = guild.FindClassByName(name, len);
	return same && same->classId != exceptClassId;
}

ErrorType GuildRegistry::CheckCreateClass(const GuildRules& rules, AccountUID actor, const wchar* name, i32 len, u16 rights) const
{
	const GuildRow* guild = GuildOf(actor);
	if(!guild) return ErrorType::GUILD_NOT_JOINED_GUILDUSER;
	const u16 actorRights = GuildRightsOf(*guild, actor);
	if(!(actorRights & GUILD_RIGHT_EDIT_CLASS)) return ErrorType::GUILD_NO_PERMISSION_EDITMEMBERSHIP;
	if((i32)guild->classes.size() >= rules.classMax) return ErrorType::GUILD_TOO_MANY_GUILDMEMBERSHIP;
	const ErrorType nameCheck = CheckGuildClassName(rules, name, len);
	if(nameCheck != ErrorType::SUCCESS) return nameCheck;
	if(ClassNameTaken(*guild, name, len, -1)) return ErrorType::GUILD_DUPLICATED_GUILDMEMBERSHIPNAME;
	if(rights > GUILD_RIGHTS_ALL) return ErrorType::GUILD_PARAMETER_ERROR;
	if(!HandsOutOnlyOwnRights(actorRights, rights)) return ErrorType::GUILD_NO_PERMISSION_EDITMEMBERSHIP;
	return ErrorType::SUCCESS;
}

ErrorType GuildRegistry::CheckEditClass(const GuildRules& rules, AccountUID actor, i32 classId, const wchar* name, i32 len, u16 rights) const
{
	const GuildRow* guild = GuildOf(actor);
	if(!guild) return ErrorType::GUILD_NOT_JOINED_GUILDUSER;
	const u16 actorRights = GuildRightsOf(*guild, actor);
	if(!(actorRights & GUILD_RIGHT_EDIT_CLASS)) return ErrorType::GUILD_NO_PERMISSION_EDITMEMBERSHIP;
	const GuildClass* c = guild->FindClass(classId);
	if(!c) return ErrorType::GUILD_NOT_FOUND_GUILDMEMBERSHIP;
	const ErrorType nameCheck = CheckGuildClassName(rules, name, len);
	if(nameCheck != ErrorType::SUCCESS) return nameCheck;
	if(ClassNameTaken(*guild, name, len, classId)) return ErrorType::GUILD_DUPLICATED_GUILDMEMBERSHIPNAME;
	if(rights > GUILD_RIGHTS_ALL) return ErrorType::GUILD_PARAMETER_ERROR;
	if(!HandsOutOnlyOwnRights(actorRights, rights) || !HandsOutOnlyOwnRights(actorRights, c->rights)) return ErrorType::GUILD_NO_PERMISSION_EDITMEMBERSHIP;
	return ErrorType::SUCCESS;
}

ErrorType GuildRegistry::CheckDeleteClass(AccountUID actor, i32 classId) const
{
	const GuildRow* guild = GuildOf(actor);
	if(!guild) return ErrorType::GUILD_NOT_JOINED_GUILDUSER;
	const u16 actorRights = GuildRightsOf(*guild, actor);
	if(!(actorRights & GUILD_RIGHT_EDIT_CLASS)) return ErrorType::GUILD_NO_PERMISSION_EDITMEMBERSHIP;
	const GuildClass* c = guild->FindClass(classId);
	if(!c) return ErrorType::GUILD_NOT_FOUND_GUILDMEMBERSHIP;
	if(c->type != GuildRankType::Custom) return ErrorType::GUILD_NOT_DELETABLE_GUILDMEMBERSHIP;
	if(!HandsOutOnlyOwnRights(actorRights, c->rights)) return ErrorType::GUILD_NO_PERMISSION_EDITMEMBERSHIP;
	return ErrorType::SUCCESS;
}

ErrorType GuildRegistry::CheckAssignClass(AccountUID actor, const wchar* nickname, i32 len, i32 oldClassId, i32 newClassId) const
{
	const GuildRow* guild = GuildOf(actor);
	if(!guild) return ErrorType::GUILD_NOT_JOINED_GUILDUSER;
	const u16 actorRights = GuildRightsOf(*guild, actor);
	if(!(actorRights & GUILD_RIGHT_ASSIGN_CLASS)) return ErrorType::GUILD_NO_PERMISSION_ASSIGNCLASS;
	const GuildMember* target = guild->FindMemberByNickname(nickname, len);
	if(!target) return ErrorType::GUILD_NOT_JOINED_GUILDUSER;
	if(target->accountUID == guild->ownerUID) return ErrorType::GUILD_NO_PERMISSION_ASSIGNCLASS;
	const GuildClass* to = guild->FindClass(newClassId);
	if(!to) return ErrorType::GUILD_NOT_FOUND_GUILDMEMBERSHIP;
	if(target->classId != oldClassId) return ErrorType::GUILD_DIRTY_GUILDMEMBERSHIP;
	if(oldClassId == newClassId) return ErrorType::GUILD_PARAMETER_ERROR;
	const GuildClass* from = guild->FindClass(oldClassId);
	ASSERT(from);
	if(!HandsOutOnlyOwnRights(actorRights, to->rights) || !HandsOutOnlyOwnRights(actorRights, from->rights)) return ErrorType::GUILD_NO_PERMISSION_ASSIGNCLASS;
	return ErrorType::SUCCESS;
}

ErrorType GuildRegistry::CheckDelegate(AccountUID actor, const wchar* nickname, i32 len) const
{
	const GuildRow* guild = GuildOf(actor);
	if(!guild) return ErrorType::GUILD_NOT_JOINED_GUILDUSER;
	if(guild->ownerUID != actor) return ErrorType::GUILD_NO_PERMISSION_DELEGATEMASTER;
	const GuildMember* target = guild->FindMemberByNickname(nickname, len);
	if(!target) return ErrorType::GUILD_NOT_JOINED_GUILDUSER;
	if(target->accountUID == actor) return ErrorType::GUILD_INCORRECT_GUILDMASTER_DELEGATION;
	return ErrorType::SUCCESS;
}

static ErrorType CheckEditText(const GuildRules& rules, const GuildRow* guild, AccountUID actor, u16 right, ErrorType noRight, const wchar* text, i32 len, i32 maxLen, ErrorType illegal, i64 editedMs, i64 nowMs)
{
	if(!guild) return ErrorType::GUILD_NOT_JOINED_GUILDUSER;
	if(!(GuildRightsOf(*guild, actor) & right)) return noRight;
	if(GuildTextEditCoolingDown(editedMs, nowMs)) return ErrorType::GUILD_PARAMETER_ERROR;
	return CheckGuildText(rules, text, len, maxLen, illegal);
}

ErrorType GuildRegistry::CheckEditNotice(const GuildRules& rules, AccountUID actor, const wchar* text, i32 len, i64 nowMs) const
{
	const GuildRow* guild = GuildOf(actor);
	return CheckEditText(rules, guild, actor, GUILD_RIGHT_NOTICE, ErrorType::GUILD_NO_PERMISSION_EDITNOTICE, text, len, GUILD_NOTICE_MAX_LEN,
		ErrorType::GUILD_ILLEGAL_LETTER_IN_NOTICE, guild ? guild->noticeEditedMs : -1, nowMs);
}

ErrorType GuildRegistry::CheckEditIntro(const GuildRules& rules, AccountUID actor, const wchar* text, i32 len, i64 nowMs) const
{
	const GuildRow* guild = GuildOf(actor);
	return CheckEditText(rules, guild, actor, GUILD_RIGHT_INTRO, ErrorType::GUILD_NO_PERMISSION_EDITINTRO, text, len, GUILD_INTRO_MAX_LEN,
		ErrorType::GUILD_ILLEGAL_LETTER_IN_INTRO, guild ? guild->introEditedMs : -1, nowMs);
}

ErrorType GuildRegistry::CheckSetInterest(AccountUID actor, const u8* bytes) const
{
	const GuildRow* guild = GuildOf(actor);
	if(!guild) return ErrorType::GUILD_NOT_JOINED_GUILDUSER;
	if(!(GuildRightsOf(*guild, actor) & GUILD_RIGHT_INTEREST)) return ErrorType::GUILD_NO_PERMISSION_SETINTEREST;
	u8 interest;
	if(!GuildInterestFromBytes(bytes, &interest)) return ErrorType::GUILD_PARAMETER_ERROR;
	return ErrorType::SUCCESS;
}

ErrorType GuildRegistry::CheckGrantEmblem(const GuildRules& rules, AccountUID actor, i32 emblemIndex) const
{
	const GuildRow* guild = GuildOf(actor);
	if(!guild) return ErrorType::GUILD_NOT_JOINED_GUILDUSER;
	if(!rules.IsValidEmblem(emblemIndex) || GuildEmblemCategory(emblemIndex) == GUILD_EMBLEM_CATEGORY_BASE) return ErrorType::GUILD_PARAMETER_ERROR;
	if(guild->HasAcquiredEmblem(emblemIndex)) return ErrorType::GUILD_DUPLICATED_GUILDEMBLEM;
	return ErrorType::SUCCESS;
}

bool GuildRulesValidate(const GuildRules& rules, const ItemCatalogue& catalogue)
{
	const ItemInfo* medal = catalogue.FindItem(rules.medalItem);
	i32 most = 0;
	for(i32 level = 2; level <= (i32)rules.levels.size(); level++) {
		most += rules.levels[level - 1].medalGiftCount;
	}
	if(!medal || medal->inventoryTab < 0 || most > medal->maxStack * INVENTORY_MAX_LINES * INVENTORY_SLOTS_PER_LINE) {
		LOG("ERROR(GuildRules): the guild medal item %u is not in the item catalogue or cannot hold %d medals", (u32)rules.medalItem, most);
		return false;
	}
	return true;
}

i64 GuildServerDay(i64 unixTime, i32 resetHour)
{
	const i64 shifted = unixTime - (i64)resetHour * GUILD_HOUR_SEC;
	return shifted >= 0 ? shifted / GUILD_DAY_SEC : (shifted - GUILD_DAY_SEC + 1) / GUILD_DAY_SEC;
}

bool GuildDayIsWeekend(i64 day)
{
	const i64 weekday = ((day % 7) + 7 + 4) % 7;
	return weekday == 0 || weekday == 6;
}

void GuildRollDay(GuildRow* guild, i64 day)
{
	if(guild->dailyDay == day) return;
	guild->dailyDay = day;
	guild->dailyStagePoint = 0;
	guild->dailyArenaPoint = 0;
	guild->dailyRollCallCount = 0;
}

i64 GuildRules::ServerDay(i64 unixTime) const
{
	return GuildServerDay(unixTime, dayResetHour);
}

i64 GuildRules::DonationFund(i64 gold) const
{
	return gold / donationGoldPerFund;
}

i32 GuildRules::LevelForPoints(i64 points) const
{
	i32 level = 1;
	for(i32 i = 1; i < (i32)levels.size(); i++) {
		if(points >= levels[i].requiredPoint) level = i + 1;
	}
	return level;
}

i32 GuildRules::MedalGifts(i32 fromLevel, i32 toLevel) const
{
	i32 count = 0;
	for(i32 level = fromLevel + 1; level <= toLevel && level <= (i32)levels.size(); level++) {
		if(level >= 1) count += levels[level - 1].medalGiftCount;
	}
	return count;
}

const GuildSkillRule* GuildRules::FindSkill(GuildSkillType type) const
{
	foreach_const(it, skills) {
		if(it->type == type) return &*it;
	}
	return nullptr;
}

const GuildSkillLevelRule* GuildRules::FindSkillLevel(GuildSkillType type, i32 level) const
{
	const GuildSkillRule* rule = FindSkill(type);
	if(!rule || level < 1 || level > (i32)rule->levels.size()) return nullptr;
	return &rule->levels[level - 1];
}

i32 GuildRules::SkillLevel(const GuildRow& guild, GuildSkillType type) const
{
	const GuildSkill* skill = guild.FindSkill(type);
	return skill ? skill->level : 0;
}

i32 GuildRules::SkillValue(const GuildRow& guild, GuildSkillType type) const
{
	const GuildSkill* skill = guild.FindSkill(type);
	if(!skill) return 0;
	const GuildSkillLevelRule* level = FindSkillLevel(type, skill->level);
	ASSERT(level);
	return level->value;
}

void GuildRules::RefreshSkillEffects(GuildRow* guild) const
{
	guild->memberMaxBonus = SkillValue(*guild, GuildSkillType::GUILD_MEMBER_MAX_UP);
}

i32 GuildRules::DailyStageMax(const GuildRow& guild, i64 day) const
{
	return (GuildDayIsWeekend(day) ? stageCapWeekend : stageCapWeekday) + SkillValue(guild, GuildSkillType::STAGE_POINT_LIMIT_UP);
}

i32 GuildRules::DailyArenaMax(const GuildRow& guild, i64 day) const
{
	return (GuildDayIsWeekend(day) ? arenaCapWeekend : arenaCapWeekday) + SkillValue(guild, GuildSkillType::ARENA_POINT_LIMIT_UP);
}

GuildConstraint GuildRules::Constraint(const GuildRow& guild, i64 day) const
{
	GuildConstraint c;
	c.maxMember = (u8)MemberMax(guild);
	c.maxEmblemLevel = (u8)EmblemLevelMax(guild);
	c.maxGuildMissionLevel = (u8)SkillValue(guild, GuildSkillType::GUILD_MISSION);
	c.maxDailyStagePoint = (u16)eastl::min(DailyStageMax(guild, day), 0xFFFF);
	c.maxDailyArenaPoint = (u16)eastl::min(DailyArenaMax(guild, day), 0xFFFF);
	return c;
}

ErrorType GuildRegistry::CheckDonate(const GuildRules& rules, AccountUID actor, i64 gold, i64 walletGold) const
{
	const GuildRow* guild = GuildOf(actor);
	if(!guild) return ErrorType::GUILD_NOT_JOINED_GUILDUSER;
	if(gold <= 0 || gold > CURRENCY_MAX || gold % rules.donationUnit != 0) return ErrorType::GUILD_PARAMETER_ERROR;
	if(guild->fund + rules.DonationFund(gold) > GUILD_FUND_MAX) return ErrorType::GUILD_PARAMETER_ERROR;
	if(walletGold < gold) return ErrorType::ITEM_BUY_NOT_ENOUGH_MONEY;
	return ErrorType::SUCCESS;
}

ErrorType GuildRegistry::CheckBuySkill(const GuildRules& rules, AccountUID actor, u8 type, u8 currentLevel, u8 level) const
{
	const GuildRow* guild = GuildOf(actor);
	if(!guild) return ErrorType::GUILD_NOT_JOINED_GUILDUSER;
	if(!(GuildRightsOf(*guild, actor) & GUILD_RIGHT_FUND)) return ErrorType::GUILD_NO_PERMISSION_BUYGUILDSKILL;
	const GuildSkillType skillType = (GuildSkillType)type;
	const GuildSkillLevelRule* rule = rules.FindSkillLevel(skillType, level);
	if(!rule) return ErrorType::GUILD_NOT_FOUND_SKILL;
	const i32 stored = rules.SkillLevel(*guild, skillType);
	if(stored >= level) return ErrorType::GUILD_DUPLICATED_SKILL;
	if(GuildSkillIsPassive(skillType) && level != stored + 1) return ErrorType::GUILD_NOT_SATISFIED_REQUIREMENTS_FOR_SKILL;
	if(guild->level < rule->unlockGuildLevel) return ErrorType::GUILD_NOT_SATISFIED_REQUIREMENTS_FOR_SKILL;
	if(currentLevel != stored) return ErrorType::GUILD_PARAMETER_ERROR;
	if(guild->fund < rule->cost) return ErrorType::GUILD_NOT_ENOUGH_FUND;
	return ErrorType::SUCCESS;
}

ErrorType GuildRegistry::CheckExtendSkill(const GuildRules& rules, AccountUID actor, u8 type, u16 extensionCount, u8 level) const
{
	const GuildRow* guild = GuildOf(actor);
	if(!guild) return ErrorType::GUILD_NOT_JOINED_GUILDUSER;
	if(!(GuildRightsOf(*guild, actor) & GUILD_RIGHT_FUND)) return ErrorType::GUILD_NO_PERMISSION_EXTENDGUILDSKILL;
	const GuildSkillType skillType = (GuildSkillType)type;
	const GuildSkill* skill = guild->FindSkill(skillType);
	if(!GuildSkillIsLimited(skillType) || !skill) return ErrorType::GUILD_NOT_FOUND_SKILL;
	if(skill->level != level) return ErrorType::GUILD_PARAMETER_ERROR;
	if(skill->extensionCount != extensionCount) return ErrorType::GUILD_DUPLICATED_SKILLEXTENSION_WARN;
	if(skill->extensionCount >= rules.skillExtensionMax) return ErrorType::GUILD_NOT_SATISFIED_REQUIREMENTS_FOR_SKILL;
	const GuildSkillLevelRule* rule = rules.FindSkillLevel(skillType, level);
	ASSERT(rule);
	if(guild->fund < rule->cost) return ErrorType::GUILD_NOT_ENOUGH_FUND;
	return ErrorType::SUCCESS;
}

ErrorType GuildRegistry::CheckChangeTag(const GuildRules& rules, AccountUID actor, const wchar* tag, i32 len) const
{
	const GuildRow* guild = GuildOf(actor);
	if(!guild) return ErrorType::GUILD_NOT_JOINED_GUILDUSER;
	if(guild->ownerUID != actor) return ErrorType::GUILD_NO_PERMISSION_EDITTAG;
	const ErrorType tagCheck = CheckGuildTag(rules, tag, len);
	if(tagCheck != ErrorType::SUCCESS) return tagCheck;
	if((i32)guild->tag.size() == len && memcmp(guild->tag.data(), tag, len * sizeof(wchar)) == 0) return ErrorType::GUILD_PARAMETER_ERROR;
	if(guild->fund < rules.tagChangeCost) return ErrorType::GUILD_NOT_ENOUGH_FUND;
	return ErrorType::SUCCESS;
}

void GuildRegistry::ExpiredSkillGuilds(i64 now, eastl::vector<u32>* out) const
{
	out->clear();
	foreach_const(g, guilds) {
		foreach_const(it, g->skills) {
			if(it->expireAt > 0 && it->expireAt <= now) {
				out->push_back(g->guildId);
				break;
			}
		}
	}
}
