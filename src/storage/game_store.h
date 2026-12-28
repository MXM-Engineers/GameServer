#pragma once
#include <common/base.h>
#include <common/inner_protocol.h>
#include <common/protocol.h>
#include <common/utils.h>
#include "account_directory.h"
#include <eathread/eathread_thread.h>
#include <eathread/eathread_semaphore.h>
#include <eathread/eathread_atomic.h>
#include <EASTL/functional.h>
#include <EASTL/deque.h>
#include <EASTL/fixed_vector.h>
#include <EASTL/vector.h>
#include <EASTL/array.h>

struct ProfileMaster
{
	ClassType classType = ClassType::NONE;
	SkinIndex skinIndex = SkinIndex::DEFAULT;
};

struct ProfileSkin
{
	ClassType classType = ClassType::NONE;
	SkinIndex skinIndex = SkinIndex::DEFAULT;
	i64 expireAt = 0;
};

enum {
	PROFILE_SETTINGS_SLOTS = 4,
	PROFILE_SETTINGS_MAX_SIZE = 6144,
	STATUS_MESSAGE_MAX_LEN = 64,
	TUTORIAL_STATE_TOWN = -1,
	TUTORIAL_STATE_PVE_PENDING = 0,
	TUTORIAL_STATE_TITAN_PENDING = 1
};

// players.staff_type, the client's chat staff type: [GM] or [NC] before the sender's name.
// Set by hand in game.db; nothing in the game changes it.
enum {
	STAFF_TYPE_NONE = 0,
	STAFF_TYPE_GM = 1,
	STAFF_TYPE_NC = 2
};

enum {
	ACCOUNT_LEVEL_MIN = 1,
	ACCOUNT_LEVEL_WIRE_MAX = 0x7FFF
};

const i64 STATUS_MESSAGE_INTERVAL_SEC = 60;

enum class SettingsSaveCheck: u8
{
	OK = 0,
	BAD_SLOT,
	EMPTY,
	TOO_LARGE
};

struct ProfileSettings
{
	bool present = false;
	eastl::vector<u8> data;
};

enum class Currency: u8
{
	GOLD = 0,
	CCOIN = 1
};

enum class LedgerAsset: u8
{
	GOLD = 0,
	CCOIN = 1,
	ITEM = 2
};

enum {
	INVENTORY_TABS = 3,
	INVENTORY_CONTAINERS = 4,
	CONTAINER_WAREHOUSE = 3,
	INVENTORY_TAB_SLOT_BASE = 100,
	INVENTORY_SLOTS_PER_LINE = 6,
	INVENTORY_MAX_LINES = 16,
	WAREHOUSE_SLOTS_PER_LINE = 6,
	WAREHOUSE_MAX_LINES = 9,
	ITEM_UID_TAG = 0x40000000,
	ITEM_UID_MAX_SEQ = 0x3FFFFFFF
};

const i64 CURRENCY_MAX = 999999999999ll;

struct ItemProperty
{
	u8 type = 0;
	i32 typeDetail = 0;
	u8 valueType = 0;
	f32 value = 0;
	u8 fixed = 0;
};

struct ProfileItem
{
	ItemUID uid = ItemUID::INVALID;
	InvenType invenType = InvenType::INVENTORY;
	i32 slot = 0;
	ItemDocIndex docIndex = ItemDocIndex::INVALID;
	i32 count = 0;
	i32 propertyGroup = -1;
	u8 lifeAbsolute = 0;
	i64 lifeEndUTC = 0;
	eastl::vector<ItemProperty> properties;
};

enum class ItemCheck: u8
{
	OK = 0,
	NOT_FOUND,
	BAD_UID,
	UID_TAKEN,
	BAD_DOC,
	BAD_COUNT,
	BAD_SLOT,
	SLOT_TAKEN,
	NO_FREE_SLOT
};

struct LedgerNote
{
	AssetChangeReason reason = AssetChangeReason::UNKNOWN;
	ItemDocIndex docIndex = ItemDocIndex::INVALID;
	i32 quantity = 0;
	i64 at = 0;
};

struct ItemUIDAllocator
{
	void Reset(u32 lastSeq);
	ItemUID Next();
	u32 LastSeq() const;

	static bool IsItemUID(ItemUID uid);
	static u32 Seq(ItemUID uid);

private:
	EA::Thread::AtomicUint32 seq{0};
};

i32 InventorySlot(i32 tab, i32 index);
i32 ItemContainer(InvenType invenType, i32 slot);
i32 ContainerSlotIndex(InvenType invenType, i32 slot);
i32 ContainerSlotsPerLine(i32 container);
i32 ContainerMaxLines(i32 container);
i32 ContainerSlot(i32 container, i32 index, InvenType* outInvenType);

enum {
	FRIEND_STATE_OFFLINE = 1,
	FRIEND_STATE_AFK = 2,
	FRIEND_STATE_BUSY = 3,
	FRIEND_STATE_ONLINE = 100
};

struct SocialLimits
{
	i32 maxFriends = 99;
	i32 maxBlocks = 99;
	i32 maxPendingRequests = 99;
};

enum class FriendFlag: u8
{
	FAVORITE = 0,
	COMRADE
};

struct SocialPeer
{
	ClassType leaderClass = ClassType::NONE;
	i32 accountLevel = ACCOUNT_LEVEL_MIN;
	i64 lastLogoutAt = 0;
	WideString statusMessage;
};

enum {
	BADGE_TYPE_NONE = 0,
	BADGE_TYPE_ACHIEVEMENT = 1,
	BADGE_TYPE_PVP_GOT = 2,
	BADGE_TYPE_VIP = 3,
	BADGE_TYPE_MAX = 4,
	BADGE_TYPE_GM = 5,
	BADGE_TYPE_NCSOFT = 6,
	TITLE_NONE = -1
};

bool IsBadgeType(i32 badgeType);
bool IsNoTitle(i32 titleIndex);

struct ProfileBadge
{
	u8 badgeType = BADGE_TYPE_NONE;
	u8 tierLevel = 0;
};

struct PlayerCard
{
	bool stored = false;
	ClassType leaderClass = ClassType::NONE;
	SkinIndex leaderSkin = SkinIndex::DEFAULT;
	i32 accountLevel = ACCOUNT_LEVEL_MIN;
	WideString statusMessage;
};

struct ProfileFriend
{
	AccountUID accountUID = AccountUID::INVALID;
	WideString nickname;
	bool favorite = false;
	bool comrade = false;
	i64 addedAt = 0;
	SocialPeer peer;
};

struct ProfileContact
{
	AccountUID accountUID = AccountUID::INVALID;
	WideString nickname;
	i64 at = 0;
	SocialPeer peer;
};

enum {
	MAIL_NICKNAME_MAX_LEN = 16,
	MAIL_SUBJECT_MAX_LEN = 25,
	MAIL_CONTENT_MAX_LEN = 800,
	MAIL_MAX_ITEMS = 16
};

enum class MailKind: u8
{
	PLAYER = 0,
	SYSTEM = 1
};

enum class MailMoveType: u8
{
	KEEP = 1,
	DISCARD = 2
};

struct MailItem
{
	i32 slot = 0;
	ItemDocIndex docIndex = ItemDocIndex::INVALID;
	i32 count = 0;
	bool taken = false;
};

struct MailItemWire
{
	ItemDocIndex docIndex;
	i32 count;
};

struct ProfileMail
{
	u64 mailId = 0;
	MailBox mailbox = MailBox::MAILBOX_INBOX;
	bool read = false;
	MailKind kind = MailKind::PLAYER;
	bool gm = false;
	AccountUID fromUID = AccountUID::INVALID;
	WideString fromNickname;
	WideString subject;
	WideString content;
	WideString templateKey;
	WideString templateArgs;
	i64 sentAt = 0;
	i64 expireAt = 0;
	i64 money = 0;
	i64 exp = 0;
	i64 ccoin = 0;
	i32 guildFund = 0;
	eastl::vector<MailItem> items;

	bool HasUntakenItems() const;
	bool HasAttachment() const;
};

struct MailCounts
{
	u16 unreadInbox = 0;
	u16 unreadArchive = 0;
	u16 unreadShop = 0;
	u16 inbox = 0;
	u16 archive = 0;
	u16 shop = 0;
};

enum {
	GUILD_NAME_MIN_LEN = 2,
	GUILD_NAME_MAX_LEN = 15,
	GUILD_TAG_MIN_LEN = 2,
	GUILD_TAG_MAX_LEN = 4,
	GUILD_MASTER_CLASS_ID = 0,
	GUILD_REGULAR_CLASS_ID = 1,
	GUILD_INTEREST_BITS = 7,
	GUILD_INTEREST_ALL = (1 << GUILD_INTEREST_BITS) - 1,
	GUILD_NOTICE_MAX_LEN = 100,
	GUILD_INTRO_MAX_LEN = 100,
	GUILD_HISTORY_KEEP_MAX = 150,
	GUILD_RIGHTS_BITS = 10,
	GUILD_RIGHTS_ALL = (1 << GUILD_RIGHTS_BITS) - 1,
	GUILD_CLASS_ID_MAX = 99,
	GUILD_FUND_MAX = 2000000000,
	GUILD_POINT_MAX = 2000000000,
	GUILD_LEVEL_MAX = 99,
	GUILD_SKILL_LEVEL_MAX = 99
};

enum class GuildJoinType: u8
{
	INVALID = 0,
	PUBLIC = 1,
	APPROVAL = 2,
	PRIVATE = 3
};

enum class GuildHistoryType: u8
{
	MANAGEMENT = 10,
	MISSION = 20,
	ASSET = 30,
	LEVEL = 40,
	GUILDPVP = 50,
	GUILDZONE = 60
};

enum class GuildHistoryEvent: u8
{
	JOIN = 11,
	QUIT = 12,
	KICK = 13,
	ASSIGN = 14,
	DELEGATION = 15,
	TAGCHANGE = 16,
	NICKCHANGE = 17,
	MISSIONCOMPLETE = 21,
	DONATION = 31,
	EMBLEMACQUISITION = 32,
	LEVELUP = 41,
	SKILLACQUISITION = 42,
	SKILLUPGRADE = 43,
	SKILLEXTENSION = 44,
	GUILDPVPPLAY = 51
};

enum class GuildAssetChangeReason: u8
{
	INVALID = 0,
	EVENT = 1,
	REWARD = 2,
	SHOP = 3,
	DONATION = 4
};

bool GuildHistoryTypeOf(GuildHistoryEvent eventType, GuildHistoryType* out);

enum class GuildSkillType: u8
{
	NONE = 0,
	GUILD_MEMBER_MAX_UP = 1,
	STAGE_POINT_LIMIT_UP = 2,
	ARENA_POINT_LIMIT_UP = 3,
	GAIN_GOLD_UP = 4,
	GAIN_XP_UP = 5,
	GUILD_MISSION = 6,
	GUILD_EMBLEM = 7,
	PASSIVE_END = 8,
	LIMITED_START = 20,
	LIMITED_REWARD_SLOT_ADD = 21,
	LIMITED_GAIN_GOLD_UP = 22,
	LIMITED_GAIN_XP_UP = 23,
	LIMITED_END = 24
};

bool GuildSkillIsPassive(GuildSkillType type);
bool GuildSkillIsLimited(GuildSkillType type);

struct GuildSkill
{
	GuildSkillType type = GuildSkillType::NONE;
	i32 level = 0;
	i64 expireAt = 0;
	i32 extensionCount = 0;
};

enum class GuildPointSource: u8
{
	ROLLCALL = 1,
	STAGE = 2,
	ARENA = 3,
	GM = 4
};

struct GuildClass
{
	i32 classId = GUILD_REGULAR_CLASS_ID;
	GuildRankType type = GuildRankType::Default;
	u8 iconIndex = 0;
	WideString name;
	u16 rights = 0;
};

struct GuildMember
{
	AccountUID accountUID = AccountUID::INVALID;
	WideString nickname;
	i32 classId = GUILD_REGULAR_CLASS_ID;
	i64 joinedAt = 0;
	i64 contributedPoint = 0;
	i64 contributedFund = 0;
	i32 pvpWin = 0;
	i32 pvpPlay = 0;
	i32 masterCount = 0;
	i64 lastRollCallDay = 0;
	SocialPeer peer;
};

struct GuildInvitation
{
	AccountUID inviteeUID = AccountUID::INVALID;
	AccountUID inviterUID = AccountUID::INVALID;
	WideString inviteeNickname;
	WideString inviterNickname;
	i64 at = 0;
};

struct GuildJoinRequest
{
	AccountUID candidateUID = AccountUID::INVALID;
	WideString nickname;
	i64 at = 0;
	i32 masterCount = 0;
	SocialPeer peer;
};

struct GuildRow
{
	u32 guildId = 0;
	WideString name;
	WideString tag;
	i32 emblemIndex = 0;
	AccountUID ownerUID = AccountUID::INVALID;
	GuildJoinType joinType = GuildJoinType::APPROVAL;
	u8 interest = 0;
	WideString intro;
	WideString notice;
	i64 guildPoint = 0;
	i32 level = 1;
	i64 fund = 0;
	i32 rp = 0;
	i32 pvpWin = 0;
	i32 pvpDraw = 0;
	i32 pvpLose = 0;
	i64 seasonPoint = 0;
	i64 createdAt = 0;
	i64 dissolveAt = 0;
	eastl::vector<GuildClass> classes;
	eastl::vector<GuildMember> members;
	eastl::vector<GuildInvitation> invitations;
	eastl::vector<GuildJoinRequest> joinRequests;
	eastl::vector<i32> acquiredEmblems;
	eastl::vector<GuildSkill> skills;
	i64 dailyDay = 0;
	i32 dailyStagePoint = 0;
	i32 dailyArenaPoint = 0;
	i32 dailyRollCallCount = 0;
	i32 memberMaxBonus = 0;
	i64 noticeEditedMs = -1;
	i64 introEditedMs = -1;

	bool HasAcquiredEmblem(i32 emblemIndex) const;
	GuildSkill* FindSkill(GuildSkillType type);
	const GuildSkill* FindSkill(GuildSkillType type) const;

	GuildMember* FindMember(AccountUID accountUID);
	const GuildMember* FindMember(AccountUID accountUID) const;
	GuildMember* FindMemberByNickname(const wchar* nickname, i32 len);
	const GuildMember* FindMemberByNickname(const wchar* nickname, i32 len) const;
	GuildClass* FindClass(i32 classId);
	const GuildClass* FindClass(i32 classId) const;
	const GuildClass* FindClassByName(const wchar* name, i32 len) const;
	bool RemoveMember(AccountUID accountUID);
	bool RemoveClass(i32 classId);
	const GuildInvitation* FindInvitation(AccountUID inviteeUID) const;
	bool RemoveInvitation(AccountUID inviteeUID);
	const GuildJoinRequest* FindJoinRequest(AccountUID candidateUID) const;
	const GuildJoinRequest* FindJoinRequestByNickname(const wchar* nickname, i32 len) const;
	bool RemoveJoinRequest(AccountUID candidateUID);
};

enum class GuildRankingType: u8
{
	INVALID = 0,
	GUILDPOINT = 1,
	GUILDRP = 2
};

enum {
	GUILD_RANK_SEASON_NO_MAX = 0xFFFF
};

bool GuildRankingTypeValid(u8 type);

struct GuildRankEntry
{
	u32 guildId = 0;
	i32 rankNo = 0;
	i32 prevRankNo = 0;
	WideString tag;
	WideString name;
	WideString ownerNickname;
	i64 value = 0;
};

struct GuildRankSeason
{
	GuildRankingType type = GuildRankingType::INVALID;
	i32 seasonNo = 0;
	i64 beginAt = 0;
	i64 endAt = 0;
	bool closed = false;
	eastl::vector<GuildRankEntry> entries;
};

struct GuildHistoryEntry
{
	GuildHistoryType historyType = GuildHistoryType::MANAGEMENT;
	GuildHistoryEvent eventType = GuildHistoryEvent::JOIN;
	i64 at = 0;
	WideString strParam1;
	WideString strParam2;
	i32 lParam1 = 0;
	i32 lParam2 = 0;
};

enum class GuildPvpResultType: u8
{
	INVALID = 0,
	WIN = 1,
	DRAW = 2,
	LOSE = 3,
	NOGAME = 4
};

struct GuildPvpOutcome
{
	GuildPvpResultType result = GuildPvpResultType::INVALID;
	i32 rpDelta = 0;
	eastl::vector<AccountUID> members;
	GuildHistoryEntry history;
};

struct GuildCreation
{
	WideString name;
	WideString nameKey;
	WideString tag;
	i32 emblemIndex = 0;
	GuildClass regularClass;
	i64 cost = 0;
	i64 at = 0;
};

WideString GuildNameKey(const wchar* name, i32 len);

struct PlayerProfile
{
	AccountUID accountUID = AccountUID::INVALID;
	u64 storeSeq = 0;
	i64 createdAt = 0;
	i64 lastLoginAt = 0;
	bool firstEntry = false;
	ClassType leaderClass = ClassType::NONE;
	SkinIndex leaderSkin = SkinIndex::DEFAULT;
	eastl::vector<ProfileMaster> masters;
	eastl::vector<ProfileSkin> skins;
	eastl::array<ProfileSettings,PROFILE_SETTINGS_SLOTS> settings;
	i32 tutorialState = TUTORIAL_STATE_TOWN;
	i32 staffType = STAFF_TYPE_NONE;
	i32 accountLevel = ACCOUNT_LEVEL_MIN;
	i64 accountExp = 0;
	eastl::vector<i32> titles;
	eastl::vector<ProfileBadge> badges;
	i32 displayTitle = TITLE_NONE;
	i32 statTitle = TITLE_NONE;
	u8 badgeType = BADGE_TYPE_NONE;
	i64 comradeDay = 0;
	i32 comradeUsed = 0;
	bool renamePending = false;
	WideString renameFrom;
	WideString statusMessage;
	i64 statusMessageAt = 0;
	i64 lastLogoutAt = 0;
	i64 gold = 0;
	i64 ccoin = 0;
	eastl::array<i32,INVENTORY_CONTAINERS> lines = {{ 4, 4, 4, 1 }};
	eastl::vector<ProfileItem> items;
	eastl::vector<ProfileFriend> friends;
	eastl::vector<ProfileContact> requestsIn;
	eastl::vector<ProfileContact> requestsOut;
	eastl::vector<ProfileContact> blocks;
	eastl::vector<ProfileMail> mails;

	ProfileMaster* FindMaster(ClassType classType);
	const ProfileMaster* FindMaster(ClassType classType) const;
	bool OwnsSkin(ClassType classType, SkinIndex skinIndex) const;
	bool OwnsTitle(i32 titleIndex) const;
	const ProfileBadge* FindBadge(i32 badgeType) const;

	static SettingsSaveCheck CheckSettingsSave(i32 settingType, i32 size);
	void SetSettings(i32 settingType, const u8* data, i32 size);
	ErrorType CheckStatusMessage(i32 len, i64 now) const;
	void SetStatusMessage(const wchar* msg, i32 len, i64 now);

	i64 Balance(Currency currency) const;
	bool CanGrant(Currency currency, i64 amount) const;
	bool CanSpend(Currency currency, i64 amount) const;
	void Grant(Currency currency, i64 amount);
	void Spend(Currency currency, i64 amount);

	ProfileItem* FindItem(ItemUID uid);
	const ProfileItem* FindItem(ItemUID uid) const;
	const ProfileItem* ItemAt(InvenType invenType, i32 slot) const;
	bool SlotUsable(InvenType invenType, i32 slot) const;
	i32 FreeSlotCount(i32 container) const;
	bool FindFreeSlot(i32 container, InvenType* outInvenType, i32* outSlot) const;

	ItemCheck CheckAddItem(const ProfileItem& item) const;
	ItemCheck CheckRemoveItem(ItemUID uid, i32 count) const;
	ItemCheck CheckMoveItem(ItemUID uid, InvenType invenType, i32 slot) const;
	void AddItem(const ProfileItem& item);
	void RemoveItem(ItemUID uid, i32 count);
	void MoveItem(ItemUID uid, InvenType invenType, i32 slot);
	void SwapItems(ItemUID uidA, ItemUID uidB);
	void GrowItem(ItemUID uid, i32 count);

	ProfileFriend* FindFriend(AccountUID accountUID);
	const ProfileFriend* FindFriend(AccountUID accountUID) const;
	const ProfileFriend* FindFriendByNickname(const wchar* nickname, i32 len) const;
	const ProfileContact* FindRequestInByNickname(const wchar* nickname, i32 len) const;
	const ProfileContact* FindBlockByNickname(const wchar* nickname, i32 len) const;
	bool IsBlocking(AccountUID accountUID) const;
	bool HasRequestIn(AccountUID accountUID) const;
	bool HasRequestOut(AccountUID accountUID) const;

	void AddFriend(const ProfileFriend& entry);
	bool RemoveFriend(AccountUID accountUID);
	void SetFriendFlag(AccountUID accountUID, FriendFlag flag, bool on);
	void AddRequestIn(const ProfileContact& entry);
	void AddRequestOut(const ProfileContact& entry);
	bool RemoveRequestIn(AccountUID accountUID);
	bool RemoveRequestOut(AccountUID accountUID);
	void AddBlock(const ProfileContact& entry);
	bool RemoveBlock(AccountUID accountUID);

	ProfileMail* FindMail(u64 mailId);
	const ProfileMail* FindMail(u64 mailId) const;
	void AddMail(const ProfileMail& mail);
	bool RemoveMail(u64 mailId);
	i32 MailboxCount(MailBox mailbox) const;
	MailCounts CountMail() const;
};

struct ProfileSeed
{
	struct Skin
	{
		ClassType classType;
		SkinIndex skinIndex;
	};

	bool dev = false;
	ClassType leaderClass = ClassType::NONE;
	i32 tutorialState = TUTORIAL_STATE_TOWN;
	i32 accountLevel = ACCOUNT_LEVEL_MIN;
	eastl::vector<ClassType> masters;
	eastl::vector<Skin> skins;

	struct Item
	{
		ItemDocIndex docIndex;
		i32 count;
		i32 propertyGroup;
		i32 container;
	};

	i64 gold = 0;
	i64 ccoin = 0;
	eastl::array<i32,INVENTORY_CONTAINERS> lines = {{ 4, 4, 4, 1 }};
	eastl::vector<Item> items;
};

bool PlaceSeedItems(const ProfileSeed& seed, ItemUIDAllocator& uids, PlayerProfile* profile, eastl::vector<ProfileItem>* placed);
void SeedProfileInMemory(const ProfileSeed& seed, ItemUIDAllocator& uids, PlayerProfile* profile);

struct GameStoreBackend
{
	virtual ~GameStoreBackend() {}

	virtual bool Open(const char* path) = 0;
	virtual void Close() = 0;

	virtual bool Begin() = 0;
	virtual bool Commit() = 0;
	virtual void Rollback() = 0;

	virtual bool LoadProfile(AccountUID accountUID, i64 now, const ProfileSeed& seed, PlayerProfile* out) = 0;
	virtual bool SetLeader(AccountUID accountUID, ClassType classType, SkinIndex skinIndex) = 0;
	virtual bool SaveSettings(AccountUID accountUID, i32 settingType, const u8* data, i32 size, i64 now) = 0;
	virtual bool SetStatusMessage(AccountUID accountUID, const wchar* msg, i32 len, i64 at) = 0;
	virtual bool SetLastLogout(AccountUID accountUID, i64 at) = 0;
	virtual bool SetTutorialState(AccountUID accountUID, i32 tutorialState) = 0;
	virtual bool SetAccountLevel(AccountUID accountUID, i32 level, i64 exp) = 0;
	virtual bool AddMaster(AccountUID accountUID, ClassType classType, i64 at) = 0;
	virtual bool ReadPlayerCard(AccountUID accountUID, PlayerCard* out) = 0;
	virtual bool AddTitle(AccountUID accountUID, i32 titleIndex, i64 at) = 0;
	virtual bool SetTitles(AccountUID accountUID, i32 displayTitle, i32 statTitle) = 0;
	virtual bool AddBadge(AccountUID accountUID, u8 badgeType, u8 tierLevel, i64 at) = 0;
	virtual bool SetBadge(AccountUID accountUID, u8 badgeType) = 0;
	virtual bool AddSkin(AccountUID accountUID, ClassType classType, SkinIndex skinIndex, i64 at) = 0;
	virtual bool SetMasterSkin(AccountUID accountUID, ClassType classType, SkinIndex skinIndex) = 0;
	virtual bool SetComradeUse(AccountUID accountUID, i64 day, i32 used) = 0;
	virtual bool SetRenamePending(AccountUID accountUID, const WideString& fromNickname, bool* outSet) = 0;
	virtual bool ClearRenamePending(AccountUID accountUID) = 0;

	virtual bool GrantCurrency(AccountUID accountUID, Currency currency, i64 amount, const LedgerNote& note) = 0;
	virtual bool SpendCurrency(AccountUID accountUID, Currency currency, i64 amount, const LedgerNote& note) = 0;
	virtual bool AddItem(AccountUID accountUID, const ProfileItem& item, const LedgerNote& note) = 0;
	virtual bool RemoveItem(AccountUID accountUID, ItemUID uid, i32 count, const LedgerNote& note) = 0;
	virtual bool MoveItem(AccountUID accountUID, ItemUID uid, InvenType invenType, i32 slot, const LedgerNote& note) = 0;
	virtual bool SwapItems(AccountUID accountUID, ItemUID uidA, ItemUID uidB, const LedgerNote& note) = 0;
	virtual bool MergeItems(AccountUID accountUID, ItemUID srcUID, ItemUID dstUID, i32 count, const LedgerNote& note) = 0;
	virtual bool GrowItem(AccountUID accountUID, ItemUID uid, i32 count, const LedgerNote& note) = 0;
	virtual bool SetInventoryLines(AccountUID accountUID, i32 container, i32 lines) = 0;

	virtual bool ReadPeer(AccountUID accountUID, SocialPeer* out) = 0;
	virtual bool AddFriendRequest(AccountUID from, AccountUID to, i64 at, const SocialLimits& limits, ErrorType* out) = 0;
	virtual bool RespondFriendRequest(AccountUID accountUID, AccountUID requester, bool accept, i64 at, const SocialLimits& limits, ErrorType* out) = 0;
	virtual bool RemoveFriend(AccountUID accountUID, AccountUID friendUID, ErrorType* out) = 0;
	virtual bool SetFriendFlag(AccountUID accountUID, AccountUID friendUID, FriendFlag flag, bool on, ErrorType* out) = 0;
	virtual bool AddBlock(AccountUID accountUID, AccountUID blockedUID, i64 at, const SocialLimits& limits, ErrorType* out) = 0;
	virtual bool RemoveBlock(AccountUID accountUID, AccountUID blockedUID, ErrorType* out) = 0;
	virtual bool IsBlocked(AccountUID owner, AccountUID other, bool* out) = 0;

	virtual bool InsertMail(AccountUID owner, i32 inboxCapacity, i64 now, ProfileMail* mail, ErrorType* out) = 0;
	virtual bool MarkMailRead(AccountUID owner, u64 mailId) = 0;
	virtual bool MoveMail(AccountUID owner, u64 mailId, MailBox to, i64 at) = 0;
	virtual bool TakeMailAttachments(AccountUID owner, u64 mailId, const i32* itemSlots, i32 itemSlotCount, i64 money, i64 ccoin, i64 exp, i64 guildFund) = 0;
	virtual bool AddMailReport(AccountUID reporter, u64 mailId, i64 at) = 0;

	virtual bool LoadGuilds(eastl::vector<GuildRow>* out) = 0;
	virtual bool CreateGuild(AccountUID master, const GuildCreation& creation, u32* outGuildId, ErrorType* out) = 0;
	virtual bool SetGuildEmblem(u32 guildId, i32 emblemIndex) = 0;
	virtual bool LeaveGuild(u32 guildId, AccountUID accountUID, i64 at, ErrorType* out) = 0;
	virtual bool SetGuildDissolution(u32 guildId, i64 dissolveAt) = 0;
	virtual bool DissolveGuild(u32 guildId, i64 at) = 0;
	virtual bool AddGuildHistory(u32 guildId, const GuildHistoryEntry& entry, i32 keep) = 0;
	virtual bool LoadGuildHistory(u32 guildId, i32 limit, eastl::vector<GuildHistoryEntry>* out) = 0;
	virtual bool AddGuildInvitation(u32 guildId, AccountUID invitee, AccountUID inviter, i64 at, ErrorType* out) = 0;
	virtual bool RemoveGuildInvitation(u32 guildId, AccountUID invitee) = 0;
	virtual bool AddGuildJoinRequest(u32 guildId, AccountUID candidate, i64 at, ErrorType* out) = 0;
	virtual bool RemoveGuildJoinRequest(u32 guildId, AccountUID candidate) = 0;
	virtual bool ExpireGuildApplications(i64 createdUpTo) = 0;
	virtual bool JoinGuild(u32 guildId, AccountUID accountUID, i64 at, ErrorType* out) = 0;
	virtual bool SetGuildJoinType(u32 guildId, GuildJoinType joinType) = 0;
	virtual bool AddGuildClass(u32 guildId, const GuildClass& guildClass) = 0;
	virtual bool EditGuildClass(u32 guildId, const GuildClass& guildClass) = 0;
	virtual bool DeleteGuildClass(u32 guildId, i32 classId) = 0;
	virtual bool SetGuildMemberClass(u32 guildId, AccountUID accountUID, i32 classId) = 0;
	virtual bool DelegateGuildMaster(u32 guildId, AccountUID formerMaster, AccountUID newMaster, i32 formerMasterClassId) = 0;
	virtual bool SetGuildNotice(u32 guildId, const WideString& notice) = 0;
	virtual bool SetGuildIntro(u32 guildId, const WideString& intro) = 0;
	virtual bool SetGuildInterest(u32 guildId, u8 interest) = 0;
	virtual bool AddGuildEmblem(u32 guildId, i32 emblemIndex, GuildAssetChangeReason reason, i64 at, ErrorType* out) = 0;
	virtual bool DonateToGuild(u32 guildId, AccountUID donor, i64 gold, i64 fund, i64 at, ErrorType* out) = 0;
	virtual bool ChangeGuildFund(u32 guildId, i64 delta, AssetChangeReason reason, AccountUID accountUID, i64 at) = 0;
	virtual bool AddGuildPoints(u32 guildId, AccountUID member, i64 points, GuildPointSource source, i64 day, i32 level) = 0;
	virtual bool ResetGuildRollCall(u32 guildId, AccountUID member, i64 day) = 0;
	virtual bool BuyGuildSkill(u32 guildId, AccountUID buyer, const GuildSkill& skill, i64 cost, i64 at) = 0;
	virtual bool ExtendGuildSkill(u32 guildId, AccountUID buyer, const GuildSkill& skill, i64 cost, i64 at) = 0;
	virtual bool ExpireGuildSkills(i64 now) = 0;
	virtual bool RemoveGuildLimitedSkills(u32 guildId) = 0;
	virtual bool ChangeGuildTag(u32 guildId, const WideString& tag, i64 cost, AccountUID master, i64 at) = 0;
	virtual bool LoadGuildRankSeasons(eastl::vector<GuildRankSeason>* out) = 0;
	virtual bool OpenGuildRankSeason(const GuildRankSeason& season) = 0;
	virtual bool CloseGuildRankSeason(const GuildRankSeason& closed, const GuildRankSeason& next) = 0;
	virtual bool RecordGuildPvpResult(u32 guildId, const GuildPvpOutcome& outcome, i32 historyKeep) = 0;

	ItemUIDAllocator itemUIDs;
};

struct GameStoreOptions
{
	ProfileSeed seed;
	AccountDirectory* directory = nullptr;
	bool assertOnFailure = true;
};

struct ProfileLoaded
{
	u32 tag;
	PlayerProfile profile;
};

typedef eastl::function<bool(GameStoreBackend&)> GameStoreWrite;
typedef eastl::function<bool(GameStoreBackend&, AccountDirectory&)> GameStoreTask;
typedef eastl::function<void(bool ok, u64 seq)> GameStoreTaskDone;

struct GameStore
{
	enum {
		MAX_LOADED_PER_TRANSFER = 128
	};

	typedef eastl::fixed_vector<ProfileLoaded,MAX_LOADED_PER_TRANSFER,false> LoadedList;

	bool Start(GameStoreBackend* backend_, const char* path, const GameStoreOptions& options_);
	void Shutdown();

	void QueueWrite(const char* name, GameStoreWrite write);
	void QueueLoadProfile(u32 tag, AccountUID accountUID);
	void TransferLoaded(LoadedList* out);
	void QueueTask(const char* name, GameStoreTask task, GameStoreTaskDone done);
	i32 RunFinishedTasks();

	i32 FailedJobCount();
	ItemUID AllocateItemUID();
	ItemUIDAllocator& ItemUIDs();
	void TakeLoadedGuilds(eastl::vector<GuildRow>* out);
	void TakeLoadedGuildRankSeasons(eastl::vector<GuildRankSeason>* out);

private:
	enum class JobKind: u8
	{
		WRITE = 0,
		LOAD_PROFILE,
		TASK
	};

	struct Job
	{
		JobKind kind = JobKind::WRITE;
		const char* name = "";
		u64 seq = 0;
		u32 tag = 0;
		AccountUID accountUID = AccountUID::INVALID;
		GameStoreWrite write;
		GameStoreTask task;
		GameStoreTaskDone done;
	};

	struct Finished
	{
		GameStoreTaskDone done;
		bool ok;
		u64 seq;
	};

	GameStoreBackend* backend = nullptr;
	GameStoreOptions options;
	EA::Thread::Thread thread;
	EA::Thread::Semaphore wakeUp{0};
	bool running = false;

	Mutex mutexQueue;
	eastl::deque<Job> queue;
	u64 nextSeq = 1;
	bool stopping = false;

	Mutex mutexLoaded;
	eastl::deque<ProfileLoaded> loaded;
	eastl::deque<Finished> finished;
	i32 failedJobs = 0;
	EA::Thread::ThreadId finishedConsumer = EA::Thread::kThreadIdInvalid;
	eastl::vector<GuildRow> loadedGuilds;
	bool guildsTaken = false;
	eastl::vector<GuildRankSeason> loadedRankSeasons;
	bool rankSeasonsTaken = false;

	static intptr_t ThreadStorage(void* pData);
	void Run();
	void RunJob(const Job& job);
	bool ResolveSocialNicknames(PlayerProfile* profile);
	bool LoadGuildsAtStart();
	void Push(Job&& job);
};
