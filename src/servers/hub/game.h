#pragma once
#include <common/base.h>
#include <common/protocol.h>
#include <common/inner_protocol.h>
#include <common/network.h>
#include <common/utils.h>
#include <EASTL/fixed_list.h>
#include <EASTL/fixed_hash_map.h>
#include <EASTL/deque.h>
#include <EASTL/functional.h>

#include "world.h"
#include "matchmaker_connector.h"
#include "guild.h"
#include "guild_rank.h"

struct ExpGrantPlan;
struct GmCommand;

struct HubGame
{
	enum {
		MAX_PLAYERS = MAX_CLIENTS
	};

	struct SpawnPoint
	{
		vec3 pos, dir;
	};

	struct Player
	{
		const ClientHandle clientHd;
		PartyUID partyUID = PartyUID::INVALID;
		SortieUID sortieUID = SortieUID::INVALID;
		u8 friendState = FRIEND_STATE_ONLINE;
		i64 friendStateAt = 0;
		u64 mailListedUpTo = 0;

		Player(): clientHd(ClientHandle::INVALID) {}

		Player(ClientHandle clientHd_):
			clientHd(clientHd_) {}
	};

	struct Party
	{
		struct Member {
			AccountUID accountUID;
		};

		const PartyUID UID;
		EntrySystemID entry;
		StageType stageType;
		AreaIndex areaIndex = AreaIndex(0);
		StageIndex stageIndex = StageIndex(0);
		MapIndex mapIndex = MapIndex(0);
		bool isQueued = false;

		eastl::fixed_vector<Member,5> memberList; // NOTE: first is leader
		// TODO: do fancy party stuff later on

		Party(PartyUID UID_): UID(UID_) {}
	};

	const ClientLocalMapping* plidMap;
	eastl::array<Account*,MAX_PLAYERS> playerAccountData;

	WorldHub world;
	HubReplication replication;

	eastl::array<ActorUID,MAX_PLAYERS> playerActorUID;
	eastl::fixed_list<Player,MAX_PLAYERS> playerList;
	eastl::array<decltype(playerList)::iterator,MAX_PLAYERS> playerMap;

	hash_map<AccountUID, ClientHandle, MAX_PLAYERS> accountClientHandleMap;

	// NOTE: we use MAX_PLAYERS as base capacity because each player can create their own party
	eastl::fixed_list<Party,MAX_PLAYERS> partyList;
	hash_map<PartyUID, decltype(partyList)::iterator, MAX_PLAYERS> partyMap;
	eastl::array<EntrySystemID,MAX_PLAYERS> pendingPartyEntry;
	eastl::array<StageType,MAX_PLAYERS> pendingPartyStage;

	eastl::fixed_vector<SpawnPoint,128> mapSpawnPoints;

	struct SocialEvent
	{
		u64 seq;
		AccountUID accountUID;
		i64 at;
		eastl::function<void(Account&)> apply;
	};

	typedef eastl::function<void(Account&)> SocialApply;
	typedef eastl::function<void(Account&, ClientHandle)> SocialNotify;

	SocialLimits socialLimits;
	i64 friendStateIntervalSec = 10;
	eastl::deque<SocialEvent> socialEvents;

	i32 mailCapacity = 50;
	i64 mailExpireSec = 0;
	i64 mailSweepIntervalSec = 60;
	i64 nextMailSweepAt = 0;

	struct PendingKick
	{
		AccountUID accountUID;
		i64 at;
	};
	eastl::vector<PendingKick> pendingKicks;

	GuildRegistry guilds;
	i64 guildSweepIntervalSec = 10;
	i64 nextGuildSweepAt = 0;
	GuildRankBook guildRanks;
	eastl::array<GuildLiveRanking,2> guildLiveRankings;

	Time localTime;
	MatchmakerConnector* matchmaker;

	void Init(Server* server_, const ClientLocalMapping* plidMap_);
	void Update(Time localTime_);

	ErrorType JukeboxQueueSong(i32 userID, SongID songID);
	void DevJukeboxQueueSong(i32 userID, SongID songID);

	bool LoadMap();

	void OnPlayerConnect(ClientHandle clientHd, Account* accountData);
	void OnPlayerDisconnect(ClientHandle clientHd);
	void OnPlayerGetCharacterInfo(ClientHandle clientHd, ActorUID actorUID);
	void OnPlayerUpdatePosition(ClientHandle clientHd, ActorUID characterActorUID, const vec3& pos, const vec3& dir, const vec3& eye, f32 rotate, f32 speed, ActionStateID state, i32 actionID);
	void OnPlayerChatMessage(ClientHandle clientHd, i32 chatType, const wchar* msg, i32 msglen);
	void OnPlayerChatWhisper(ClientHandle clientHd, const wchar* destNick, const wchar* msg);
	void OnPlayerGmCommand(ClientHandle clientHd, const wchar* text, i32 len);
	void OnPlayerEnterCity(ClientHandle clientHd);
	void OnPlayerTierRecord(ClientHandle clientHd);
	void OnPlayerSetLeaderCharacter(ClientHandle clientHd, LocalActorID characterID, SkinIndex skinIndex);
	void SpawnLeader(ClientHandle clientHd, ClassType classType, SkinIndex skinIndex);
	void OnPlayerCharacterUnlock(ClientHandle clientHd, u32 characterDocIndex, u8 payType);
	void OnPlayerNpCharacterUnlock(ClientHandle clientHd, u32 goodsId, u32 characterDocIndex);
	void LookupUserInfo(ClientHandle clientHd, const wchar* nickname, i32 len, bool leaderInfo);
	void OnPlayerGetUserInfo(ClientHandle clientHd, const wchar* nickname, i32 len);
	void OnPlayerFriendRequestLeaderInfo(ClientHandle clientHd, const wchar* nickname, i32 len);
	void UpdateShownTitle(ClientHandle clientHd, const char* why);
	void OnPlayerTitleSelect(ClientHandle clientHd, i32 displayTitle, i32 statTitle);
	void OnPlayerSelectBadge(ClientHandle clientHd, u8 badgeType);
	bool GrantTitle(ClientHandle clientHd, i32 titleIndex, const char* source);
	bool GrantBadge(ClientHandle clientHd, u8 badgeType, u8 tierLevel, const char* source);
	void RunTitleGmCommand(ClientHandle clientHd, const GmCommand& cmd);
	void OnPlayerSelectSkin(ClientHandle clientHd, ClassType classType, SkinIndex skinIndex);
	void OnPlayerSkinUnlock(ClientHandle clientHd, ClassType classType, SkinIndex skinIndex);
	void OnPlayerNpSkinUnlock(ClientHandle clientHd, ClassType classType, SkinIndex skinIndex);
	void SendComradeInfo(ClientHandle clientHd, const PlayerProfile& profile);
	bool UseComrade(ClientHandle clientHd, const char* source);
	void SendRecommendedFriends(ClientHandle clientHd);
	void FriendsOnLeaderChange(const Account& account);
	ErrorType NicknameChangeAllowed(const Account& account, const wchar* nickname, i32 len) const;
	void OnPlayerCheckNickname(ClientHandle clientHd, const wchar* nickname, i32 len);
	void OnPlayerSetNickname(ClientHandle clientHd, const wchar* nickname, i32 len);
	void ForceNicknameChange(ClientHandle clientHd, const wchar* nickname, i32 len);
	void RunPendingKicks(i64 now);
	void CompleteNicknameChange(ClientHandle clientHd, Account& account);
	void RunSocialGmCommand(ClientHandle clientHd, const GmCommand& cmd);
	void OnPlayerSaveSettings(ClientHandle clientHd, u8 settingType, const u8* data, i32 size);
	void OnPlayerCommunityStatusMessage(ClientHandle clientHd, const wchar* msg, i32 len);
	void OnPlayerItemDelete(ClientHandle clientHd, InvenType invenType, ItemUID uid, u32 count);
	void OnPlayerWarehouseItemChange(ClientHandle clientHd, ItemUID uid, i32 srcInvenType, i32 dstInvenType, u32 dstSlot, i32 count);
	void OnPlayerInventoryExpand(ClientHandle clientHd, u32 invenTab);
	void OnPlayerInventoryRearrange(ClientHandle clientHd, u32 invenTab);
	void OnPlayerWarehouseRearrange(ClientHandle clientHd);
	void RearrangeContainer(ClientHandle clientHd, Account* account, i32 container);
	void OnPlayerRequestShopItemList(ClientHandle clientHd, u32 creatureDocIndex);
	void OnPlayerBuyShopItem(ClientHandle clientHd, LocalActorID npcActorID, ItemDocIndex docIndex, u32 count);
	void OnPlayerSellShopItem(ClientHandle clientHd, LocalActorID npcActorID, const Cl::CQ_SellShopItem::Entry* entries, i32 count);
	i32 ShopOfNpcActor(ClientHandle clientHd, LocalActorID npcActorID);
	void WarehouseDropOnItem(ClientHandle clientHd, Account* account, ItemUID uid, ItemUID occupantUID, i32 count);
	void OnPlayerItemTrade(ClientHandle clientHd, LocalActorID traderActorID, u32 tradeItemID, u8 count);
	void OnPlayerWarehouseExpand(ClientHandle clientHd);
	void OnPlayerItemChange(ClientHandle clientHd, ItemUID uid, u32 dstSlot);
	void OnPlayerItemMerge(ClientHandle clientHd, ItemUID srcUID, ItemUID dstUID, u32 remainder);
	void OnPlayerFriendRequest(ClientHandle clientHd, const wchar* nickname, i32 len);
	void OnPlayerFriendRespond(ClientHandle clientHd, const wchar* nickname, i32 len, bool accept);
	void OnPlayerFriendRemove(ClientHandle clientHd, const wchar* nickname, i32 len);
	void OnPlayerFriendFlag(ClientHandle clientHd, const wchar* nickname, i32 len, FriendFlag flag, bool on);
	void OnPlayerBlockAdd(ClientHandle clientHd, const wchar* nickname, i32 len);
	void OnPlayerBlockRemove(ClientHandle clientHd, const wchar* nickname, i32 len);
	void OnPlayerFriendStateChange(ClientHandle clientHd, u32 state);
	void OnPlayerMailShowList(ClientHandle clientHd, u8 mailboxType);
	void OnPlayerMailWrite(ClientHandle clientHd, const wchar* nickname, i32 nicknameLen, const wchar* subject, i32 subjectLen, const wchar* content, i32 contentLen);
	void OnPlayerMailRead(ClientHandle clientHd, u64 mailId);
	void OnPlayerMailGetAttachment(ClientHandle clientHd, const u64* mailIds, i32 count);
	void OnPlayerMailMove(ClientHandle clientHd, u8 moveType, const u64* mailIds, i32 count);
	void OnPlayerMailGetNewMail(ClientHandle clientHd);
	void OnPlayerMailReportSpam(ClientHandle clientHd, const wchar* senderNickname, i32 senderNicknameLen, u64 mailId);
	void OnPlayerSyncActionState(ClientHandle clientHd, ActorUID actorUID, ActionStateID state, i32 param1, i32 param2, f32 rotate, f32 upperRotate);
	void OnPlayerJukeboxQueueSong(ClientHandle clientHd, SongID songID);
	void OnPlayerReadyToLoad(ClientHandle clientHd);
	void SkipTutorialToTown(ClientHandle clientHd);
	void OnCreateParty(ClientHandle clientHd, EntrySystemID entry, StageType stageType);
	void OnEnqueueGame(ClientHandle clientHd);
	void OnSortieRoomFound(ClientHandle clientHd, SortieUID sortieID);
	void OnSortieRoomConfirm(ClientHandle clientHd, bool confirm);

	void MmOnPartyCreated(PartyUID partyUID, AccountUID leader);
	void MmOnPartyEnqueued(PartyUID partyUID);
	void MmOnMatchFound(const In::MN_MatchingPartyFound& matchingParty);

	bool ParseChatCommand(ClientHandle clientHd, const wchar* msg, const i32 len);
	void SendDbgMsg(ClientHandle clientHd, const wchar* msg);

	void SpawnNPC(CreatureIndex docID, i32 localID, const vec3& pos, const vec3& dir);

	Account* FindOnlineAccount(AccountUID accountUID, ClientHandle* outClientHd);
	Player* FindPlayer(ClientHandle clientHd);
	u8 PresenceOf(AccountUID accountUID);
	FriendWire MakeFriendWire(const ProfileFriend& entry);
	void BuildSocialWire(const PlayerProfile& profile, SocialWire* out);
	void ApplySocial(u64 seq, AccountUID accountUID, SocialApply apply, SocialNotify notify);
	void ReplaySocialEvents(Account& account);
	void PruneSocialEvents(i64 now);
	void FriendsOnConnect(ClientHandle clientHd, Account& account);
	void FriendsOnDisconnect(Account& account);
	void BroadcastFriendState(const Account& account, u8 state, i64 at);
	void BroadcastStatusMessage(const Account& account);
	bool SendSystemMail(const WideString& recipientNickname, const ProfileMail& draft, AccountUID replyTo);
	void SweepExpiredMail(i64 now);
	bool ParseMailCommand(ClientHandle clientHd, const wchar* args, i32 len);
	void SendOwnAccountLevel(ClientHandle clientHd, bool isLevelUp);
	void BroadcastAccountLevel(const Account& account);
	void ApplyAccountLevelPlan(ClientHandle clientHd, const ExpGrantPlan& plan, const char* source);
	void NotifyAccountLevelPlan(ClientHandle clientHd, const ExpGrantPlan& plan, const char* source);
	void GrantAccountExp(ClientHandle clientHd, i64 amount, const char* source);
	void SetAccountLevel(ClientHandle clientHd, i64 level, i64 exp, const char* source);
	bool ParseLevelDevCommand(ClientHandle clientHd, const wchar* msg, i32 len);
	void RunLevelGmCommand(ClientHandle clientHd, const GmCommand& cmd);
	GuildLoginWire GuildOnConnect(Account& account);
	void GuildAfterConnect(Account& account);
	void GuildOnDisconnect(Account& account);
	void OnPlayerGuildCreate(ClientHandle clientHd, const wchar* name, i32 nameLen, const wchar* tag, i32 tagLen);
	void OnPlayerGuildSetEmblem(ClientHandle clientHd, i32 emblemIndex);
	void OnPlayerGuildGetProfile(ClientHandle clientHd);
	void OnPlayerGuildGetMemberList(ClientHandle clientHd);
	void OnPlayerGuildGetMemberStatus(ClientHandle clientHd);
	void OnPlayerGuildGetPublicProfile(ClientHandle clientHd, const wchar* name, i32 len);
	void OnPlayerGuildGetPublicProfileFromUser(ClientHandle clientHd, const wchar* nickname, i32 len);
	void OnPlayerGuildGetInvitations(ClientHandle clientHd);
	void OnPlayerGuildGetHistory(ClientHandle clientHd);
	void OnPlayerGuildQuit(ClientHandle clientHd);
	void OnPlayerGuildDissolve(ClientHandle clientHd);
	void OnPlayerGuildCancelDissolve(ClientHandle clientHd);
	void SweepGuildDissolutions(i64 now);
	void DissolveGuildNow(u32 guildId, AccountUID quitter, const char* why);
	GuildProfileWire MakeGuildProfileWire(const GuildRow& guild);
	GuildMemberWire MakeGuildMemberWire(const GuildMember& member);
	void SetPlayerGuildTag(AccountUID accountUID, const WideString& tag);
	void RunGuildGmCommand(ClientHandle clientHd, const GmCommand& cmd);
	Account* GuildActor(ClientHandle clientHd);
	void SendToGuild(const GuildRow& guild, AccountUID except, const eastl::function<void(ClientHandle)>& send);
	void BroadcastGuildStatus(const GuildRow& guild);
	GuildMember JoiningGuildMember(AccountUID accountUID, const WideString& nickname, i32 masterCount, const SocialPeer& peer, i64 at);
	void AddGuildMember(u32 guildId, const GuildMember& member, const char* how);
	void SweepGuildApplications(i64 now);
	void OnPlayerGuildInvite(ClientHandle clientHd, const wchar* nickname, i32 len);
	void OnPlayerGuildRespondInvitation(ClientHandle clientHd, const wchar* guildName, i32 len, bool accept);
	void OnPlayerGuildJoin(ClientHandle clientHd, const wchar* guildName, i32 len);
	void OnPlayerGuildGetJoinRequests(ClientHandle clientHd);
	void OnPlayerGuildRespondJoinRequest(ClientHandle clientHd, const wchar* nickname, i32 len, bool accept);
	void OnPlayerGuildKick(ClientHandle clientHd, const wchar* nickname, i32 len);
	void OnPlayerGuildSetJoinType(ClientHandle clientHd, u8 joinType);
	void OnPlayerGuildCreateClass(ClientHandle clientHd, u8 iconIndex, const wchar* name, i32 len, const u8* rightBytes);
	void OnPlayerGuildEditClass(ClientHandle clientHd, i32 classId, u8 iconIndex, const wchar* name, i32 len, const u8* rightBytes);
	void OnPlayerGuildDeleteClass(ClientHandle clientHd, i32 classId);
	void OnPlayerGuildAssignClass(ClientHandle clientHd, const wchar* nickname, i32 len, i32 oldClassId, i32 newClassId);
	void OnPlayerGuildDelegateMaster(ClientHandle clientHd, const wchar* nickname, i32 len);
	void OnPlayerGuildEditNotice(ClientHandle clientHd, const wchar* notice, i32 len);
	void OnPlayerGuildEditIntro(ClientHandle clientHd, const wchar* intro, i32 len);
	void OnPlayerGuildSetInterest(ClientHandle clientHd, const u8* interestBytes);
	void OnPlayerGuildChat(ClientHandle clientHd, const wchar* msg, i32 len);
	void SendGuildEmblemList(ClientHandle clientHd, const GuildRow& guild);
	void GrantGuildEmblem(ClientHandle clientHd, i32 emblemIndex);
	void AddGuildHistorySamples(ClientHandle clientHd);
	void GuildOnLeaderChange(const Account& account);
	void SendGuildPointAndFundToMembers(const GuildRow& guild);
	void SendGuildConstraintToMembers(const GuildRow& guild);
	void SendGuildSkillsToMembers(const GuildRow& guild);
	bool GuildRollCallDue(const GuildRow& guild, AccountUID accountUID, i64 now);
	i64 AddGuildPoints(u32 guildId, AccountUID memberUID, i64 points, GuildPointSource source);
	void GuildLevelUp(GuildRow* guild, i32 prevLevel);
	void GuildRollCall(Account& account);
	void OnPlayerGuildDonate(ClientHandle clientHd, i64 gold);
	void OnPlayerGuildBuySkill(ClientHandle clientHd, u8 type, u8 currentLevel, u8 level);
	void OnPlayerGuildExtendSkill(ClientHandle clientHd, u8 type, u16 extensionCount, u8 level);
	void OnPlayerGuildEditTag(ClientHandle clientHd, const wchar* tag, i32 len);
	void SweepGuildSkills(i64 now);
	void RunGuildGrowthGmCommand(ClientHandle clientHd, i64 sub, i64 amount);
	void InitGuildRankSeasons(i64 now);
	bool GuildRankingServed(u8 rankingType) const;
	const GuildLiveRanking& LiveGuildRanking(GuildRankingType type, i64 now);
	GuildSearchWire MakeGuildSearchWire(const GuildRow& guild) const;
	void OnPlayerGuildGetRankSeasons(ClientHandle clientHd, u8 rankingType);
	void OnPlayerGuildGetRankList(ClientHandle clientHd, u8 rankingType, u16 seasonNo, u32 pageNo, u8 rowsPerPage);
	void OnPlayerGuildGetRank(ClientHandle clientHd, u8 rankingType, u16 seasonNo, const wchar* guildName, i32 len);
	void OnPlayerGuildGetRankRewards(ClientHandle clientHd, u8 rankingType);
	void OnPlayerGuildGetRecommended(ClientHandle clientHd, u8 requestedCount);
	void OnPlayerGuildSearch(ClientHandle clientHd, const GuildSearchRequest& req);
	void SweepGuildRankSeasons(i64 now);
	void CloseGuildRankSeason(GuildRankingType type, i64 now, const char* why);
	void RunGuildRankGmCommand(ClientHandle clientHd, i64 rankingType);
	void GrantMailGuildFund(ClientHandle clientHd, const Account& account, u32 guildId, i64 fund, u64 mailId);
	i32 GuildRpRankNo(const GuildRow& guild);
	void OnPlayerGuildGetPlayingPvpList(ClientHandle clientHd, u16 pageNo, u8 rowsPerPage);
	void OnPlayerGuildWatchPvp(ClientHandle clientHd, u32 instanceId);
	bool IsGuildPvpEntry(EntrySystemID entry) const;
	bool RecordGuildPvpResult(u32 guildId, GuildPvpResultType result, const WideString& opponentName, const eastl::vector<AccountUID>& players);
	void RunGuildPvpGmCommand(ClientHandle clientHd, i64 result);
};

SocialPeer PeerOf(const Account& account);
GuildHistoryEntry GuildManagementEntry(GuildHistoryEvent eventType, const WideString& nickname, i64 at);
void RefreshGuildMemberSnapshot(GuildMember* member, const Account& account);
u32 LeaderCreatureIndex(ClassType classType);
void ApplyShownTitle(const PlayerProfile& profile, WorldHub::ActorPlayer* actor);
bool RenamerItemLoad(const wchar* dataDir);
ItemDocIndex RenamerItem();
i64 HubServerDay(i64 now);
void RollComradeDay(PlayerProfile* profile, i64 day);
i64 FriendWireTime(i64 unixTime);
