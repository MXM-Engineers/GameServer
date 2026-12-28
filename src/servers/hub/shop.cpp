#include "shop.h"
#include <EASTL/sort.h>

static ProfileItem ShopItemRow(const ItemCatalogue& catalogue, const ItemInfo& info, i32 count)
{
	ProfileItem row;
	row.docIndex = info.docIndex;
	row.count = count;
	if(info.optionGroup >= 0) {
		const ItemPropertyGroup* group = catalogue.FindPropertyGroup(info.optionGroup);
		ASSERT(group);
		ItemProperty prop;
		prop.type = (u8)group->property.type;
		prop.typeDetail = group->property.typeDetail;
		prop.valueType = (u8)group->property.valueType;
		prop.value = group->property.value;
		prop.fixed = 1;
		row.propertyGroup = info.optionGroup;
		row.properties.push_back(prop);
	}
	return row;
}

static bool CanTopUp(const ItemInfo& info, const ProfileItem& item)
{
	return item.invenType == InvenType::INVENTORY && item.docIndex == info.docIndex && item.count < info.maxStack &&
		item.propertyGroup < 0 && item.properties.empty() && item.lifeAbsolute == 0 && item.lifeEndUTC == 0;
}

ErrorType PlanItemGrant(const ItemCatalogue& catalogue, const PlayerProfile& profile, ItemDocIndex docIndex, u32 count, ItemUIDAllocator& uids, eastl::vector<ProfileItem>* added, eastl::vector<ItemStackGrow>* grown)
{
	const ItemInfo* info = catalogue.FindItem(docIndex);
	if(!info || info->inventoryTab < 0) return ErrorType::ITEM_BUY_INVALID_ITEM;
	if(count == 0 || count > (u32)INT32_MAX - (u32)info->maxStack) return ErrorType::ITEM_BUY_CANNOT_BUY;

	added->clear();
	grown->clear();
	i32 left = (i32)count;

	if(info->maxStack > 1 && info->optionGroup < 0) {
		eastl::vector<const ProfileItem*> stacks;
		foreach_const(it, profile.items) {
			if(CanTopUp(*info, *it)) stacks.push_back(&*it);
		}
		eastl::sort(stacks.begin(), stacks.end(), [](const ProfileItem* a, const ProfileItem* b) { return a->slot < b->slot; });
		foreach_const(it, stacks) {
			if(left == 0) break;
			ItemStackGrow grow;
			grow.uid = (*it)->uid;
			grow.docIndex = docIndex;
			grow.count = MIN(left, info->maxStack - (*it)->count);
			grown->push_back(grow);
			left -= grow.count;
		}
	}

	const i32 rows = (left + info->maxStack - 1) / info->maxStack;
	if(profile.FreeSlotCount(info->inventoryTab) < rows) {
		grown->clear();
		return ErrorType::ITEM_BUY_INVEN_FULL;
	}

	const i32 container = info->inventoryTab;
	const i32 total = profile.lines[container] * ContainerSlotsPerLine(container);
	for(i32 i = 0; i < total && left > 0; i++) {
		InvenType invenType;
		const i32 slot = ContainerSlot(container, i, &invenType);
		if(profile.ItemAt(invenType, slot)) continue;

		const i32 stack = MIN(left, info->maxStack);
		ProfileItem row = ShopItemRow(catalogue, *info, stack);
		row.uid = uids.Next();
		row.invenType = invenType;
		row.slot = slot;
		ASSERT(profile.CheckAddItem(row) == ItemCheck::OK);
		added->push_back(row);
		left -= stack;
	}
	ASSERT(left == 0);
	return ErrorType::SUCCESS;
}

void ApplyItemGrant(PlayerProfile* profile, const eastl::vector<ProfileItem>& added, const eastl::vector<ItemStackGrow>& grown)
{
	foreach_const(it, grown) {
		profile->GrowItem(it->uid, it->count);
	}
	foreach_const(it, added) {
		ASSERT(profile->CheckAddItem(*it) == ItemCheck::OK);
		profile->AddItem(*it);
	}
}

bool WriteItemGrant(GameStoreBackend& backend, AccountUID accountUID, const eastl::vector<ProfileItem>& added, const eastl::vector<ItemStackGrow>& grown, AssetChangeReason reason, i64 at)
{
	foreach_const(it, grown) {
		LedgerNote note;
		note.reason = reason;
		note.docIndex = it->docIndex;
		note.quantity = it->count;
		note.at = at;
		if(!backend.GrowItem(accountUID, it->uid, it->count, note)) return false;
	}
	foreach_const(it, added) {
		LedgerNote note;
		note.reason = reason;
		note.docIndex = it->docIndex;
		note.quantity = it->count;
		note.at = at;
		if(!backend.AddItem(accountUID, *it, note)) return false;
	}
	return true;
}

void ArrangeItems(PlayerProfile* profile, i32 container, eastl::vector<ItemArrangeStep>* steps, eastl::vector<ProfileItem>* moved)
{
	steps->clear();
	moved->clear();

	eastl::vector<ProfileItem> sorted;
	foreach_const(it, profile->items) {
		if(ItemContainer(it->invenType, it->slot) == container) sorted.push_back(*it);
	}
	eastl::sort(sorted.begin(), sorted.end(), [](const ProfileItem& a, const ProfileItem& b) {
		if(a.docIndex != b.docIndex) return (u32)a.docIndex < (u32)b.docIndex;
		if(a.count != b.count) return a.count > b.count;
		return (u32)a.uid < (u32)b.uid;
	});

	for(i32 i = 0; i < (i32)sorted.size(); i++) {
		ItemArrangeStep step;
		step.uid = sorted[i].uid;
		step.docIndex = sorted[i].docIndex;
		step.count = sorted[i].count;
		step.slot = ContainerSlot(container, i, &step.invenType);
		if(profile->FindItem(step.uid)->slot == step.slot) continue;

		const ProfileItem* occupant = profile->ItemAt(step.invenType, step.slot);
		if(occupant) {
			step.swapUID = occupant->uid;
			profile->SwapItems(step.uid, step.swapUID);
		}
		else {
			profile->MoveItem(step.uid, step.invenType, step.slot);
		}
		steps->push_back(step);
	}

	foreach_const(it, sorted) {
		const ProfileItem* now = profile->FindItem(it->uid);
		if(now->slot != it->slot) moved->push_back(*now);
	}
}

bool WriteItemArrange(GameStoreBackend& backend, AccountUID accountUID, const eastl::vector<ItemArrangeStep>& steps, i64 at)
{
	foreach_const(it, steps) {
		LedgerNote note;
		note.docIndex = it->docIndex;
		note.quantity = it->count;
		note.at = at;
		const bool done = it->swapUID != ItemUID::INVALID ? backend.SwapItems(accountUID, it->uid, it->swapUID, note) : backend.MoveItem(accountUID, it->uid, it->invenType, it->slot, note);
		if(!done) return false;
	}
	return true;
}

void ItemGrantNotices(const PlayerProfile& profile, const eastl::vector<ProfileItem>& added, const eastl::vector<ItemStackGrow>& grown, eastl::vector<ProfileItem>* out)
{
	out->clear();
	foreach_const(it, grown) {
		const ProfileItem* item = profile.FindItem(it->uid);
		ASSERT(item);
		out->push_back(*item);
	}
	out->insert(out->end(), added.begin(), added.end());
}

ErrorType PlanShopBuy(const ItemCatalogue& catalogue, const PlayerProfile& profile, i32 shopID, ItemDocIndex docIndex, u32 count, ItemUIDAllocator& uids, ShopBuyPlan* out)
{
	const ShopInfo* shop = catalogue.FindShop(shopID);
	if(!shop || shop->Position(docIndex) < 0) return ErrorType::ITEM_BUY_INVALID_ITEM;
	const ItemInfo* info = catalogue.FindItem(docIndex);
	if(!info) return ErrorType::ITEM_BUY_INVALID_ITEM;

	if(count == 0 || count > SHOP_BUY_MAX_COUNT) return ErrorType::ITEM_BUY_CANNOT_BUY;
	if(!info->buyWithGold || info->buyValue <= 0 || info->buyValue >= SHOP_PRICE_NOT_FOR_SALE) return ErrorType::ITEM_BUY_CANNOT_BUY;
	if(info->inventoryTab < 0) return ErrorType::ITEM_BUY_CANNOT_BUY;

	const i64 price = info->buyValue * (i64)count;
	if(!profile.CanSpend(Currency::GOLD, price)) return ErrorType::ITEM_BUY_NOT_ENOUGH_MONEY;

	const ErrorType placed = PlanItemGrant(catalogue, profile, docIndex, count, uids, &out->items, &out->grown);
	if(placed != ErrorType::SUCCESS) return placed;

	out->shopID = shopID;
	out->docIndex = docIndex;
	out->count = (i32)count;
	out->unitPrice = info->buyValue;
	out->price = price;
	return ErrorType::SUCCESS;
}

void ApplyShopBuy(PlayerProfile* profile, const ShopBuyPlan& plan)
{
	ASSERT(profile->CanSpend(Currency::GOLD, plan.price));
	profile->Spend(Currency::GOLD, plan.price);
	ApplyItemGrant(profile, plan.items, plan.grown);
}

bool WriteShopBuy(GameStoreBackend& backend, AccountUID accountUID, const ShopBuyPlan& plan, i64 at)
{
	LedgerNote note;
	note.reason = AssetChangeReason::SHOP_BUY_ITEM;
	note.docIndex = plan.docIndex;
	note.quantity = plan.count;
	note.at = at;
	if(!backend.SpendCurrency(accountUID, Currency::GOLD, plan.price, note)) return false;
	return WriteItemGrant(backend, accountUID, plan.items, plan.grown, AssetChangeReason::SHOP_BUY_ITEM, at);
}

ErrorType PlanShopSell(const ItemCatalogue& catalogue, const PlayerProfile& profile, const ShopSellRequest* requests, i32 requestCount, ShopSellPlan* out)
{
	if(requestCount <= 0 || requestCount > SHOP_SELL_MAX_ITEMS) return ErrorType::ITEM_SELL_DONOT_HAVE;

	out->lines.clear();
	out->amount = 0;

	for(i32 r = 0; r < requestCount; r++) {
		const ShopSellRequest& req = requests[r];
		const ProfileItem* item = profile.FindItem(req.uid);
		if(!item || item->invenType != InvenType::INVENTORY) return ErrorType::ITEM_SELL_DONOT_HAVE;
		if(req.count == 0 || req.count > (u32)item->count) return ErrorType::ITEM_SELL_DONOT_HAVE;
		foreach_const(it, out->lines) {
			if(it->uid == req.uid) return ErrorType::ITEM_SELL_DONOT_HAVE;
		}

		const ItemInfo* info = catalogue.FindItem(item->docIndex);
		if(!info) return ErrorType::ITEM_SELL_INVALID_ITEM;
		if(!info->sellableToShop) return ErrorType::ITEM_SELL_CANNOT_SELL;

		ShopSellLine line;
		line.uid = req.uid;
		line.docIndex = item->docIndex;
		line.count = (i32)req.count;
		line.amount = info->sellValue * (i64)req.count;
		out->lines.push_back(line);
		out->amount += line.amount;
	}

	if(!profile.CanGrant(Currency::GOLD, out->amount)) return ErrorType::ITEM_SELL_CANNOT_SELL;
	return ErrorType::SUCCESS;
}

void ApplyShopSell(PlayerProfile* profile, const ShopSellPlan& plan)
{
	foreach_const(it, plan.lines) {
		ASSERT(profile->CheckRemoveItem(it->uid, it->count) == ItemCheck::OK);
		profile->RemoveItem(it->uid, it->count);
	}
	ASSERT(profile->CanGrant(Currency::GOLD, plan.amount));
	profile->Grant(Currency::GOLD, plan.amount);
}

bool WriteShopSell(GameStoreBackend& backend, AccountUID accountUID, const ShopSellPlan& plan, i64 at)
{
	i32 quantity = 0;
	foreach_const(it, plan.lines) {
		LedgerNote note;
		note.reason = AssetChangeReason::SHOP_SELL_ITEM;
		note.docIndex = it->docIndex;
		note.quantity = it->count;
		note.at = at;
		if(!backend.RemoveItem(accountUID, it->uid, it->count, note)) return false;
		quantity += it->count;
	}

	if(plan.amount == 0) return true;

	LedgerNote note;
	note.reason = AssetChangeReason::SHOP_SELL_ITEM;
	note.docIndex = plan.lines.size() == 1 ? plan.lines[0].docIndex : ItemDocIndex::INVALID;
	note.quantity = quantity;
	note.at = at;
	return backend.GrantCurrency(accountUID, Currency::GOLD, plan.amount, note);
}
