#pragma once
#include <common/network.h>
#include <common/vector_math.h>
#include <common/utils.h>
#include <common/protocol.h>
#include <common/inner_protocol.h>
#include <common/packet_serialize.h>
#include <EASTL/array.h>
#include <EASTL/fixed_vector.h>
#include <EASTL/fixed_set.h>
#include <EASTL/fixed_map.h>
#include <EASTL/fixed_list.h>
#include <mxm/core.h>
#include <storage/game_store.h>
#include <mxm/item_content.h>
#include "guild.h"

struct Account;

struct FriendWire
{
	WideString nickname;
	u32 leaderCreatureIndex = 0;
	u8 state = FRIEND_STATE_OFFLINE;
	u16 level = ACCOUNT_LEVEL_MIN;
	u8 isFavorite = 0;
	u8 isComrade = 0;
	i64 lastLogoutDate = 0;
};

struct RequestWire
{
	WideString nickname;
	u32 leaderCreatureIndex = 0;
};

struct UserInfoWire
{
	WideString nickname;
	WideString statusMessage;
	i32 level = ACCOUNT_LEVEL_MIN;
	ClassType leaderClass = ClassType::NONE;
	SkinIndex leaderSkin = SkinIndex::DEFAULT;
};

struct FriendCandidateWire
{
	WideString nickname;
	u32 leaderCreatureIndex = 0;
};

struct SocialWire
{
	eastl::vector<FriendWire> friends;
	eastl::vector<RequestWire> requests;
	eastl::vector<WideString> blocks;
};

struct GuildMemberWire
{
	WideString nickname;
	i32 membershipId = GUILD_REGULAR_CLASS_ID;
	u16 level = ACCOUNT_LEVEL_MIN;
	u16 leaderClassType = 0;
	u16 masterCount = 0;
	i32 achievementScore = 0;
	i32 contributedGuildPoint = 0;
	i32 contributedGuildFund = 0;
	u16 guildPvpWin = 0;
	u16 guildPvpPlay = 0;
	i64 lastLogoutDate = 0;
};

struct GuildProfileWire
{
	u8 level = 1;
	u8 memberMax = 0;
	WideString ownerNickname;
	i32 curDailyStageGuildPoint = 0;
	i32 maxDailyStageGuildPoint = 0;
	i32 curDailyArenaGuildPoint = 0;
	i32 maxDailyArenaGuildPoint = 0;
	u8 todayRollCallCount = 0;
	i32 rpRankNo = -1;
};

struct GuildSearchWire
{
	WideString name;
	WideString tag;
	i32 emblemIndex = 0;
	u8 level = 1;
	u8 joinType = 0;
	u8 memberNum = 0;
	u8 memberMax = 0;
	u8 interest = 0;
};

struct GuildInvitationWire
{
	WideString guildName;
	WideString inviterNickname;
};

struct GuildLoginWire
{
	bool inGuild = false;
	WideString tag;
	i64 dissolutionDate = 0;
	bool firstTodayRollCall = false;
	eastl::vector<GuildStatusRow> statuses;
};

struct MatchingParty
{
	struct Player
	{
		WideString& name;
		u8 userID;
		u8 team;
		u8 isBot;
		// TODO: more useful stuff
	};

	SortieUID sortieUID;
	eastl::fixed_vector<Player,16,false> players;
};

struct HubReplication
{
	enum class ActorType: i32
	{
		INVALID = 0,
		PLAYER = 1,
		NPC = 2,
		JUKEBOX = 3,
	};

	template<ActorType TYPE_>
	struct Actor
	{
		ActorUID actorUID;
		CreatureIndex docID;
		vec3 pos;
		vec3 dir;

		inline ActorType Type() const { return TYPE_; }
	};

	struct ActorPlayer: Actor<ActorType::PLAYER>
	{
		ActorUID parentActorUID;
		vec3 eye;
		f32 rotate;
		f32 upperRotate;
		f32 speed;
		ClassType classType;
		SkinIndex skinIndex;

		WideString name;
		WideString guildTag;
		i32 accountLevel;
		i64 accountExp;
		i32 displayTitle = TITLE_NONE;
		i32 statTitle = TITLE_NONE;
		u8 badgeType = BADGE_TYPE_NONE;
		u8 badgeTierLevel = 0;
		i32 weaponID;
		i32 additionnalOverHeatGauge;
		i32 additionnalOverHeatGaugeRatio;
		u8 playerStateInTown;
		eastl::fixed_vector<u8,16> matchingGameModes;

		ActionStateID actionState;
		i32 spawnAnim = 0;
		i32 ownerID = 0;
		u8 dirToNearPC = 0;
		i32 wanderDist = -1;
		i32 tagID = -1;
		i32 faction = 0;
		i32 seed = 0;

		i32 actionParam1;
		i32 actionParam2;
	};

	struct ActorNpc: Actor<ActorType::NPC>
	{
		i32 type;
		i32 localID;
		i32 faction;
		i32 spawnAnim = 0;
		i32 ownerID = 0;
		u8 dirToNearPC = 0;
		i32 wanderDist = -1;
		i32 tagID = -1;
		ActionStateID actionState = ActionStateID::INVALID;
		i32 seed = 0;

	};

	struct ActorJukebox: Actor<ActorType::JUKEBOX>
	{
		struct Track
		{
			SongID songID;
			WideString requesterNick;
		};

		i32 localID;
		i32 spawnAnim = 0;
		i32 ownerID = 0;
		u8 dirToNearPC = 0;
		i32 wanderDist = -1;
		i32 tagID = -1;
		i32 faction = -1;
		ActionStateID actionState = ActionStateID::INVALID;
		i32 seed = 0;
		i32 type = 1;



		i32 playPosition;
		Time playStartTime; // identifier
		Track currentSong;
		eastl::fixed_vector<Track,JUKEBOX_MAX_TRACKS,false> tracks;

		ActorJukebox() {
			actorUID = ActorUID::INVALID;
		}
	};

	struct Party
	{
		u32 UID;
		ClientHandle leader;
		EntrySystemID entry;
		StageType stageType;
		// TODO: do fancy party stuff later on
	};

	struct Frame
	{
		struct Transform
		{
			vec3 pos;
			vec3 dir;
			vec3 eye;
			f32 rotate;
			f32 speed;

			bool HasNotChanged(const Transform& other) const;
		};

		struct ActionState
		{
			ActionStateID actionState;
			i32 actionParam1;
			i32 actionParam2;
			f32 rotate;
			f32 upperRotate;

			bool HasNotChanged(const ActionState& other) const;
		};

		// TODO: replace fixed_map with fixed_hash_map
		eastl::fixed_list<ActorPlayer,2048,true> playerList;
		eastl::fixed_list<ActorNpc,2048,true> npcList;
		eastl::fixed_map<ActorUID,decltype(playerList)::iterator,2048,true> playerMap;
		eastl::fixed_map<ActorUID,decltype(npcList)::iterator,2048,true> npcMap;

		eastl::fixed_set<ActorUID,2048> actorUIDSet;
		eastl::fixed_map<ActorUID,ActorType,2048,true> actorType;

		eastl::fixed_map<ActorUID,Transform,2048> transformMap;
		eastl::fixed_map<ActorUID,ActionState,2048> actionStateMap;

		ActorJukebox jukebox;

		void Clear();
	};

	enum class PlayerState: u8 {
		DISCONNECTED=0,
		CONNECTED=1,
		IN_GAME=2,
	};

	struct PlayerLocalInfo
	{
		eastl::fixed_map<ActorUID,LocalActorID,2048> localActorIDMap;
		eastl::fixed_set<ActorUID,2048> actorUIDSet;
		LocalActorID nextPlayerLocalActorID;
		LocalActorID nextNpcLocalActorID;
		LocalActorID nextMonsterLocalActorID;
		bool isFirstLoad;

		void Reset();
	};

	Server* server;
	Frame frames[2];
	Frame* frameCur;
	Frame* framePrev;

	// TODO: we propably do not need to store every possible client data here
	// Use a fixed_vector?

	const ClientLocalMapping* plidMap;

	eastl::array<ClientHandle,MAX_CLIENTS> playerClientHd;
	eastl::array<PlayerState,MAX_CLIENTS> playerState;
	eastl::array<PlayerLocalInfo,MAX_CLIENTS> playerLocalInfo;

	void Init(Server* server_);

	void FrameEnd();
	void FramePushPlayerActor(const ActorPlayer& actor);
	void FramePushNpcActor(const ActorNpc& actor);
	void FramePushJukebox(const ActorJukebox& actor);

	void OnPlayerConnect(ClientHandle clientHd);
	void SendLoadLobby(ClientHandle clientHd, MapIndex stageIndex, i32 achievementScore);
	void SetPlayerAsInGame(ClientHandle clientHd);
	void SendCharacterInfo(ClientHandle clientHd, ActorUID actorUID, CreatureIndex docID, ClassType classType, i32 health, i32 healthMax);
	void SendPlayerSetLeaderMaster(ClientHandle clientHd, ActorUID masterActorUID, ClassType classType, SkinIndex skinIndex);
	void SendSetLeaderRefused(ClientHandle clientHd, ErrorType error, ClassType currentClass, SkinIndex currentSkin);

	void SendChatMessageToAll(const wchar* senderName, u8 senderStaffType, i32 chatType, const wchar* msg, i32 msgLen);
	void SendChatMessageToClient(ClientHandle toClientID, const wchar* senderName, i32 chatType, const wchar* msg, i32 msgLen = -1);
	void SendChatWhisperConfirmToClient(ClientHandle senderClientHd, const wchar* destNick, const wchar* msg, ErrorType retval);
	void SendChatWhisperToClient(ClientHandle destClientHd, const wchar* senderName, u8 senderStaffType, const wchar* msg);

	void SendDoConnectChannel(ClientHandle clientHd, const wchar* nickname, const i32 ip[4], u16 port);
	void SendSoloMasterPickStart(ClientHandle clientHd, UserID userID);
	void SendAccountInfo(ClientHandle clientHd, const Account& account);
	void SendAccountDataLobby(ClientHandle clientHd, const Account& account, const SocialWire& social, const GuildLoginWire& guild);
	void SendProfileCharacters(ClientHandle clientHd, const PlayerProfile& profile);
	void SendProfileCharacterSkins(ClientHandle clientHd, const PlayerProfile& profile);
	void SendCharacterUnlockResult(ClientHandle clientHd, ErrorType result, u32 characterDocIndex);
	void SendGetUserInfoResult(ClientHandle clientHd, ErrorType result, const UserInfoWire& info);
	void SendFriendRequestLeaderInfoResult(ClientHandle clientHd, ErrorType result, const UserInfoWire& info);
	void SendProfileTitles(ClientHandle clientHd, const PlayerProfile& profile);
	void SendTitleSelectResult(ClientHandle clientHd, ErrorType result, i32 displayTitle, i32 statTitle);
	void SendTitleAdd(ClientHandle clientHd, i32 titleIndex);
	void SendSelectBadge(ClientHandle clientHd, u8 badgeType);
	void SendAchievementScore(ClientHandle clientHd, i32 achievementScore);
	void SendTierRecord(ClientHandle clientHd, const PlayerProfile& profile);
	void SendCharacterSkinSelectResult(ClientHandle clientHd, ErrorType result, ClassType classType, SkinIndex skinIndex);
	void SendCharacterSkinUnlock(ClientHandle clientHd, ErrorType result, ClassType classType, SkinIndex skinIndex);
	void SendPveComradeInfo(ClientHandle clientHd, i32 available, i32 max);
	void SendRecommendedFriends(ClientHandle clientHd, const eastl::vector<FriendCandidateWire>& candidates);
	void SendFriendLeaderChanged(ClientHandle clientHd, const WideString& nickname, u32 creatureIndex);
	void SendFriendNicknameChanged(ClientHandle clientHd, const WideString& oldNickname, const WideString& newNickname);
	void SendGuildMemberNicknameChanged(ClientHandle clientHd, const WideString& oldNickname, const WideString& newNickname);
	void SendDisconnectReason(ClientHandle clientHd, Sv::DisconnectReason reason);
	void SendMyGuild(ClientHandle clientHd, const WideString& tag, i64 dissolutionDate, bool firstTodayRollCall);
	void SendGuildCreateResult(ClientHandle clientHd, ErrorType result, const WideString& name, const WideString& tag);
	void SendGuildDissolveResult(ClientHandle clientHd, ErrorType result, i64 dissolutionDate);
	void SendGuildCancelDissolutionResult(ClientHandle clientHd, ErrorType result);
	void SendGuildQuitResult(ClientHandle clientHd, ErrorType result);
	void SendGuildMemberQuit(ClientHandle clientHd, const WideString& nickname, bool kickedOut);
	void SendGuildEmblemResult(ClientHandle clientHd, ErrorType result, i32 emblemIndex);
	void SendGuildEmblemChanged(ClientHandle clientHd, i32 emblemIndex);
	void SendGuildProfile(ClientHandle clientHd, ErrorType result, const GuildRow* guild, const GuildProfileWire& extra);
	void SendGuildMemberList(ClientHandle clientHd, ErrorType result, const eastl::vector<GuildMemberWire>& members);
	void SendGuildMemberStatus(ClientHandle clientHd, const eastl::vector<GuildStatusRow>& statuses);
	void SendGuildPublicProfile(ClientHandle clientHd, ErrorType result, const GuildRow* guild, const GuildProfileWire& extra);
	void SendGuildPublicProfileFromUser(ClientHandle clientHd, ErrorType result, const GuildRow* guild, const GuildProfileWire& extra, const WideString& memberNickname);
	void SendGuildInvitationList(ClientHandle clientHd, ErrorType result, const eastl::vector<GuildInvitationWire>& invitations);
	void SendGuildInviteResult(ClientHandle clientHd, ErrorType result, const WideString& inviteeNickname);
	void SendGuildInvitation(ClientHandle clientHd, const WideString& guildName, const WideString& inviterNickname);
	void SendGuildRespondInvitationResult(ClientHandle clientHd, ErrorType result, bool accept, const WideString& guildName, const WideString& guildTag);
	void SendGuildJoinResult(ClientHandle clientHd, ErrorType result, const WideString& guildName, GuildJoinType joinType);
	void SendGuildJoinRequestList(ClientHandle clientHd, ErrorType result, const eastl::vector<GuildMemberWire>& candidates);
	void SendGuildRespondJoinRequestResult(ClientHandle clientHd, ErrorType result, bool approve, const GuildMemberWire& candidate);
	void SendGuildJoinApproval(ClientHandle clientHd, const WideString& guildName, const WideString& guildTag);
	void SendGuildMemberJoin(ClientHandle clientHd, const GuildMemberWire& member);
	void SendGuildKickResult(ClientHandle clientHd, ErrorType result, const WideString& nickname);
	void SendGuildJoinTypeResult(ClientHandle clientHd, ErrorType result, GuildJoinType joinType);
	void SendGuildClassCreateResult(ClientHandle clientHd, ErrorType result, const GuildClass& guildClass);
	void SendGuildClassEditResult(ClientHandle clientHd, ErrorType result, const GuildClass& guildClass);
	void SendGuildClassDeleteResult(ClientHandle clientHd, ErrorType result, i32 classId, const GuildClass& regularClass, const eastl::vector<WideString>& movedNicknames);
	void SendGuildClassAdded(ClientHandle clientHd, const GuildClass& guildClass);
	void SendGuildClassModified(ClientHandle clientHd, const GuildClass& guildClass);
	void SendGuildClassRemoved(ClientHandle clientHd, i32 classId);
	void SendGuildMemberClassResult(ClientHandle clientHd, ErrorType result, const WideString& nickname, i32 oldClassId, i32 newClassId, const WideString& className);
	void SendGuildMemberClassChanged(ClientHandle clientHd, i32 oldClassId, i32 newClassId, const WideString& className, const WideString& nickname);
	void SendGuildMasterResult(ClientHandle clientHd, ErrorType result, i32 myClassId, const WideString& newMasterNickname);
	void SendGuildMasterDelegation(ClientHandle clientHd, const WideString& formerMasterNickname, i32 formerMasterClassId, const WideString& newMasterNickname);
	void SendGuildHistoryList(ClientHandle clientHd, ErrorType result, const eastl::vector<GuildHistoryEntry>& entries);
	void SendGuildChannelEnter(ClientHandle clientHd, const WideString& guildName, const WideString& nickname, u8 onlineStatus);
	void SendGuildChannelLeave(ClientHandle clientHd, const WideString& guildName, const WideString& nickname);
	void SendGuildNoticeResult(ClientHandle clientHd, ErrorType result, const WideString& notice);
	void SendGuildIntroResult(ClientHandle clientHd, ErrorType result, const WideString& intro);
	void SendGuildInterestResult(ClientHandle clientHd, ErrorType result, u8 interest);
	void SendGuildNotice(ClientHandle clientHd, const WideString& notice);
	void SendGuildEmblemList(ClientHandle clientHd, ErrorType result, const eastl::vector<i32>& emblems);
	void SendGuildEmblemAdded(ClientHandle clientHd, i32 emblemIndex, GuildAssetChangeReason reason);
	void SendGuildMemberLeaderClass(ClientHandle clientHd, const WideString& nickname, u16 leaderClass);
	void SendGuildDonateResult(ClientHandle clientHd, ErrorType result, i64 donatedGold, i64 fundGain, i64 totalFund);
	void SendGuildFundAdded(ClientHandle clientHd, const WideString& nickname, i64 fundGain, i64 totalFund);
	void SendGuildPointAndFund(ClientHandle clientHd, i64 changeDate, i64 totalPoint, i64 seasonalPoint, i64 totalFund);
	void SendGuildLevelUp(ClientHandle clientHd, i32 prevLevel, i32 level);
	void SendGuildConstraint(ClientHandle clientHd, i64 changeDate, const GuildConstraint& constraint);
	void SendGuildSkillList(ClientHandle clientHd, ErrorType result, const eastl::vector<GuildSkill>& skills);
	void SendGuildBuySkillResult(ClientHandle clientHd, ErrorType result, u8 type, u8 level, i64 expiryDate, u16 timeLimitHour, i64 cost, i64 totalFund);
	void SendGuildSkillBought(ClientHandle clientHd, bool upgraded, const WideString& nickname, u8 type, u8 level, u16 timeLimitHour, i64 expiryDate, i64 cost, i64 totalFund);
	void SendGuildExtendSkillResult(ClientHandle clientHd, ErrorType result, u8 type, u8 level, u16 extensionCount, i64 expiryDate, i64 cost, i64 totalFund);
	void SendGuildSkillExtended(ClientHandle clientHd, const WideString& nickname, u8 type, u8 level, u16 extensionCount, u16 extensionHour, i64 expiryDate, i64 cost, i64 totalFund);
	void SendGuildTagResult(ClientHandle clientHd, ErrorType result, const WideString& tag, i64 cost, i64 totalFund);
	void SendGuildTagChanged(ClientHandle clientHd, const WideString& tag, i64 cost, i64 totalFund);
	void SendGuildRankSeasons(ClientHandle clientHd, ErrorType result, u8 rankingType, const eastl::vector<const GuildRankSeason*>& seasons);
	void SendGuildRankList(ClientHandle clientHd, ErrorType result, u8 rankingType, u16 seasonNo, i32 pageNo, u8 rowsPerPage, i32 maxPage, i64 latestUpdateTime, const GuildRankEntry* entries, i32 count);
	void SendGuildRank(ClientHandle clientHd, ErrorType result, u8 rankingType, u16 seasonNo, const GuildRankEntry& entry);
	void SendGuildRankRewards(ClientHandle clientHd, ErrorType result, u8 rankingType, const eastl::vector<GuildRankRewardBand>& bands);
	void SendGuildRecommended(ClientHandle clientHd, ErrorType result, const eastl::vector<GuildSearchWire>& guilds);
	void SendGuildSearchResult(ClientHandle clientHd, ErrorType result, i32 pageNo, u8 rowsPerPage, i32 maxPage, const eastl::vector<GuildSearchWire>& guilds);
	void SendGuildPlayingPvpList(ClientHandle clientHd, ErrorType result, u16 pageNo, u8 rowsPerPage, u16 maxPageNo);
	void SendGuildWatchPvpResult(ClientHandle clientHd, ErrorType result, u32 instanceId);
	void SendPartyCreateRefused(ClientHandle clientHd, ErrorType result, StageType stageType);
	void SendChatMessageFrom(ClientHandle toClientHd, i32 chatType, const WideString& senderName, u8 senderStaffType, const wchar* msg, i32 msgLen);
	void SendFriendRequestResult(ClientHandle clientHd, ErrorType result, const wchar* nickname, i32 len);
	void SendFriendRequested(ClientHandle clientHd, const RequestWire& request);
	void SendFriendRespondResult(ClientHandle clientHd, ErrorType result, const wchar* nickname, i32 len, bool accept);
	void SendFriendResponded(ClientHandle clientHd, const WideString& nickname, bool accept);
	void SendFriendAdded(ClientHandle clientHd, const FriendWire& entry);
	void SendNicknameCheckResult(ClientHandle clientHd, ErrorType result, const wchar* nickname, i32 len);
	void SendNicknameSetResult(ClientHandle clientHd, ErrorType result, const wchar* nickname, i32 len);
	void SendFriendRemoveResult(ClientHandle clientHd, ErrorType result, const wchar* nickname, i32 len);
	void SendFriendRemoved(ClientHandle clientHd, const WideString& nickname);
	void SendFriendFlagResult(ClientHandle clientHd, FriendFlag flag, bool on, ErrorType result, const wchar* nickname, i32 len);
	void SendBlockAddResult(ClientHandle clientHd, ErrorType result, const wchar* nickname, i32 len);
	void SendBlockRemoveResult(ClientHandle clientHd, ErrorType result, const wchar* nickname, i32 len);
	void SendFriendStateChangeResult(ClientHandle clientHd, ErrorType result);
	void SendFriendStateChanged(ClientHandle clientHd, const WideString& nickname, u8 state, i64 stateUpdatedTime);
	void SendCommunityStatusMessage(ClientHandle clientHd, const WideString& nickname, const WideString& msg);
	void SendCommunityStatusMessageResult(ClientHandle clientHd, ErrorType result);
	void SendCommunityStatusMessage(ClientHandle clientHd, const wchar* nickname, const wchar* msg, i32 msgLen);
	void SendMoney(ClientHandle clientHd, i64 gold, AssetChangeReason reason);
	void SendCCoin(ClientHandle clientHd, i64 ccoin, AssetChangeReason reason);
	void SendExp(ClientHandle clientHd, LocalActorID leaderCSN, const WideString& nickname, bool isLevelUp, i32 level, i64 currentLevelExp);
	void SendExpGain(ClientHandle clientHd, i64 amount);
	void SendProfileItems(ClientHandle clientHd, const PlayerProfile& profile);
	void SendWarehouseItems(ClientHandle clientHd, const PlayerProfile& profile);
	void SendItemUpdate(ClientHandle clientHd, const ProfileItem* items, i32 count, u32 context);
	void SendItemChangeResult(ClientHandle clientHd, ItemUID uid, u32 slot, ErrorType result);
	void SendItemMergeResult(ClientHandle clientHd, ItemUID srcUID, i32 srcCount, ItemUID dstUID, i32 dstCount, ErrorType result);
	void SendWarehouseExpandResult(ClientHandle clientHd, ErrorType result, i32 lineCount);
	void SendItemTradeResult(ClientHandle clientHd, ErrorType result, const ProfileItem* received, i32 count);
	void SendWarehouseItemUpdate(ClientHandle clientHd, const ProfileItem* items, i32 count);
	void SendItemNotices(ClientHandle clientHd, const ProfileItem* items, i32 count);
	void SendItemDeleteResult(ClientHandle clientHd, InvenType invenType, ErrorType result);
	void SendWarehouseItemChangeResult(ClientHandle clientHd, ItemUID uid, i32 orgInvenType, i32 targetInvenType, u32 targetSlot, ErrorType result);
	void SendJukeboxEnqueueResult(ClientHandle clientHd, ErrorType result);
	void SendInventoryExpandResult(ClientHandle clientHd, ErrorType result, u32 invenTab, i32 lineCount);
	void SendShopItemList(ClientHandle clientHd, const ShopInfo& shop, const ItemCatalogue& catalogue);
	void SendBuyShopItemResult(ClientHandle clientHd, ErrorType result, ItemDocIndex docIndex);
	void SendSellShopItemResult(ClientHandle clientHd, ErrorType result, const ItemDocIndex* docIndexes, i32 count, i64 amount);
	void SendMailUnreadNotice(ClientHandle clientHd, const MailCounts& counts);
	void SendMailList(ClientHandle clientHd, u8 mailboxType, const eastl::vector<const ProfileMail*>& mails);
	void SendMailListNewInbox(ClientHandle clientHd, const eastl::vector<const ProfileMail*>& mails);
	void SendMailRead(ClientHandle clientHd, const ProfileMail& mail);
	void SendMailWriteResult(ClientHandle clientHd, ErrorType result);
	void SendMailMoveResult(ClientHandle clientHd, ErrorType result);
	void SendMailGetAttachmentResult(ClientHandle clientHd, ErrorType result, u64 mailId, i64 expireAt, const eastl::vector<MailItemWire>& taken, const eastl::vector<MailItemWire>& remain);
	void SendMailReportResult(ClientHandle clientHd, ErrorType result);

	void SendGameReady(ClientHandle clientHd);

	void SendCalendar(ClientHandle clientHd);
	void SendAreaPopularity(ClientHandle clientHd, AreaIndex areaID);
	void SendPartyCreateSucess(ClientHandle clientHd, UserID ownerUserID, StageType stageType);

	void SendPartyEnqueue(ClientHandle clientHd, StageIndex stageIndex);
	void SendMatchingPartyFound(ClientHandle clientHd, const In::MN_MatchingPartyFound& matchingParty, StageIndex stageIndex, const eastl::fixed_vector<UserID,16>& rowIDs, u8 myTeam);

	void OnClientDisconnect(ClientHandle clientHd);

	void PlayerRegisterMasterActor(ClientHandle clientHd, ActorUID masterActorUID, ClassType classType); // TODO: temp, find a better solution

	LocalActorID GetLocalActorID(ClientHandle clientHd, ActorUID actorUID); // Can return INVALID
	ActorUID GetWorldActorUID(ClientHandle clientHd, LocalActorID localActorID); // Can return INVALID

private:
	void PlayerForceLocalActorID(ClientHandle clientHd, ActorUID actorUID, LocalActorID localActorID);

	void UpdatePlayersLocalState();
	void FrameDifference();

	void SendPlayerStock(ClientHandle clientHd, const ActorPlayer& actor);
	void SendActorPlayerSpawn(ClientHandle clientHd, const ActorPlayer& actor);
	void SendActorNpcSpawn(ClientHandle clientHd, const ActorNpc& actor);
	void SendJukeboxSpawn(ClientHandle clientHd, const ActorJukebox& actor);
	void SendActorDestroy(ClientHandle clientHd, ActorUID actorUID);
	void SendJukeboxPlay(ClientHandle clientHd, SongID songID, const wchar* requesterNick, i32 playPosInSec);
	void SendJukeboxQueue(ClientHandle clientHd, const ActorJukebox::Track* tracks, const i32 trackCount);

	void SendMasterSkillSlots(ClientHandle clientHd, const ActorPlayer& actor);

	void SendInitialFrame(ClientHandle clientHd);

	void CreateLocalActorID(ClientHandle clientHd, ActorUID actorUID);
	void DeleteLocalActorID(ClientHandle clientHd, ActorUID actorUID);

	template<typename Packet>
	inline void SendPacket(ClientHandle clientHd, const Packet& packet)
	{
		SendPacketData<Packet>(clientHd, sizeof(packet), &packet);
	}

	template<typename Packet, u32 CAPACITY>
	inline void SendPacket(ClientHandle clientHd, const PacketWriter<Packet,CAPACITY>& writer)
	{
		SendPacketData<Packet>(clientHd, writer.size, writer.data);
	}

	template<typename Packet>
	inline void SendPacketData(ClientHandle clientHd, u16 packetSize, const void* packetData)
	{
		NT_LOG("[client%x] Replication :: %s", clientHd, PacketSerialize<Packet>(packetData, packetSize));
		server->SendPacketData(clientHd, Packet::NET_ID, packetSize, packetData);
	}
};
