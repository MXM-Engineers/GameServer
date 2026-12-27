#include "skin.h"
#include <common/utils.h>
#include <tinyxml2.h>
#include <EAStdC/EAString.h>
#include <EASTL/sort.h>

using namespace tinyxml2;

static SkinRules g_SkinRules;

static bool ParseFile(const wchar* clientDataDir, const wchar* relPath, XMLDocument* doc)
{
	Path filePath = clientDataDir;
	PathAppend(filePath, relPath);

	i32 fileSize;
	u8* fileData = FileOpenAndReadAll(filePath.data(), &fileSize);
	if(!fileData) {
		LOG("ERROR(SkinRules): failed to open '%ls'", filePath.data());
		return false;
	}
	defer(memFree(fileData));

	if(doc->Parse((char*)fileData, fileSize) != XML_SUCCESS) {
		LOG("ERROR(SkinRules): error parsing '%ls' > '%s'", filePath.data(), doc->ErrorStr());
		return false;
	}
	return true;
}

bool SkinRules::Load(const wchar* clientDataDir, const char* clientLocale, const eastl::vector<MasterDoc>& masters)
{
	skins.clear();

	XMLDocument doc;
	if(!ParseFile(clientDataDir, L"/Design/GAMEINFO/CHARACTERSKIN.XML", &doc)) return false;
	const XMLElement* root = doc.FirstChildElement("ENTITY_FILE");
	const XMLElement* table = root ? root->FirstChildElement("ST_SKIN_TABLE") : nullptr;
	if(!table) {
		LOG("ERROR(SkinRules): CHARACTERSKIN.XML has no ENTITY_FILE/ST_SKIN_TABLE");
		return false;
	}

	i32 skipped = 0;
	for(const XMLElement* elt = table->FirstChildElement("_Skin"); elt; elt = elt->NextSiblingElement("_Skin")) {
		const char* key = elt->Attribute("DATAKEY");
		const char* className = elt->Attribute("_ClassType");
		i32 skinIndex = -1;
		if(!key || !className || elt->QueryIntAttribute("_SkinIndex", &skinIndex) != XML_SUCCESS || skinIndex < 0) {
			LOG("ERROR(SkinRules): _Skin without DATAKEY, _ClassType or _SkinIndex");
			return false;
		}

		SkinInfo skin;
		skin.key = key;
		foreach_const(it, masters) {
			if(it->className == className) skin.classType = it->classType;
		}
		if(skin.classType == ClassType::NONE) {
			skipped++;
			continue;
		}
		skin.skinIndex = (SkinIndex)skinIndex;
		const char* purchase = elt->Attribute("_Purchase");
		skin.purchase = purchase && EA::StdC::Strcmp(purchase, "True") == 0;
		elt->QueryIntAttribute("_NCoinPrice", &skin.ncoinPrice);
		if(skin.ncoinPrice < 0) {
			LOG("ERROR(SkinRules): skin %s has a bad _NCoinPrice %d", key, skin.ncoinPrice);
			return false;
		}
		if(Find(skin.classType, skin.skinIndex)) {
			LOG("ERROR(SkinRules): skin %s repeats class %d index %d", key, (i32)skin.classType, skinIndex);
			return false;
		}
		skins.push_back(skin);
	}

	XMLDocument prices;
	if(!ParseFile(clientDataDir, ServicePricePath(clientLocale).data(), &prices)) return false;
	const XMLElement* proot = prices.FirstChildElement("SERVICEPRICE_FILE");
	const XMLElement* list = proot ? proot->FirstChildElement("ST_SERVICEPRICE") : nullptr;
	if(!list) {
		LOG("ERROR(SkinRules): ServicePrice.xml has no SERVICEPRICE_FILE/ST_SERVICEPRICE");
		return false;
	}

	i32 chipSkins = 0;
	i32 unknownChipSkins = 0;
	for(const XMLElement* elt = list->FirstChildElement("_SkinChipPrice"); elt; elt = elt->NextSiblingElement("_SkinChipPrice")) {
		const char* key = elt->Attribute("DATAKEY");
		u32 item = 0;
		i32 price = 0;
		if(!key || elt->QueryUnsignedAttribute("_BuyItemIndex", &item) != XML_SUCCESS || elt->QueryIntAttribute("_BuyItemPrice", &price) != XML_SUCCESS || item == 0 || price <= 0 || price > 99) {
			LOG("ERROR(SkinRules): _SkinChipPrice without DATAKEY or with a bad item or price");
			return false;
		}
		SkinInfo* skin = nullptr;
		foreach(it, skins) {
			if(it->key == key) skin = &*it;
		}
		if(!skin) {
			unknownChipSkins++;
			continue;
		}
		if(skin->chipItem != ItemDocIndex::INVALID) {
			LOG("ERROR(SkinRules): _SkinChipPrice %s is listed twice", key);
			return false;
		}
		skin->chipItem = (ItemDocIndex)item;
		skin->chipPrice = price;
		chipSkins++;
	}

	if(skins.empty()) {
		LOG("ERROR(SkinRules): no master skins");
		return false;
	}
	LOG("SkinRules :: %d master skin(s) (%d of other classes skipped), %d sold for skin chips (%d chip price(s) name no skin)", (i32)skins.size(), skipped, chipSkins, unknownChipSkins);
	return true;
}

const SkinInfo* SkinRules::Find(ClassType classType, SkinIndex skinIndex) const
{
	foreach_const(it, skins) {
		if(it->classType == classType && it->skinIndex == skinIndex) return &*it;
	}
	return nullptr;
}

ErrorType CheckSkinSelect(const SkinRules& rules, const PlayerProfile& profile, ClassType classType, SkinIndex skinIndex)
{
	if(!rules.Find(classType, skinIndex)) return ErrorType::CHARACTER_SKIN_SELECT_INVALID_DATA;
	if(!profile.FindMaster(classType)) return ErrorType::CHARACTER_SKIN_SELECT_LOCKED_CHARACTER;
	if(!profile.OwnsSkin(classType, skinIndex)) return ErrorType::CHARACTER_SKIN_SELECT_LOCKED_SKIN;
	return ErrorType::SUCCESS;
}

ErrorType PlanSkinUnlock(const SkinRules& rules, const PlayerProfile& profile, ClassType classType, SkinIndex skinIndex, SkinUnlockPlan* out)
{
	*out = SkinUnlockPlan();
	const SkinInfo* skin = rules.Find(classType, skinIndex);
	if(!skin || !skin->purchase) return ErrorType::CHARACTER_SKIN_UNLOCK_INVALID_DATA;
	if(!profile.FindMaster(classType)) return ErrorType::CHARACTER_SKIN_UNLOCK_LOCKED_CHARACTER;
	if(profile.OwnsSkin(classType, skinIndex)) return ErrorType::CHARACTER_SKIN_UNLOCK_ALREADY_UNLOCKED;

	out->classType = classType;
	out->skinIndex = skinIndex;
	if(skin->chipItem == ItemDocIndex::INVALID) {
		out->payCCoin = skin->ncoinPrice > 0;
		out->cost = skin->ncoinPrice;
		if(!profile.CanSpend(Currency::CCOIN, out->cost)) {
			*out = SkinUnlockPlan();
			return ErrorType::CHARACTER_SKIN_UNLOCK_NOT_ENOUGH_BM;
		}
		return ErrorType::SUCCESS;
	}
	out->chipItem = skin->chipItem;
	out->cost = skin->chipPrice;
	if(!PlanItemSpend(profile, skin->chipItem, skin->chipPrice, &out->spent, &out->taken)) {
		*out = SkinUnlockPlan();
		return ErrorType::CHARACTER_SKIN_UNLOCK_NOT_ENOUGH_SKINSTONE;
	}
	return ErrorType::SUCCESS;
}

void ApplySkinUnlock(PlayerProfile* profile, const SkinUnlockPlan& plan)
{
	ASSERT(profile->FindMaster(plan.classType) && !profile->OwnsSkin(plan.classType, plan.skinIndex));
	ASSERT(plan.spent.size() == plan.taken.size());
	if(plan.payCCoin) profile->Spend(Currency::CCOIN, plan.cost);
	for(i32 i = 0; i < (i32)plan.spent.size(); i++) {
		profile->RemoveItem(plan.spent[i].uid, plan.taken[i]);
	}
	ProfileSkin skin;
	skin.classType = plan.classType;
	skin.skinIndex = plan.skinIndex;
	profile->skins.push_back(skin);
	eastl::sort(profile->skins.begin(), profile->skins.end(), [](const ProfileSkin& a, const ProfileSkin& b) {
		if(a.classType != b.classType) return (i32)a.classType < (i32)b.classType;
		return (i32)a.skinIndex < (i32)b.skinIndex;
	});
}

bool WriteSkinUnlock(GameStoreBackend& backend, AccountUID accountUID, const SkinUnlockPlan& plan, i64 at)
{
	if(plan.payCCoin) {
		LedgerNote note;
		note.reason = AssetChangeReason::SKIN_UNLOCK;
		note.quantity = 1;
		note.at = at;
		if(!backend.SpendCurrency(accountUID, Currency::CCOIN, plan.cost, note)) return false;
	}
	for(i32 i = 0; i < (i32)plan.spent.size(); i++) {
		LedgerNote note;
		note.reason = AssetChangeReason::SKIN_UNLOCK;
		note.docIndex = plan.spent[i].docIndex;
		note.quantity = plan.taken[i];
		note.at = at;
		if(!backend.RemoveItem(accountUID, plan.spent[i].uid, plan.taken[i], note)) return false;
	}
	return backend.AddSkin(accountUID, plan.classType, plan.skinIndex, at);
}

void ApplySkinSelect(PlayerProfile* profile, ClassType classType, SkinIndex skinIndex)
{
	ProfileMaster* master = profile->FindMaster(classType);
	ASSERT(master && profile->OwnsSkin(classType, skinIndex));
	master->skinIndex = skinIndex;
	if(profile->leaderClass == classType) profile->leaderSkin = skinIndex;
}

bool SkinRulesLoad(const wchar* clientDataDir, const char* clientLocale, const eastl::vector<MasterDoc>& masters)
{
	return g_SkinRules.Load(clientDataDir, clientLocale, masters);
}

const SkinRules& GetSkinRules()
{
	return g_SkinRules;
}
