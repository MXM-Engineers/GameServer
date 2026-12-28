#include "replication.h"

#include <common/protocol.h>
#include <common/packet_serialize.h>
#include <EASTL/algorithm.h>
#include <EASTL/fixed_hash_map.h>
#include <EAStdC/EAString.h>

#include "config.h"
#include "coordinator.h" // AccountData
#include "game.h"
#include "title.h"
#include <mxm/game_content.h>


void HubReplication::Frame::Clear()
{
	playerList.clear();
	npcList.clear();
	playerMap.clear();
	npcMap.clear();
	actorUIDSet.clear();
	actorType.clear();
	transformMap.clear();
	actionStateMap.clear();
}

void HubReplication::PlayerLocalInfo::Reset()
{
	localActorIDMap.clear();
	actorUIDSet.clear();
	nextPlayerLocalActorID = LocalActorID::FIRST_OTHER_PLAYER;
	nextNpcLocalActorID = LocalActorID::FIRST_NPC;
	nextMonsterLocalActorID = LocalActorID::INVALID;
	isFirstLoad = true;
}

void HubReplication::Init(Server* server_)
{
	server = server_;
	memset(&playerState, 0, sizeof(playerState));

	framePrev = &frames[0];
	frameCur = &frames[1];
}

void HubReplication::FrameEnd()
{
	ProfileFunction();

	UpdatePlayersLocalState();

	FrameDifference();

	// send SN_ScanEnd if requested
	for(int clientID = 0; clientID < MAX_CLIENTS; clientID++) {
		if(playerState[clientID] != PlayerState::IN_GAME) continue;

		if(playerLocalInfo[clientID].isFirstLoad) {
			playerLocalInfo[clientID].isFirstLoad = false;

			SendInitialFrame(playerClientHd[clientID]);
		}
	}

	eastl::swap(frameCur, framePrev);
	frameCur->Clear(); // clear frame
}

void HubReplication::FramePushPlayerActor(const ActorPlayer& actor)
{
	ASSERT(frameCur->playerMap.find(actor.actorUID) == frameCur->playerMap.end());
	ASSERT(frameCur->actorUIDSet.find(actor.actorUID) == frameCur->actorUIDSet.end());

	frameCur->playerList.emplace_back(actor);
	frameCur->playerMap.emplace(actor.actorUID, --frameCur->playerList.end());
	frameCur->actorUIDSet.insert(actor.actorUID);
	frameCur->actorType.emplace(actor.actorUID, actor.Type());

	Frame::Transform tf;
	tf.pos = actor.pos;
	tf.dir = actor.dir;
	tf.eye = actor.eye;
	tf.rotate = actor.rotate;
	tf.speed = actor.speed;
	frameCur->transformMap.emplace(actor.actorUID, tf);

	Frame::ActionState at;
	at.actionState = actor.actionState;
	at.actionParam1 = actor.actionParam1;
	at.actionParam2 = actor.actionParam2;
	at.rotate = actor.rotate;
	at.upperRotate = actor.upperRotate;
	frameCur->actionStateMap.emplace(actor.actorUID, at);
}

void HubReplication::FramePushNpcActor(const HubReplication::ActorNpc& actor)
{
	ASSERT(frameCur->playerMap.find(actor.actorUID) == frameCur->playerMap.end());
	ASSERT(frameCur->actorUIDSet.find(actor.actorUID) == frameCur->actorUIDSet.end());

	frameCur->npcList.emplace_back(actor);
	frameCur->npcMap.emplace(actor.actorUID, --frameCur->npcList.end());
	frameCur->actorUIDSet.insert(actor.actorUID);
	frameCur->actorType.emplace(actor.actorUID, actor.Type());

	Frame::Transform tf;
	tf.pos = actor.pos;
	tf.dir = actor.dir;
	tf.eye = vec3(0, 0, 0);
	tf.rotate = 0;
	tf.speed = 0;
	frameCur->transformMap.emplace(actor.actorUID, tf);

	/*
	Frame::ActionState at;
	at.actionState = actor.actionState;
	at.actionParam1 = actor.actionParam1;
	at.actionParam2 = actor.actionParam2;
	at.rotate = actor.rotate;
	at.upperRotate = actor.upperRotate;
	frameCur->actionStateMap.emplace(actor.actorUID, at);
	*/
}

void HubReplication::FramePushJukebox(const HubReplication::ActorJukebox& actor)
{
	ASSERT(frameCur->actorUIDSet.find(actor.actorUID) == frameCur->actorUIDSet.end());

	frameCur->jukebox = actor;

	frameCur->actorUIDSet.insert(actor.actorUID);
	frameCur->actorType.emplace(actor.actorUID, actor.Type());
}

void HubReplication::OnPlayerConnect(ClientHandle clientHd)
{
	const i32 clientID = plidMap->Get(clientHd);

	playerClientHd[clientID] = clientHd;
	playerState[clientID] = PlayerState::CONNECTED;
	playerLocalInfo[clientID].Reset();
}

void HubReplication::SendLoadLobby(ClientHandle clientHd, MapIndex stageIndex, i32 achievementScore)
{
	// SN_LoadCharacterStart
	SendPacketData<Sv::SN_LoadCharacterStart>(clientHd, 0, nullptr);

	// SN_SetGameGvt
	{
		Sv::SN_SetGameGvt gameGvt;
		// Possible loss of information here? Not sure what the time format should be
		u32 time = (u32)TimeDiffMs(TimeRelNow());
		gameGvt.sendTime = time;
		gameGvt.virtualTime = time;
		SendPacket(clientHd, gameGvt);
	}

	// SN_SummaryInfoAll
	{
		PacketWriter<Sv::SN_SummaryInfoAll> packet;

		packet.Write<u16>(0);

		SendPacket(clientHd, packet);
	}

	// SN_AvailableSummaryRewardCountList
	{
		PacketWriter<Sv::SN_AvailableSummaryRewardCountList> packet;

		packet.Write<u16>(8);

		const i32 rewardCount[8] = {
			220004100,
			2,
			220002200,
			3,
			220005100,
			3,
			220003300,
			2
		};

		packet.WriteRaw(rewardCount, sizeof(rewardCount));

		SendPacket(clientHd, packet);
	}


	// SN_SummaryInfoLatest
	{
		PacketWriter<Sv::SN_SummaryInfoLatest> packet;

		packet.Write<u16>(10);

		const Sv::SN_SummaryInfoLatest::Info infoList[10] = {
			{ 220002200, StageIndex(200002201), 3, 220002201, 0, (i64)0xa6605c00 },
			{ 220002200, StageIndex(200002201), 3, 220002204, 0, (i64)0xa6605c00 },
			{ 220002200, StageIndex(200002201), 3, 220002205, 0, (i64)0xa6605c00 },
			{ 220005100, StageIndex(200005101), 3, 220005101, 0, (i64)0x6a2bfc00 },
			{ 220005100, StageIndex(200005101), 3, 220005102, 0, (i64)0x6a2bfc00 },
			{ 220005100, StageIndex(200005101), 3, 220005105, 0, (i64)0x6a2bfc00 },
			{ 220003300, StageIndex(200003301), 3, 220003301, 0, (i64)0xe0c7fa00 },
			{ 220003300, StageIndex(200003301), 3, 220003305, 0, (i64)0xe0c7fa00 },
			{ 220004100, StageIndex(200004101), 3, 220004101, 0, (i64)0x9eea8400 },
			{ 220004100, StageIndex(200004101), 3, 220004105, 0, (i64)0x9eea8400 },
		};

		packet.WriteRaw(infoList, sizeof(infoList));

		SendPacket(clientHd, packet);
	}

	SendAchievementScore(clientHd, achievementScore);

	// SN_AchieveLatest
	{
		PacketWriter<Sv::SN_AchieveLatest> packet;

		packet.Write<u16>(0); // achList_count

		SendPacket(clientHd, packet);
	}

	// SN_CityMapInfo
	Sv::SN_CityMapInfo cityMapInfo;
	cityMapInfo.CityMapID = (MapIndex)Config().LobbyMap;
	SendPacket(clientHd, cityMapInfo);

	// SQ_CityLobbyJoinCity
	SendPacketData<Sv::SQ_CityLobbyJoinCity>(clientHd, 0, nullptr);

	// SN_SetGameGvt
	{
		Sv::SN_SetGameGvt gameGvt;
		gameGvt.sendTime = 0;
		gameGvt.virtualTime = 0;
		SendPacket(clientHd, gameGvt);
	}
}

void HubReplication::SetPlayerAsInGame(ClientHandle clientHd)
{
	const i32 clientID = plidMap->Get(clientHd);
	playerState[clientID] = PlayerState::IN_GAME;
}

void HubReplication::SendCharacterInfo(ClientHandle clientHd, ActorUID actorUID, CreatureIndex docID, ClassType classType, i32 health, i32 healthMax)
{
	const i32 clientID = plidMap->Get(clientHd);

	if(playerState[clientID] != PlayerState::IN_GAME) {
		LOG("WARNING(EventPlayerRequestCharacterInfo): player not in game (clientID=%d, state=%d)", clientID, (i32)playerState[clientID]);
		return;
	}

	// SA_GetCharacterInfo
	Sv::SA_GetCharacterInfo info;
	info.characterID = GetLocalActorID(clientHd, actorUID);
	info.docIndex = docID;
	info.classType = classType;
	info.hp = health;
	info.maxHp = healthMax;
	SendPacket(clientHd, info);
}

void HubReplication::SendPlayerSetLeaderMaster(ClientHandle clientHd, ActorUID masterActorUID, ClassType classType, SkinIndex skinIndex)
{
	LocalActorID laiLeader = (LocalActorID)((u32)LocalActorID::FIRST_SELF_MASTER + (i32)classType);
	ASSERT(laiLeader >= LocalActorID::FIRST_SELF_MASTER && laiLeader < LocalActorID::LAST_SELF_MASTER);

	PlayerForceLocalActorID(clientHd, masterActorUID, laiLeader);

	const i32 clientID = plidMap->Get(clientHd);
	if(playerState[clientID] < PlayerState::IN_GAME) {
		// SN_LeaderCharacter
		Sv::SN_LeaderCharacter leader;
		leader.leaderID = laiLeader;
		leader.skinIndex = skinIndex;
		SendPacket(clientHd, leader);
	}
	else {
		// NOTE: only seems to close the master window
		// SA_LeaderCharacter
		Sv::SA_SetLeader leader;
		leader.result = 0;
		leader.leaderID = laiLeader;
		leader.skinIndex = skinIndex;
		SendPacket(clientHd, leader);
	}
}

void HubReplication::SendSetLeaderRefused(ClientHandle clientHd, ErrorType error, ClassType currentClass, SkinIndex currentSkin)
{
	Sv::SA_SetLeader leader;
	leader.result = (i32)error;
	leader.leaderID = (LocalActorID)((u32)LocalActorID::FIRST_SELF_MASTER + (i32)currentClass);
	leader.skinIndex = currentSkin;
	SendPacket(clientHd, leader);
}

void HubReplication::SendChatMessageToAll(const wchar* senderName, u8 senderStaffType, i32 chatType, const wchar* msg, i32 msgLen)
{
	// TODO: restrict message length

	PacketWriter<Sv::SN_ChatChannelMessage> packet;

	packet.Write<i32>(chatType); // chatType
	packet.WriteStringObj(senderName);
	packet.Write<u8>(senderStaffType); // 0 normal, 1 [GM], 2 [NC]
	packet.WriteStringObj(msg, msgLen);

	for(int clientID= 0; clientID < MAX_CLIENTS; clientID++) {
		if(playerState[clientID] != PlayerState::IN_GAME) continue;

		SendPacket(playerClientHd[clientID], packet);
	}
}

void HubReplication::SendChatMessageToClient(ClientHandle toClientHd, const wchar* senderName, i32 chatType, const wchar* msg, i32 msgLen)
{
	const i32 clientID = plidMap->Get(toClientHd);
	if(playerState[clientID] != PlayerState::IN_GAME) return;

	if(msgLen == -1) msgLen = EA::StdC::Strlen(msg);

	PacketWriter<Sv::SN_ChatChannelMessage,1024> packet;

	packet.Write<i32>(chatType); // chatType
	packet.WriteStringObj(senderName);
	packet.Write<u8>(0); // senderStaffType
	packet.WriteStringObj(msg, msgLen);

	SendPacket(toClientHd, packet);
}

void HubReplication::SendChatWhisperConfirmToClient(ClientHandle senderClientHd, const wchar* destNick, const wchar* msg, ErrorType retval)
{
	PacketWriter<Sv::SA_WhisperSend> packet;

	packet.Write<ErrorType>(retval);
	packet.WriteStringObj(destNick);
	packet.WriteStringObj(msg);

	SendPacket(senderClientHd, packet);
}

void HubReplication::SendChatWhisperToClient(ClientHandle destClientHd, const wchar* senderName, u8 senderStaffType, const wchar* msg)
{
	PacketWriter<Sv::SN_WhisperReceived> packet;

	packet.WriteStringObj(senderName); // senderNick
	packet.Write<u8>(senderStaffType); // 0 normal, 1 [GM], 2 [NC]
	packet.WriteStringObj(msg); // msg

	SendPacket(destClientHd, packet);
}

void HubReplication::SendCommunityStatusMessageResult(ClientHandle clientHd, ErrorType result)
{
	Sv::SA_CommunityStatusMessage packet;
	packet.retval = (u32)result;
	SendPacket(clientHd, packet);
}

void HubReplication::SendCommunityStatusMessage(ClientHandle clientHd, const wchar* nickname, const wchar* msg, i32 msgLen)
{
	PacketWriter<Sv::SN_CommunityStatusMessage> packet;
	packet.WriteStringObj(nickname);
	packet.WriteStringObj(msg, msgLen);
	SendPacket(clientHd, packet);
}

template<typename Packet>
static void WriteResultAndName(PacketWriter<Packet>& packet, ErrorType result, const wchar* nickname, i32 len)
{
	packet.template Write<u32>((u32)result);
	packet.WriteStringObj(nickname, len);
}

void HubReplication::SendFriendRequestResult(ClientHandle clientHd, ErrorType result, const wchar* nickname, i32 len)
{
	PacketWriter<Sv::SA_FriendRequest> packet;
	WriteResultAndName(packet, result, nickname, len);
	SendPacket(clientHd, packet);
}

void HubReplication::SendFriendRequested(ClientHandle clientHd, const RequestWire& request)
{
	PacketWriter<Sv::SN_FriendRequested> packet;
	packet.WriteStringObj(request.nickname.data(), (i32)request.nickname.size());
	packet.Write<u32>(request.leaderCreatureIndex);
	SendPacket(clientHd, packet);
}

void HubReplication::SendFriendRespondResult(ClientHandle clientHd, ErrorType result, const wchar* nickname, i32 len, bool accept)
{
	PacketWriter<Sv::SA_FriendRespond> packet;
	WriteResultAndName(packet, result, nickname, len);
	packet.Write<u8>(accept ? 1 : 0);
	SendPacket(clientHd, packet);
}

void HubReplication::SendFriendResponded(ClientHandle clientHd, const WideString& nickname, bool accept)
{
	PacketWriter<Sv::SN_FriendResponded> packet;
	packet.WriteStringObj(nickname.data(), (i32)nickname.size());
	packet.Write<u8>(accept ? 1 : 0);
	SendPacket(clientHd, packet);
}

void HubReplication::SendFriendAdded(ClientHandle clientHd, const FriendWire& entry)
{
	PacketWriter<Sv::SN_FriendAdded> packet;
	packet.WriteStringObj(entry.nickname.data(), (i32)entry.nickname.size());
	packet.Write<u32>(entry.leaderCreatureIndex);
	packet.Write<u8>(entry.state);
	packet.Write<u16>(entry.level);
	packet.Write<u8>(entry.isFavorite);
	packet.Write<u8>(entry.isComrade);
	packet.Write<u8>(0);
	packet.Write<i64>(entry.lastLogoutDate);
	SendPacket(clientHd, packet);
}

void HubReplication::SendNicknameCheckResult(ClientHandle clientHd, ErrorType result, const wchar* nickname, i32 len)
{
	PacketWriter<Sv::SA_CheckDupNickname> packet;
	WriteResultAndName(packet, result, nickname, len);
	SendPacket(clientHd, packet);
}

void HubReplication::SendNicknameSetResult(ClientHandle clientHd, ErrorType result, const wchar* nickname, i32 len)
{
	PacketWriter<Sv::SA_NicknameSet> packet;
	WriteResultAndName(packet, result, nickname, len);
	SendPacket(clientHd, packet);
}

void HubReplication::SendFriendRemoveResult(ClientHandle clientHd, ErrorType result, const wchar* nickname, i32 len)
{
	PacketWriter<Sv::SA_FriendRemove> packet;
	WriteResultAndName(packet, result, nickname, len);
	SendPacket(clientHd, packet);
}

void HubReplication::SendFriendRemoved(ClientHandle clientHd, const WideString& nickname)
{
	PacketWriter<Sv::SN_FriendRemoved> packet;
	packet.WriteStringObj(nickname.data(), (i32)nickname.size());
	SendPacket(clientHd, packet);
}

void HubReplication::SendFriendFlagResult(ClientHandle clientHd, FriendFlag flag, bool on, ErrorType result, const wchar* nickname, i32 len)
{
	switch(flag) {
		case FriendFlag::FAVORITE: {
			if(on) {
				PacketWriter<Sv::SA_FriendSetFavorite> packet;
				WriteResultAndName(packet, result, nickname, len);
				SendPacket(clientHd, packet);
			}
			else {
				PacketWriter<Sv::SA_FriendUnsetFavorite> packet;
				WriteResultAndName(packet, result, nickname, len);
				SendPacket(clientHd, packet);
			}
		} break;

		case FriendFlag::COMRADE: {
			if(on) {
				PacketWriter<Sv::SA_FriendSetComrade> packet;
				WriteResultAndName(packet, result, nickname, len);
				SendPacket(clientHd, packet);
			}
			else {
				PacketWriter<Sv::SA_FriendUnsetComrade> packet;
				WriteResultAndName(packet, result, nickname, len);
				SendPacket(clientHd, packet);
			}
		} break;
	}
}

void HubReplication::SendBlockAddResult(ClientHandle clientHd, ErrorType result, const wchar* nickname, i32 len)
{
	PacketWriter<Sv::SA_CommunityBlockAdd> packet;
	WriteResultAndName(packet, result, nickname, len);
	SendPacket(clientHd, packet);
}

void HubReplication::SendBlockRemoveResult(ClientHandle clientHd, ErrorType result, const wchar* nickname, i32 len)
{
	PacketWriter<Sv::SA_CommunityBlockRemove> packet;
	WriteResultAndName(packet, result, nickname, len);
	SendPacket(clientHd, packet);
}

void HubReplication::SendFriendStateChangeResult(ClientHandle clientHd, ErrorType result)
{
	Sv::SA_FriendStateChange packet;
	packet.retval = (u32)result;
	SendPacket(clientHd, packet);
}

void HubReplication::SendFriendStateChanged(ClientHandle clientHd, const WideString& nickname, u8 state, i64 stateUpdatedTime)
{
	PacketWriter<Sv::SN_FriendStateChanged> packet;
	packet.WriteStringObj(nickname.data(), (i32)nickname.size());
	packet.Write<u8>(state);
	packet.Write<u8>(0);
	packet.Write<i64>(stateUpdatedTime);
	SendPacket(clientHd, packet);
}

void HubReplication::SendCommunityStatusMessage(ClientHandle clientHd, const WideString& nickname, const WideString& msg)
{
	PacketWriter<Sv::SN_CommunityStatusMessage> packet;
	packet.WriteStringObj(nickname.data(), (i32)nickname.size());
	packet.WriteStringObj(msg.data(), (i32)msg.size());
	SendPacket(clientHd, packet);
}

enum {
	ITEM_PACKET_CAPACITY = 8000
};

static i32 ProfileItemWireSize(const ProfileItem& item)
{
	return (i32)(sizeof(Sv::PST_ProfileItem) - sizeof(Sv::PST_Property)) + (i32)item.properties.size() * (i32)sizeof(Sv::PST_Property);
}

template<typename Packet, u32 CAPACITY>
static void WriteProfileItem(PacketWriter<Packet,CAPACITY>& packet, const ProfileItem& item)
{
	packet.template Write<u32>((u32)item.uid);
	packet.template Write<u8>((u8)item.invenType);
	packet.template Write<i32>(item.slot);
	packet.template Write<u32>((u32)item.docIndex);
	packet.template Write<i32>(item.count);
	packet.template Write<i32>(item.propertyGroup);
	packet.template Write<u8>(item.lifeAbsolute);
	packet.template Write<i64>(item.lifeEndUTC);
	packet.template Write<u16>((u16)item.properties.size());
	foreach_const(p, item.properties) {
		packet.template Write<u8>(p->type);
		packet.template Write<i32>(p->typeDetail);
		packet.template Write<u8>(p->valueType);
		packet.template Write<f32>(p->value);
		packet.template Write<u8>(p->fixed);
	}
}

void HubReplication::SendMoney(ClientHandle clientHd, i64 gold, AssetChangeReason reason)
{
	Sv::SN_Money packet;
	packet.nMoney = gold;
	packet.nReason = (i32)reason;
	SendPacket(clientHd, packet);
}

void HubReplication::SendExp(ClientHandle clientHd, LocalActorID leaderCSN, const WideString& nickname, bool isLevelUp, i32 level, i64 currentLevelExp)
{
	ASSERT(level >= ACCOUNT_LEVEL_MIN && level <= ACCOUNT_LEVEL_WIRE_MAX);
	ASSERT(currentLevelExp >= 0 && currentLevelExp <= 0xFFFFFFFFll);
	PacketWriter<Sv::SN_Exp> packet;
	packet.Write<u32>((u32)leaderCSN);
	packet.WriteStringObj(nickname.data(), (i32)nickname.size());
	packet.Write<u8>(isLevelUp ? 1 : 0);
	packet.Write<u16>((u16)level);
	packet.Write<u32>((u32)currentLevelExp);
	SendPacket(clientHd, packet);
}

void HubReplication::SendExpGain(ClientHandle clientHd, i64 amount)
{
	ASSERT(amount > 0 && amount <= 0xFFFFFFFFll);
	Sv::SN_ExpGain packet;
	packet.amount = (u32)amount;
	SendPacket(clientHd, packet);
}

void HubReplication::SendCCoin(ClientHandle clientHd, i64 ccoin, AssetChangeReason reason)
{
	Sv::SN_CCoin packet;
	packet.amount = ccoin;
	packet.nReason = (u32)reason;
	SendPacket(clientHd, packet);
}

void HubReplication::SendProfileItems(ClientHandle clientHd, const PlayerProfile& profile)
{
	eastl::fixed_vector<const ProfileItem*,512,true> list;
	foreach_const(it, profile.items) {
		if(it->invenType == InvenType::INVENTORY) list.push_back(&*it);
	}

	u8 packetNum = 1;
	i32 next = 0;
	do {
		PacketWriter<Sv::SN_ProfileItems,ITEM_PACKET_CAPACITY> packet;
		i32 used = (i32)(sizeof(u8) + sizeof(u16));
		i32 end = next;
		while(end < (i32)list.size() && used + ProfileItemWireSize(*list[end]) <= ITEM_PACKET_CAPACITY) {
			used += ProfileItemWireSize(*list[end]);
			end++;
		}
		ASSERT(end > next || list.empty());

		packet.Write<u8>(packetNum);
		packet.Write<u16>((u16)(end - next));
		for(i32 i = next; i < end; i++) {
			WriteProfileItem(packet, *list[i]);
		}
		SendPacket(clientHd, packet);

		next = end;
		packetNum++;
	} while(next < (i32)list.size());
}

void HubReplication::SendWarehouseItems(ClientHandle clientHd, const PlayerProfile& profile)
{
	PacketWriter<Sv::SN_WarehouseItems,ITEM_PACKET_CAPACITY> packet;

	u16 count = 0;
	foreach_const(it, profile.items) {
		if(it->invenType == InvenType::WAREHOUSE) count++;
	}
	packet.Write<u16>(count);
	foreach_const(it, profile.items) {
		if(it->invenType == InvenType::WAREHOUSE) WriteProfileItem(packet, *it);
	}

	SendPacket(clientHd, packet);
}

void HubReplication::SendItemUpdate(ClientHandle clientHd, const ProfileItem* items, i32 count, u32 context)
{
	PacketWriter<Sv::SN_ItemUpdate,ITEM_PACKET_CAPACITY> packet;

	ASSERT(count >= 0 && count <= 0xFFFF);
	packet.Write<u16>((u16)count);
	for(i32 i = 0; i < count; i++) {
		WriteProfileItem(packet, items[i]);
	}
	packet.Write<u32>(context);

	SendPacket(clientHd, packet);
}

void HubReplication::SendWarehouseItemUpdate(ClientHandle clientHd, const ProfileItem* items, i32 count)
{
	PacketWriter<Sv::SN_WarehouseItemUpdate,ITEM_PACKET_CAPACITY> packet;

	ASSERT(count >= 0 && count <= 0xFFFF);
	packet.Write<u16>((u16)count);
	for(i32 i = 0; i < count; i++) {
		ASSERT(items[i].invenType == InvenType::WAREHOUSE);
		WriteProfileItem(packet, items[i]);
	}

	SendPacket(clientHd, packet);
}

void HubReplication::SendItemNotices(ClientHandle clientHd, const ProfileItem* items, i32 count)
{
	i32 start = 0;
	while(start < count) {
		const InvenType invenType = items[start].invenType;
		i32 end = start + 1;
		while(end < count && items[end].invenType == invenType) end++;

		if(invenType == InvenType::WAREHOUSE) SendWarehouseItemUpdate(clientHd, items + start, end - start);
		else {
			ASSERT(invenType == InvenType::INVENTORY);
			SendItemUpdate(clientHd, items + start, end - start, 0);
		}
		start = end;
	}
}

void HubReplication::SendItemDeleteResult(ClientHandle clientHd, InvenType invenType, ErrorType result)
{
	if(invenType == InvenType::WAREHOUSE) {
		Sv::SA_WarehouseItemDelete packet;
		packet.result = (u32)result;
		SendPacket(clientHd, packet);
		return;
	}
	Sv::SA_ItemDelete packet;
	packet.result = (u32)result;
	SendPacket(clientHd, packet);
}

void HubReplication::SendWarehouseItemChangeResult(ClientHandle clientHd, ItemUID uid, i32 orgInvenType, i32 targetInvenType, u32 targetSlot, ErrorType result)
{
	Sv::SA_WarehouseItemChange packet;
	packet.orgItemID = uid;
	packet.orgInvenType = (u32)orgInvenType;
	packet.targetInvenType = (u32)targetInvenType;
	packet.targetSlot = targetSlot;
	packet.nErrorType = (u32)result;
	SendPacket(clientHd, packet);
}

void HubReplication::SendJukeboxEnqueueResult(ClientHandle clientHd, ErrorType result)
{
	Sv::SA_JukeboxEnqueue packet;
	packet.result = (u32)result;
	SendPacket(clientHd, packet);
}

void HubReplication::SendInventoryExpandResult(ClientHandle clientHd, ErrorType result, u32 invenTab, i32 lineCount)
{
	Sv::SA_InventoryExpand packet;
	packet.result = (u32)result;
	packet.invenTab = invenTab;
	packet.lineCount = (u32)lineCount;
	SendPacket(clientHd, packet);
}

void HubReplication::SendDoConnectChannel(ClientHandle clientHd, const wchar* nickname, const i32 ip[4], u16 port)
{
	PacketWriter<Sv::SN_DoConnectChannelServer,256> packet;
	packet.Write<u16>(1);
	const u8 addr[4] = { (u8)ip[0], (u8)ip[1], (u8)ip[2], (u8)ip[3] };
	packet.Write<u8[4]>(addr);
	packet.Write<u16>(port);
	const wchar* serverName = L"XMX_SERVER";
	packet.Write<u16>(10);
	packet.WriteRaw(serverName, 10 * sizeof(wchar));
	packet.WriteStringObj(nickname, (i32)EA::StdC::Strlen(nickname));
	packet.Write<i32>(536);
	packet.Write<i32>(1);
	SendPacket(clientHd, packet);
}

void HubReplication::SendSoloMasterPickStart(ClientHandle clientHd, UserID userID)
{
	PacketWriter<Sv::SN_SortieMasterPickPhaseStepStart> packet;
	packet.Write<i32>(0); // timeSec
	packet.Write<u16>(1); // alliesTeamUserIds_count
	packet.Write(userID);
	packet.Write<u16>(0); // enemiesTeamUserIds_count
	SendPacket(clientHd, packet);
}

void HubReplication::SendAccountInfo(ClientHandle clientHd, const Account& account)
{
	PacketWriter<Sv::SN_AccountInfo> packet;

	packet.WriteStringObj(account.nickname.data()); // nick
	packet.Write<i32>(account.profile.lines[0]); // inventoryLineCountTab0
	packet.Write<i32>(account.profile.lines[1]); // inventoryLineCountTab1
	packet.Write<i32>(account.profile.lines[2]); // inventoryLineCountTab2
	packet.Write<i32>(account.profile.displayTitle);
	packet.Write<i32>(account.profile.statTitle);
	packet.Write<i32>(account.profile.lines[CONTAINER_WAREHOUSE]); // warehouseLineCount
	packet.Write<i32>(account.profile.tutorialState); // tutorialState
	packet.Write<i32>(3600); // masterGearDurability
	packet.Write<u8>(account.profile.badgeType);

	SendPacket(clientHd, packet);
}

void HubReplication::SendShopItemList(ClientHandle clientHd, const ShopInfo& shop, const ItemCatalogue& catalogue)
{
	PacketWriter<Sv::SN_ShopItemList,ITEM_PACKET_CAPACITY> packet;

	ASSERT(shop.items.size() <= 0xFFFF);
	packet.Write<u16>((u16)shop.items.size());
	for(i32 i = 0; i < (i32)shop.items.size(); i++) {
		const ItemInfo* info = catalogue.FindItem(shop.items[i]);
		ASSERT(info);
		Sv::SN_ShopItemList::Item item;
		item.m_ItemKey = (u32)i;
		item.m_IDX = (u32)info->docIndex;
		item.m_Count = 1;
		item.m_Price = (u32)info->buyValue;
		item.UpgradeIndex = 0;
		packet.Write(item);
	}

	SendPacket(clientHd, packet);
}

void HubReplication::SendItemChangeResult(ClientHandle clientHd, ItemUID uid, u32 slot, ErrorType result)
{
	Sv::SA_ItemChange packet;
	packet.nEquipKey = (u32)uid;
	packet.nESlot = slot;
	packet.nErrorType = (u32)result;
	SendPacket(clientHd, packet);
}

void HubReplication::SendItemMergeResult(ClientHandle clientHd, ItemUID srcUID, i32 srcCount, ItemUID dstUID, i32 dstCount, ErrorType result)
{
	Sv::SA_ItemMerge packet;
	packet.nEquipKey = (u32)srcUID;
	packet.nCount = (u32)srcCount;
	packet.nEquipKey2 = (u32)dstUID;
	packet.nCount2 = (u32)dstCount;
	packet.nErrorType = (u32)result;
	SendPacket(clientHd, packet);
}

void HubReplication::SendWarehouseExpandResult(ClientHandle clientHd, ErrorType result, i32 lineCount)
{
	Sv::SA_WarehouseExpand packet;
	packet.result = (u32)result;
	packet.lineCount = (u32)lineCount;
	SendPacket(clientHd, packet);
}

void HubReplication::SendItemTradeResult(ClientHandle clientHd, ErrorType result, const ProfileItem* received, i32 count)
{
	PacketWriter<Sv::SA_ItemTrade,ITEM_PACKET_CAPACITY> packet;

	ASSERT(count >= 0 && count <= 0xFFFF);
	packet.Write<u32>((u32)result);
	packet.Write<i64>(0);
	packet.Write<u16>((u16)count);
	for(i32 i = 0; i < count; i++) {
		packet.Write<ItemUID>(received[i].uid);
		packet.Write<ItemDocIndex>(received[i].docIndex);
		packet.Write<u32>((u32)received[i].count);
	}

	SendPacket(clientHd, packet);
}

void HubReplication::SendBuyShopItemResult(ClientHandle clientHd, ErrorType result, ItemDocIndex docIndex)
{
	Sv::SA_BuyShopItem packet;
	packet.Result = (u32)result;
	packet.m_IDX = (u32)docIndex;
	SendPacket(clientHd, packet);
}

void HubReplication::SendSellShopItemResult(ClientHandle clientHd, ErrorType result, const ItemDocIndex* docIndexes, i32 count, i64 amount)
{
	PacketWriter<Sv::SA_SellShopItem,ITEM_PACKET_CAPACITY> packet;

	ASSERT(count >= 0 && count <= 0xFFFF);
	packet.Write<u32>((u32)result);
	packet.Write<u16>((u16)count);
	for(i32 i = 0; i < count; i++) {
		packet.Write<u32>((u32)docIndexes[i]);
	}
	packet.Write<i64>(amount);

	SendPacket(clientHd, packet);
}

enum {
	MAIL_PACKET_CAPACITY = 8000
};

static i64 MailWireTime(i64 unixTime)
{
	return FriendWireTime(unixTime);
}

static const WideString& MailWireSubject(const ProfileMail& mail)
{
	return mail.templateKey.empty() ? mail.subject : mail.templateKey;
}

static const WideString& MailWireContent(const ProfileMail& mail)
{
	return mail.templateKey.empty() ? mail.content : mail.templateArgs;
}

static i32 MailExWireSize(const ProfileMail& mail)
{
	i32 untaken = 0;
	foreach_const(it, mail.items) {
		if(!it->taken) untaken++;
	}
	return (i32)(sizeof(i64) * 3 + sizeof(u8) * 3 + sizeof(u16) + mail.fromNickname.size() * sizeof(wchar) +
		sizeof(u16) + MailWireSubject(mail).size() * sizeof(wchar) + sizeof(u16) + untaken * sizeof(u32));
}

template<typename Packet, u32 CAPACITY>
static void WriteMailEx(PacketWriter<Packet,CAPACITY>& packet, const ProfileMail& mail)
{
	packet.template Write<i64>((i64)mail.mailId);
	packet.template Write<i64>(MailWireTime(mail.sentAt));
	packet.template Write<i64>(MailWireTime(mail.expireAt));
	packet.template Write<u8>(mail.read ? 1 : 0);
	packet.template Write<u8>(mail.gm ? 1 : 0);
	packet.template Write<u8>(mail.HasAttachment() ? 1 : 0);
	packet.WriteStringObj(mail.fromNickname.data(), (i32)mail.fromNickname.size());
	const WideString& subject = MailWireSubject(mail);
	packet.WriteStringObj(subject.data(), (i32)subject.size());
	u16 untaken = 0;
	foreach_const(it, mail.items) {
		if(!it->taken) untaken++;
	}
	packet.template Write<u16>(untaken);
	foreach_const(it, mail.items) {
		if(!it->taken) packet.template Write<u32>((u32)it->docIndex);
	}
}

void HubReplication::SendMailUnreadNotice(ClientHandle clientHd, const MailCounts& counts)
{
	PacketWriter<Sv::SN_MailUnreadNotice> packet;
	packet.Write<u16>(counts.unreadInbox);
	packet.Write<u16>(counts.unreadArchive);
	packet.Write<u16>(counts.unreadShop);
	packet.Write<u16>(counts.inbox);
	packet.Write<u16>(counts.archive);
	packet.Write<u16>(counts.shop);
	packet.Write<u16>(0);
	SendPacket(clientHd, packet);
}

void HubReplication::SendMailList(ClientHandle clientHd, u8 mailboxType, const eastl::vector<const ProfileMail*>& mails)
{
	u8 packetNum = 1;
	i32 next = 0;
	do {
		PacketWriter<Sv::SN_MailList,MAIL_PACKET_CAPACITY> packet;
		i32 used = (i32)(sizeof(u8) * 2 + sizeof(u16));
		i32 end = next;
		while(end < (i32)mails.size() && used + MailExWireSize(*mails[end]) <= MAIL_PACKET_CAPACITY) {
			used += MailExWireSize(*mails[end]);
			end++;
		}
		ASSERT(end > next || mails.empty());

		const bool last = end >= (i32)mails.size();
		packet.Write<u8>(last ? (u8)(packetNum | 0x80) : packetNum);
		packet.Write<u8>(mailboxType);
		packet.Write<u16>((u16)(end - next));
		for(i32 i = next; i < end; i++) {
			WriteMailEx(packet, *mails[i]);
		}
		SendPacket(clientHd, packet);

		next = end;
		packetNum++;
	} while(next < (i32)mails.size());
}

void HubReplication::SendMailListNewInbox(ClientHandle clientHd, const eastl::vector<const ProfileMail*>& mails)
{
	i32 next = 0;
	do {
		PacketWriter<Sv::SN_MailListNewInbox,MAIL_PACKET_CAPACITY> packet;
		i32 used = (i32)(sizeof(u8) + sizeof(u16));
		i32 end = next;
		while(end < (i32)mails.size() && used + MailExWireSize(*mails[end]) <= MAIL_PACKET_CAPACITY) {
			used += MailExWireSize(*mails[end]);
			end++;
		}
		ASSERT(end > next || mails.empty());

		packet.Write<u8>((u8)MailBox::MAILBOX_INBOX);
		packet.Write<u16>((u16)(end - next));
		for(i32 i = next; i < end; i++) {
			WriteMailEx(packet, *mails[i]);
		}
		SendPacket(clientHd, packet);
		next = end;
	} while(next < (i32)mails.size());
}

void HubReplication::SendMailRead(ClientHandle clientHd, const ProfileMail& mail)
{
	PacketWriter<Sv::SN_MailRead,MAIL_PACKET_CAPACITY> packet;
	packet.Write<i64>((i64)mail.mailId);
	packet.Write<u8>(mail.read ? 1 : 0);
	packet.Write<u8>(mail.gm ? 1 : 0);
	packet.WriteStringObj(mail.fromNickname.data(), (i32)mail.fromNickname.size());
	const WideString& subject = MailWireSubject(mail);
	packet.WriteStringObj(subject.data(), (i32)subject.size());
	const WideString& content = MailWireContent(mail);
	packet.WriteStringObj(content.data(), (i32)content.size());
	packet.Write<i64>(MailWireTime(mail.sentAt));
	packet.Write<i64>(MailWireTime(mail.expireAt));
	packet.Write<i64>(mail.money);
	packet.Write<i64>(mail.exp);
	packet.Write<i64>(mail.ccoin);
	packet.Write<u32>((u32)mail.guildFund);
	u16 untaken = 0;
	foreach_const(it, mail.items) {
		if(!it->taken) untaken++;
	}
	packet.Write<u16>(untaken);
	foreach_const(it, mail.items) {
		if(it->taken) continue;
		packet.Write<u32>((u32)it->docIndex);
		packet.Write<u32>((u32)it->count);
	}
	SendPacket(clientHd, packet);
}

void HubReplication::SendMailWriteResult(ClientHandle clientHd, ErrorType result)
{
	Sv::SN_MailWriteResult packet;
	packet.nErrorType = (u32)result;
	SendPacket(clientHd, packet);
}

void HubReplication::SendMailMoveResult(ClientHandle clientHd, ErrorType result)
{
	Sv::SN_MailMoveResult packet;
	packet.nErrorType = (u32)result;
	SendPacket(clientHd, packet);
}

void HubReplication::SendMailGetAttachmentResult(ClientHandle clientHd, ErrorType result, u64 mailId, i64 expireAt, const eastl::vector<MailItemWire>& taken, const eastl::vector<MailItemWire>& remain)
{
	PacketWriter<Sv::SN_MailGetAttachmentResult,1024> packet;
	packet.Write<u32>((u32)result);
	packet.Write<i64>((i64)mailId);
	packet.Write<i64>(MailWireTime(expireAt));
	packet.Write<u16>((u16)taken.size());
	foreach_const(it, taken) {
		packet.Write<u32>((u32)it->docIndex);
		packet.Write<u32>((u32)it->count);
	}
	packet.Write<u16>((u16)remain.size());
	foreach_const(it, remain) {
		packet.Write<u32>((u32)it->docIndex);
		packet.Write<u32>((u32)it->count);
	}
	SendPacket(clientHd, packet);
}

void HubReplication::SendMailReportResult(ClientHandle clientHd, ErrorType result)
{
	Sv::SA_NpReportMail packet;
	packet.result = (u32)result;
	SendPacket(clientHd, packet);
}

void HubReplication::SendProfileCharacters(ClientHandle clientHd, const PlayerProfile& profile)
{
	const GameXmlContent& content = GetGameXmlContent();
	PacketWriter<Sv::SN_ProfileCharacters,2048> packet;

	u16 masterCount = 0;
	foreach_const(it, profile.masters) {
		if(content.masterClassTypeMap.find(it->classType) != content.masterClassTypeMap.end()) masterCount++;
	}
	packet.Write<u16>(masterCount);

	foreach_const(owned, profile.masters) {
		const auto found = content.masterClassTypeMap.find(owned->classType);
		if(found == content.masterClassTypeMap.end()) continue;
		const GameXmlContent::Master* it = found->second;

		Sv::SN_ProfileCharacters::Character chara;
		chara.characterID = (LocalActorID)((u32)LocalActorID::FIRST_SELF_MASTER + (i32)it->classType);
		chara.creatureIndex = it->ID;
		chara.skillSlot1 = it->skillIDs[0];
		chara.skillSlot2 = it->skillIDs[1];
		chara.classType = it->classType;
		chara.x = 0;
		chara.y = 0;
		chara.z = 0;
		chara.characterType = 1;
		chara.skinIndex = owned->skinIndex;
		chara.weaponIndex = it->defaultWeaponIDs[0];
		chara.masterGearNo = 1;
		packet.Write(chara);
	}

	SendPacket(clientHd, packet);
}

void HubReplication::SendProfileCharacterSkins(ClientHandle clientHd, const PlayerProfile& profile)
{
	PacketWriter<Sv::SN_ProfileCharacterSkinList,4096> packet;

	packet.Write<u16>((u16)profile.skins.size());

	foreach_const(it, profile.skins) {
		packet.Write<ClassType>(it->classType);
		packet.Write<SkinIndex>(it->skinIndex);
		packet.Write<i32>(0);
		packet.Write<i64>(it->expireAt);
	}

	SendPacket(clientHd, packet);
}

void HubReplication::SendCharacterUnlockResult(ClientHandle clientHd, ErrorType result, u32 characterDocIndex)
{
	PacketWriter<Sv::SA_CharacterUnlock> packet;
	packet.Write<u32>((u32)result);
	packet.Write<u32>(characterDocIndex);
	SendPacket(clientHd, packet);
}

void HubReplication::SendGetUserInfoResult(ClientHandle clientHd, ErrorType result, const UserInfoWire& info)
{
	const GameXmlContent& content = GetGameXmlContent();
	const auto found = content.masterClassTypeMap.find(info.leaderClass);
	const GameXmlContent::Master* master = (result == ErrorType::SUCCESS && found != content.masterClassTypeMap.end()) ? found->second : nullptr;

	PacketWriter<Sv::SA_GetUserinfo,1024> packet;
	packet.Write<u32>((u32)result);
	packet.WriteStringObj(info.nickname.data(), info.nickname.size());
	packet.Write<u16>((u16)info.level);
	packet.Write<i32>(0);
	packet.Write<u8>(0);
	packet.WriteStringObj(info.statusMessage.data(), info.statusMessage.size());
	packet.Write<u32>(master ? (u32)master->ID : 0);
	packet.Write<u32>(0);
	packet.Write<u32>(0);
	packet.Write<u8>(master ? (u8)info.leaderSkin : 0);

	packet.Write<u16>(master ? (u16)master->skillIDs.size() : 0);
	if(master) {
		for(i32 si = 0; si < (i32)master->skillIDs.size(); si++) {
			packet.Write<u32>((u32)master->skillIDs[si]);
			packet.Write<u8>(1);
			packet.Write<u8>((si < (i32)master->skillUnlocked.size()) ? master->skillUnlocked[si] : (u8)1);
		}
	}

	packet.Write<u8>(master ? 1 : 0);
	packet.Write<u32>(master && !master->defaultWeaponIDs.empty() ? (u32)master->defaultWeaponIDs[0] : 0);
	packet.Write<u8>(0);
	packet.Write<u8>(master ? 1 : 0);
	packet.Write<u16>(0);
	SendPacket(clientHd, packet);
}

void HubReplication::SendFriendRequestLeaderInfoResult(ClientHandle clientHd, ErrorType result, const UserInfoWire& info)
{
	const GameXmlContent& content = GetGameXmlContent();
	const auto found = content.masterClassTypeMap.find(info.leaderClass);
	const GameXmlContent::Master* master = (result == ErrorType::SUCCESS && found != content.masterClassTypeMap.end()) ? found->second : nullptr;

	PacketWriter<Sv::SA_FriendRequestLeaderInfo,1024> packet;
	packet.Write<u32>((u32)result);
	packet.WriteStringObj(info.nickname.data(), info.nickname.size());
	packet.WriteStringObj(info.statusMessage.data(), info.statusMessage.size());
	packet.Write<u16>((u16)info.level);
	packet.Write<u32>(master ? (u32)master->ID : 0);
	packet.Write<u32>(0);
	packet.Write<u32>(0);
	packet.Write<u32>(0);

	packet.Write<u16>(master ? (u16)master->skillIDs.size() : 0);
	if(master) {
		const LocalActorID characterID = (LocalActorID)((u32)LocalActorID::FIRST_SELF_MASTER + (i32)master->classType);
		for(i32 si = 0; si < (i32)master->skillIDs.size(); si++) {
			packet.Write<LocalActorID>(characterID);
			packet.Write<u32>((u32)master->skillIDs[si]);
			packet.Write<u8>((si < (i32)master->skillUnlocked.size()) ? master->skillUnlocked[si] : (u8)1);
			packet.Write<u8>(1);
			packet.Write<u16>(0);
		}
	}
	SendPacket(clientHd, packet);
}

void HubReplication::SendProfileTitles(ClientHandle clientHd, const PlayerProfile& profile)
{
	PacketWriter<Sv::SN_ProfileTitles,2048> packet;
	packet.Write<u16>((u16)profile.titles.size());
	foreach_const(it, profile.titles) {
		packet.Write<i32>(*it);
	}
	SendPacket(clientHd, packet);
}

void HubReplication::SendTitleSelectResult(ClientHandle clientHd, ErrorType result, i32 displayTitle, i32 statTitle)
{
	PacketWriter<Sv::SA_TitleSelect> packet;
	packet.Write<u32>((u32)result);
	packet.Write<i32>(displayTitle);
	packet.Write<i32>(statTitle);
	SendPacket(clientHd, packet);
}

void HubReplication::SendTitleAdd(ClientHandle clientHd, i32 titleIndex)
{
	PacketWriter<Sv::SN_TitleAdd> packet;
	packet.Write<i32>(titleIndex);
	SendPacket(clientHd, packet);
}

void HubReplication::SendSelectBadge(ClientHandle clientHd, u8 badgeType)
{
	PacketWriter<Sv::SA_SelectBadge> packet;
	packet.Write<u8>(badgeType);
	SendPacket(clientHd, packet);
}

void HubReplication::SendAchievementScore(ClientHandle clientHd, i32 achievementScore)
{
	PacketWriter<Sv::SN_AchieveInfo> packet;
	packet.Write<u8>(1); // packetNum
	packet.Write<i32>(achievementScore);
	packet.Write<u16>(0); // achList_count
	SendPacket(clientHd, packet);
}

void HubReplication::SendTierRecord(ClientHandle clientHd, const PlayerProfile& profile)
{
	const ProfileBadge* badge = profile.FindBadge(BADGE_TYPE_PVP_GOT);

	PacketWriter<Sv::SA_TierRecord> packet;
	packet.Write<u8>(0); // seasonId
	packet.Write<i32>(0); // allTierWin
	packet.Write<i32>(0); // allTierDraw
	packet.Write<i32>(0); // allTierLose
	packet.Write<i32>(0); // allTierLeave
	packet.Write<u16>(badge ? 1 : 0); // stageRecordList_count
	if(badge) {
		packet.Write<u8>(BADGE_TYPE_PVP_GOT); // pveStageType
		packet.Write<u8>(badge->tierLevel); // tierType
		packet.Write<u16>(0); // tierPoint
		packet.Write<u16>(0); // sectorId
		packet.Write<u8>(0); // sectorRanking
		packet.Write<i32>(0); // seasonalWin
		packet.Write<i32>(0); // seasonalDraw
		packet.Write<i32>(0); // seasonalLose
		packet.Write<i32>(0); // seasonalLeave
	}
	SendPacket(clientHd, packet);
}

void HubReplication::SendCharacterSkinSelectResult(ClientHandle clientHd, ErrorType result, ClassType classType, SkinIndex skinIndex)
{
	PacketWriter<Sv::SA_CharacterSkinSelect> packet;
	packet.Write<u32>((u32)result);
	packet.Write<ClassType>(classType);
	packet.Write<SkinIndex>(skinIndex);
	SendPacket(clientHd, packet);
}

void HubReplication::SendCharacterSkinUnlock(ClientHandle clientHd, ErrorType result, ClassType classType, SkinIndex skinIndex)
{
	PacketWriter<Sv::SN_CharacterSkinUnlock> packet;
	packet.Write<u32>((u32)result);
	packet.Write<ClassType>(classType);
	packet.Write<SkinIndex>(skinIndex);
	packet.Write<u32>(0);
	SendPacket(clientHd, packet);
}

void HubReplication::SendPveComradeInfo(ClientHandle clientHd, i32 available, i32 max)
{
	PacketWriter<Sv::SN_PveComradeInfo> packet;
	packet.Write<i32>(available);
	packet.Write<i32>(max);
	SendPacket(clientHd, packet);
}

void HubReplication::SendRecommendedFriends(ClientHandle clientHd, const eastl::vector<FriendCandidateWire>& candidates)
{
	PacketWriter<Sv::SN_RecommendedfriendList,1024> packet;
	packet.Write<u16>((u16)candidates.size());
	foreach_const(it, candidates) {
		packet.WriteStringObj(it->nickname.data(), it->nickname.size());
		packet.Write<u32>(it->leaderCreatureIndex);
	}
	SendPacket(clientHd, packet);
}

void HubReplication::SendFriendLeaderChanged(ClientHandle clientHd, const WideString& nickname, u32 creatureIndex)
{
	PacketWriter<Sv::SN_FriendLeaderChanged> packet;
	packet.WriteStringObj(nickname.data(), nickname.size());
	packet.Write<u32>(creatureIndex);
	SendPacket(clientHd, packet);
}

void HubReplication::SendFriendNicknameChanged(ClientHandle clientHd, const WideString& oldNickname, const WideString& newNickname)
{
	PacketWriter<Sv::SN_FriendNicknameChanged> packet;
	packet.WriteStringObj(oldNickname.data(), oldNickname.size());
	packet.WriteStringObj(newNickname.data(), newNickname.size());
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildMemberNicknameChanged(ClientHandle clientHd, const WideString& oldNickname, const WideString& newNickname)
{
	PacketWriter<Sv::SN_GuildmemberChgnickname> packet;
	packet.WriteStringObj(oldNickname.data(), oldNickname.size());
	packet.WriteStringObj(newNickname.data(), newNickname.size());
	SendPacket(clientHd, packet);
}

void HubReplication::SendDisconnectReason(ClientHandle clientHd, Sv::DisconnectReason reason)
{
	PacketWriter<Sv::SN_DisconnectReason> packet;
	packet.Write<u32>((u32)reason);
	SendPacket(clientHd, packet);
}

void HubReplication::SendAccountDataLobby(ClientHandle clientHd, const Account& account, const SocialWire& social, const GuildLoginWire& guild)
{
	// SN_RegionServicePolicy
	{
		PacketWriter<Sv::SN_RegionServicePolicy> packet;

		packet.Write<u16>(1); // newMasterRestrict_count
		packet.Write<u8>(1); // newMasterRestrict[0]

		packet.Write<u16>(1); // userGradePolicy_count
		packet.Write<u8>(5); // userGradePolicy[0].userGrade
		packet.Write<u16>(1); // userGradePolicy[0].benefits_count
		packet.Write<u8>(9); // userGradePolicy[0].benefits[0]

		packet.Write<u8>(2); // purchaseCCoinMethod
		packet.Write<u8>(1); // exchangeCCoinForGoldMethod
		packet.Write<u8>(0); // rewardCCoinMethod
		packet.Write<u8>(1); // pveRewardSlotOpenBuyChanceMethod

		packet.Write<u16>((u16)Config().regionBanMaster.size());
		for(auto id : Config().regionBanMaster) packet.Write<i32>(id);

		packet.Write<u16>((u16)Config().regionNewMaster.size());
		for(auto id : Config().regionNewMaster) packet.Write<i32>(id);

		packet.Write<u16>((u16)Config().eventBanMaster.size());
		for(auto id : Config().eventBanMaster) packet.Write<i32>(id);

		packet.Write<i32>(0x50000); // checkPeriodSec
		packet.Write<i32>(0xA0000); // maxTalkCount
		packet.Write<i32>(0x780000); // blockPeriodSec

		packet.Write<u16>(0); // regionBanSkinList_count
		packet.Write<u16>(0); // pcCafeSkinList_count

		packet.Write<u8>(0); // useFatigueSystem

		SendPacket(clientHd, packet);
	}

	// SN_AllCharacterBaseData
	{
		PacketWriter<Sv::SN_AllCharacterBaseData,2048> packet;

		packet.Write<u16>(1); // charaList_count

		packet.Write<i32>(100000001); // charaList[0].masterID
		packet.Write<u16>(22); // charaList[0].baseStats_count

		// charaList[0].baseStats
		typedef Sv::SN_AllCharacterBaseData::Character::Stat Stat;
		packet.Write(Stat{ 0, 2400.f });
		packet.Write(Stat{ 2, 200.f });
		packet.Write(Stat{ 37, 120.f });
		packet.Write(Stat{ 5, 5.f });
		packet.Write(Stat{ 42, 0.6f });
		packet.Write(Stat{ 7, 92.3077f });
		packet.Write(Stat{ 9, 3.f });
		packet.Write(Stat{ 10, 150.f });
		packet.Write(Stat{ 18, 100.f });
		packet.Write(Stat{ 13, 100.f });
		packet.Write(Stat{ 14, 100.f });
		packet.Write(Stat{ 15, 100.f });
		packet.Write(Stat{ 52, 100.f });
		packet.Write(Stat{ 16, 1.f });
		packet.Write(Stat{ 29, 20.f });
		packet.Write(Stat{ 23, 9.f });
		packet.Write(Stat{ 31, 14.f });
		packet.Write(Stat{ 22, 2.f });
		packet.Write(Stat{ 54, 15.f });
		packet.Write(Stat{ 63, 3.f });
		packet.Write(Stat{ 64, 150.f });
		packet.Write(Stat{ 55, 15.f });

		packet.Write<u16>(7); // charaList[0].skillData_count

		// charaList[0].skillData
		typedef Sv::SN_AllCharacterBaseData::Character::SkillRatio SkillR;
		packet.Write(SkillR{ 180010020, 355.f, 0.42f, 0.f, 0.f, 0.f });
		packet.Write(SkillR{ 180010040, 995.f, 0.81f, 0.f, 0.f, 0.1f });
		packet.Write(SkillR{ 180010010, 550.f, 0.56f, 0.f, 0.f, 0.f });
		packet.Write(SkillR{ 180010030, 0.f, 0.f, 0.f, 0.f, 0.f });
		packet.Write(SkillR{ 180010050, 680.f, 0.37f, 0.f, 0.f, 0.f });
		packet.Write(SkillR{ 180010000, 0.f, 1.0f, 0.f, 0.f, 0.f });
		packet.Write(SkillR{ 180010002, 0.f, 1.0f, 0.f, 0.f, 0.f });

		packet.Write<i32>(1); // cur
		packet.Write<i32>(1); // max

		SendPacket(clientHd, packet);
	}

	const GameXmlContent& content = GetGameXmlContent();

	SendProfileCharacters(clientHd, account.profile);

	// SN_ProfileWeapons
	{
		PacketWriter<Sv::SN_ProfileWeapons,4096> packet;

		u16 weaponCount = content.masters.size() * 3;
		packet.Write<u16>(weaponCount); // weaponList_count

		foreach_const(it, content.masters) {
			const GameXmlContent::Master& master = *it;

			Sv::SN_ProfileWeapons::Weapon weapon;
			weapon.characterID = (LocalActorID)((u32)LocalActorID::FIRST_SELF_MASTER + (i32)master.classType);

			for(int wi = 0; wi < 3; wi++) {
				weapon.weaponType = wi+1;
				// FIXME: because we load weapons from WEAPON.xml instead of CREATURE_CHARACTER.xml
				// we don't get the default weapons. This can be fixed later when we have a real unlock system.
				// - LordSk (10/10/2021)
				weapon.weaponIndex = master.weaponIDs[1 + wi*4];
				weapon.grade = 0;
				weapon.isUnlocked = wi == 0;
				weapon.isActivated = wi == 0;
				packet.Write(weapon);
			}
		}

		SendPacket(clientHd, packet);
	}

	SendMyGuild(clientHd, guild.tag, guild.dissolutionDate, guild.firstTodayRollCall);

	// SN_ProfileMasterGears
	{
		PacketWriter<Sv::SN_ProfileMasterGears> packet;

		packet.Write<u16>(0); // masterGears_count

		SendPacket(clientHd, packet);
	}

	SendProfileItems(clientHd, account.profile);

	// SN_ProfileSkills
	{
		PacketWriter<Sv::SN_ProfileSkills,8192> packet;

		packet.Write<u8>(1); // packetNum

		i32 skillCount = 0;
		foreach_const(it, content.masters) {
			foreach_const(skill, it->skillIDs) {
				skillCount++;
			}
		}
		packet.Write<u16>(skillCount); // skills_count

		foreach_const(it, content.masters) {
			const LocalActorID characterID = (LocalActorID)((u32)LocalActorID::FIRST_SELF_MASTER + (i32)it->classType);
			for(int si = 0; si < (int)it->skillIDs.size(); si++) {
				packet.Write(characterID);
				packet.Write(it->skillIDs[si]);
				const u8 unlocked = (si < (int)it->skillUnlocked.size()) ? it->skillUnlocked[si] : (u8)1;
				packet.Write<u8>(unlocked);
				packet.Write<u8>(1);
				packet.Write<u16>(0);
			}
		}

		SendPacket(clientHd, packet);
	}

	SendProfileTitles(clientHd, account.profile);

	SendProfileCharacterSkins(clientHd, account.profile);

	SendAccountInfo(clientHd, account);

	// SN_AccountExtraInfo
	{
		PacketWriter<Sv::SN_AccountExtraInfo> packet;

		// membership
		Sv::SN_AccountExtraInfo::UserGrade grade = {
			5,
			1,
			CurrentFiletimeTimestampUTC() + (1*24*3600*10000000ull),
			0,
			0,
			0
		};

		packet.WriteVec(&grade, 1);
		packet.Write<i32>(0); // activityPoint
		packet.Write<u8>(0); // activityRewaredState

		SendPacket(clientHd, packet);
	}

	// SN_AccountEquipmentList
	{
		PacketWriter<Sv::SN_AccountEquipmentList> packet;

		packet.Write<i32>(-1);

		SendPacket(clientHd, packet);
	}

	// SN_Unknown_62472
	{
		PacketWriter<Sv::SN_Unknown_62472> packet;

		packet.Write<u8>(1);

		SendPacket(clientHd, packet);
	}

	// SN_FriendList
	{
		PacketWriter<Sv::SN_FriendList,8192> packet;

		packet.Write<u16>((u16)social.friends.size());
		foreach_const(it, social.friends) {
			packet.WriteStringObj(it->nickname.data(), (i32)it->nickname.size());
			packet.Write<u32>(it->leaderCreatureIndex);
			packet.Write<u8>(it->state);
			packet.Write<u16>(it->level);
			packet.Write<u8>(it->isFavorite);
			packet.Write<u8>(it->isComrade);
			packet.Write<u8>(0);
			packet.Write<i64>(it->lastLogoutDate);
		}

		SendPacket(clientHd, packet);
	}

	SendPveComradeInfo(clientHd, eastl::max(0, Config().ServiceRuleComradeCountPerDay - account.profile.comradeUsed), Config().ServiceRuleComradeCountPerDay);

	// SN_AchieveUpdate
	{
		PacketWriter<Sv::SN_AchieveUpdate> packet;

		packet.Write<i32>(AchievementScoreOf(account.profile)); // achievementScore
		packet.Write<i32>(300190005); // index
		packet.Write<i32>(1); // type
		packet.Write<u8>(0); // isCleared
		packet.Write<u16>(0); // achievedList_count
		packet.Write<i64>(6); // progressInt64
		packet.Write<i64>(6); // date

		SendPacket(clientHd, packet);
	}

	// SN_FriendRequestList
	{
		PacketWriter<Sv::SN_FriendRequestList,8192> packet;

		packet.Write<u16>((u16)social.requests.size());
		foreach_const(it, social.requests) {
			packet.WriteStringObj(it->nickname.data(), (i32)it->nickname.size());
			packet.Write<u32>(it->leaderCreatureIndex);
		}

		SendPacket(clientHd, packet);
	}

	// SN_BlockList
	{
		PacketWriter<Sv::SN_BlockList,8192> packet;

		packet.Write<u16>((u16)social.blocks.size());
		foreach_const(it, social.blocks) {
			packet.WriteStringObj(it->data(), (i32)it->size());
		}

		SendPacket(clientHd, packet);
	}

	SendMailUnreadNotice(clientHd, account.profile.CountMail());

	SendWarehouseItems(clientHd, account.profile);

	// SN_MutualFriendList
	{
		PacketWriter<Sv::SN_MutualFriendList> packet;

		packet.Write<u16>(0); // candidates_count

		SendPacket(clientHd, packet);
	}

	if(guild.inGuild) SendGuildMemberStatus(clientHd, guild.statuses);

	SendMoney(clientHd, account.profile.gold, AssetChangeReason::INITIALIZE);
	SendCCoin(clientHd, account.profile.ccoin, AssetChangeReason::INITIALIZE);

	// SN_UpdateEntrySystem
	{
		PacketWriter<Sv::SN_UpdateEntrySystem,2048> packet;

		packet.Write<u16>(7); // entrySystemListCount

		{
			packet.Write<u32>(210036011); // entrySystemIndex

			// areaList
			const Sv::SN_UpdateEntrySystem::Area areaList[] = {
				{ 2, AreaIndex(190009205) }
			};
			packet.WriteVec(areaList, ARRAY_COUNT(areaList));

			// stageList
			packet.Write<u16>(1);
			packet.Write<u8>(2); // areaKey
			packet.Write<i32>(200101330); // stageIndex
			const u8 gametypes[] = { 4, 6 };
			packet.WriteVec(gametypes, ARRAY_COUNT(gametypes));
		}
		{
			packet.Write<u32>(210036010); // entrySystemIndex

			// areaList
			const Sv::SN_UpdateEntrySystem::Area areaList[] = {
				{ 3, AreaIndex(190009204) }
			};
			packet.WriteVec(areaList, ARRAY_COUNT(areaList));

			// stageList
			packet.Write<u16>(1);
			packet.Write<u8>(3); // areaKey
			packet.Write<i32>(200101320); // stageIndex
			const u8 gametypes[] = { 4, 6 };
			packet.WriteVec(gametypes, ARRAY_COUNT(gametypes));
		}
		{
			packet.Write<u32>(210037002); // entrySystemIndex

			// areaList
			const Sv::SN_UpdateEntrySystem::Area areaList[] = {
				{ 4, AreaIndex(190004000) }
			};
			packet.WriteVec(areaList, ARRAY_COUNT(areaList));

			// stageList
			packet.Write<u16>(1);
			packet.Write<u8>(4); // areaKey
			packet.Write<i32>(200000100); // stageIndex
			const u8 gametypes[] = { 1 };
			packet.WriteVec(gametypes, ARRAY_COUNT(gametypes));
		}
		{
			packet.Write<u32>(210037000); // entrySystemIndex

			// areaList
			const Sv::SN_UpdateEntrySystem::Area areaList[] = {
				{ 5, AreaIndex(190000006) },
				{ 6, AreaIndex(190000007) },
				{ 7, AreaIndex(190000008) },
				{ 8, AreaIndex(190000009) },
				{ 9, AreaIndex(190000010) },
				{ 10, AreaIndex(190000011) },
			};
			packet.WriteVec(areaList, ARRAY_COUNT(areaList));

			// stageList
			packet.Write<u16>(12);
			{
				packet.Write<u8>(5); // areaKey
				packet.Write<i32>(200007101); // stageIndex
				const u8 gametypes[] = { 1 };
				packet.WriteVec(gametypes, ARRAY_COUNT(gametypes));
			}
			{
				packet.Write<u8>(5); // areaKey
				packet.Write<i32>(200007103); // stageIndex
				const u8 gametypes[] = { 1 };
				packet.WriteVec(gametypes, ARRAY_COUNT(gametypes));
			}
			{
				packet.Write<u8>(6); // areaKey
				packet.Write<i32>(200007201); // stageIndex
				const u8 gametypes[] = { 1 };
				packet.WriteVec(gametypes, ARRAY_COUNT(gametypes));
			}
			{
				packet.Write<u8>(6); // areaKey
				packet.Write<i32>(200007203); // stageIndex
				const u8 gametypes[] = { 1 };
				packet.WriteVec(gametypes, ARRAY_COUNT(gametypes));
			}
			{
				packet.Write<u8>(7); // areaKey
				packet.Write<i32>(200007301); // stageIndex
				const u8 gametypes[] = { 1 };
				packet.WriteVec(gametypes, ARRAY_COUNT(gametypes));
			}
			{
				packet.Write<u8>(7); // areaKey
				packet.Write<i32>(200007303); // stageIndex
				const u8 gametypes[] = { 1 };
				packet.WriteVec(gametypes, ARRAY_COUNT(gametypes));
			}
			{
				packet.Write<u8>(8); // areaKey
				packet.Write<i32>(200007401); // stageIndex
				const u8 gametypes[] = { 1 };
				packet.WriteVec(gametypes, ARRAY_COUNT(gametypes));
			}
			{
				packet.Write<u8>(8); // areaKey
				packet.Write<i32>(200007403); // stageIndex
				const u8 gametypes[] = { 1 };
				packet.WriteVec(gametypes, ARRAY_COUNT(gametypes));
			}
			{
				packet.Write<u8>(9); // areaKey
				packet.Write<i32>(200007501); // stageIndex
				const u8 gametypes[] = { 1 };
				packet.WriteVec(gametypes, ARRAY_COUNT(gametypes));
			}
			{
				packet.Write<u8>(9); // areaKey
				packet.Write<i32>(200007503); // stageIndex
				const u8 gametypes[] = { 1 };
				packet.WriteVec(gametypes, ARRAY_COUNT(gametypes));
			}
			{
				packet.Write<u8>(10); // areaKey
				packet.Write<i32>(200007601); // stageIndex
				const u8 gametypes[] = { 1 };
				packet.WriteVec(gametypes, ARRAY_COUNT(gametypes));
			}
			{
				packet.Write<u8>(10); // areaKey
				packet.Write<i32>(200007603); // stageIndex
				const u8 gametypes[] = { 1 };
				packet.WriteVec(gametypes, ARRAY_COUNT(gametypes));
			}
		}
		{
			packet.Write<u32>(210037006); // entrySystemIndex

			// areaList
			const Sv::SN_UpdateEntrySystem::Area areaList[] = {
				{ 11, AreaIndex(190001000) }
			};
			packet.WriteVec(areaList, ARRAY_COUNT(areaList));

			// stageList
			packet.Write<u16>(1);
			packet.Write<u8>(11); // areaKey
			packet.Write<i32>(200011109); // stageIndex
			const u8 gametypes[] = { 1 };
			packet.WriteVec(gametypes, ARRAY_COUNT(gametypes));
		}
		{
			packet.Write<u32>(210036812); // entrySystemIndex

			// areaList
			const Sv::SN_UpdateEntrySystem::Area areaList[] = {
				{ 1, AreaIndex(190002101) }
			};
			packet.WriteVec(areaList, ARRAY_COUNT(areaList));

			// stageList
			// stageList
			packet.Write<u16>(3);
			{
				packet.Write<u8>(1); // areaKey
				packet.Write<i32>(200020102); // stageIndex
				const u8 gametypes[] = { 4, 6 };
				packet.WriteVec(gametypes, ARRAY_COUNT(gametypes));
			}
			{
				packet.Write<u8>(1); // areaKey
				packet.Write<i32>(200101000); // stageIndex
				const u8 gametypes[] = { 4, 6, 5 };
				packet.WriteVec(gametypes, ARRAY_COUNT(gametypes));
			}
			{
				packet.Write<u8>(1); // areaKey
				packet.Write<i32>(200006112); // stageIndex
				const u8 gametypes[] = { 4 };
				packet.WriteVec(gametypes, ARRAY_COUNT(gametypes));
			}
		}
		{
			packet.Write<u32>(210037003); // entrySystemIndex

			// areaList
			const Sv::SN_UpdateEntrySystem::Area areaList[] = {
				{ 18, AreaIndex(190002200) }
			};
			packet.WriteVec(areaList, ARRAY_COUNT(areaList));

			// stageList
			packet.Write<u16>(1);
			packet.Write<u8>(18); // areaKey
			packet.Write<i32>(200006203); // stageIndex
			const u8 gametypes[] = { 7 };
			packet.WriteVec(gametypes, ARRAY_COUNT(gametypes));
		}


		SendPacket(clientHd, packet);
	}
}

void HubReplication::SendGameReady(ClientHandle clientHd)
{
	Sv::SA_GameReady ready;
	ready.waitingTimeMS = 3000;
	ready.serverTimestamp = (i64)TimeDiffMs(TimeRelNow());
	ready.readyElapsedMS = 0;
	SendPacket(clientHd, ready);

	Sv::SN_NotifyIngameSkillPoint notify;
	notify.userId = UserID(1);
	notify.skillPoint = 1;
	SendPacket(clientHd, notify);

	Sv::SN_NotifyTimestamp notifyTimestamp;
	notifyTimestamp.serverTimestamp = (i64)TimeDiffMs(TimeRelNow());
	notifyTimestamp.curCount = 4;
	notifyTimestamp.maxCount = 5;
	SendPacket(clientHd, notifyTimestamp);

	/*
	// Sv::SN_RunClientLevelEventSeq
	{
		Sv::SN_RunClientLevelEventSeq seq;
		seq.needCompleteTriggerAckID = -1;
		seq.rootEventID = 218;
		seq.caller = 0;
		seq.serverTime = (i64)TimeDiffMs(TimeRelNow());
		LOG("[client%03d] Server :: SN_RunClientLevelEventSeq", clientID);
		SendPacket(clientHd, seq);
	}
	// Sv::SN_RunClientLevelEventSeq
	{
		Sv::SN_RunClientLevelEventSeq seq;
		seq.needCompleteTriggerAckID = -1;
		seq.rootEventID = 219;
		seq.caller = 0;
		seq.serverTime = (i64)TimeDiffMs(TimeRelNow());
		LOG("[client%03d] Server :: SN_RunClientLevelEventSeq", clientID);
		SendPacket(clientHd, seq);
	}
	// Sv::SN_RunClientLevelEventSeq
	{
		Sv::SN_RunClientLevelEventSeq seq;
		seq.needCompleteTriggerAckID = -1;
		seq.rootEventID = 274;
		seq.caller = 0;
		seq.serverTime = (i64)TimeDiffMs(TimeRelNow());
		LOG("[client%03d] Server :: SN_RunClientLevelEventSeq", clientID);
		SendPacket(clientHd, seq);
	}
	// Sv::SN_RunClientLevelEvent
	{
		Sv::SN_RunClientLevelEvent event;
		event.eventID = 48;
		event.caller = 0;
		event.serverTime = (i64)TimeDiffMs(TimeRelNow());
		LOG("[client%03d] Server :: SN_RunClientLevelEvent", clientID);
		SendPacket(clientHd, event);
	}
	// Sv::SN_RunClientLevelEventSeq
	{
		Sv::SN_RunClientLevelEventSeq seq;
		seq.needCompleteTriggerAckID = 1000000;
		seq.rootEventID = 1000001;
		seq.caller = 21035;
		seq.serverTime = (i64)TimeDiffMs(TimeRelNow());
		LOG("[client%03d] Server :: SN_RunClientLevelEventSeq", clientID);
		SendPacket(clientHd, seq);
	}
	// Sv::SN_RunClientLevelEvent
	{
		Sv::SN_RunClientLevelEvent event;
		event.eventID = 150;
		event.caller = 21035;
		event.serverTime = (i64)TimeDiffMs(TimeRelNow());
		LOG("[client%03d] Server :: SN_RunClientLevelEvent", clientID);
		SendPacket(clientHd, event);
	}
	*/

	/*
	Sv::SN_NotifyIsInSafeZone safe;
	safe.userID = 1;
	safe.inSafeZone = 1;
	LOG("[client%03d] Server :: SN_NotifyIsInSafeZone", clientID);
	SendPacket(clientHd, safe);
	*/
}

void HubReplication::SendCalendar(ClientHandle clientHd)
{
	// SA_CalendarDetail
	{
		PacketWriter<Sv::SA_CalendarDetail,2048> packet;

		const u64 now = CurrentFiletimeTimestampUTC();
		const u64 before = now - (2*24*3600*10000000ull); // 2 days before
		const u64 after = now + (2*24*3600*10000000ull); // 2 days after

		packet.Write<u64>(now); // todayUTCDateTime

		const Sv::SA_CalendarDetail::Event events[] = {
			{
				4,
				80602001,
				before,
				after
			},
			{
				4,
				80602002,
				before,
				after
			},
			{
				4,
				80602003,
				before,
				after
			},
			{
				4,
				80602004,
				before,
				after
			},
			{
				4,
				80602006,
				before,
				after
			},
			{
				4,
				80602007,
				before,
				after
			},
			{
				4,
				80602005,
				before,
				after
			},
			{
				4,
				70600005,
				before,
				after
			},
			{
				4,
				70600006,
				before,
				after
			},
			{
				4,
				70600008,
				before,
				after
			},
			{
				4,
				70600009,
				before,
				after
			},
			{
				4,
				70600010,
				before,
				after
			},
			{
				4,
				70600012,
				before,
				after
			},
			{
				4,
				70600002,
				before,
				after
			},
			{
				6,
				980000714,
				before,
				after
			},
			{
				6,
				980000168,
				before,
				after
			},
			{
				6,
				980000147,
				before,
				after
			},
			{
				6,
				980000735,
				before,
				after
			},
			{
				6,
				980000756,
				before,
				after
			},
			{
				6,
				980000777,
				before,
				after
			},
			{
				6,
				980000798,
				before,
				after
			},
			{
				6,
				980000819,
				before,
				after
			},
			{
				6,
				980000840,
				before,
				after
			},
			{
				6,
				980000861,
				before,
				after
			},
			{
				4,
				80602001,
				before,
				after
			},
			{
				4,
				80602002,
				before,
				after
			},
			{
				4,
				80602003,
				before,
				after
			},
			{
				4,
				80602004,
				before,
				after
			},
			{
				4,
				80602006,
				before,
				after
			},
			{
				4,
				80602007,
				before,
				after
			},
			{
				4,
				80602005,
				before,
				after
			},
			{
				4,
				70600005,
				before,
				after
			},
			{
				4,
				70600006,
				before,
				after
			},
			{
				4,
				70600008,
				before,
				after
			},
			{
				4,
				70600009,
				before,
				after
			},
			{
				4,
				70600010,
				before,
				after
			},
			{
				4,
				70600012,
				before,
				after
			},
			{
				4,
				70600002,
				before,
				after
			},
			{
				6,
				980000714,
				before,
				after
			},
			{
				6,
				980000168,
				before,
				after
			},
			{
				6,
				980000147,
				before,
				after
			},
			{
				6,
				980000735,
				before,
				after
			},
			{
				6,
				980000756,
				before,
				after
			},
			{
				6,
				980000777,
				before,
				after
			},
			{
				6,
				980000798,
				before,
				after
			},
			{
				6,
				980000819,
				before,
				after
			},
			{
				6,
				980000840,
				before,
				after
			},
			{
				6,
				980000861,
				before,
				after
			},
			{
				4,
				80602001,
				before,
				after
			},
			{
				4,
				80602002,
				before,
				after
			},
			{
				4,
				80602003,
				before,
				after
			},
			{
				4,
				80602004,
				before,
				after
			},
			{
				4,
				80602006,
				before,
				after
			},
			{
				4,
				80602007,
				before,
				after
			},
			{
				4,
				80602005,
				before,
				after
			},
			{
				4,
				70600005,
				before,
				after
			},
			{
				4,
				70600006,
				before,
				after
			},
			{
				4,
				70600008,
				before,
				after
			},
			{
				4,
				70600009,
				before,
				after
			},
			{
				4,
				70600010,
				before,
				after
			},
			{
				4,
				70600012,
				before,
				after
			},
			{
				4,
				70600002,
				before,
				after
			},
			{
				6,
				980000714,
				before,
				after
			},
			{
				6,
				980000168,
				before,
				after
			},
			{
				6,
				980000147,
				before,
				after
			},
			{
				6,
				980000735,
				before,
				after
			},
			{
				6,
				980000756,
				before,
				after
			},
			{
				6,
				980000777,
				before,
				after
			},
			{
				6,
				980000798,
				before,
				after
			},
			{
				6,
				980000819,
				before,
				after
			},
			{
				6,
				980000840,
				before,
				after
			},
			{
				6,
				980000861,
				before,
				after
			}
		};

		packet.WriteVec(events, ARRAY_COUNT(events));

		SendPacket(clientHd, packet);
	}
}

void HubReplication::SendAreaPopularity(ClientHandle clientHd, AreaIndex areaID)
{
	const GameXmlContent& content = GetGameXmlContent();
	bool known = false;
	for(auto& area : content.areaStages) {
		if(area.ID == areaID) { known = true; break; }
	}

	{
		Sv::SA_AreaPopularity packet;
		packet.errCode = known ? 0 : 1;
		SendPacket(clientHd, packet);
	}

	{
		PacketWriter<Sv::SN_AreaPopularity> packet;

		packet.Write(areaID);
		if(!known) {
			packet.Write<u16>(0);
			SendPacket(clientHd, packet);
			return;
		}
		i32 gameType = 1;
		for(auto& entry : content.entrySystems) {
			for(auto id : entry.areas) {
				if(id != areaID) continue;
				if(entry.entryType == "ENTRY_TYPE_SPORTS") gameType = 7;
			}
			for(auto id : entry.scheduleAreas) {
				if(id != areaID) continue;
				if(entry.entryType == "ENTRY_TYPE_SPORTS") gameType = 7;
			}
		}
		u16 count = 0;
		for(auto& area : content.areaStages) {
			if(area.ID != areaID) continue;
			for(auto stageID : area.stages) {
				(void)stageID;
				count++;
			}
		}
		packet.Write<u16>(count);
		for(auto& area : content.areaStages) {
			if(area.ID != areaID) continue;
			for(auto stageID : area.stages) {
				packet.Write(stageID);
				packet.Write<i32>(gameType);
				packet.Write<i32>(1);
			}
		}

		SendPacket(clientHd, packet);
	}
}

void HubReplication::SendPartyCreateSucess(ClientHandle clientHd, UserID ownerUserID, StageType stageType)
{
	PacketWriter<Sv::SA_PartyCreate> packet;

	//packet.Write<i32>(175); // retval (ERROR_TYPE_PARTY_CREATE_PENALTY_TIME) <- this one is silent
	packet.Write<i32>(0); // retval: success
	packet.Write(ownerUserID); // ownerUserID
	packet.Write(stageType); // stageType

	SendPacket(clientHd, packet);
}

void HubReplication::SendPartyCreateRefused(ClientHandle clientHd, ErrorType result, StageType stageType)
{
	ASSERT(result != ErrorType::SUCCESS);
	PacketWriter<Sv::SA_PartyCreate> packet;
	packet.Write<i32>((i32)result);
	packet.Write(UserID(0));
	packet.Write(stageType);
	SendPacket(clientHd, packet);
}

void HubReplication::SendPartyEnqueue(ClientHandle clientHd, StageIndex stageIndex)
{
	Sv::SA_EnqueueGame packet;
	packet.retval = 0;
	SendPacket(clientHd, packet);

	Sv::SN_EnqueueMatchingQueue matching;
	matching.stageIndex = stageIndex;
	matching.currentMatchingTimeMs = 0;
	matching.avgMatchingTimeMs = 121634;
	matching.disableMatchExpansion = 0;
	matching.isMatchingExpanded = 0;
	SendPacket(clientHd, matching);
}

void HubReplication::SendMatchingPartyFound(ClientHandle clientHd, const In::MN_MatchingPartyFound& matchingParty, StageIndex stageIndex, const eastl::fixed_vector<UserID,16>& rowIDs, u8 myTeam)
{
	PacketWriter<Sv::SQ_MatchingPartyFound,512> packet;

	packet.Write(matchingParty.sortieUID); // sortieID
	packet.Write(stageIndex);
	packet.Write(matchingParty.gameType);
	packet.Write(GameDefinition::System); // gameDefinitionType
	packet.Write(StageRule::Unfair); // stageRule

	// allies
	i32 alliesCount = 0;
	for(int i = 0; i < matchingParty.playerCount; i++) {
		if(matchingParty.playerList[i].team == myTeam) alliesCount++;
	}
	packet.Write<u16>(alliesCount);

	for(int i = 0; i < matchingParty.playerCount; i++) {
		const auto& p = matchingParty.playerList[i];
		if(p.team == myTeam) {
			packet.Write(rowIDs[i]);
			packet.WriteStringObj(p.name.data, p.name.len); // nickname
			packet.Write<u8>(p.isBot); // isBot
			packet.Write<i32>(0); // tier
			packet.Write<i32>(0); // tierGroupRanking
			packet.Write<i32>(0); // tierSeriesFlag
			packet.Write<i32>(0); // pvpRate
		}
	}

	// enemies
	i32 enemiesCount = 0;
	for(int i = 0; i < matchingParty.playerCount; i++) {
		if(matchingParty.playerList[i].team != myTeam) enemiesCount++;
	}
	packet.Write<u16>(enemiesCount);

	for(int i = 0; i < matchingParty.playerCount; i++) {
		const auto& p = matchingParty.playerList[i];
		if(p.team != myTeam) {
			packet.Write(rowIDs[i]);
			packet.WriteStringObj(p.name.data, p.name.len); // nickname
			packet.Write<u8>(p.isBot); // isBot
			packet.Write<i32>(0); // tier
			packet.Write<i32>(0); // tierGroupRanking
			packet.Write<i32>(0); // tierSeriesFlag
			packet.Write<i32>(0); // pvpRate
		}
	}

	// spectators
	packet.Write<u16>(0);

	// NOTE: if timeToWaitInSec is 0 there is no popup to accept
	packet.Write<i32>(30); // timeToWaitInSec
	packet.Write<u8>(1); // elementMain
	packet.Write<u8>(0); // elementSub

	SendPacket(clientHd, packet);
}

void HubReplication::OnClientDisconnect(ClientHandle clientHd)
{
	const i32 clientID = plidMap->Get(clientHd);
	playerState[clientID] = PlayerState::DISCONNECTED;
	playerClientHd[clientID] = ClientHandle::INVALID;
}

void HubReplication::PlayerRegisterMasterActor(ClientHandle clientHd, ActorUID masterActorUID, ClassType classType)
{
	LocalActorID laiLeader = (LocalActorID)((u32)LocalActorID::FIRST_SELF_MASTER + (i32)classType);
	ASSERT(laiLeader >= LocalActorID::FIRST_SELF_MASTER && laiLeader < LocalActorID::LAST_SELF_MASTER);

	PlayerForceLocalActorID(clientHd, masterActorUID, laiLeader);
}

void HubReplication::PlayerForceLocalActorID(ClientHandle clientHd, ActorUID actorUID, LocalActorID localActorID)
{
	const i32 clientID = plidMap->Get(clientHd);
	auto& map = playerLocalInfo[clientID].localActorIDMap;
	ASSERT(map.find(actorUID) == map.end());
	map.emplace(actorUID, localActorID);
}

LocalActorID HubReplication::GetLocalActorID(ClientHandle clientHd, ActorUID actorUID)
{
	const i32 clientID = plidMap->Get(clientHd);
	const auto& map = playerLocalInfo[clientID].localActorIDMap;
	auto found = map.find(actorUID);
	if(found != map.end()) {
		return found->second;
	}
	return LocalActorID::INVALID;
}

ActorUID HubReplication::GetWorldActorUID(ClientHandle clientHd, LocalActorID localActorID)
{
	const i32 clientID = plidMap->Get(clientHd);
	// TODO: second map, for this reverse lookup
	const auto& map = playerLocalInfo[clientID].localActorIDMap;
	foreach(it, map) {
		if(it->second == localActorID) {
			return it->first;
		}
	}

	return ActorUID::INVALID;
}

void HubReplication::UpdatePlayersLocalState()
{
	for(int clientID = 0; clientID < MAX_CLIENTS; clientID++) {
		if(playerState[clientID] != PlayerState::IN_GAME) continue;

		PlayerLocalInfo& localInfo = playerLocalInfo[clientID];
		auto& playerActorUIDSet = localInfo.actorUIDSet; // replicated actors UID set

		eastl::fixed_vector<ActorUID,2048,true> removedList;
		eastl::fixed_vector<ActorUID,2048,true> addedList;
		eastl::set_difference(playerActorUIDSet.begin(), playerActorUIDSet.end(), frameCur->actorUIDSet.begin(), frameCur->actorUIDSet.end(), eastl::back_inserter(removedList));
		eastl::set_difference(frameCur->actorUIDSet.begin(), frameCur->actorUIDSet.end(), playerActorUIDSet.begin(), playerActorUIDSet.end(), eastl::back_inserter(addedList));

		const ClientHandle clientHd = playerClientHd[clientID];

		// send destroy entity for deleted actors
		foreach(setIt, removedList) {
			const ActorUID actorUID = *setIt;

#ifdef CONF_DEBUG // we don't actually need to verify the actor was in the previous frame, but do it in debug mode anyway
			const auto actorIt = framePrev->actorUIDSet.find(actorUID);
			ASSERT(actorIt != framePrev->actorUIDSet.end());
			auto type = framePrev->actorType.find(actorUID);
			ASSERT(type != framePrev->actorType.end());
			switch(type->second) {
				case ActorType::PLAYER: {
					auto pm = framePrev->playerMap.find(actorUID);
					ASSERT(pm != framePrev->playerMap.end());
					ASSERT(pm->second->actorUID == actorUID);
				} break;

				case ActorType::NPC: {
					auto pm = framePrev->npcMap.find(actorUID);
					ASSERT(pm != framePrev->npcMap.end());
					ASSERT(pm->second->actorUID == actorUID);
				} break;

				default: {
					ASSERT_MSG(0, "case not handled");
				} break;
			}
#endif

			SendActorDestroy(clientHd, actorUID);

			// Remove LocalActorID link
			DeleteLocalActorID(clientHd, actorUID);
		}

		// send new spawns
		foreach(setIt, addedList) {
			const ActorUID actorUID = *setIt;

			// Create a LocalActorID link if none exists already
			// If one exists already, we have pre-allocated it (like with leader master)
			if(GetLocalActorID(clientHd, actorUID) == LocalActorID::INVALID) {
				CreateLocalActorID(clientHd, actorUID);
			}

			auto type = frameCur->actorType.find(actorUID);
			ASSERT(type != frameCur->actorType.end());

			switch(type->second) {
				case ActorType::PLAYER: {
					const auto pm = frameCur->playerMap.find(actorUID);
					ASSERT(pm != frameCur->playerMap.end());
					ASSERT(pm->second->actorUID == actorUID);
					SendActorPlayerSpawn(clientHd, *pm->second);
				} break;

				case ActorType::NPC: {
					const auto pm = frameCur->npcMap.find(actorUID);
					ASSERT(pm != frameCur->npcMap.end());
					ASSERT(pm->second->actorUID == actorUID);
					SendActorNpcSpawn(clientHd, *pm->second);
				} break;

				case ActorType::JUKEBOX: {
					ASSERT(actorUID == frameCur->jukebox.actorUID);
					SendJukeboxSpawn(clientHd, frameCur->jukebox);
				} break;

				default: {
					ASSERT_MSG(0, "case not handled");
				} break;
			}
		}

		playerActorUIDSet = frameCur->actorUIDSet;

		// TODO: remove, extra checks
#ifdef CONF_DEBUG
		auto& localActorIDMap = localInfo.localActorIDMap;
		foreach(it, playerActorUIDSet) {
			ASSERT(localActorIDMap.find(*it) != localActorIDMap.end());
		}
		foreach(it, localActorIDMap) {
			ASSERT(playerActorUIDSet.find(it->first) != playerActorUIDSet.end());
		}
		eastl::fixed_set<LocalActorID,2048> laiSet;
		foreach(it, localActorIDMap) {
			ASSERT(laiSet.find(it->second) == laiSet.end());
			laiSet.emplace(it->second);
		}
#endif
	}
}

void HubReplication::FrameDifference()
{
	// send position update

	eastl::fixed_vector<eastl::pair<ActorUID,Frame::Transform>, 2048> tfToSendList;
	eastl::fixed_vector<eastl::pair<ActorUID,Frame::ActionState>, 2048> atToSendList;
	eastl::fixed_vector<const ActorPlayer*, 2048> stockToSendList;

	// find if the position has changed since last frame
	foreach(it, frameCur->actorUIDSet) {
		const ActorUID actorUID = *it;
		auto type = frameCur->actorType.find(actorUID);
		ASSERT(type != frameCur->actorType.end());

		switch(type->second) {
			case ActorType::PLAYER: {
				// was present in last frame
				if(framePrev->actorUIDSet.find(actorUID) != framePrev->actorUIDSet.end()) {
					// transform
					{
						auto pf = framePrev->transformMap.find(actorUID);
						ASSERT(pf != framePrev->transformMap.end());
						const Frame::Transform& prev = pf->second;

						auto cf = frameCur->transformMap.find(actorUID);
						ASSERT(cf != frameCur->transformMap.end());
						const Frame::Transform& cur = cf->second;

						if(!prev.HasNotChanged(cur)) {
							tfToSendList.emplace_back(actorUID, cur);
						}
					}

					// title and badge
					{
						auto pp = framePrev->playerMap.find(actorUID);
						ASSERT(pp != framePrev->playerMap.end());
						const ActorPlayer& prev = *pp->second;

						auto cp = frameCur->playerMap.find(actorUID);
						ASSERT(cp != frameCur->playerMap.end());
						const ActorPlayer& cur = *cp->second;

						if(prev.displayTitle != cur.displayTitle || prev.statTitle != cur.statTitle ||
						   prev.badgeType != cur.badgeType || prev.badgeTierLevel != cur.badgeTierLevel) {
							stockToSendList.push_back(&cur);
						}
					}
				}

				// action state
				{
					auto cf = frameCur->actionStateMap.find(actorUID);
					ASSERT(cf != frameCur->actionStateMap.end());
					const Frame::ActionState& cur = cf->second;

					if(cur.actionState != ActionStateID::INVALID) {
						atToSendList.emplace_back(actorUID, cur);
					}
				}
			} break;

			case ActorType::NPC: {
				// nothing for now, NPCs don't change
			} break;

			case ActorType::JUKEBOX: {
				// was present in last frame
				if(framePrev->actorUIDSet.find(actorUID) != framePrev->actorUIDSet.end()) {
					const ActorJukebox& prev = framePrev->jukebox;
					const ActorJukebox& cur = frameCur->jukebox;

					ASSERT(prev.actorUID == cur.actorUID); // actually the same jukebox

					if(cur.currentSong.songID != SongID::INVALID) {
						if(prev.currentSong.songID != cur.currentSong.songID || prev.playStartTime != cur.playStartTime) {

							for(int clientID= 0; clientID < MAX_CLIENTS; clientID++) {
								if(playerState[clientID] != PlayerState::IN_GAME) continue;

								SendJukeboxPlay(playerClientHd[clientID], cur.currentSong.songID, cur.currentSong.requesterNick.data(), cur.playPosition);
							}
						}
					}

					bool doSendTracks = false;
					if(prev.tracks.size() == cur.tracks.size()) {
						for(int t = 0; t < cur.tracks.size(); t++) {
							if(prev.tracks[t].songID != cur.tracks[t].songID ||
							   prev.tracks[t].requesterNick.compare(cur.tracks[t].requesterNick)) {
								doSendTracks = true;
								break;
							}
						}
					}
					else {
						doSendTracks = true;
					}

					if(doSendTracks) {
						for(int clientID= 0; clientID < MAX_CLIENTS; clientID++) {
							if(playerState[clientID] != PlayerState::IN_GAME) continue;

							SendJukeboxQueue(playerClientHd[clientID], cur.tracks.data(), cur.tracks.size());
						}
					}
				}
			} break;

			default: ASSERT_MSG(0, "case not handled"); break;
		}
	}

	// send updates
	foreach(it, tfToSendList) {
		const auto& e = *it;
		const Frame::Transform& tf = e.second;

		Sv::SN_GamePlayerSyncByInt sync;
		sync.p3nPos = v2f(tf.pos);
		sync.p3nDir = v2f(tf.dir);
		sync.p3nEye = v2f(tf.eye);
		sync.nRotate = tf.rotate;
		sync.nSpeed = tf.speed;
		sync.nState = -1;
		sync.nActionIDX = -1;

		for(int clientID = 0; clientID < MAX_CLIENTS; clientID++) {
			if(playerState[clientID] != PlayerState::IN_GAME) continue;

			const ClientHandle clientHd = playerClientHd[clientID];
			sync.characterID = GetLocalActorID(clientHd, e.first);
			SendPacket(clientHd, sync);
		}
	}

	foreach(it, atToSendList) {
		const auto& e = *it;
		const Frame::ActionState& at = e.second;

		Sv::SN_PlayerSyncActionStateOnly packet;
		memset(&packet, 0, sizeof(packet));
		packet.state = at.actionState;
		packet.param1 = at.actionParam1;
		packet.param2 = at.actionParam2;
		packet.rotate = at.rotate;
		packet.upperRotate = at.upperRotate;

		for(int clientID= 0; clientID < MAX_CLIENTS; clientID++) {
			if(playerState[clientID] != PlayerState::IN_GAME) continue;

			const ClientHandle clientHd = playerClientHd[clientID];
			packet.characterID = GetLocalActorID(clientHd, e.first);
			SendPacket(clientHd, packet);
		}
	}

	foreach(it, stockToSendList) {
		for(int clientID = 0; clientID < MAX_CLIENTS; clientID++) {
			if(playerState[clientID] != PlayerState::IN_GAME) continue;

			SendPlayerStock(playerClientHd[clientID], **it);
		}
	}
}

void HubReplication::SendPlayerStock(ClientHandle clientHd, const ActorPlayer& actor)
{
	const LocalActorID localActorID = GetLocalActorID(clientHd, actor.actorUID);
	ASSERT(localActorID != LocalActorID::INVALID);

	PacketWriter<Sv::SN_GamePlayerStock> packet;

	packet.Write<LocalActorID>(localActorID); // playerID
	packet.WriteStringObj(actor.name.data()); // name
	packet.Write<ClassType>(actor.classType); // class_
	packet.Write<i32>(actor.displayTitle);
	packet.Write<i32>(actor.statTitle);
	packet.Write<u8>(actor.badgeType);
	packet.Write<u8>(actor.badgeTierLevel);
	packet.WriteStringObj(actor.guildTag.data()); // guildTag
	packet.Write<u8>(0); // vipLevel
	packet.Write<u8>(0); // staffType
	packet.Write<u8>(0); // isSubstituted

	SendPacket(clientHd, packet);
}

void HubReplication::SendActorPlayerSpawn(ClientHandle clientHd, const ActorPlayer& actor)
{
	DBG_ASSERT(actor.actorUID != ActorUID::INVALID);
	const LocalActorID localActorID = GetLocalActorID(clientHd, actor.actorUID);
	ASSERT(localActorID != LocalActorID::INVALID);

	// this is the main actor
	if(actor.parentActorUID == ActorUID::INVALID) {
		// SN_GameCreateActor
		{
			PacketWriter<Sv::SN_GameCreateActor> packet;

			packet.Write<LocalActorID>(localActorID); // objectID
			packet.Write<i32>(1);
			packet.Write<CreatureIndex>(actor.docID);
			packet.Write<i32>(-1);

			packet.Write(actor.pos);
			packet.Write(actor.dir);
			packet.Write<i32>(actor.spawnAnim);
			packet.Write<ActionStateID>(actor.actionState);
			packet.Write<i32>(actor.ownerID);
			packet.Write<u8>(actor.dirToNearPC);
			packet.Write<i32>(actor.wanderDist);
			packet.Write<i32>(actor.tagID);
			packet.Write<i32>(actor.faction);
			packet.Write<ClassType>(actor.classType);
			packet.Write<SkinIndex>(actor.skinIndex);
			packet.Write<i32>(actor.seed);


			WriteInitStat(packet, GetGameXmlContent().GetMaster(actor.classType).baseStats);




			packet.Write<u8>(1); // isInSight
			packet.Write<u8>(0); // isDead
			packet.Write<i64>((i64)TimeDiffMs(TimeRelNow())); // serverTime

			packet.Write<u16>(0); // meshChangeActionHistory_count

			SendPacket(clientHd, packet);
		}
	}
	// this is the sub actor
	else {
		const LocalActorID parentLocalActorID = GetLocalActorID(clientHd, actor.parentActorUID);
		ASSERT(parentLocalActorID != LocalActorID::INVALID);

		// SN_GameCreateSubActor
		{
			PacketWriter<Sv::SN_GameCreateSubActor> packet;

			packet.Write<LocalActorID>(localActorID); // objectID
			packet.Write<LocalActorID>(parentLocalActorID); // mainEntityID
			packet.Write<i32>(1);
			packet.Write<CreatureIndex>(actor.docID);
			packet.Write<i32>(-1);

			packet.Write(actor.pos);
			packet.Write(actor.dir);
			packet.Write<i32>(actor.spawnAnim);
			packet.Write<ActionStateID>(actor.actionState);
			packet.Write<i32>(actor.ownerID);
			packet.Write<i32>(actor.tagID);
			packet.Write<i32>(actor.faction);
			packet.Write<ClassType>(actor.classType);
			packet.Write<SkinIndex>(actor.skinIndex);
			packet.Write<i32>(actor.seed);


			WriteInitStat(packet, GetGameXmlContent().GetMaster(actor.classType).baseStats);




			packet.Write<u16>(0); // meshChangeActionHistory_count

			SendPacket(clientHd, packet);
		}
	}

	// SN_SpawnPosForMinimap
	{
		PacketWriter<Sv::SN_SpawnPosForMinimap> packet;

		packet.Write<LocalActorID>(localActorID); // objectID
		packet.Write(actor.pos); // p3nPos

		SendPacket(clientHd, packet);
	}

	SendPlayerStock(clientHd, actor);

	// SN_GamePlayerEquipWeapon
	{
		PacketWriter<Sv::SN_GamePlayerEquipWeapon> packet;

		packet.Write<LocalActorID>(localActorID); // characterID
		packet.Write<WeaponIndex>(GetGameXmlContent().GetMaster(actor.classType).defaultWeaponIDs[0]);
		packet.Write<f32>(0.f);
		packet.Write<f32>(0.f);

		SendPacket(clientHd, packet);
	}

	if(actor.parentActorUID == ActorUID::INVALID) {
		const bool isSelf = localActorID >= LocalActorID::FIRST_SELF_MASTER && localActorID < LocalActorID::LAST_SELF_MASTER;
		SendExp(clientHd, localActorID, actor.name, false, actor.accountLevel, isSelf ? actor.accountExp : 0);
	}

	/*
	if(stageType == StageType::CITY) {
		// SN_PlayerStateInTown
		{
			PacketWriter<> packet;

			packet.Write<LocalActorID>(localActorID); // playerID
			packet.Write<u8>(0); // playerStateInTown
			packet.Write<u16>(0); // matchingGameModes_count

			LOG("[client%03d] Server :: SN_PlayerStateInTown :: state=%d", clientID, -1);
			SendPacket<>(clientID, Sv::SN_PlayerStateInTownpacket);
		}
	}
	*/

	/*
	// SN_StatusSnapshot
	{
		PacketWriter<> packet;

		packet.Write<LocalActorID>(localActorID); // objectID
		packet.Write<u16>(1); // statusArray_count

		packet.Write<i32>(1230350000); // statusIndex
		packet.Write<u8>(1); // bEnabled
		packet.Write<i32>(0); // caster
		packet.Write<u8>(1); // overlapCount
		packet.Write<u8>(0); // customValue
		packet.Write<i32>(0); // durationTimeMs
		packet.Write<i32>(0); // remainTimeMs

		LOG("[client%03d] Server :: %s", clientID, PacketSerialize<Sv::SN_StatusSnapshot>(packet.data, packet.size));
		SendPacket<>(clientID, Sv::SN_StatusSnapshotpacket);
	}
	*/
}

void HubReplication::SendActorNpcSpawn(ClientHandle clientHd, const ActorNpc& actor)
{
	const i32 clientID = plidMap->Get(clientHd);

	DBG_ASSERT(actor.actorUID != ActorUID::INVALID);
	auto found = playerLocalInfo[clientID].localActorIDMap.find(actor.actorUID);
	ASSERT(found != playerLocalInfo[clientID].localActorIDMap.end());

	const LocalActorID localActorID = found->second;

	// SN_GameCreateActor
	{
		PacketWriter<Sv::SN_GameCreateActor> packet;

		packet.Write<LocalActorID>(localActorID); // objectID
		packet.Write<i32>(actor.type);
		packet.Write<CreatureIndex>(actor.docID);
		packet.Write<i32>(actor.localID);
		packet.Write(actor.pos);
		packet.Write(actor.dir);
		packet.Write<i32>(actor.spawnAnim);
		packet.Write<ActionStateID>(actor.actionState);
		packet.Write<i32>(actor.ownerID);
		packet.Write<u8>(actor.dirToNearPC);
		packet.Write<i32>(actor.wanderDist);
		packet.Write<i32>(actor.tagID);
		packet.Write<i32>(actor.faction);
		packet.Write<ClassType>(ClassType::NONE);
		packet.Write<SkinIndex>(SkinIndex::DEFAULT);
		packet.Write<i32>(actor.seed);


		packet.Write<u16>(0);
		packet.Write<u16>(0);




		packet.Write<u8>(1); // isInSight
		packet.Write<u8>(0); // isDead
		packet.Write<i64>((i64)TimeDiffMs(TimeRelNow())); // serverTime

		packet.Write<u16>(0); // meshChangeActionHistory_count

		SendPacket(clientHd, packet);
	}

	// SN_SpawnPosForMinimap
	{
		PacketWriter<Sv::SN_SpawnPosForMinimap> packet;

		packet.Write<LocalActorID>(localActorID); // objectID
		packet.Write(actor.pos); // p3nPos

		SendPacket(clientHd, packet);
	}
}

void HubReplication::SendJukeboxSpawn(ClientHandle clientHd, const HubReplication::ActorJukebox& actor)
{
	const i32 clientID = plidMap->Get(clientHd);

	DBG_ASSERT(actor.actorUID != ActorUID::INVALID);
	auto found = playerLocalInfo[clientID].localActorIDMap.find(actor.actorUID);
	ASSERT(found != playerLocalInfo[clientID].localActorIDMap.end());

	const LocalActorID localActorID = found->second;

	// SN_GameCreateActor
	{
		PacketWriter<Sv::SN_GameCreateActor> packet;

		packet.Write<LocalActorID>(localActorID); // objectID
		packet.Write<i32>(actor.type);
		packet.Write<CreatureIndex>(actor.docID);
		packet.Write<i32>(actor.localID);
		packet.Write(actor.pos);
		packet.Write(actor.dir);
		packet.Write<i32>(actor.spawnAnim);
		packet.Write<ActionStateID>(actor.actionState);
		packet.Write<i32>(actor.ownerID);
		packet.Write<u8>(actor.dirToNearPC);
		packet.Write<i32>(actor.wanderDist);
		packet.Write<i32>(actor.tagID);
		packet.Write<i32>(actor.faction);
		packet.Write<ClassType>(ClassType::NONE);
		packet.Write<SkinIndex>(SkinIndex::DEFAULT);
		packet.Write<i32>(actor.seed);


		packet.Write<u16>(0);
		packet.Write<u16>(0);




		packet.Write<u8>(1); // isInSight
		packet.Write<u8>(0); // isDead
		packet.Write<i64>((i64)TimeDiffMs(TimeRelNow())); // serverTime

		packet.Write<u16>(0); // meshChangeActionHistory_count

		SendPacket(clientHd, packet);
	}

	/*
	// SN_JukeboxHotTrackList
	{
		PacketWriter<> packet;

		packet.Write<u16>(0); // trackList_count

		LOG("[client%03d] Server :: SN_JukeboxHotTrackList ::", clientID);
		SendPacket<>(clientID, Sv::SN_JukeboxHotTrackListpacket);
	}
	*/

	SongID songID = actor.currentSong.songID;
	if(songID == SongID::INVALID) {
		songID = SongID::Default; // send lobby song by default
	}

	SendJukeboxPlay(clientHd, songID, actor.currentSong.requesterNick.data(), actor.playPosition);
	SendJukeboxQueue(clientHd, actor.tracks.data(), actor.tracks.size());
}

void HubReplication::SendActorDestroy(ClientHandle clientHd, ActorUID actorUID)
{
	const i32 clientID = plidMap->Get(clientHd);

	auto found = playerLocalInfo[clientID].localActorIDMap.find(actorUID);
	ASSERT(found != playerLocalInfo[clientID].localActorIDMap.end());
	const LocalActorID localActorID = found->second;

	Sv::SN_DestroyEntity packet;
	packet.objectID = localActorID;
	SendPacket(clientHd, packet);
}

void HubReplication::SendJukeboxPlay(ClientHandle clientHd, SongID songID, const wchar* requesterNick, i32 playPosInSec)
{
	PacketWriter<Sv::SN_JukeboxPlay> packet;

	packet.Write<i32>(0); // result
	packet.Write<SongID>(songID); // trackID
	packet.WriteStringObj(requesterNick); // nickname
	packet.Write<u16>(playPosInSec); // playPositionSec

	SendPacket(clientHd, packet);
}

void HubReplication::SendJukeboxQueue(ClientHandle clientHd, const ActorJukebox::Track* tracks, const i32 trackCount)
{
	PacketWriter<Sv::SN_JukeboxEnqueuedList> packet;

	packet.Write<u16>(trackCount); // trackList_count
	for(int i = 0; i < trackCount; i++) {
		packet.Write<SongID>(tracks[i].songID);
		packet.WriteStringObj(tracks[i].requesterNick.data(), tracks[i].requesterNick.size());
	}

	SendPacket(clientHd, packet);
}

void HubReplication::SendMasterSkillSlots(ClientHandle clientHd, const HubReplication::ActorPlayer& actor)
{
	DBG_ASSERT(actor.actorUID != ActorUID::INVALID);
	const LocalActorID localActorID = GetLocalActorID(clientHd, actor.actorUID);
	ASSERT(localActorID != LocalActorID::INVALID);

	const GameXmlContent& content = GetGameXmlContent();

	// SN_PlayerSkillSlot
	{
		PacketWriter<Sv::SN_PlayerSkillSlot> packet;

		packet.Write<LocalActorID>(localActorID); // characterID

		const GameXmlContent::Master& master = content.GetMaster(actor.classType);
		ASSERT(master.skillUnlocked.size() == master.skillIDs.size());

		packet.Write<u16>(master.skillIDs.size());
		for(size_t i = 0; i < master.skillIDs.size(); i++) {
			packet.Write<SkillID>(master.skillIDs[i]);
			packet.Write<u32>(0);
			packet.Write<u8>(1);
			packet.Write<u16>(0);
			packet.Write<u8>(master.skillUnlocked[i]);
			packet.Write<u8>(1);
		}

		packet.Write<SkillID>(SkillID::INVALID); // stageSkillIndex1
		packet.Write<SkillID>(SkillID::INVALID); // stageSkillIndex2
		packet.Write<SkillID>(master.skillIDs[0]); // currentSkillSlot1
		packet.Write<SkillID>(master.skillIDs[1]); // currentSkillSlot2
		packet.Write<SkillID>(master.skillIDs.back()); // shirkSkillSlot

		SendPacket(clientHd, packet);
	}
}

void HubReplication::SendInitialFrame(ClientHandle clientHd)
{
	// SN_ScanEnd
	SendPacketData<Sv::SN_ScanEnd>(clientHd, 0, nullptr);

	// SN_TownHudStatistics
	{
		PacketWriter<Sv::SN_TownHudStatistics> packet;

		packet.Write<u8>(0); // gameModeType
		packet.Write<u8>(0); // gameType
		packet.Write<u16>(3); // argList_count

		// arglist
		packet.Write<i32>(479);
		packet.Write<i32>(0);
		packet.Write<i32>(16);

		SendPacket(clientHd, packet);
	}
}

void HubReplication::CreateLocalActorID(ClientHandle clientHd, ActorUID actorUID)
{
	const i32 clientID = plidMap->Get(clientHd);

	PlayerLocalInfo& localInfo = playerLocalInfo[clientID];
	auto& localActorIDMap = localInfo.localActorIDMap;
	localActorIDMap.emplace(actorUID, localInfo.nextPlayerLocalActorID);
	localInfo.nextPlayerLocalActorID = (LocalActorID)((u32)localInfo.nextPlayerLocalActorID + 1);
	// TODO: find first free LocalActorID

	// TODO: start at 5000 for NPCs? Does it even matter?
}

void HubReplication::DeleteLocalActorID(ClientHandle clientHd, ActorUID actorUID)
{
	const i32 clientID = plidMap->Get(clientHd);

	auto& localActorIDMap = playerLocalInfo[clientID].localActorIDMap;
	localActorIDMap.erase(localActorIDMap.find(actorUID));
}

bool HubReplication::Frame::Transform::HasNotChanged(const Frame::Transform& other) const
{
	const f32 posEpsilon = 0.1f;
	if(fabs(pos.x - other.pos.x) > posEpsilon) return false;
	if(fabs(pos.y - other.pos.y) > posEpsilon) return false;
	if(fabs(pos.z - other.pos.z) > posEpsilon) return false;
	if(fabs(dir.x - other.dir.x) > posEpsilon) return false;
	if(fabs(dir.y - other.dir.y) > posEpsilon) return false;
	if(fabs(dir.z - other.dir.z) > posEpsilon) return false;
	if(fabs(eye.x - other.eye.x) > posEpsilon) return false;
	if(fabs(eye.y - other.eye.y) > posEpsilon) return false;
	if(fabs(eye.z - other.eye.z) > posEpsilon) return false;
	/*const f32 rotEpsilon = 0.01f;
	if(fabs(rotate - other.rotate) > rotEpsilon) return false;*/
	const f32 speedEpsilon = 0.1f;
	if(fabs(speed - other.speed) > speedEpsilon) return false;
	return true;
}

bool HubReplication::Frame::ActionState::HasNotChanged(const HubReplication::Frame::ActionState& other) const
{
	if(other.actionState == ActionStateID::INVALID) return true;
	if(actionState != other.actionState) return false;
	if(actionParam1 != other.actionParam1) return false;
	if(actionParam2 != other.actionParam2) return false;
	return true;
}
