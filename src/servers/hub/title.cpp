#include "title.h"
#include <common/utils.h>
#include <mxm/item_content.h>
#include <tinyxml2.h>
#include <EAStdC/EAString.h>

using namespace tinyxml2;

static TitleTable g_TitleTable;

bool TitleTable::Load(const wchar* clientDataDir)
{
	titles.clear();

	Path filePath = clientDataDir;
	PathAppend(filePath, L"/Design/DOCUMENT/TITLE.xml");

	i32 fileSize;
	u8* fileData = FileOpenAndReadAll(filePath.data(), &fileSize);
	if(!fileData) {
		LOG("ERROR(TitleTable): failed to open '%ls'", filePath.data());
		return false;
	}
	defer(memFree(fileData));

	XMLDocument doc;
	if(doc.Parse((char*)fileData, fileSize) != XML_SUCCESS) {
		LOG("ERROR(TitleTable): error parsing '%ls' > '%s'", filePath.data(), doc.ErrorStr());
		return false;
	}
	const XMLElement* root = doc.FirstChildElement("ENTITY_FILE");
	if(!root) {
		LOG("ERROR(TitleTable): '%ls' has no ENTITY_FILE", filePath.data());
		return false;
	}

	i32 statCount = 0;
	for(const XMLElement* info = root->FirstChildElement("INFO"); info; info = info->NextSiblingElement("INFO")) {
		const XMLElement* elt = info->FirstChildElement("ST_TITLEINFO");
		TitleInfo title;
		if(!elt || elt->QueryIntAttribute("_Index", &title.index) != XML_SUCCESS || title.index <= 0) {
			LOG("ERROR(TitleTable): INFO without ST_TITLEINFO or a positive _Index");
			return false;
		}
		if(Find(title.index)) {
			LOG("ERROR(TitleTable): title %d is listed twice", title.index);
			return false;
		}
		const char* goods = elt->Attribute("_IsGoods");
		title.isGoods = goods && EA::StdC::Strcmp(goods, "True") == 0;

		for(const XMLElement* st = elt->FirstChildElement("_STATINFO"); st; st = st->NextSiblingElement("_STATINFO")) {
			TitleStat stat;
			const char* type = st->Attribute("_Type");
			const char* valueType = st->Attribute("_ValueType");
			stat.statType = type ? StatTypeFromName(type) : -1;
			if(stat.statType < 0 || !valueType || st->QueryFloatAttribute("_Value", &stat.value) != XML_SUCCESS) {
				LOG("ERROR(TitleTable): title %d has a bad _STATINFO", title.index);
				return false;
			}
			if(EA::StdC::Strcmp(valueType, "MUL") == 0) stat.multiply = true;
			else if(EA::StdC::Strcmp(valueType, "ADD") != 0) {
				LOG("ERROR(TitleTable): title %d has an unknown _ValueType '%s'", title.index, valueType);
				return false;
			}
			title.stats.push_back(stat);
			statCount++;
		}
		titles.push_back(title);
	}

	if(titles.empty()) {
		LOG("ERROR(TitleTable): '%ls' has no titles", filePath.data());
		return false;
	}
	LOG("TitleTable :: %d title(s) with %d stat bonus(es)", (i32)titles.size(), statCount);
	return LoadAchievementTiers(clientDataDir);
}

bool TitleTable::LoadAchievementTiers(const wchar* clientDataDir)
{
	achievementTierPoints.clear();

	Path filePath = clientDataDir;
	PathAppend(filePath, L"/Design/GAMEINFO/ServiceRule.xml");

	i32 fileSize;
	u8* fileData = FileOpenAndReadAll(filePath.data(), &fileSize);
	if(!fileData) {
		LOG("ERROR(TitleTable): failed to open '%ls'", filePath.data());
		return false;
	}
	defer(memFree(fileData));

	XMLDocument doc;
	if(doc.Parse((char*)fileData, fileSize) != XML_SUCCESS) {
		LOG("ERROR(TitleTable): error parsing '%ls' > '%s'", filePath.data(), doc.ErrorStr());
		return false;
	}
	const XMLElement* root = doc.FirstChildElement("SERVICERULE_FILE");
	const XMLElement* rule = root ? root->FirstChildElement("ST_SERVICERULE") : nullptr;
	if(!rule) {
		LOG("ERROR(TitleTable): '%ls' has no ST_SERVICERULE", filePath.data());
		return false;
	}
	for(const XMLElement* elt = rule->FirstChildElement("_AchievementTierPoint"); elt; elt = elt->NextSiblingElement("_AchievementTierPoint")) {
		i32 tier = 0;
		i32 minPoint = 0;
		if(elt->QueryIntAttribute("_Tier", &tier) != XML_SUCCESS || elt->QueryIntAttribute("_MinPoint", &minPoint) != XML_SUCCESS || tier != (i32)achievementTierPoints.size() + 1) {
			LOG("ERROR(TitleTable): '%ls' has a bad _AchievementTierPoint", filePath.data());
			return false;
		}
		achievementTierPoints.push_back(minPoint);
	}
	if(achievementTierPoints.empty()) {
		LOG("ERROR(TitleTable): '%ls' has no _AchievementTierPoint", filePath.data());
		return false;
	}
	return true;
}

i32 TitleTable::AchievementTierMinPoint(i32 tier) const
{
	if(tier <= 0) return 0;
	return achievementTierPoints[eastl::min(tier, (i32)achievementTierPoints.size()) - 1];
}

const TitleInfo* TitleTable::Find(i32 titleIndex) const
{
	foreach_const(it, titles) {
		if(it->index == titleIndex) return &*it;
	}
	return nullptr;
}

ErrorType CheckTitleSelect(const PlayerProfile& profile, i32 displayTitle, i32 statTitle)
{
	if(!IsNoTitle(displayTitle) && !profile.OwnsTitle(displayTitle)) return ErrorType::TITLE_SELECT_FAIL;
	if(!IsNoTitle(statTitle) && !profile.OwnsTitle(statTitle)) return ErrorType::TITLE_SELECT_FAIL;
	return ErrorType::SUCCESS;
}

bool CheckBadgeSelect(const PlayerProfile& profile, i32 badgeType)
{
	return badgeType == BADGE_TYPE_NONE || (IsBadgeType(badgeType) && profile.FindBadge(badgeType));
}

i32 AchievementScoreOf(const PlayerProfile& profile)
{
	const ProfileBadge* badge = profile.FindBadge(BADGE_TYPE_ACHIEVEMENT);
	return badge ? g_TitleTable.AchievementTierMinPoint(badge->tierLevel) : 0;
}

bool TitleTableLoad(const wchar* clientDataDir)
{
	return g_TitleTable.Load(clientDataDir);
}

const TitleTable& GetTitleTable()
{
	return g_TitleTable;
}
