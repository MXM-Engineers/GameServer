#pragma once
#include <common/base.h>
#include <common/protocol.h>
#include <storage/game_store.h>
#include <mxm/item_content.h>
#include <EASTL/vector.h>

enum {
	SHOP_BUY_MAX_COUNT = 99,
	SHOP_SELL_MAX_ITEMS = 128
};

const i64 SHOP_PRICE_NOT_FOR_SALE = 999999;

struct ItemStackGrow
{
	ItemUID uid = ItemUID::INVALID;
	ItemDocIndex docIndex = ItemDocIndex::INVALID;
	i32 count = 0;
};

struct ShopBuyPlan
{
	i32 shopID = 0;
	ItemDocIndex docIndex = ItemDocIndex::INVALID;
	i32 count = 0;
	i64 unitPrice = 0;
	i64 price = 0;
	eastl::vector<ProfileItem> items;
	eastl::vector<ItemStackGrow> grown;
};

struct ShopSellRequest
{
	ItemUID uid;
	u32 count;
};

struct ShopSellLine
{
	ItemUID uid = ItemUID::INVALID;
	ItemDocIndex docIndex = ItemDocIndex::INVALID;
	i32 count = 0;
	i64 amount = 0;
};

struct ShopSellPlan
{
	eastl::vector<ShopSellLine> lines;
	i64 amount = 0;
};

ErrorType PlanItemGrant(const ItemCatalogue& catalogue, const PlayerProfile& profile, ItemDocIndex docIndex, u32 count, ItemUIDAllocator& uids, eastl::vector<ProfileItem>* added, eastl::vector<ItemStackGrow>* grown);
void ApplyItemGrant(PlayerProfile* profile, const eastl::vector<ProfileItem>& added, const eastl::vector<ItemStackGrow>& grown);
bool WriteItemGrant(GameStoreBackend& backend, AccountUID accountUID, const eastl::vector<ProfileItem>& added, const eastl::vector<ItemStackGrow>& grown, AssetChangeReason reason, i64 at);
void ItemGrantNotices(const PlayerProfile& profile, const eastl::vector<ProfileItem>& added, const eastl::vector<ItemStackGrow>& grown, eastl::vector<ProfileItem>* out);

struct ItemArrangeStep
{
	ItemUID uid = ItemUID::INVALID;
	ItemUID swapUID = ItemUID::INVALID;
	ItemDocIndex docIndex = ItemDocIndex::INVALID;
	i32 count = 0;
	InvenType invenType = InvenType::INVENTORY;
	i32 slot = 0;
};

void ArrangeItems(PlayerProfile* profile, i32 container, eastl::vector<ItemArrangeStep>* steps, eastl::vector<ProfileItem>* moved);
bool WriteItemArrange(GameStoreBackend& backend, AccountUID accountUID, const eastl::vector<ItemArrangeStep>& steps, i64 at);

ErrorType PlanShopBuy(const ItemCatalogue& catalogue, const PlayerProfile& profile, i32 shopID, ItemDocIndex docIndex, u32 count, ItemUIDAllocator& uids, ShopBuyPlan* out);
void ApplyShopBuy(PlayerProfile* profile, const ShopBuyPlan& plan);
bool WriteShopBuy(GameStoreBackend& backend, AccountUID accountUID, const ShopBuyPlan& plan, i64 at);

ErrorType PlanShopSell(const ItemCatalogue& catalogue, const PlayerProfile& profile, const ShopSellRequest* requests, i32 requestCount, ShopSellPlan* out);
void ApplyShopSell(PlayerProfile* profile, const ShopSellPlan& plan);
bool WriteShopSell(GameStoreBackend& backend, AccountUID accountUID, const ShopSellPlan& plan, i64 at);
