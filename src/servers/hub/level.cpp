#include "level.h"
#include <common/utils.h>
#include <tinyxml2.h>
#include <EAStdC/EAString.h>

using namespace tinyxml2;

static ExpTable g_ExpTable;

static bool AttributeIs(const XMLElement* elt, const char* name, const char* value)
{
	const char* attr = elt->Attribute(name);
	return attr && EA::StdC::Strcmp(attr, value) == 0;
}

bool ExpTable::Load(const wchar* dataDir)
{
	levels.clear();

	Path filePath = dataDir;
	PathAppend(filePath, L"/Design/GAMEINFO/ExpInfo.xml");

	i32 fileSize;
	u8* fileData = FileOpenAndReadAll(filePath.data(), &fileSize);
	if(!fileData) {
		LOG("ERROR(ExpTable): failed to open '%ls'", filePath.data());
		return false;
	}
	defer(memFree(fileData));

	XMLDocument doc;
	if(doc.Parse((char*)fileData, fileSize) != XML_SUCCESS) {
		LOG("ERROR(ExpTable): error parsing '%ls' > '%s'", filePath.data(), doc.ErrorStr());
		return false;
	}
	const XMLElement* root = doc.FirstChildElement("ENTITY_FILE");
	const XMLElement* list = root ? root->FirstChildElement("ST_EXP_INFO") : nullptr;
	if(!list) {
		LOG("ERROR(ExpTable): '%ls' has no ENTITY_FILE/ST_EXP_INFO", filePath.data());
		return false;
	}

	for(const XMLElement* info = list->FirstChildElement("EXP_INFO"); info; info = info->NextSiblingElement("EXP_INFO")) {
		LevelInfo level;
		i64 required = 0;
		if(info->QueryIntAttribute("DATAKEY", &level.level) != XML_SUCCESS || info->QueryInt64Attribute("_RequiredExp", &required) != XML_SUCCESS) {
			LOG("ERROR(ExpTable): EXP_INFO entry without DATAKEY or _RequiredExp");
			return false;
		}
		const i32 expected = levels.empty() ? ACCOUNT_LEVEL_MIN : levels.back().level + 1;
		if(level.level != expected || level.level > ACCOUNT_LEVEL_WIRE_MAX || required <= 0 || required > EXP_GRANT_MAX) {
			LOG("ERROR(ExpTable): EXP_INFO %d is out of order or has a bad _RequiredExp (%lld), expected level %d", level.level, (long long)required, expected);
			return false;
		}
		level.requiredExp = required;
		level.broadcast = AttributeIs(info, "_BroadcastLvlUp", "True");

		for(const XMLElement* reward = info->FirstChildElement("_Reward"); reward; reward = reward->NextSiblingElement("_Reward")) {
			LevelReward entry;
			if(AttributeIs(reward, "_Type", "REWARD_TYPE_DESCRIPTION")) continue;
			if(AttributeIs(reward, "_Type", "ITEM")) {
				u32 docIndex = 0;
				if(reward->QueryUnsignedAttribute("_ItemIndex", &docIndex) != XML_SUCCESS || docIndex == 0) {
					LOG("ERROR(ExpTable): level %d has an item reward without _ItemIndex", level.level);
					return false;
				}
				entry.type = LevelRewardType::ITEM;
				entry.docIndex = (ItemDocIndex)docIndex;
			}
			else if(AttributeIs(reward, "_Type", "GOLD")) {
				entry.type = LevelRewardType::GOLD;
			}
			else {
				LOG("ERROR(ExpTable): level %d has an unknown reward type '%s'", level.level, reward->Attribute("_Type"));
				return false;
			}
			if(reward->QueryIntAttribute("_Amount", &entry.amount) != XML_SUCCESS || entry.amount <= 0) {
				LOG("ERROR(ExpTable): level %d has a reward without a positive _Amount", level.level);
				return false;
			}
			level.rewards.push_back(entry);
		}
		levels.push_back(level);
	}

	if(levels.empty()) {
		LOG("ERROR(ExpTable): '%ls' has no levels", filePath.data());
		return false;
	}
	LOG("ExpTable :: loaded levels %d to %d", MinLevel(), MaxLevel());
	return true;
}

bool ExpTable::Validate(const ItemCatalogue& catalogue) const
{
	foreach_const(level, levels) {
		foreach_const(reward, level->rewards) {
			if(reward->type != LevelRewardType::ITEM) continue;
			const ItemInfo* info = catalogue.FindItem(reward->docIndex);
			if(!info || info->inventoryTab < 0) {
				LOG("ERROR(ExpTable): level %d rewards item %u, which is unknown or has no inventory tab", level->level, (u32)reward->docIndex);
				return false;
			}
		}
	}
	return true;
}

i32 ExpTable::MinLevel() const
{
	ASSERT(!levels.empty());
	return levels.front().level;
}

i32 ExpTable::MaxLevel() const
{
	ASSERT(!levels.empty());
	return levels.back().level;
}

const LevelInfo* ExpTable::Find(i32 level) const
{
	if(levels.empty() || level < MinLevel() || level > MaxLevel()) return nullptr;
	return &levels[level - MinLevel()];
}

bool ExpTable::IsValidState(i32 level, i64 exp) const
{
	const LevelInfo* info = Find(level);
	if(!info || exp < 0) return false;
	if(level == MaxLevel()) return exp == 0;
	return exp < info->requiredExp;
}

static void AddRewardItem(eastl::vector<LevelRewardItem>* items, ItemDocIndex docIndex, i32 count)
{
	eastl::vector<LevelRewardItem>& list = *items;
	foreach(it, list) {
		if(it->docIndex == docIndex) {
			it->count += count;
			return;
		}
	}
	LevelRewardItem item;
	item.docIndex = docIndex;
	item.count = count;
	list.push_back(item);
}

static void ResetPlan(const PlayerProfile& profile, ExpGrantPlan* out)
{
	*out = ExpGrantPlan();
	out->levelBefore = profile.accountLevel;
	out->expBefore = profile.accountExp;
	out->levelAfter = profile.accountLevel;
	out->expAfter = profile.accountExp;
}

bool PlanExpGrant(const ExpTable& table, const ItemCatalogue& catalogue, const PlayerProfile& profile, i64 amount, ItemUIDAllocator& uids, ExpGrantPlan* out)
{
	ResetPlan(profile, out);
	if(amount <= 0 || amount > EXP_GRANT_MAX || !table.IsValidState(profile.accountLevel, profile.accountExp)) return false;
	if(profile.accountLevel == table.MaxLevel()) return true;

	i32 level = profile.accountLevel;
	i64 exp = profile.accountExp + amount;
	i64 gold = 0;
	while(level < table.MaxLevel() && exp >= table.Find(level)->requiredExp) {
		exp -= table.Find(level)->requiredExp;
		level++;
		foreach_const(reward, table.Find(level)->rewards) {
			if(reward->type == LevelRewardType::GOLD) gold += reward->amount;
			else AddRewardItem(&out->rewardItems, reward->docIndex, reward->amount);
		}
	}

	out->granted = amount;
	if(level == table.MaxLevel()) {
		out->granted -= exp;
		exp = 0;
	}
	out->levelAfter = level;
	out->expAfter = exp;
	out->gold = gold;

	if(gold > 0 && !profile.CanGrant(Currency::GOLD, gold)) {
		out->mailGold = gold;
		out->gold = 0;
	}

	PlayerProfile work;
	work.lines = profile.lines;
	work.items = profile.items;
	foreach_const(it, out->rewardItems) {
		eastl::vector<ProfileItem> added;
		eastl::vector<ItemStackGrow> grown;
		if(PlanItemGrant(catalogue, work, it->docIndex, (u32)it->count, uids, &added, &grown) != ErrorType::SUCCESS) {
			out->added.clear();
			out->grown.clear();
			out->mailItems = out->rewardItems;
			break;
		}
		ApplyItemGrant(&work, added, grown);
		out->added.insert(out->added.end(), added.begin(), added.end());
		out->grown.insert(out->grown.end(), grown.begin(), grown.end());
	}
	return true;
}

bool PlanSetLevel(const ExpTable& table, const PlayerProfile& profile, i32 level, i64 exp, ExpGrantPlan* out)
{
	ResetPlan(profile, out);
	if(!table.IsValidState(level, exp)) return false;
	out->levelAfter = level;
	out->expAfter = exp;
	return true;
}

void ApplyExpGrant(PlayerProfile* profile, const ExpGrantPlan& plan)
{
	ASSERT(profile->accountLevel == plan.levelBefore && profile->accountExp == plan.expBefore);
	profile->accountLevel = plan.levelAfter;
	profile->accountExp = plan.expAfter;
	if(plan.gold > 0) profile->Grant(Currency::GOLD, plan.gold);
	ApplyItemGrant(profile, plan.added, plan.grown);
}

bool WriteExpGrant(GameStoreBackend& backend, AccountUID accountUID, const ExpGrantPlan& plan, i64 at)
{
	if(!backend.SetAccountLevel(accountUID, plan.levelAfter, plan.expAfter)) return false;
	if(plan.gold > 0) {
		LedgerNote note;
		note.reason = AssetChangeReason::LEVEL_UP_REWARD;
		note.at = at;
		if(!backend.GrantCurrency(accountUID, Currency::GOLD, plan.gold, note)) return false;
	}
	return WriteItemGrant(backend, accountUID, plan.added, plan.grown, AssetChangeReason::LEVEL_UP_REWARD, at);
}

void LevelRewardMails(const ExpGrantPlan& plan, eastl::vector<ProfileMail>* out)
{
	out->clear();
	if(plan.mailGold == 0 && plan.mailItems.empty()) return;

	i32 next = 0;
	do {
		ProfileMail mail;
		mail.gm = true;
		mail.fromNickname = L"System";
		mail.subject = L"Level Up Rewards";
		mail.content = WideString(LFMT(L"Rewards for reaching account level %d. Your inventory had no room for them.", plan.levelAfter));
		if(out->empty()) mail.money = plan.mailGold;
		for(i32 slot = 0; slot < MAIL_MAX_ITEMS && next < (i32)plan.mailItems.size(); slot++, next++) {
			MailItem item;
			item.docIndex = plan.mailItems[next].docIndex;
			item.count = plan.mailItems[next].count;
			mail.items.push_back(item);
		}
		out->push_back(mail);
	} while(next < (i32)plan.mailItems.size());
}

bool ExpTableLoad(const wchar* dataDir, const ItemCatalogue& catalogue)
{
	return g_ExpTable.Load(dataDir) && g_ExpTable.Validate(catalogue);
}

const ExpTable& GetExpTable()
{
	return g_ExpTable;
}
