#include "game_store.h"
#include <time.h>

ProfileMaster* PlayerProfile::FindMaster(ClassType classType)
{
	foreach(it, masters) {
		if(it->classType == classType) return &*it;
	}
	return nullptr;
}

const ProfileMaster* PlayerProfile::FindMaster(ClassType classType) const
{
	foreach_const(it, masters) {
		if(it->classType == classType) return &*it;
	}
	return nullptr;
}

bool PlayerProfile::OwnsSkin(ClassType classType, SkinIndex skinIndex) const
{
	foreach_const(it, skins) {
		if(it->classType == classType && it->skinIndex == skinIndex) return true;
	}
	return false;
}

bool PlayerProfile::OwnsTitle(i32 titleIndex) const
{
	foreach_const(it, titles) {
		if(*it == titleIndex) return true;
	}
	return false;
}

const ProfileBadge* PlayerProfile::FindBadge(i32 badgeType) const
{
	foreach_const(it, badges) {
		if(it->badgeType == badgeType) return &*it;
	}
	return nullptr;
}

bool IsBadgeType(i32 badgeType)
{
	return badgeType >= BADGE_TYPE_ACHIEVEMENT && badgeType <= BADGE_TYPE_NCSOFT && badgeType != BADGE_TYPE_MAX;
}

bool IsNoTitle(i32 titleIndex)
{
	return titleIndex == TITLE_NONE || titleIndex == 0;
}

SettingsSaveCheck PlayerProfile::CheckSettingsSave(i32 settingType, i32 size)
{
	if(settingType < 0 || settingType >= PROFILE_SETTINGS_SLOTS) return SettingsSaveCheck::BAD_SLOT;
	if(size <= 0) return SettingsSaveCheck::EMPTY;
	if(size > PROFILE_SETTINGS_MAX_SIZE) return SettingsSaveCheck::TOO_LARGE;
	return SettingsSaveCheck::OK;
}

void PlayerProfile::SetSettings(i32 settingType, const u8* data, i32 size)
{
	ASSERT(CheckSettingsSave(settingType, size) == SettingsSaveCheck::OK);
	ProfileSettings& slot = settings[settingType];
	slot.present = true;
	slot.data.assign(data, data + size);
}

ErrorType PlayerProfile::CheckStatusMessage(i32 len, i64 now) const
{
	if(len > STATUS_MESSAGE_MAX_LEN) return ErrorType::STATUS_MESSAGE_TOO_LONG;
	if(statusMessageAt != 0 && now - statusMessageAt < STATUS_MESSAGE_INTERVAL_SEC) return ErrorType::STATUS_MESSAGE_TOO_OFTEN;
	return ErrorType::SUCCESS;
}

void PlayerProfile::SetStatusMessage(const wchar* msg, i32 len, i64 now)
{
	ASSERT(len >= 0 && len <= STATUS_MESSAGE_MAX_LEN);
	statusMessage.assign(msg, len);
	statusMessageAt = now;
}

WideString GuildNameKey(const wchar* name, i32 len)
{
	WideString key;
	for(i32 i = 0; i < len; i++) {
		const wchar c = name[i];
		key.push_back((c >= L'A' && c <= L'Z') ? (wchar)(c - L'A' + L'a') : c);
	}
	return key;
}

GuildMember* GuildRow::FindMember(AccountUID accountUID)
{
	foreach(it, members) {
		if(it->accountUID == accountUID) return &*it;
	}
	return nullptr;
}

const GuildMember* GuildRow::FindMember(AccountUID accountUID) const
{
	foreach_const(it, members) {
		if(it->accountUID == accountUID) return &*it;
	}
	return nullptr;
}

GuildMember* GuildRow::FindMemberByNickname(const wchar* nickname, i32 len)
{
	foreach(it, members) {
		if(SameNickname(it->nickname.data(), (i32)it->nickname.size(), nickname, len)) return &*it;
	}
	return nullptr;
}

const GuildMember* GuildRow::FindMemberByNickname(const wchar* nickname, i32 len) const
{
	foreach_const(it, members) {
		if(SameNickname(it->nickname.data(), (i32)it->nickname.size(), nickname, len)) return &*it;
	}
	return nullptr;
}

GuildClass* GuildRow::FindClass(i32 classId)
{
	foreach(it, classes) {
		if(it->classId == classId) return &*it;
	}
	return nullptr;
}

const GuildClass* GuildRow::FindClass(i32 classId) const
{
	foreach_const(it, classes) {
		if(it->classId == classId) return &*it;
	}
	return nullptr;
}

const GuildClass* GuildRow::FindClassByName(const wchar* name, i32 len) const
{
	const WideString key = GuildNameKey(name, len);
	foreach_const(it, classes) {
		if(GuildNameKey(it->name.data(), (i32)it->name.size()) == key) return &*it;
	}
	return nullptr;
}

bool GuildRow::RemoveMember(AccountUID accountUID)
{
	foreach(it, members) {
		if(it->accountUID == accountUID) {
			members.erase(it);
			return true;
		}
	}
	return false;
}

bool GuildRow::RemoveClass(i32 classId)
{
	foreach(it, classes) {
		if(it->classId == classId) {
			classes.erase(it);
			return true;
		}
	}
	return false;
}

const GuildInvitation* GuildRow::FindInvitation(AccountUID inviteeUID) const
{
	foreach_const(it, invitations) {
		if(it->inviteeUID == inviteeUID) return &*it;
	}
	return nullptr;
}

bool GuildRow::RemoveInvitation(AccountUID inviteeUID)
{
	foreach(it, invitations) {
		if(it->inviteeUID == inviteeUID) {
			invitations.erase(it);
			return true;
		}
	}
	return false;
}

const GuildJoinRequest* GuildRow::FindJoinRequest(AccountUID candidateUID) const
{
	foreach_const(it, joinRequests) {
		if(it->candidateUID == candidateUID) return &*it;
	}
	return nullptr;
}

const GuildJoinRequest* GuildRow::FindJoinRequestByNickname(const wchar* nickname, i32 len) const
{
	foreach_const(it, joinRequests) {
		if(SameNickname(it->nickname.data(), (i32)it->nickname.size(), nickname, len)) return &*it;
	}
	return nullptr;
}

bool GuildRow::HasAcquiredEmblem(i32 emblemIndex) const
{
	foreach_const(it, acquiredEmblems) {
		if(*it == emblemIndex) return true;
	}
	return false;
}

GuildSkill* GuildRow::FindSkill(GuildSkillType type)
{
	foreach(it, skills) {
		if(it->type == type) return &*it;
	}
	return nullptr;
}

const GuildSkill* GuildRow::FindSkill(GuildSkillType type) const
{
	foreach_const(it, skills) {
		if(it->type == type) return &*it;
	}
	return nullptr;
}

bool GuildSkillIsPassive(GuildSkillType type)
{
	return type > GuildSkillType::NONE && type < GuildSkillType::PASSIVE_END;
}

bool GuildSkillIsLimited(GuildSkillType type)
{
	return type > GuildSkillType::LIMITED_START && type < GuildSkillType::LIMITED_END;
}

bool GuildHistoryTypeOf(GuildHistoryEvent eventType, GuildHistoryType* out)
{
	switch(eventType) {
		case GuildHistoryEvent::JOIN:
		case GuildHistoryEvent::QUIT:
		case GuildHistoryEvent::KICK:
		case GuildHistoryEvent::ASSIGN:
		case GuildHistoryEvent::DELEGATION:
		case GuildHistoryEvent::TAGCHANGE:
		case GuildHistoryEvent::NICKCHANGE: *out = GuildHistoryType::MANAGEMENT; return true;
		case GuildHistoryEvent::MISSIONCOMPLETE: *out = GuildHistoryType::MISSION; return true;
		case GuildHistoryEvent::DONATION:
		case GuildHistoryEvent::EMBLEMACQUISITION: *out = GuildHistoryType::ASSET; return true;
		case GuildHistoryEvent::LEVELUP:
		case GuildHistoryEvent::SKILLACQUISITION:
		case GuildHistoryEvent::SKILLUPGRADE:
		case GuildHistoryEvent::SKILLEXTENSION: *out = GuildHistoryType::LEVEL; return true;
		case GuildHistoryEvent::GUILDPVPPLAY: *out = GuildHistoryType::GUILDPVP; return true;
	}
	return false;
}

bool GuildRow::RemoveJoinRequest(AccountUID candidateUID)
{
	foreach(it, joinRequests) {
		if(it->candidateUID == candidateUID) {
			joinRequests.erase(it);
			return true;
		}
	}
	return false;
}

void ItemUIDAllocator::Reset(u32 lastSeq)
{
	ASSERT(lastSeq <= ITEM_UID_MAX_SEQ);
	seq.SetValue(lastSeq);
}

ItemUID ItemUIDAllocator::Next()
{
	const u32 next = seq.Increment();
	ASSERT_MSG(next <= ITEM_UID_MAX_SEQ, "item uid space exhausted");
	return (ItemUID)(ITEM_UID_TAG | next);
}

u32 ItemUIDAllocator::LastSeq() const
{
	return seq.GetValue();
}

bool ItemUIDAllocator::IsItemUID(ItemUID uid)
{
	return ((u32)uid & 0xC0000000) == ITEM_UID_TAG && ((u32)uid & ITEM_UID_MAX_SEQ) != 0;
}

u32 ItemUIDAllocator::Seq(ItemUID uid)
{
	ASSERT(IsItemUID(uid));
	return (u32)uid & ITEM_UID_MAX_SEQ;
}

i32 InventorySlot(i32 tab, i32 index)
{
	ASSERT(tab >= 0 && tab < INVENTORY_TABS);
	ASSERT(index >= 0 && index < INVENTORY_MAX_LINES * INVENTORY_SLOTS_PER_LINE);
	return (tab + 1) * INVENTORY_TAB_SLOT_BASE + index;
}

i32 ItemContainer(InvenType invenType, i32 slot)
{
	if(slot < 0) return -1;
	if(invenType == InvenType::WAREHOUSE) {
		return slot < WAREHOUSE_MAX_LINES * WAREHOUSE_SLOTS_PER_LINE ? CONTAINER_WAREHOUSE : -1;
	}
	if(invenType != InvenType::INVENTORY) return -1;
	const i32 tab = slot / INVENTORY_TAB_SLOT_BASE - 1;
	const i32 index = slot % INVENTORY_TAB_SLOT_BASE;
	if(tab < 0 || tab >= INVENTORY_TABS) return -1;
	if(index >= INVENTORY_MAX_LINES * INVENTORY_SLOTS_PER_LINE) return -1;
	return tab;
}

i32 ContainerSlotIndex(InvenType invenType, i32 slot)
{
	ASSERT(ItemContainer(invenType, slot) >= 0);
	if(invenType == InvenType::WAREHOUSE) return slot;
	return slot % INVENTORY_TAB_SLOT_BASE;
}

i32 ContainerSlotsPerLine(i32 container)
{
	ASSERT(container >= 0 && container < INVENTORY_CONTAINERS);
	return container == CONTAINER_WAREHOUSE ? WAREHOUSE_SLOTS_PER_LINE : INVENTORY_SLOTS_PER_LINE;
}

i32 ContainerMaxLines(i32 container)
{
	ASSERT(container >= 0 && container < INVENTORY_CONTAINERS);
	return container == CONTAINER_WAREHOUSE ? WAREHOUSE_MAX_LINES : INVENTORY_MAX_LINES;
}

i32 ContainerSlot(i32 container, i32 index, InvenType* outInvenType)
{
	ASSERT(container >= 0 && container < INVENTORY_CONTAINERS);
	if(container == CONTAINER_WAREHOUSE) {
		ASSERT(index >= 0 && index < WAREHOUSE_MAX_LINES * WAREHOUSE_SLOTS_PER_LINE);
		*outInvenType = InvenType::WAREHOUSE;
		return index;
	}
	*outInvenType = InvenType::INVENTORY;
	return InventorySlot(container, index);
}

i64 PlayerProfile::Balance(Currency currency) const
{
	switch(currency) {
		case Currency::GOLD: return gold;
		case Currency::CCOIN: return ccoin;
	}
	ASSERT(0);
	return 0;
}

bool PlayerProfile::CanGrant(Currency currency, i64 amount) const
{
	if(amount < 0 || amount > CURRENCY_MAX) return false;
	return Balance(currency) <= CURRENCY_MAX - amount;
}

bool PlayerProfile::CanSpend(Currency currency, i64 amount) const
{
	if(amount < 0) return false;
	return Balance(currency) >= amount;
}

void PlayerProfile::Grant(Currency currency, i64 amount)
{
	ASSERT(CanGrant(currency, amount));
	if(currency == Currency::GOLD) gold += amount;
	else ccoin += amount;
}

void PlayerProfile::Spend(Currency currency, i64 amount)
{
	ASSERT(CanSpend(currency, amount));
	if(currency == Currency::GOLD) gold -= amount;
	else ccoin -= amount;
}

ProfileItem* PlayerProfile::FindItem(ItemUID uid)
{
	foreach(it, items) {
		if(it->uid == uid) return &*it;
	}
	return nullptr;
}

const ProfileItem* PlayerProfile::FindItem(ItemUID uid) const
{
	foreach_const(it, items) {
		if(it->uid == uid) return &*it;
	}
	return nullptr;
}

const ProfileItem* PlayerProfile::ItemAt(InvenType invenType, i32 slot) const
{
	foreach_const(it, items) {
		if(it->invenType == invenType && it->slot == slot) return &*it;
	}
	return nullptr;
}

bool PlayerProfile::SlotUsable(InvenType invenType, i32 slot) const
{
	const i32 container = ItemContainer(invenType, slot);
	if(container < 0) return false;
	return ContainerSlotIndex(invenType, slot) < lines[container] * ContainerSlotsPerLine(container);
}

i32 PlayerProfile::FreeSlotCount(i32 container) const
{
	ASSERT(container >= 0 && container < INVENTORY_CONTAINERS);
	i32 used = 0;
	foreach_const(it, items) {
		if(ItemContainer(it->invenType, it->slot) == container) used++;
	}
	const i32 total = lines[container] * ContainerSlotsPerLine(container);
	return used >= total ? 0 : total - used;
}

bool PlayerProfile::FindFreeSlot(i32 container, InvenType* outInvenType, i32* outSlot) const
{
	ASSERT(container >= 0 && container < INVENTORY_CONTAINERS);
	const i32 total = lines[container] * ContainerSlotsPerLine(container);
	for(i32 i = 0; i < total; i++) {
		InvenType invenType;
		const i32 slot = ContainerSlot(container, i, &invenType);
		if(!ItemAt(invenType, slot)) {
			*outInvenType = invenType;
			*outSlot = slot;
			return true;
		}
	}
	return false;
}

ItemCheck PlayerProfile::CheckAddItem(const ProfileItem& item) const
{
	if(!ItemUIDAllocator::IsItemUID(item.uid)) return ItemCheck::BAD_UID;
	if(FindItem(item.uid)) return ItemCheck::UID_TAKEN;
	if(item.docIndex == ItemDocIndex::INVALID) return ItemCheck::BAD_DOC;
	if(item.count <= 0) return ItemCheck::BAD_COUNT;
	if(!SlotUsable(item.invenType, item.slot)) return ItemCheck::BAD_SLOT;
	if(ItemAt(item.invenType, item.slot)) return ItemCheck::SLOT_TAKEN;
	return ItemCheck::OK;
}

ItemCheck PlayerProfile::CheckRemoveItem(ItemUID uid, i32 count) const
{
	const ProfileItem* item = FindItem(uid);
	if(!item) return ItemCheck::NOT_FOUND;
	if(count <= 0 || count > item->count) return ItemCheck::BAD_COUNT;
	return ItemCheck::OK;
}

ItemCheck PlayerProfile::CheckMoveItem(ItemUID uid, InvenType invenType, i32 slot) const
{
	const ProfileItem* item = FindItem(uid);
	if(!item) return ItemCheck::NOT_FOUND;
	if(!SlotUsable(invenType, slot)) return ItemCheck::BAD_SLOT;
	const ProfileItem* occupant = ItemAt(invenType, slot);
	if(occupant && occupant != item) return ItemCheck::SLOT_TAKEN;
	return ItemCheck::OK;
}

void PlayerProfile::AddItem(const ProfileItem& item)
{
	ASSERT(CheckAddItem(item) == ItemCheck::OK);
	items.push_back(item);
}

void PlayerProfile::RemoveItem(ItemUID uid, i32 count)
{
	ASSERT(CheckRemoveItem(uid, count) == ItemCheck::OK);
	foreach(it, items) {
		if(it->uid != uid) continue;
		if(it->count == count) items.erase(it);
		else it->count -= count;
		return;
	}
}

void PlayerProfile::MoveItem(ItemUID uid, InvenType invenType, i32 slot)
{
	ASSERT(CheckMoveItem(uid, invenType, slot) == ItemCheck::OK);
	ProfileItem* item = FindItem(uid);
	item->invenType = invenType;
	item->slot = slot;
}

void PlayerProfile::SwapItems(ItemUID uidA, ItemUID uidB)
{
	ProfileItem* a = FindItem(uidA);
	ProfileItem* b = FindItem(uidB);
	ASSERT(a && b && a != b);
	eastl::swap(a->invenType, b->invenType);
	eastl::swap(a->slot, b->slot);
}

void PlayerProfile::GrowItem(ItemUID uid, i32 count)
{
	ProfileItem* item = FindItem(uid);
	ASSERT(item && count > 0);
	item->count += count;
}

bool PlaceSeedItems(const ProfileSeed& seed, ItemUIDAllocator& uids, PlayerProfile* profile, eastl::vector<ProfileItem>* placed)
{
	placed->clear();
	foreach_const(it, seed.items) {
		ProfileItem item;
		if(!profile->FindFreeSlot(it->container, &item.invenType, &item.slot)) return false;
		item.uid = uids.Next();
		item.docIndex = it->docIndex;
		item.count = it->count;
		item.propertyGroup = it->propertyGroup;
		if(profile->CheckAddItem(item) != ItemCheck::OK) return false;
		profile->AddItem(item);
		placed->push_back(item);
	}
	return true;
}

void SeedProfileInMemory(const ProfileSeed& seed, ItemUIDAllocator& uids, PlayerProfile* profile)
{
	ASSERT(!seed.masters.empty());
	profile->masters.clear();
	profile->skins.clear();
	foreach_const(it, seed.masters) {
		ProfileMaster master;
		master.classType = *it;
		profile->masters.push_back(master);
	}
	foreach_const(it, seed.skins) {
		ProfileSkin skin;
		skin.classType = it->classType;
		skin.skinIndex = it->skinIndex;
		profile->skins.push_back(skin);
	}
	profile->leaderClass = seed.leaderClass;
	profile->leaderSkin = SkinIndex::DEFAULT;
	profile->accountLevel = seed.accountLevel;
	profile->accountExp = 0;

	profile->gold = seed.gold;
	profile->ccoin = seed.ccoin;
	profile->lines = seed.lines;
	profile->items.clear();
	eastl::vector<ProfileItem> placed;
	const bool fits = PlaceSeedItems(seed, uids, profile, &placed);
	ASSERT_MSG(fits, "seed items do not fit the seed inventory");
}

ProfileFriend* PlayerProfile::FindFriend(AccountUID accountUID)
{
	foreach(it, friends) {
		if(it->accountUID == accountUID) return &*it;
	}
	return nullptr;
}

const ProfileFriend* PlayerProfile::FindFriend(AccountUID accountUID) const
{
	foreach_const(it, friends) {
		if(it->accountUID == accountUID) return &*it;
	}
	return nullptr;
}

const ProfileFriend* PlayerProfile::FindFriendByNickname(const wchar* nickname, i32 len) const
{
	foreach_const(it, friends) {
		if(SameNickname(it->nickname.data(), (i32)it->nickname.size(), nickname, len)) return &*it;
	}
	return nullptr;
}

static const ProfileContact* FindContactByNickname(const eastl::vector<ProfileContact>& list, const wchar* nickname, i32 len)
{
	foreach_const(it, list) {
		if(SameNickname(it->nickname.data(), (i32)it->nickname.size(), nickname, len)) return &*it;
	}
	return nullptr;
}

static bool HasContact(const eastl::vector<ProfileContact>& list, AccountUID accountUID)
{
	foreach_const(it, list) {
		if(it->accountUID == accountUID) return true;
	}
	return false;
}

static bool RemoveContact(eastl::vector<ProfileContact>* list, AccountUID accountUID)
{
	for(auto it = list->begin(); it != list->end(); ++it) {
		if(it->accountUID == accountUID) {
			list->erase(it);
			return true;
		}
	}
	return false;
}

static void AddContact(eastl::vector<ProfileContact>* list, const ProfileContact& entry)
{
	ASSERT(entry.accountUID != AccountUID::INVALID);
	ASSERT(!HasContact(*list, entry.accountUID));
	list->push_back(entry);
}

const ProfileContact* PlayerProfile::FindRequestInByNickname(const wchar* nickname, i32 len) const
{
	return FindContactByNickname(requestsIn, nickname, len);
}

const ProfileContact* PlayerProfile::FindBlockByNickname(const wchar* nickname, i32 len) const
{
	return FindContactByNickname(blocks, nickname, len);
}

bool PlayerProfile::IsBlocking(AccountUID accountUID) const
{
	return HasContact(blocks, accountUID);
}

bool PlayerProfile::HasRequestIn(AccountUID accountUID) const
{
	return HasContact(requestsIn, accountUID);
}

bool PlayerProfile::HasRequestOut(AccountUID accountUID) const
{
	return HasContact(requestsOut, accountUID);
}

void PlayerProfile::AddFriend(const ProfileFriend& entry)
{
	ASSERT(entry.accountUID != AccountUID::INVALID);
	ASSERT(!FindFriend(entry.accountUID));
	friends.push_back(entry);
}

bool PlayerProfile::RemoveFriend(AccountUID accountUID)
{
	foreach(it, friends) {
		if(it->accountUID == accountUID) {
			friends.erase(it);
			return true;
		}
	}
	return false;
}

void PlayerProfile::SetFriendFlag(AccountUID accountUID, FriendFlag flag, bool on)
{
	ProfileFriend* entry = FindFriend(accountUID);
	ASSERT(entry);
	switch(flag) {
		case FriendFlag::FAVORITE: entry->favorite = on; break;
		case FriendFlag::COMRADE: entry->comrade = on; break;
	}
}

void PlayerProfile::AddRequestIn(const ProfileContact& entry)
{
	AddContact(&requestsIn, entry);
}

void PlayerProfile::AddRequestOut(const ProfileContact& entry)
{
	AddContact(&requestsOut, entry);
}

bool PlayerProfile::RemoveRequestIn(AccountUID accountUID)
{
	return RemoveContact(&requestsIn, accountUID);
}

bool PlayerProfile::RemoveRequestOut(AccountUID accountUID)
{
	return RemoveContact(&requestsOut, accountUID);
}

void PlayerProfile::AddBlock(const ProfileContact& entry)
{
	AddContact(&blocks, entry);
}

bool PlayerProfile::RemoveBlock(AccountUID accountUID)
{
	return RemoveContact(&blocks, accountUID);
}

bool ProfileMail::HasUntakenItems() const
{
	foreach_const(it, items) {
		if(!it->taken) return true;
	}
	return false;
}

bool ProfileMail::HasAttachment() const
{
	return money > 0 || ccoin > 0 || exp > 0 || guildFund > 0 || HasUntakenItems();
}

ProfileMail* PlayerProfile::FindMail(u64 mailId)
{
	foreach(it, mails) {
		if(it->mailId == mailId) return &*it;
	}
	return nullptr;
}

const ProfileMail* PlayerProfile::FindMail(u64 mailId) const
{
	foreach_const(it, mails) {
		if(it->mailId == mailId) return &*it;
	}
	return nullptr;
}

void PlayerProfile::AddMail(const ProfileMail& mail)
{
	ASSERT(mail.mailId != 0);
	ASSERT(mail.mailbox == MailBox::MAILBOX_INBOX || mail.mailbox == MailBox::MAILBOX_ARCHIVE);
	ASSERT(!FindMail(mail.mailId));
	mails.push_back(mail);
}

bool PlayerProfile::RemoveMail(u64 mailId)
{
	foreach(it, mails) {
		if(it->mailId != mailId) continue;
		mails.erase(it);
		return true;
	}
	return false;
}

i32 PlayerProfile::MailboxCount(MailBox mailbox) const
{
	i32 count = 0;
	foreach_const(it, mails) {
		if(it->mailbox == mailbox) count++;
	}
	return count;
}

MailCounts PlayerProfile::CountMail() const
{
	MailCounts counts;
	foreach_const(it, mails) {
		if(it->mailbox == MailBox::MAILBOX_INBOX) {
			counts.inbox++;
			if(!it->read) counts.unreadInbox++;
		}
		else if(it->mailbox == MailBox::MAILBOX_ARCHIVE) {
			counts.archive++;
			if(!it->read) counts.unreadArchive++;
		}
		else if(it->mailbox == MailBox::MAILBOX_SHOP) {
			counts.shop++;
			if(!it->read) counts.unreadShop++;
		}
	}
	return counts;
}

bool GameStore::Start(GameStoreBackend* backend_, const char* path, const GameStoreOptions& options_)
{
	ASSERT(!running);
	ASSERT(backend_);

	if(!backend_->Open(path)) return false;

	backend = backend_;
	options = options_;
	stopping = false;
	failedJobs = 0;
	if(!LoadGuildsAtStart()) {
		backend->Close();
		backend = nullptr;
		return false;
	}
	running = true;
	thread.Begin(ThreadStorage, this);
	return true;
}

bool GameStore::LoadGuildsAtStart()
{
	loadedGuilds.clear();
	guildsTaken = false;
	loadedRankSeasons.clear();
	rankSeasonsTaken = false;
	bool ok = backend->Begin();
	if(ok) ok = backend->LoadGuilds(&loadedGuilds);
	if(ok) ok = backend->LoadGuildRankSeasons(&loadedRankSeasons);
	if(ok) ok = backend->Commit();
	if(!ok) {
		backend->Rollback();
		LOG("ERROR(GameStore): could not load the guilds");
		return false;
	}

	foreach(g, loadedGuilds) {
		for(auto it = g->members.begin(); it != g->members.end();) {
			if(!options.directory) {
				LOG("ERROR(GameStore): guild %u has members but the store has no account directory", g->guildId);
				return false;
			}
			const DirectoryLookup r = options.directory->FindNickname(it->accountUID, &it->nickname);
			if(r == DirectoryLookup::FAILED) return false;
			if(r == DirectoryLookup::NOT_FOUND || it->nickname.empty()) {
				if(it->accountUID == g->ownerUID) {
					LOG("ERROR(GameStore): guild %u: its master %u has no nickname in the account directory", g->guildId, (u32)it->accountUID);
					return false;
				}
				LOG("GameStore :: guild %u: member %u has no nickname in the account directory, left out", g->guildId, (u32)it->accountUID);
				it = g->members.erase(it);
				continue;
			}
			++it;
		}

		for(auto it = g->invitations.begin(); it != g->invitations.end();) {
			const DirectoryLookup invitee = options.directory ? options.directory->FindNickname(it->inviteeUID, &it->inviteeNickname) : DirectoryLookup::FAILED;
			const DirectoryLookup inviter = options.directory ? options.directory->FindNickname(it->inviterUID, &it->inviterNickname) : DirectoryLookup::FAILED;
			if(invitee == DirectoryLookup::FAILED || inviter == DirectoryLookup::FAILED) return false;
			if(invitee == DirectoryLookup::NOT_FOUND || inviter == DirectoryLookup::NOT_FOUND || it->inviteeNickname.empty() || it->inviterNickname.empty()) {
				LOG("GameStore :: guild %u: invitation of %u by %u has no nickname in the account directory, left out", g->guildId, (u32)it->inviteeUID, (u32)it->inviterUID);
				it = g->invitations.erase(it);
				continue;
			}
			++it;
		}

		for(auto it = g->joinRequests.begin(); it != g->joinRequests.end();) {
			const DirectoryLookup r = options.directory ? options.directory->FindNickname(it->candidateUID, &it->nickname) : DirectoryLookup::FAILED;
			if(r == DirectoryLookup::FAILED) return false;
			if(r == DirectoryLookup::NOT_FOUND || it->nickname.empty()) {
				LOG("GameStore :: guild %u: join request of %u has no nickname in the account directory, left out", g->guildId, (u32)it->candidateUID);
				it = g->joinRequests.erase(it);
				continue;
			}
			++it;
		}
	}
	LOG("GameStore :: %d guild(s) loaded", (i32)loadedGuilds.size());
	return true;
}

void GameStore::TakeLoadedGuildRankSeasons(eastl::vector<GuildRankSeason>* out)
{
	ASSERT(running);
	ASSERT_MSG(!rankSeasonsTaken, "the guild ranking seasons loaded at start can only be taken once");
	rankSeasonsTaken = true;
	out->swap(loadedRankSeasons);
	loadedRankSeasons.clear();
}

void GameStore::TakeLoadedGuilds(eastl::vector<GuildRow>* out)
{
	ASSERT(running);
	ASSERT_MSG(!guildsTaken, "the guilds loaded at start can only be taken once");
	guildsTaken = true;
	out->swap(loadedGuilds);
	loadedGuilds.clear();
}

void GameStore::Shutdown()
{
	if(!running) return;

	{
		LOCK_MUTEX(mutexQueue);
		ASSERT(!stopping);
		stopping = true;
	}
	wakeUp.Post();
	thread.WaitForEnd();

	ASSERT(queue.empty());
	backend->Close();
	backend = nullptr;
	running = false;
}

void GameStore::QueueWrite(const char* name, GameStoreWrite write)
{
	ASSERT(write);
	Job job;
	job.kind = JobKind::WRITE;
	job.name = name;
	job.write = eastl::move(write);
	Push(eastl::move(job));
}

void GameStore::QueueLoadProfile(u32 tag, AccountUID accountUID)
{
	ASSERT(accountUID != AccountUID::INVALID);
	Job job;
	job.kind = JobKind::LOAD_PROFILE;
	job.name = "LoadProfile";
	job.tag = tag;
	job.accountUID = accountUID;
	Push(eastl::move(job));
}

void GameStore::QueueTask(const char* name, GameStoreTask task, GameStoreTaskDone done)
{
	ASSERT(task);
	ASSERT(done);
	ASSERT_MSG(options.directory, "game store tasks need an account directory");
	Job job;
	job.kind = JobKind::TASK;
	job.name = name;
	job.task = eastl::move(task);
	job.done = eastl::move(done);
	Push(eastl::move(job));
}

i32 GameStore::RunFinishedTasks()
{
	const EA::Thread::ThreadId self = EA::Thread::GetThreadId();
	if(finishedConsumer == EA::Thread::kThreadIdInvalid) finishedConsumer = self;
	ASSERT_MSG(finishedConsumer == self, "finished game store tasks must always run on the same thread");

	eastl::deque<Finished> list;
	{
		LOCK_MUTEX(mutexLoaded);
		list.swap(finished);
	}

	foreach(it, list) {
		it->done(it->ok, it->seq);
	}
	return (i32)list.size();
}

void GameStore::TransferLoaded(LoadedList* out)
{
	out->clear();
	LOCK_MUTEX(mutexLoaded);
	while(!loaded.empty() && out->size() < out->capacity()) {
		out->push_back(loaded.front());
		loaded.pop_front();
	}
}

ItemUID GameStore::AllocateItemUID()
{
	ASSERT(running);
	return backend->itemUIDs.Next();
}

ItemUIDAllocator& GameStore::ItemUIDs()
{
	ASSERT(running);
	return backend->itemUIDs;
}

i32 GameStore::FailedJobCount()
{
	LOCK_MUTEX(mutexLoaded);
	return failedJobs;
}

void GameStore::Push(Job&& job)
{
	ASSERT(running);
	{
		LOCK_MUTEX(mutexQueue);
		ASSERT(!stopping);
		job.seq = nextSeq++;
		queue.push_back(eastl::move(job));
	}
	wakeUp.Post();
}

intptr_t GameStore::ThreadStorage(void* pData)
{
	ProfileSetThreadName("Storage");
	((GameStore*)pData)->Run();
	return 0;
}

void GameStore::Run()
{
	for(;;) {
		const i32 woken = wakeUp.Wait();
		ASSERT(woken >= 0);

		Job job;
		{
			LOCK_MUTEX(mutexQueue);
			if(queue.empty()) {
				if(stopping) break;
				continue;
			}
			job = eastl::move(queue.front());
			queue.pop_front();
		}

		RunJob(job);
	}

	LOG("GameStore :: storage thread drained its queue and stops");
}

void GameStore::RunJob(const Job& job)
{
	ProfileFunction();

	const i64 now = (i64)time(nullptr);

	bool ok = backend->Begin();
	PlayerProfile profile;
	if(ok) {
		switch(job.kind) {
			case JobKind::WRITE: ok = job.write(*backend); break;
			case JobKind::LOAD_PROFILE: ok = backend->LoadProfile(job.accountUID, now, options.seed, &profile) && ResolveSocialNicknames(&profile); break;
			case JobKind::TASK: ok = job.task(*backend, *options.directory); break;
		}

		if(ok) ok = backend->Commit();
		if(!ok) backend->Rollback();
	}

	if(!ok) {
		LOG("ERROR(GameStore): job '%s' failed and was rolled back (account=%u)", job.name, (u32)job.accountUID);
		{
			LOCK_MUTEX(mutexLoaded);
			failedJobs++;
		}
		if(job.kind == JobKind::TASK) {
			LOCK_MUTEX(mutexLoaded);
			finished.push_back(Finished{ job.done, false, job.seq });
		}
		if(options.assertOnFailure) ASSERT_MSG(0, "game store job failed");
		return;
	}

	if(job.kind == JobKind::TASK) {
		LOCK_MUTEX(mutexLoaded);
		finished.push_back(Finished{ job.done, true, job.seq });
	}

	if(job.kind == JobKind::LOAD_PROFILE) {
		profile.storeSeq = job.seq;
		LOCK_MUTEX(mutexLoaded);
		loaded.push_back(ProfileLoaded{ job.tag, profile });
	}
}

template<typename Entry>
static bool ResolveNicknames(AccountDirectory* directory, AccountUID owner, const char* listName, eastl::vector<Entry>* list)
{
	for(auto it = list->begin(); it != list->end();) {
		ASSERT(directory);
		const DirectoryLookup r = directory->FindNickname(it->accountUID, &it->nickname);
		if(r == DirectoryLookup::FAILED) return false;
		if(r == DirectoryLookup::NOT_FOUND || it->nickname.empty()) {
			LOG("GameStore :: account %u: %s entry %u has no nickname in the account directory, left out", (u32)owner, listName, (u32)it->accountUID);
			it = list->erase(it);
			continue;
		}
		++it;
	}
	return true;
}

bool GameStore::ResolveSocialNicknames(PlayerProfile* profile)
{
	if(profile->friends.empty() && profile->requestsIn.empty() && profile->requestsOut.empty() && profile->blocks.empty()) return true;
	if(!options.directory) {
		LOG("ERROR(GameStore): account %u has friends, requests or blocks but the store has no account directory", (u32)profile->accountUID);
		return false;
	}
	return ResolveNicknames(options.directory, profile->accountUID, "friend", &profile->friends) &&
		ResolveNicknames(options.directory, profile->accountUID, "request in", &profile->requestsIn) &&
		ResolveNicknames(options.directory, profile->accountUID, "request out", &profile->requestsOut) &&
		ResolveNicknames(options.directory, profile->accountUID, "block", &profile->blocks);
}
