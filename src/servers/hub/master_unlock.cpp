#include "master_unlock.h"
#include <common/utils.h>
#include <tinyxml2.h>
#include <EAStdC/EAString.h>
#include <EASTL/sort.h>

using namespace tinyxml2;

static MasterUnlockRules g_MasterUnlockRules;

static bool ParseFile(const wchar* dataDir, const wchar* relPath, XMLDocument* doc)
{
	Path filePath = dataDir;
	PathAppend(filePath, relPath);

	i32 fileSize;
	u8* fileData = FileOpenAndReadAll(filePath.data(), &fileSize);
	if(!fileData) {
		LOG("ERROR(MasterUnlockRules): failed to open '%ls'", filePath.data());
		return false;
	}
	defer(memFree(fileData));

	if(doc->Parse((char*)fileData, fileSize) != XML_SUCCESS) {
		LOG("ERROR(MasterUnlockRules): error parsing '%ls' > '%s'", filePath.data(), doc->ErrorStr());
		return false;
	}
	return true;
}

Path ServicePricePath(const char* clientLocale)
{
	Path path = L"/L10N/Locale/";
	path.append_convert(clientLocale);
	PathAppend(path, L"/Design/GAMEINFO/ServicePrice.xml");
	return path;
}

bool FindUniqueEtcItem(const wchar* dataDir, const char* etcType, ItemDocIndex* out)
{
	XMLDocument doc;
	if(!ParseFile(dataDir, L"/Design/DOCUMENT/ITEM_BASIC.xml", &doc)) return false;
	const XMLElement* root = doc.FirstChildElement("ENTITY_FILE");
	if(!root) {
		LOG("ERROR(MasterUnlockRules): ITEM_BASIC.xml has no ENTITY_FILE");
		return false;
	}

	*out = ItemDocIndex::INVALID;
	for(const XMLElement* info = root->FirstChildElement("INFO"); info; info = info->NextSiblingElement("INFO")) {
		const XMLElement* etc = info->FirstChildElement("EtcItemComData");
		const char* type = etc ? etc->Attribute("_Type") : nullptr;
		if(!type || EA::StdC::Strcmp(type, etcType) != 0) continue;
		u32 id = 0;
		if(info->QueryUnsignedAttribute("ID", &id) != XML_SUCCESS || id == 0 || *out != ItemDocIndex::INVALID) {
			LOG("ERROR(MasterUnlockRules): ITEM_BASIC.xml must hold exactly one %s item with an ID", etcType);
			return false;
		}
		*out = (ItemDocIndex)id;
	}
	if(*out == ItemDocIndex::INVALID) {
		LOG("ERROR(MasterUnlockRules): ITEM_BASIC.xml has no %s item", etcType);
		return false;
	}
	return true;
}

bool MasterUnlockRules::Load(const wchar* dataDir, const wchar* clientDataDir, const char* clientLocale, const eastl::vector<MasterDoc>& masters)
{
	prices.clear();
	if(!FindUniqueEtcItem(dataDir, "ETC_TYPE_LEVELUPCOIN", &levelUpCoin)) return false;

	XMLDocument doc;
	if(!ParseFile(clientDataDir, ServicePricePath(clientLocale).data(), &doc)) return false;
	const XMLElement* root = doc.FirstChildElement("SERVICEPRICE_FILE");
	const XMLElement* list = root ? root->FirstChildElement("ST_SERVICEPRICE") : nullptr;
	if(!list) {
		LOG("ERROR(MasterUnlockRules): ServicePrice.xml has no SERVICEPRICE_FILE/ST_SERVICEPRICE");
		return false;
	}

	for(const XMLElement* elt = list->FirstChildElement("_MasterPrice"); elt; elt = elt->NextSiblingElement("_MasterPrice")) {
		MasterPrice price;
		if(elt->QueryUnsignedAttribute("DATAKEY", &price.docIndex) != XML_SUCCESS ||
		   elt->QueryIntAttribute("_CharacterUnlockCost", &price.levelUpCoinCost) != XML_SUCCESS ||
		   elt->QueryIntAttribute("_CharacterUnlockCCoinCost", &price.ccoinCost) != XML_SUCCESS) {
			LOG("ERROR(MasterUnlockRules): _MasterPrice without DATAKEY, _CharacterUnlockCost or _CharacterUnlockCCoinCost");
			return false;
		}
		if(price.levelUpCoinCost < 0 || price.levelUpCoinCost > 999 || price.ccoinCost < 0) {
			LOG("ERROR(MasterUnlockRules): _MasterPrice %u has a bad cost (%d, %d)", price.docIndex, price.levelUpCoinCost, price.ccoinCost);
			return false;
		}
		foreach_const(it, masters) {
			if(it->docIndex == price.docIndex) price.classType = it->classType;
		}
		if(price.classType == ClassType::NONE) {
			LOG("ERROR(MasterUnlockRules): _MasterPrice %u is not a known master", price.docIndex);
			return false;
		}
		if(Find(price.docIndex)) {
			LOG("ERROR(MasterUnlockRules): _MasterPrice %u is listed twice", price.docIndex);
			return false;
		}
		prices.push_back(price);
	}

	if(prices.empty()) {
		LOG("ERROR(MasterUnlockRules): ServicePrice.xml has no _MasterPrice");
		return false;
	}
	LOG("MasterUnlockRules :: %d master price(s), paid with %d to %d of item %u (ETC_TYPE_LEVELUPCOIN)", (i32)prices.size(),
		eastl::min_element(prices.begin(), prices.end(), [](const MasterPrice& a, const MasterPrice& b) { return a.levelUpCoinCost < b.levelUpCoinCost; })->levelUpCoinCost,
		eastl::max_element(prices.begin(), prices.end(), [](const MasterPrice& a, const MasterPrice& b) { return a.levelUpCoinCost < b.levelUpCoinCost; })->levelUpCoinCost,
		(u32)levelUpCoin);
	return true;
}

const MasterPrice* MasterUnlockRules::Find(u32 docIndex) const
{
	foreach_const(it, prices) {
		if(it->docIndex == docIndex) return &*it;
	}
	return nullptr;
}

i32 CountInventoryItems(const PlayerProfile& profile, ItemDocIndex docIndex)
{
	i32 owned = 0;
	foreach_const(it, profile.items) {
		if(it->invenType == InvenType::INVENTORY && it->docIndex == docIndex) owned += it->count;
	}
	return owned;
}

bool PlanItemSpend(const PlayerProfile& profile, ItemDocIndex docIndex, i32 amount, eastl::vector<ProfileItem>* spent, eastl::vector<i32>* taken)
{
	ASSERT(amount >= 0);
	if(CountInventoryItems(profile, docIndex) < amount) return false;

	eastl::vector<const ProfileItem*> stacks;
	foreach_const(it, profile.items) {
		if(it->invenType == InvenType::INVENTORY && it->docIndex == docIndex) stacks.push_back(&*it);
	}
	eastl::sort(stacks.begin(), stacks.end(), [](const ProfileItem* a, const ProfileItem* b) { return a->slot < b->slot; });

	i32 remaining = amount;
	foreach_const(it, stacks) {
		if(remaining == 0) break;
		const i32 take = eastl::min((*it)->count, remaining);
		spent->push_back(**it);
		spent->back().count -= take;
		taken->push_back(take);
		remaining -= take;
	}
	ASSERT(remaining == 0);
	return true;
}

ErrorType PlanMasterUnlock(const MasterUnlockRules& rules, const PlayerProfile& profile, u32 docIndex, u8 payType, MasterUnlockPlan* out)
{
	*out = MasterUnlockPlan();
	const MasterPrice* price = rules.Find(docIndex);
	if(!price) return ErrorType::CHARACTER_UNLOCK_FAILURE;
	if(profile.FindMaster(price->classType)) return ErrorType::CHARACTER_UNLOCK_FAILURE;
	if(payType > (u8)MasterUnlockPay::CCOIN) return ErrorType::CHARACTER_UNLOCK_FAILURE;
	if(profile.tutorialState != TUTORIAL_STATE_TOWN) return ErrorType::CHARACTER_UNLOCK_TUTORIAL_NOT_COMPLETED;

	out->docIndex = docIndex;
	out->classType = price->classType;
	out->pay = (MasterUnlockPay)payType;
	if(out->pay == MasterUnlockPay::CCOIN) {
		out->cost = price->ccoinCost;
		if(!profile.CanSpend(Currency::CCOIN, out->cost)) {
			*out = MasterUnlockPlan();
			return ErrorType::CHARACTER_UNLOCK_NOT_ENOUGH_CCOIN;
		}
		return ErrorType::SUCCESS;
	}
	out->cost = price->levelUpCoinCost;
	if(!PlanItemSpend(profile, rules.levelUpCoin, out->cost, &out->spent, &out->taken)) {
		*out = MasterUnlockPlan();
		return ErrorType::CHARACTER_UNLOCK_NOT_ENOUGH_LEVELUPCOIN;
	}
	return ErrorType::SUCCESS;
}

void ApplyMasterUnlock(PlayerProfile* profile, const MasterUnlockPlan& plan)
{
	ASSERT(plan.classType != ClassType::NONE && !profile->FindMaster(plan.classType));
	ASSERT(plan.spent.size() == plan.taken.size());
	if(plan.pay == MasterUnlockPay::CCOIN) profile->Spend(Currency::CCOIN, plan.cost);
	for(i32 i = 0; i < (i32)plan.spent.size(); i++) {
		profile->RemoveItem(plan.spent[i].uid, plan.taken[i]);
	}

	ProfileMaster master;
	master.classType = plan.classType;
	master.skinIndex = SkinIndex::DEFAULT;
	profile->masters.push_back(master);
	eastl::sort(profile->masters.begin(), profile->masters.end(), [](const ProfileMaster& a, const ProfileMaster& b) { return (i32)a.classType < (i32)b.classType; });

	if(!profile->OwnsSkin(plan.classType, SkinIndex::DEFAULT)) {
		ProfileSkin skin;
		skin.classType = plan.classType;
		skin.skinIndex = SkinIndex::DEFAULT;
		profile->skins.push_back(skin);
		eastl::sort(profile->skins.begin(), profile->skins.end(), [](const ProfileSkin& a, const ProfileSkin& b) {
			if(a.classType != b.classType) return (i32)a.classType < (i32)b.classType;
			return (i32)a.skinIndex < (i32)b.skinIndex;
		});
	}
}

bool WriteMasterUnlock(GameStoreBackend& backend, AccountUID accountUID, const MasterUnlockPlan& plan, i64 at)
{
	if(plan.pay == MasterUnlockPay::CCOIN && plan.cost > 0) {
		LedgerNote note;
		note.reason = AssetChangeReason::CHARACTER_UNLOCK;
		note.docIndex = (ItemDocIndex)plan.docIndex;
		note.quantity = 1;
		note.at = at;
		if(!backend.SpendCurrency(accountUID, Currency::CCOIN, plan.cost, note)) return false;
	}
	for(i32 i = 0; i < (i32)plan.spent.size(); i++) {
		LedgerNote note;
		note.reason = AssetChangeReason::CHARACTER_UNLOCK;
		note.docIndex = plan.spent[i].docIndex;
		note.quantity = plan.taken[i];
		note.at = at;
		if(!backend.RemoveItem(accountUID, plan.spent[i].uid, plan.taken[i], note)) return false;
	}
	return backend.AddMaster(accountUID, plan.classType, at);
}

bool MasterUnlockRulesLoad(const wchar* dataDir, const wchar* clientDataDir, const char* clientLocale, const eastl::vector<MasterDoc>& masters)
{
	return g_MasterUnlockRules.Load(dataDir, clientDataDir, clientLocale, masters);
}

const MasterUnlockRules& GetMasterUnlockRules()
{
	return g_MasterUnlockRules;
}
