#pragma once
#include "database.h"
#include "game_store.h"

struct SqliteGameStore: GameStoreBackend
{
	Database db;

	bool Open(const char* path) override;
	void Close() override;

	bool Begin() override;
	bool Commit() override;
	void Rollback() override;

	bool LoadProfile(AccountUID accountUID, i64 now, const ProfileSeed& seed, PlayerProfile* out) override;
	bool SetLeader(AccountUID accountUID, ClassType classType, SkinIndex skinIndex) override;
	bool SaveSettings(AccountUID accountUID, i32 settingType, const u8* data, i32 size, i64 now) override;
	bool SetStatusMessage(AccountUID accountUID, const wchar* msg, i32 len, i64 at) override;
	bool SetLastLogout(AccountUID accountUID, i64 at) override;
	bool SetTutorialState(AccountUID accountUID, i32 tutorialState) override;
	bool SetAccountLevel(AccountUID accountUID, i32 level, i64 exp) override;
	bool AddMaster(AccountUID accountUID, ClassType classType, i64 at) override;
	bool ReadPlayerCard(AccountUID accountUID, PlayerCard* out) override;
	bool AddTitle(AccountUID accountUID, i32 titleIndex, i64 at) override;
	bool SetTitles(AccountUID accountUID, i32 displayTitle, i32 statTitle) override;
	bool AddBadge(AccountUID accountUID, u8 badgeType, u8 tierLevel, i64 at) override;
	bool SetBadge(AccountUID accountUID, u8 badgeType) override;
	bool AddSkin(AccountUID accountUID, ClassType classType, SkinIndex skinIndex, i64 at) override;
	bool SetMasterSkin(AccountUID accountUID, ClassType classType, SkinIndex skinIndex) override;
	bool SetComradeUse(AccountUID accountUID, i64 day, i32 used) override;
	bool SetRenamePending(AccountUID accountUID, const WideString& fromNickname, bool* outSet) override;
	bool ClearRenamePending(AccountUID accountUID) override;

	bool GrantCurrency(AccountUID accountUID, Currency currency, i64 amount, const LedgerNote& note) override;
	bool SpendCurrency(AccountUID accountUID, Currency currency, i64 amount, const LedgerNote& note) override;
	bool AddItem(AccountUID accountUID, const ProfileItem& item, const LedgerNote& note) override;
	bool RemoveItem(AccountUID accountUID, ItemUID uid, i32 count, const LedgerNote& note) override;
	bool MoveItem(AccountUID accountUID, ItemUID uid, InvenType invenType, i32 slot, const LedgerNote& note) override;
	bool SwapItems(AccountUID accountUID, ItemUID uidA, ItemUID uidB, const LedgerNote& note) override;
	bool MergeItems(AccountUID accountUID, ItemUID srcUID, ItemUID dstUID, i32 count, const LedgerNote& note) override;
	bool GrowItem(AccountUID accountUID, ItemUID uid, i32 count, const LedgerNote& note) override;
	bool SetInventoryLines(AccountUID accountUID, i32 container, i32 lines) override;

	bool ReadPeer(AccountUID accountUID, SocialPeer* out) override;
	bool AddFriendRequest(AccountUID from, AccountUID to, i64 at, const SocialLimits& limits, ErrorType* out) override;
	bool RespondFriendRequest(AccountUID accountUID, AccountUID requester, bool accept, i64 at, const SocialLimits& limits, ErrorType* out) override;
	bool RemoveFriend(AccountUID accountUID, AccountUID friendUID, ErrorType* out) override;
	bool SetFriendFlag(AccountUID accountUID, AccountUID friendUID, FriendFlag flag, bool on, ErrorType* out) override;
	bool AddBlock(AccountUID accountUID, AccountUID blockedUID, i64 at, const SocialLimits& limits, ErrorType* out) override;
	bool RemoveBlock(AccountUID accountUID, AccountUID blockedUID, ErrorType* out) override;
	bool IsBlocked(AccountUID owner, AccountUID other, bool* out) override;

	bool InsertMail(AccountUID owner, i32 inboxCapacity, i64 now, ProfileMail* mail, ErrorType* out) override;
	bool MarkMailRead(AccountUID owner, u64 mailId) override;
	bool MoveMail(AccountUID owner, u64 mailId, MailBox to, i64 at) override;
	bool TakeMailAttachments(AccountUID owner, u64 mailId, const i32* itemSlots, i32 itemSlotCount, i64 money, i64 ccoin, i64 exp, i64 guildFund) override;
	bool AddMailReport(AccountUID reporter, u64 mailId, i64 at) override;

	bool LoadGuilds(eastl::vector<GuildRow>* out) override;
	bool CreateGuild(AccountUID master, const GuildCreation& creation, u32* outGuildId, ErrorType* out) override;
	bool SetGuildEmblem(u32 guildId, i32 emblemIndex) override;
	bool LeaveGuild(u32 guildId, AccountUID accountUID, i64 at, ErrorType* out) override;
	bool SetGuildDissolution(u32 guildId, i64 dissolveAt) override;
	bool DissolveGuild(u32 guildId, i64 at) override;
	bool AddGuildHistory(u32 guildId, const GuildHistoryEntry& entry, i32 keep) override;
	bool LoadGuildHistory(u32 guildId, i32 limit, eastl::vector<GuildHistoryEntry>* out) override;
	bool AddGuildInvitation(u32 guildId, AccountUID invitee, AccountUID inviter, i64 at, ErrorType* out) override;
	bool RemoveGuildInvitation(u32 guildId, AccountUID invitee) override;
	bool AddGuildJoinRequest(u32 guildId, AccountUID candidate, i64 at, ErrorType* out) override;
	bool RemoveGuildJoinRequest(u32 guildId, AccountUID candidate) override;
	bool ExpireGuildApplications(i64 createdUpTo) override;
	bool JoinGuild(u32 guildId, AccountUID accountUID, i64 at, ErrorType* out) override;
	bool SetGuildJoinType(u32 guildId, GuildJoinType joinType) override;
	bool AddGuildClass(u32 guildId, const GuildClass& guildClass) override;
	bool EditGuildClass(u32 guildId, const GuildClass& guildClass) override;
	bool DeleteGuildClass(u32 guildId, i32 classId) override;
	bool SetGuildMemberClass(u32 guildId, AccountUID accountUID, i32 classId) override;
	bool DelegateGuildMaster(u32 guildId, AccountUID formerMaster, AccountUID newMaster, i32 formerMasterClassId) override;
	bool SetGuildNotice(u32 guildId, const WideString& notice) override;
	bool SetGuildIntro(u32 guildId, const WideString& intro) override;
	bool SetGuildInterest(u32 guildId, u8 interest) override;
	bool AddGuildEmblem(u32 guildId, i32 emblemIndex, GuildAssetChangeReason reason, i64 at, ErrorType* out) override;
	bool DonateToGuild(u32 guildId, AccountUID donor, i64 gold, i64 fund, i64 at, ErrorType* out) override;
	bool ChangeGuildFund(u32 guildId, i64 delta, AssetChangeReason reason, AccountUID accountUID, i64 at) override;
	bool AddGuildPoints(u32 guildId, AccountUID member, i64 points, GuildPointSource source, i64 day, i32 level) override;
	bool ResetGuildRollCall(u32 guildId, AccountUID member, i64 day) override;
	bool BuyGuildSkill(u32 guildId, AccountUID buyer, const GuildSkill& skill, i64 cost, i64 at) override;
	bool ExtendGuildSkill(u32 guildId, AccountUID buyer, const GuildSkill& skill, i64 cost, i64 at) override;
	bool ExpireGuildSkills(i64 now) override;
	bool RemoveGuildLimitedSkills(u32 guildId) override;
	bool ChangeGuildTag(u32 guildId, const WideString& tag, i64 cost, AccountUID master, i64 at) override;
	bool LoadGuildRankSeasons(eastl::vector<GuildRankSeason>* out) override;
	bool OpenGuildRankSeason(const GuildRankSeason& season) override;
	bool CloseGuildRankSeason(const GuildRankSeason& closed, const GuildRankSeason& next) override;
	bool RecordGuildPvpResult(u32 guildId, const GuildPvpOutcome& outcome, i32 historyKeep) override;

private:
	bool SeedMasters(AccountUID accountUID, i64 now, const ProfileSeed& seed);
	bool LoadMasters(AccountUID accountUID, PlayerProfile* out);
	bool LoadTitles(AccountUID accountUID, PlayerProfile* out);
	bool LoadSettings(AccountUID accountUID, PlayerProfile* out);
	bool SeedWallet(AccountUID accountUID, i64 now, const ProfileSeed& seed, PlayerProfile* out);
	bool LoadWallet(AccountUID accountUID, PlayerProfile* out);
	bool LoadInventory(AccountUID accountUID, PlayerProfile* out);
	bool ChangeCurrency(AccountUID accountUID, Currency currency, i64 delta, const LedgerNote& note);
	bool WriteLedger(AccountUID accountUID, LedgerAsset asset, i64 delta, i64 balance, ItemDocIndex docIndex, ItemUID uid, const LedgerNote& note);
	bool StoredSlotFree(AccountUID accountUID, InvenType invenType, i32 slot, ItemUID except);
	bool StoredSlotUsable(AccountUID accountUID, InvenType invenType, i32 slot);
	bool ReadLastItemSeq(u32* out);
	bool LoadSocial(AccountUID accountUID, PlayerProfile* out);
	bool LoadContacts(const char* sql, AccountUID accountUID, eastl::vector<ProfileContact>* out);
	bool PairExists(const char* sql, AccountUID a, AccountUID b, bool* out);
	bool CountFor(const char* sql, AccountUID accountUID, i64* out);
	bool ExpireMail(AccountUID accountUID, i64 now);
	bool LoadMail(AccountUID accountUID, PlayerProfile* out);
	bool LoadGuildMembers(GuildRow* guild);
	bool LoadGuildClasses(GuildRow* guild);
	bool ActiveGuildExists(u32 guildId, bool* out);
	bool LoadGuildApplications(GuildRow* guild);
	bool LoadGuildEmblems(GuildRow* guild);
	bool LoadGuildSkills(GuildRow* guild);
	bool LoadGuildDaily(GuildRow* guild);
	bool EnsureGuildDaily(u32 guildId, i64 day);
	bool SetGuildText(u32 guildId, const char* sql, const WideString& text, i32 maxLen);
	bool GuildOfAccount(AccountUID accountUID, u32* outGuildId);
	bool RemoveApplicationsOf(AccountUID accountUID);
	bool InsertGuildRankSeason(const GuildRankSeason& season);
};

const i32 GAME_DB_RENAME_VERSION = 12;

bool ReadForcedRename(const char* gameDatabasePath, AccountUID accountUID, const WideString& nickname);

