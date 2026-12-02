#pragma once
#include <common/base.h>
#include <common/protocol.h>
#include <EASTL/vector.h>
#include <EASTL/hash_map.h>

enum class ItemKind: u8
{
	GEAR = 0,
	ETC = 1
};

enum class ItemPropertyType: u8
{
	INVALID = 0,
	STAT_TYPE = 1,
	OVERHEAT = 2,
	REDUCE_PVP_DEADTIME = 3,
	REGEN_STAMINA_ON_HIT = 4
};

enum class ItemValueType: u8
{
	ADD = 0,
	MUL = 1
};

struct ItemFixedProperty
{
	ItemPropertyType type = ItemPropertyType::INVALID;
	i32 typeDetail = -1;
	ItemValueType valueType = ItemValueType::ADD;
	f32 value = 0;
};

struct ItemPropertyGroup
{
	i32 ID = 0;
	ItemFixedProperty property;
};

struct ItemInfo
{
	ItemDocIndex docIndex = ItemDocIndex::INVALID;
	ItemKind kind = ItemKind::ETC;
	i32 inventoryTab = -1;
	i32 maxStack = 1;
	bool buyWithGold = true;
	i64 buyValue = 0;
	i64 sellValue = 0;
	bool sellableToShop = false;
	i32 optionGroup = -1;
};

struct ShopInfo
{
	i32 ID = 0;
	eastl::vector<ItemDocIndex> items;

	i32 Position(ItemDocIndex docIndex) const;
};

struct TradeRequirement
{
	ItemDocIndex docIndex = ItemDocIndex::INVALID;
	i32 amount = 0;
};

struct TradeInfo
{
	u32 ID = 0;
	eastl::vector<TradeRequirement> required;
	ItemDocIndex gives = ItemDocIndex::INVALID;
	i64 goldCost = 0;
};

struct TraderInfo
{
	u32 ID = 0;
	eastl::vector<u32> trades;

	bool Offers(u32 tradeID) const;
};

struct ItemCatalogue
{
	eastl::hash_map<u32,ItemInfo> items;
	eastl::hash_map<i32,ItemPropertyGroup> propertyGroups;
	eastl::hash_map<i32,ShopInfo> shops;
	eastl::hash_map<u32,i32> npcShops;
	eastl::hash_map<u32,TradeInfo> trades;
	eastl::hash_map<u32,TraderInfo> npcTraders;

	bool Load(const wchar* dataDir);

	const ItemInfo* FindItem(ItemDocIndex docIndex) const;
	const ItemPropertyGroup* FindPropertyGroup(i32 groupID) const;
	const ShopInfo* FindShop(i32 shopID) const;
	i32 NpcShop(u32 creatureDocIndex) const;
	const TradeInfo* FindTrade(u32 tradeID) const;
	const TraderInfo* NpcTrader(u32 creatureDocIndex) const;

private:
	bool LoadItems(const wchar* dataDir);
	bool LoadPropertyGroups(const wchar* dataDir);
	bool LoadShops(const wchar* dataDir);
	bool LoadNpcShops(const wchar* dataDir);
	bool LoadTrades(const wchar* dataDir);
	bool LoadTraders(const wchar* dataDir);
};

i32 StatTypeFromName(const char* name);
