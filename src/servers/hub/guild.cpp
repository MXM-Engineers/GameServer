#include "guild.h"
#include <common/utils.h>
#include <tinyxml2.h>
#include <EAStdC/EAString.h>
#include <EAStdC/EASprintf.h>
#include <stdlib.h>

using namespace tinyxml2;

static GuildRules g_GuildRules;

bool GuildRulesLoad(const wchar* dataDir, const wchar* clientDataDir, i32 baseMemberMax, i64 dissolutionDelaySec)
{
	if(clientDataDir[0] == 0) {
		LOG("ERROR(GuildRules): ClientDataPath is not set in hub.cfg; point it at the retail client's data folder, the one that holds Design/STRING/mbaFilterName.txt");
		return false;
	}
	if(baseMemberMax < 1 || baseMemberMax > 100 || dissolutionDelaySec < 0) {
		LOG("ERROR(GuildRules): GuildBaseMemberMax must be 1..100 and GuildDissolutionDelaySec not negative");
		return false;
	}
	if(!g_GuildRules.Load(dataDir, clientDataDir)) return false;
	g_GuildRules.baseMemberMax = baseMemberMax;
	g_GuildRules.dissolutionDelaySec = dissolutionDelaySec;
	LOG("GuildRules :: %d members per guild, dissolution after %lld s", baseMemberMax, (long long)dissolutionDelaySec);
	return true;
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

	Path filterPath = clientDataDir;
	PathAppend(filterPath, L"/Design/STRING/mbaFilterName.txt");
	if(!filter.Load(filterPath.data())) return false;

	LOG("GuildRules :: create at account level %d for %lld gold, %d emblems, name filter of %d words", requiredAccountLevel, (long long)creationGold, (i32)validEmblems.size(), filter.WordCount());
	return true;
}

bool GuildRules::IsValidEmblem(i32 emblemIndex) const
{
	foreach_const(it, validEmblems) {
		if(*it == emblemIndex) return true;
	}
	return false;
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
	const GuildMember* member = guild->FindMember(accountUID);
	ASSERT(member);
	if(member->classId != GUILD_MASTER_CLASS_ID) {
		const GuildClass* c = guild->FindClass(member->classId);
		ASSERT(c);
		if(!(c->rights & GUILD_RIGHT_EMBLEM)) return ErrorType::GUILD_NO_PERMISSION_CHGEMBLEM;
	}
	if(!rules.IsValidEmblem(emblemIndex)) return ErrorType::GUILD_PARAMETER_ERROR;
	return ErrorType::SUCCESS;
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
