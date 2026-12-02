#include "item_content.h"
#include <common/utils.h>
#include <tinyxml2.h>
#include <EAStdC/EAString.h>
#include <stdlib.h>

using namespace tinyxml2;

static const char* g_StatTypeNames[] = {
	"STAT_TYPE_HEALTH",
	"STAT_TYPE_SKILL",
	"STAT_TYPE_STAMINA",
	"STAT_TYPE_HEALTHREGEN",
	"STAT_TYPE_SKILLREGEN",
	"STAT_TYPE_STAMINAREGEN",
	"STAT_TYPE_ATTACK",
	"STAT_TYPE_DEFENCE",
	"STAT_TYPE_SKILLPOWER",
	"STAT_TYPE_CRITICALRATE",
	"STAT_TYPE_CRITICALDAMAGE",
	"STAT_TYPE_WEAK_CRITICALRATE",
	"STAT_TYPE_LIFESTEAL",
	"STAT_TYPE_BASESPEED",
	"STAT_TYPE_MOVESPEED",
	"STAT_TYPE_ATTACKSPEED",
	"STAT_TYPE_ABILITYPOINT",
	"STAT_TYPE_ENERGY",
	"STAT_TYPE_ROTATESPEED",
	"STAT_TYPE_SHIELD_DEFENCE",
	"STAT_TYPE_DEFENCE_PENETRATION",
	"STAT_TYPE_SKILL_DEFENCE_PENETRATION",
	"STAT_TYPE_PICKUP_RADIUS",
	"STAT_TYPE_TAG_HEALTHREGEN_VALUE",
	"STAT_TYPE_TAG_SKILLREGEN_VALUE",
	"STAT_TYPE_TAG_STAMINAREGEN_VALUE",
	"STAT_TYPE_TAG_BUBBLEREGEN_VALUE",
	"STAT_TYPE_TAG_HEALTHREGEN_RATIO",
	"STAT_TYPE_TAG_SKILLREGEN_RATIO",
	"STAT_TYPE_TAG_STAMINAREGEN_RATIO",
	"STAT_TYPE_TAG_BUBBLEREGEN_RATIO",
	"STAT_TYPE_TAG_COOLTIME",
	"STAT_TYPE_ROLLING_STAMINA",
	"STAT_TYPE_ADD_DAMAGE_ON_BOUND",
	"STAT_TYPE_ADD_DAMAGE_ON_HIT",
	"STAT_TYPE_MANA",
	"STAT_TYPE_RAGE",
	"STAT_TYPE_ULTIMATE",
	"STAT_TYPE_GROGGY",
	"STAT_TYPE_MANAREGEN",
	"STAT_TYPE_RAGEREGEN",
	"STAT_TYPE_ENERGYREGEN",
	"STAT_TYPE_ULTIMATEREGEN",
	"STAT_TYPE_GROGGYREGEN",
	"STAT_TYPE_TAG_MANAREGEN_VALUE",
	"STAT_TYPE_TAG_RAGEREGEN_VALUE",
	"STAT_TYPE_TAG_ENERGYREGEN_VALUE",
	"STAT_TYPE_TAG_MANAREGEN_RATIO",
	"STAT_TYPE_TAG_RAGEREGEN_RATIO",
	"STAT_TYPE_TAG_ENERGYREGEN_RATIO",
	"STAT_TYPE_RAGE_DAMAGE_RECOVERY_RATIO",
	"STAT_TYPE_RAGE_ATTACK_RECOVERY_VALUE",
	"STAT_TYPE_REMOTESPEED",
	"STAT_TYPE_SKILL_COOLTIME_DISCOUNT",
	"STAT_TYPE_ELEMENT_DAMAGE_BONUS",
	"STAT_TYPE_ELEMENT_SKILL_DAMAGE_BONUS",
	"STAT_TYPE_BUBBLE",
	"STAT_TYPE_BUBBLEREGEN",
	"STAT_TYPE_SKILLDAMAGE_REDUCE_RATIO",
	"STAT_TYPE_SKILLDAMAGE_RATIO",
	"STAT_TYPE_REFLECT_DAMAGE_VALUE",
	"STAT_TYPE_REFLECT_DAMAGE_RATIO",
	"STAT_TYPE_SKILL_LIFESTEAL",
	"STAT_TYPE_SKILL_CRITICALRATE",
	"STAT_TYPE_SKILL_CRITICALDAMAGE",
	"STAT_TYPE_TOUGHNESS",
};

static const char* g_EtcTypesTab1[] = {
	"ETC_TYPE_LEVELUPCOIN",
	"ETC_TYPE_EATER",
	"ETC_TYPE_LIFECHARGER",
	"ETC_TYPE_SUPPORTKIT",
	"ETC_TYPE_RONBOOSTER",
	"ETC_TYPE_EXPBOOSTER",
	"ETC_TYPE_MEDALBOOSTER",
	"ETC_TYPE_TICKET",
	"ETC_TYPE_VIP",
	"ETC_TYPE_BOX",
	"ETC_TYPE_MISC",
	"ETC_TYPE_OTHERS",
	"ETC_TYPE_BOOTY",
	"ETC_TYPE_SKINSTONE",
	"ETC_TYPE_RENAMER",
	"ETC_TYPE_LIFETIME_SKIN",
	"ETC_TYPE_LIFETIME_MASTER",
	"ETC_TYPE_JUKEBOX",
	"ETC_TYPE_NONE",
};

static const char* g_EtcTypesTab2[] = {
	"ETC_TYPE_INGREDIENT",
	"ETC_TYPE_MATERIA_INGREDIENT",
	"ETC_TYPE_MATERIA_ESSENCE",
};

i32 StatTypeFromName(const char* name)
{
	for(i32 i = 0; i < (i32)ARRAY_COUNT(g_StatTypeNames); i++) {
		if(EA::StdC::Strcmp(g_StatTypeNames[i], name) == 0) return i;
	}
	return -1;
}

static bool NameIn(const char* name, const char** list, i32 count)
{
	for(i32 i = 0; i < count; i++) {
		if(EA::StdC::Strcmp(list[i], name) == 0) return true;
	}
	return false;
}

static i32 EtcInventoryTab(const char* etcType)
{
	if(NameIn(etcType, g_EtcTypesTab1, ARRAY_COUNT(g_EtcTypesTab1))) return 1;
	if(NameIn(etcType, g_EtcTypesTab2, ARRAY_COUNT(g_EtcTypesTab2))) return 2;
	return -1;
}

static bool LoadDocument(const wchar* dataDir, const wchar* fileName, XMLDocument& doc)
{
	Path filePath = dataDir;
	PathAppend(filePath, fileName);

	i32 fileSize;
	u8* fileData = FileOpenAndReadAll(filePath.data(), &fileSize);
	if(!fileData) {
		LOG("ERROR(ItemCatalogue): failed to open '%ls'", filePath.data());
		return false;
	}
	defer(memFree(fileData));

	if(doc.Parse((char*)fileData, fileSize) != XML_SUCCESS) {
		LOG("ERROR(ItemCatalogue): error parsing '%ls' > '%s'", filePath.data(), doc.ErrorStr());
		return false;
	}
	if(!doc.FirstChildElement("ENTITY_FILE")) {
		LOG("ERROR(ItemCatalogue): '%ls' has no ENTITY_FILE", filePath.data());
		return false;
	}
	return true;
}

static bool AttributeIs(const XMLElement* elt, const char* name, const char* value)
{
	const char* attr = elt->Attribute(name);
	return attr && EA::StdC::Strcmp(attr, value) == 0;
}

i32 ShopInfo::Position(ItemDocIndex docIndex) const
{
	for(i32 i = 0; i < (i32)items.size(); i++) {
		if(items[i] == docIndex) return i;
	}
	return -1;
}

bool ItemCatalogue::LoadItems(const wchar* dataDir)
{
	XMLDocument doc;
	if(!LoadDocument(dataDir, L"/Design/DOCUMENT/ITEM_BASIC.xml", doc)) return false;

	for(const XMLElement* info = doc.FirstChildElement("ENTITY_FILE")->FirstChildElement("INFO"); info; info = info->NextSiblingElement("INFO")) {
		ItemInfo item;
		u32 id = 0;
		if(info->QueryUnsignedAttribute("ID", &id) != XML_SUCCESS || id == 0) {
			LOG("ERROR(ItemCatalogue): ITEM_BASIC entry without ID");
			return false;
		}
		item.docIndex = (ItemDocIndex)id;

		const XMLElement* com = info->FirstChildElement("ItemComData");
		if(!com) {
			LOG("ERROR(ItemCatalogue): item %u has no ItemComData", id);
			return false;
		}

		if(AttributeIs(com, "_Type", "ITEM_TYPE_GEAR")) {
			item.kind = ItemKind::GEAR;
			item.inventoryTab = 0;
		}
		else if(AttributeIs(com, "_Type", "ITEM_TYPE_ETC")) {
			item.kind = ItemKind::ETC;
			const XMLElement* etc = info->FirstChildElement("EtcItemComData");
			const char* etcType = etc ? etc->Attribute("_Type") : nullptr;
			item.inventoryTab = etcType ? EtcInventoryTab(etcType) : -1;
		}
		else {
			LOG("ERROR(ItemCatalogue): item %u has unknown type '%s'", id, com->Attribute("_Type"));
			return false;
		}

		com->QueryIntAttribute("_MaxStack", &item.maxStack);
		com->QueryInt64Attribute("_BuyValue", &item.buyValue);
		com->QueryInt64Attribute("_SellValue", &item.sellValue);
		com->QueryIntAttribute("_OptionGroupIndex", &item.optionGroup);
		item.sellableToShop = AttributeIs(com, "_SellTypeToShop", "1");
		const char* buyType = com->Attribute("_BuyType");
		item.buyWithGold = !buyType || EA::StdC::Strcmp(buyType, "BUY_TYPE_RON") == 0;

		if(item.maxStack < 1 || item.buyValue < 0 || item.sellValue < 0) {
			LOG("ERROR(ItemCatalogue): item %u has stack %d buy %lld sell %lld", id, item.maxStack, (long long)item.buyValue, (long long)item.sellValue);
			return false;
		}

		items[id] = item;
	}

	return true;
}

bool ItemCatalogue::LoadPropertyGroups(const wchar* dataDir)
{
	XMLDocument doc;
	if(!LoadDocument(dataDir, L"/Design/DOCUMENT/ITEM_PROPERTY_GROUP.xml", doc)) return false;

	for(const XMLElement* info = doc.FirstChildElement("ENTITY_FILE")->FirstChildElement("INFO"); info; info = info->NextSiblingElement("INFO")) {
		ItemPropertyGroup group;
		if(info->QueryIntAttribute("ID", &group.ID) != XML_SUCCESS) {
			LOG("ERROR(ItemCatalogue): ITEM_PROPERTY_GROUP entry without ID");
			return false;
		}

		const XMLElement* st = info->FirstChildElement("ST_ITEMPROPERTY_GROUP");
		const XMLElement* fixed = st ? st->FirstChildElement("_Fixed") : nullptr;
		if(!fixed || fixed->NextSiblingElement("_Fixed")) {
			LOG("ERROR(ItemCatalogue): property group %d does not have exactly one _Fixed property", group.ID);
			return false;
		}

		f32 valueMin = 0;
		f32 valueMax = 0;
		fixed->QueryFloatAttribute("_ValueMin", &valueMin);
		fixed->QueryFloatAttribute("_ValueMax", &valueMax);
		if(valueMin != valueMax) {
			LOG("ERROR(ItemCatalogue): property group %d has a range %g..%g", group.ID, valueMin, valueMax);
			return false;
		}
		group.property.value = valueMin;

		if(AttributeIs(fixed, "_ValueType", "ADD")) group.property.valueType = ItemValueType::ADD;
		else if(AttributeIs(fixed, "_ValueType", "MUL")) group.property.valueType = ItemValueType::MUL;
		else {
			LOG("ERROR(ItemCatalogue): property group %d has unknown value type", group.ID);
			return false;
		}

		if(AttributeIs(fixed, "_Type", "ITEM_PROPERTY_TYPE_STAT_TYPE")) group.property.type = ItemPropertyType::STAT_TYPE;
		else if(AttributeIs(fixed, "_Type", "ITEM_PROPERTY_TYPE_OVERHEAT")) group.property.type = ItemPropertyType::OVERHEAT;
		else if(AttributeIs(fixed, "_Type", "ITEM_PROPERTY_TYPE_REDUCE_PVP_DEADTIME")) group.property.type = ItemPropertyType::REDUCE_PVP_DEADTIME;
		else if(AttributeIs(fixed, "_Type", "ITEM_PROPERTY_TYPE_REGEN_STAMINA_ON_HIT")) group.property.type = ItemPropertyType::REGEN_STAMINA_ON_HIT;
		else {
			LOG("ERROR(ItemCatalogue): property group %d has unknown type '%s'", group.ID, fixed->Attribute("_Type"));
			return false;
		}

		const char* detail = fixed->Attribute("_TypeDetail");
		if(group.property.type == ItemPropertyType::STAT_TYPE) {
			group.property.typeDetail = detail ? StatTypeFromName(detail) : -1;
			if(group.property.typeDetail < 0) {
				LOG("ERROR(ItemCatalogue): property group %d has unknown stat '%s'", group.ID, detail ? detail : "");
				return false;
			}
		}

		propertyGroups[group.ID] = group;
	}

	return true;
}

bool ItemCatalogue::LoadShops(const wchar* dataDir)
{
	XMLDocument doc;
	if(!LoadDocument(dataDir, L"/Design/DOCUMENT/SHOP.xml", doc)) return false;

	i32 skipped = 0;

	for(const XMLElement* info = doc.FirstChildElement("ENTITY_FILE")->FirstChildElement("INFO"); info; info = info->NextSiblingElement("INFO")) {
		ShopInfo shop;
		if(info->QueryIntAttribute("ID", &shop.ID) != XML_SUCCESS) {
			LOG("ERROR(ItemCatalogue): SHOP entry without ID");
			return false;
		}

		const XMLElement* st = info->FirstChildElement("ST_COMMONSHOP");
		if(st) {
			for(const XMLElement* it = st->FirstChildElement("_ITEM"); it; it = it->NextSiblingElement("_ITEM")) {
				u32 docIndex = 0;
				if(it->QueryUnsignedAttribute("_Index", &docIndex) != XML_SUCCESS) {
					LOG("ERROR(ItemCatalogue): shop %d has an item without _Index", shop.ID);
					return false;
				}
				if(!FindItem((ItemDocIndex)docIndex)) {
					skipped++;
					continue;
				}
				shop.items.push_back((ItemDocIndex)docIndex);
			}
		}

		shops[shop.ID] = shop;
	}

	if(skipped > 0) LOG("ItemCatalogue :: %d shop entries name items outside ITEM_BASIC and are left out", skipped);
	return true;
}

bool ItemCatalogue::LoadNpcShops(const wchar* dataDir)
{
	XMLDocument doc;
	if(!LoadDocument(dataDir, L"/Design/DOCUMENT/CREATURE_NPC.xml", doc)) return false;

	for(const XMLElement* info = doc.FirstChildElement("ENTITY_FILE")->FirstChildElement("INFO"); info; info = info->NextSiblingElement("INFO")) {
		const XMLElement* dialog = info->FirstChildElement("DialogComData");
		i32 shopID = 0;
		if(!dialog || dialog->QueryIntAttribute("_shop", &shopID) != XML_SUCCESS) continue;

		u32 id = 0;
		if(info->QueryUnsignedAttribute("ID", &id) != XML_SUCCESS) {
			LOG("ERROR(ItemCatalogue): CREATURE_NPC shop entry without ID");
			return false;
		}
		if(!FindShop(shopID)) {
			LOG("ERROR(ItemCatalogue): npc %u opens unknown shop %d", id, shopID);
			return false;
		}
		npcShops[id] = shopID;
	}

	return true;
}

bool ItemCatalogue::LoadTrades(const wchar* dataDir)
{
	XMLDocument doc;
	if(!LoadDocument(dataDir, L"/Design/DOCUMENT/TRADEITEM.xml", doc)) return false;

	i32 skipped = 0;
	for(const XMLElement* info = doc.FirstChildElement("ENTITY_FILE")->FirstChildElement("INFO"); info; info = info->NextSiblingElement("INFO")) {
		TradeInfo trade;
		if(info->QueryUnsignedAttribute("ID", &trade.ID) != XML_SUCCESS) {
			LOG("ERROR(ItemCatalogue): TRADEITEM entry without ID");
			return false;
		}
		const XMLElement* st = info->FirstChildElement("TRADEITEM");
		if(!st) {
			LOG("ERROR(ItemCatalogue): trade %u has no TRADEITEM", trade.ID);
			return false;
		}

		bool usable = true;
		for(const XMLElement* req = st->FirstChildElement("_REQUIRED"); req; req = req->NextSiblingElement("_REQUIRED")) {
			TradeRequirement r;
			u32 docIndex = 0;
			if(req->QueryUnsignedAttribute("_ItemIndex", &docIndex) != XML_SUCCESS || req->QueryIntAttribute("_Amount", &r.amount) != XML_SUCCESS || r.amount <= 0) {
				LOG("ERROR(ItemCatalogue): trade %u has a malformed _REQUIRED", trade.ID);
				return false;
			}
			r.docIndex = (ItemDocIndex)docIndex;
			if(!FindItem(r.docIndex)) usable = false;
			trade.required.push_back(r);
		}

		const XMLElement* buy = st->FirstChildElement("_BUY");
		const char* dataType = buy ? buy->Attribute("_DataType") : nullptr;
		u32 key = 0;
		if(!buy || !dataType || buy->QueryUnsignedAttribute("_DataKey", &key) != XML_SUCCESS) {
			LOG("ERROR(ItemCatalogue): trade %u has a malformed _BUY", trade.ID);
			return false;
		}
		if(EA::StdC::Strcmp(dataType, "ItemIndex") == 0) {
			trade.gives = (ItemDocIndex)key;
			if(!FindItem(trade.gives)) usable = false;
		}
		else {
			usable = false;
		}

		const XMLElement* cost = st->FirstChildElement("_COST");
		const char* costType = cost ? cost->Attribute("_Type") : nullptr;
		if(!costType || EA::StdC::Strcmp(costType, "BUY_TYPE_RON") != 0) {
			usable = false;
		}
		else {
			cost->QueryInt64Attribute("_Amount", &trade.goldCost);
		}

		if(!usable) {
			skipped++;
			continue;
		}
		trades[trade.ID] = trade;
	}

	if(skipped > 0) LOG("ItemCatalogue :: %d trades give drop boxes, pay other than gold or name items outside ITEM_BASIC and are left out", skipped);
	return true;
}

bool ItemCatalogue::LoadTraders(const wchar* dataDir)
{
	XMLDocument doc;
	if(!LoadDocument(dataDir, L"/Design/DOCUMENT/TRADER.xml", doc)) return false;

	for(const XMLElement* info = doc.FirstChildElement("ENTITY_FILE")->FirstChildElement("INFO"); info; info = info->NextSiblingElement("INFO")) {
		TraderInfo trader;
		const XMLElement* st = info->FirstChildElement("ST_TRADER");
		u32 npc = 0;
		if(info->QueryUnsignedAttribute("ID", &trader.ID) != XML_SUCCESS || !st || st->QueryUnsignedAttribute("_NpcIndex", &npc) != XML_SUCCESS) {
			LOG("ERROR(ItemCatalogue): malformed TRADER entry");
			return false;
		}
		for(const XMLElement* it = st->FirstChildElement("_TRADELIST"); it; it = it->NextSiblingElement("_TRADELIST")) {
			u32 tradeID = 0;
			if(it->QueryUnsignedAttribute("_ItemIndex", &tradeID) != XML_SUCCESS) {
				LOG("ERROR(ItemCatalogue): trader %u has a _TRADELIST without _ItemIndex", trader.ID);
				return false;
			}
			trader.trades.push_back(tradeID);
		}
		npcTraders[npc] = trader;
	}
	return true;
}

bool TraderInfo::Offers(u32 tradeID) const
{
	foreach_const(it, trades) {
		if(*it == tradeID) return true;
	}
	return false;
}

const TradeInfo* ItemCatalogue::FindTrade(u32 tradeID) const
{
	auto found = trades.find(tradeID);
	if(found == trades.end()) return nullptr;
	return &found->second;
}

const TraderInfo* ItemCatalogue::NpcTrader(u32 creatureDocIndex) const
{
	auto found = npcTraders.find(creatureDocIndex);
	if(found == npcTraders.end()) return nullptr;
	return &found->second;
}

bool ItemCatalogue::Load(const wchar* dataDir)
{
	if(!LoadItems(dataDir)) return false;
	if(!LoadPropertyGroups(dataDir)) return false;
	if(!LoadShops(dataDir)) return false;
	if(!LoadNpcShops(dataDir)) return false;
	if(!LoadTrades(dataDir)) return false;
	if(!LoadTraders(dataDir)) return false;

	foreach_const(it, items) {
		const ItemInfo& item = it->second;
		if(item.optionGroup >= 0 && !FindPropertyGroup(item.optionGroup)) {
			LOG("ERROR(ItemCatalogue): item %u uses unknown property group %d", (u32)item.docIndex, item.optionGroup);
			return false;
		}
	}

	LOG("Loaded %d items, %d property groups, %d shops, %d shop npcs, %d trades, %d traders", (i32)items.size(), (i32)propertyGroups.size(), (i32)shops.size(), (i32)npcShops.size(), (i32)trades.size(), (i32)npcTraders.size());
	return true;
}

const ItemInfo* ItemCatalogue::FindItem(ItemDocIndex docIndex) const
{
	auto found = items.find((u32)docIndex);
	if(found == items.end()) return nullptr;
	return &found->second;
}

const ItemPropertyGroup* ItemCatalogue::FindPropertyGroup(i32 groupID) const
{
	auto found = propertyGroups.find(groupID);
	if(found == propertyGroups.end()) return nullptr;
	return &found->second;
}

const ShopInfo* ItemCatalogue::FindShop(i32 shopID) const
{
	auto found = shops.find(shopID);
	if(found == shops.end()) return nullptr;
	return &found->second;
}

i32 ItemCatalogue::NpcShop(u32 creatureDocIndex) const
{
	auto found = npcShops.find(creatureDocIndex);
	if(found == npcShops.end()) return 0;
	return found->second;
}
