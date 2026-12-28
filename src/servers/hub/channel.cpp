#include "channel.h"

#include "coordinator.h"
#include <common/packet_validator.h>
#include <mxm/game_content.h>
#include "game.h"

bool HubPacketHandler::Init(HubGame* game_)
{
	game = game_;
	replication = &game->replication;
	server = game->replication.server;
	return true;
}

void HubPacketHandler::OnClientsConnected(const eastl::pair<ClientHandle, Account*>* clientList, const i32 count)
{
	for(int i = 0; i < count; i++) {
		auto& it = clientList[i];
		game->OnPlayerConnect(it.first, it.second);
	}
}

void HubPacketHandler::OnClientsDisconnected(const ClientHandle* clientList, const i32 count)
{
	for(int i = 0; i < count; i++) {
		ClientHandle clientHd = clientList[i];
		game->OnPlayerDisconnect(clientHd);
	}
}

void HubPacketHandler::OnNewPacket(ClientHandle clientHd, const NetHeader& header, const u8* packetData)
{
	const i32 packetSize = header.size - sizeof(NetHeader);

#define HANDLE_CASE(PACKET) case Cl::PACKET::NET_ID: { HandlePacket_##PACKET(clientHd, header, packetData, packetSize); } break

	switch(header.netID) {
		HANDLE_CASE(CQ_CreateGuild);
		HANDLE_CASE(CQ_DissolveGuild);
		HANDLE_CASE(CQ_CancelGuildDissolution);
		HANDLE_CASE(CQ_QuitGuild);
		HANDLE_CASE(CQ_GetGuildInvitationList);
		HANDLE_CASE(CQ_GetGuildProfile);
		HANDLE_CASE(CQ_GetGuildMemberList);
		HANDLE_CASE(CQ_GetGuildHistoryList);
		HANDLE_CASE(CQ_GetGuildPublicProfile);
		HANDLE_CASE(CQ_GetGuildPublicProfileFromUser);
		HANDLE_CASE(CQ_GetGuildMemberStatusList);
		HANDLE_CASE(CQ_SetGuildEmblem);
		HANDLE_CASE(CQ_GetGuildRankingSeasonList);
		HANDLE_CASE(CQ_KickGuildMember);
		HANDLE_CASE(CQ_JoinGuild);
		HANDLE_CASE(CQ_GetGuildJoinRequestList);
		HANDLE_CASE(CQ_RespondGuildJoinRequest);
		HANDLE_CASE(CQ_InviteGuildMember);
		HANDLE_CASE(CQ_RespondGuildInvitation);
		HANDLE_CASE(CQ_SetGuildJoinType);
		HANDLE_CASE(CQ_SetGuildMemberClass);
		HANDLE_CASE(CQ_SetGuildMaster);
		HANDLE_CASE(CQ_CreateGuildMembership);
		HANDLE_CASE(CQ_DeleteGuildMembership);
		HANDLE_CASE(CQ_EditGuildMembership);
		HANDLE_CASE(CQ_EditGuildNotice);
		HANDLE_CASE(CQ_EditGuildIntro);
		HANDLE_CASE(CQ_SetGuildInterest);
		HANDLE_CASE(CQ_DonateToGuild);
		HANDLE_CASE(CQ_BuyGuildSkill);
		HANDLE_CASE(CQ_ExtendGuildLimitedSkill);
		HANDLE_CASE(CQ_EditGuildTag);
		HANDLE_CASE(CQ_GetGuildRankList);
		HANDLE_CASE(CQ_GetGuildRank);
		HANDLE_CASE(CQ_GetGuildRankRewardInfo);
		HANDLE_CASE(CQ_GetRecommendedGuildList);
		HANDLE_CASE(CQ_SearchGuild);
		HANDLE_CASE(CQ_GetPlayingGuildPvpList);
		HANDLE_CASE(CQ_WatchGuildPvp);

		HANDLE_CASE(CN_ReadyToLoadCharacter);
		HANDLE_CASE(CN_ReadyToLoadGameMap);
		HANDLE_CASE(CQ_TierRecord);
		HANDLE_CASE(CA_SetGameGvt);
		HANDLE_CASE(CA_CityLobbyJoinCity);
		HANDLE_CASE(CQ_GetCharacterInfo);
		HANDLE_CASE(CN_GamePlayerSyncByInt);
		HANDLE_CASE(CN_ChannelChatMessage);
		HANDLE_CASE(CQ_SetLeaderCharacter);
		HANDLE_CASE(CQ_CharacterUnlock);
		HANDLE_CASE(CQ_NpCharacterUnlock);
		HANDLE_CASE(CQ_GetUserInfo);
		HANDLE_CASE(CQ_FriendRequestLeaderInfo);
		HANDLE_CASE(CQ_TitleSelect);
		HANDLE_CASE(CQ_SelectBadge);
		HANDLE_CASE(CQ_SelectSkin);
		HANDLE_CASE(CQ_CharacterSkinUnlock);
		HANDLE_CASE(CQ_NpCharacterSkinUnlock);
		HANDLE_CASE(CN_GamePlayerSyncActionStateOnly);
		HANDLE_CASE(CQ_JukeboxQueueSong);
		HANDLE_CASE(CQ_WhisperSend);
		HANDLE_CASE(CN_CommunityChat);
		HANDLE_CASE(CQ_SaveSettings);
		HANDLE_CASE(CQ_CommunityStatusMessage);
		HANDLE_CASE(CQ_FriendRequest);
		HANDLE_CASE(CQ_FriendRequestRespond);
		HANDLE_CASE(CQ_FriendStateChange);
		HANDLE_CASE(CQ_FriendSetComrade);
		HANDLE_CASE(CQ_FriendUnsetComrade);
		HANDLE_CASE(CQ_FriendSetFavorite);
		HANDLE_CASE(CQ_FriendUnsetFavorite);
		HANDLE_CASE(CQ_FriendRemove);
		HANDLE_CASE(CheckDupNickname);
		HANDLE_CASE(SetNickname);
		HANDLE_CASE(CQ_CommunityBlockAdd);
		HANDLE_CASE(CQ_CommunityBlockRemove);
		HANDLE_CASE(CQ_MailShowList);
		HANDLE_CASE(CQ_MailWrite);
		HANDLE_CASE(CQ_MailRead);
		HANDLE_CASE(CQ_MailGetAttachment);
		HANDLE_CASE(CQ_MailGetAttachmentMulti);
		HANDLE_CASE(CQ_MailMove);
		HANDLE_CASE(CQ_MailGetNewMail);
		HANDLE_CASE(CQ_MailReportSpam);
		HANDLE_CASE(CQ_ItemDelete);
		HANDLE_CASE(CQ_WarehouseItemDelete);
		HANDLE_CASE(CQ_WarehouseItemChange);
		HANDLE_CASE(CQ_InventoryExpand);
		HANDLE_CASE(CN_InventoryRearrange);
		HANDLE_CASE(CN_WarehouseRearrange);
		HANDLE_CASE(CN_RequestShopItemList);
		HANDLE_CASE(CQ_BuyShopItem);
		HANDLE_CASE(CQ_ItemTrade);
		HANDLE_CASE(CQ_WarehouseExpand);
		HANDLE_CASE(CQ_ItemChange);
		HANDLE_CASE(CQ_ItemMerge);
		HANDLE_CASE(CQ_SellShopItem);
		HANDLE_CASE(CQ_PartyCreate);
		HANDLE_CASE(CQ_RTT_Time);
		HANDLE_CASE(CQ_LoadingProgressData);
		HANDLE_CASE(CQ_RequestCalendar);
		HANDLE_CASE(CQ_RequestAreaPopularity);
		HANDLE_CASE(CQ_PartyModify);
		HANDLE_CASE(CQ_PartyOptionModify);
		HANDLE_CASE(CQ_EnqueueGame);
		HANDLE_CASE(CA_SortieRoomFound);
		HANDLE_CASE(CN_SortieRoomConfirm);

		default: {
			NT_LOG("[client%x] Client :: Unknown packet :: size=%d netID=%d", clientHd, header.size, header.netID);
		} break;
	}

#undef HANDLE_CASE
}

void HubPacketHandler::OnMatchmakerPacket(const NetHeader& header, const u8* packetData)
{
	const i32 packetSize = header.size - sizeof(NetHeader);

	switch(header.netID) {
		// TODO: move this one to connector
		case In::MR_Handshake::NET_ID: {
			const In::MR_Handshake resp = SafeCast<In::MR_Handshake>(packetData, packetSize);
			if(resp.result == 1) {
				LOG("[MM] Connected to Matchmaker server");
			}
			else {
				WARN("[MM] handshake failed (%d)", resp.result);
				ASSERT_MSG(0, "mm handshake failed"); // should not happen
			}
		} break;

		case In::MR_PartyCreated::NET_ID: {
			const In::MR_PartyCreated resp = SafeCast<In::MR_PartyCreated>(packetData, packetSize);
			game->MmOnPartyCreated(resp.partyUID, resp.leader);
		} break;

		case In::MR_PartyEnqueued::NET_ID: {
			const In::MR_PartyEnqueued resp = SafeCast<In::MR_PartyEnqueued>(packetData, packetSize);
			game->MmOnPartyEnqueued(resp.partyUID);
		} break;

		case In::MN_MatchingPartyFound::NET_ID: {
			const In::MN_MatchingPartyFound resp = SafeCast<In::MN_MatchingPartyFound>(packetData, packetSize);
			game->MmOnMatchFound(resp);
		} break;
	}
}

void HubPacketHandler::HandlePacket_CQ_CreateGuild(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_CreateGuild>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_CreateGuild (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_CreateGuild>(packetData, packetSize));

	ConstBuffer buff(packetData, packetSize);
	const u16 nameLen = buff.Read<u16>();
	const wchar* name = (const wchar*)buff.ReadRaw(nameLen * sizeof(wchar));
	const u16 tagLen = buff.Read<u16>();
	const wchar* tag = (const wchar*)buff.ReadRaw(tagLen * sizeof(wchar));
	game->OnPlayerGuildCreate(clientHd, name, nameLen, tag, tagLen);
}

void HubPacketHandler::HandlePacket_CQ_SetGuildEmblem(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_SetGuildEmblem>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_SetGuildEmblem (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_SetGuildEmblem>(packetData, packetSize));

	const Cl::CQ_SetGuildEmblem& emblem = SafeCast<Cl::CQ_SetGuildEmblem>(packetData, packetSize);
	game->OnPlayerGuildSetEmblem(clientHd, (i32)emblem.field1_id_id);
}

void HubPacketHandler::HandlePacket_CQ_DissolveGuild(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_DissolveGuild>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_DissolveGuild (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_DissolveGuild>(packetData, packetSize));
	game->OnPlayerGuildDissolve(clientHd);
}

void HubPacketHandler::HandlePacket_CQ_CancelGuildDissolution(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_CancelGuildDissolution>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_CancelGuildDissolution (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_CancelGuildDissolution>(packetData, packetSize));
	game->OnPlayerGuildCancelDissolve(clientHd);
}

void HubPacketHandler::HandlePacket_CQ_QuitGuild(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_QuitGuild>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_QuitGuild (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_QuitGuild>(packetData, packetSize));
	game->OnPlayerGuildQuit(clientHd);
}

void HubPacketHandler::HandlePacket_CQ_GetGuildInvitationList(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_GetGuildInvitationList>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_GetGuildInvitationList (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_GetGuildInvitationList>(packetData, packetSize));
	game->OnPlayerGuildGetInvitations(clientHd);
}

void HubPacketHandler::HandlePacket_CQ_GetGuildProfile(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_GetGuildProfile>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_GetGuildProfile (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_GetGuildProfile>(packetData, packetSize));
	game->OnPlayerGuildGetProfile(clientHd);
}

void HubPacketHandler::HandlePacket_CQ_GetGuildMemberList(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_GetGuildMemberList>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_GetGuildMemberList (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_GetGuildMemberList>(packetData, packetSize));
	game->OnPlayerGuildGetMemberList(clientHd);
}

void HubPacketHandler::HandlePacket_CQ_GetGuildHistoryList(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_GetGuildHistoryList>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_GetGuildHistoryList (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_GetGuildHistoryList>(packetData, packetSize));
	game->OnPlayerGuildGetHistory(clientHd);
}

void HubPacketHandler::HandlePacket_CQ_GetGuildMemberStatusList(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_GetGuildMemberStatusList>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_GetGuildMemberStatusList (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_GetGuildMemberStatusList>(packetData, packetSize));
	game->OnPlayerGuildGetMemberStatus(clientHd);
}

void HubPacketHandler::HandlePacket_CQ_GetGuildPublicProfile(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_GetGuildPublicProfile>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_GetGuildPublicProfile (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_GetGuildPublicProfile>(packetData, packetSize));

	ConstBuffer buff(packetData, packetSize);
	const u16 len = buff.Read<u16>();
	const wchar* text = (const wchar*)buff.ReadRaw(len * sizeof(wchar));
	game->OnPlayerGuildGetPublicProfile(clientHd, text, len);
}

void HubPacketHandler::HandlePacket_CQ_GetGuildPublicProfileFromUser(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_GetGuildPublicProfileFromUser>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_GetGuildPublicProfileFromUser (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_GetGuildPublicProfileFromUser>(packetData, packetSize));

	ConstBuffer buff(packetData, packetSize);
	const u16 len = buff.Read<u16>();
	const wchar* text = (const wchar*)buff.ReadRaw(len * sizeof(wchar));
	game->OnPlayerGuildGetPublicProfileFromUser(clientHd, text, len);
}

void HubPacketHandler::HandlePacket_CN_ReadyToLoadCharacter(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CN_ReadyToLoadCharacter>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CN_ReadyToLoadCharacter (size=%d)", clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: CN_ReadyToLoadCharacter ::", clientHd);
	game->OnPlayerReadyToLoad(clientHd);
}

void HubPacketHandler::HandlePacket_CQ_TierRecord(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_TierRecord>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_TierRecord (size=%d)", clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: CQ_TierRecord ::", clientHd);
	game->OnPlayerTierRecord(clientHd);
}

void HubPacketHandler::HandlePacket_CN_ReadyToLoadGameMap(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CN_ReadyToLoadGameMap>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CN_ReadyToLoadGameMap (size=%d)", clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: CN_ReadyToLoadGame ::", clientHd);
	game->OnPlayerReadyToLoad(clientHd);
}

void HubPacketHandler::HandlePacket_CA_SetGameGvt(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CA_SetGameGvt>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CA_SetGameGvt (size=%d)", clientHd, packetSize);
		return;
	}
	const Cl::CA_SetGameGvt& gvt = SafeCast<Cl::CA_SetGameGvt>(packetData, packetSize);
	NT_LOG("[client%x] Client :: CA_SetGameGvt :: sendTime=%d virtualTime=%d unk=%d", clientHd, gvt.sendTime, gvt.virtualTime, gvt.unk);
}

void HubPacketHandler::HandlePacket_CA_CityLobbyJoinCity(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CA_CityLobbyJoinCity>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CA_CityLobbyJoinCity (size=%d)", clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: CA_CityLobbyJoinCity ::", clientHd);
	replication->SetPlayerAsInGame(clientHd);
}

void HubPacketHandler::HandlePacket_CQ_GetCharacterInfo(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_GetCharacterInfo>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_GetCharacterInfo (size=%d)", clientHd, packetSize);
		return;
	}
	const Cl::CQ_GetCharacterInfo& req = SafeCast<Cl::CQ_GetCharacterInfo>(packetData, packetSize);
	NT_LOG("[client%x] Client :: CQ_GetCharacterInfo :: characterID=0x%08x", clientHd, (u32)req.characterID);

	ActorUID actorUID = replication->GetWorldActorUID(clientHd, req.characterID);
	if(actorUID == ActorUID::INVALID) {
		WARN("Client sent an invalid actor (localActorID=%d)", req.characterID);
		return;
	}

	game->OnPlayerGetCharacterInfo(clientHd, actorUID);
}

void HubPacketHandler::HandlePacket_CN_GamePlayerSyncByInt(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CN_GamePlayerSyncByInt>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CN_GamePlayerSyncByInt (size=%d)", clientHd, packetSize);
		return;
	}
	const Cl::CN_GamePlayerSyncByInt& update = SafeCast<Cl::CN_GamePlayerSyncByInt>(packetData, packetSize);
	NT_LOG("[client%x] Client :: CN_GamePlayerSyncByInt :: { characterID=0x%08x p3nPos=(%g, %g, %g) p3nDir=(%g, %g, %g) p3nEye=(%g, %g, %g) nRotate=%g nSpeed=%g nState=%d nActionIDX=%d", clientHd, (u32)update.characterID, update.p3nPos.x, update.p3nPos.y, update.p3nPos.z, update.p3nDir.x, update.p3nDir.y, update.p3nDir.z, update.p3nEye.x, update.p3nEye.y, update.p3nEye.z, update.nRotate, update.nSpeed, (i32)update.nState, update.nActionIDX);

	ActorUID actorUID = replication->GetWorldActorUID(clientHd, update.characterID);
	if(actorUID == ActorUID::INVALID) {
		WARN("Client sent an invalid actor (localActorID=%d)", update.characterID);
		return;
	}

	game->OnPlayerUpdatePosition(clientHd, actorUID, f2v(update.p3nPos), f2v(update.p3nDir), f2v(update.p3nEye), update.nRotate, update.nSpeed, update.nState, update.nActionIDX);
}

void HubPacketHandler::HandlePacket_CN_ChannelChatMessage(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CN_ChannelChatMessage>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CN_ChannelChatMessage (size=%d)", clientHd, packetSize);
		return;
	}
	ConstBuffer buff(packetData, packetSize);
	i32 chatType = buff.Read<i32>();
	const u16 msgLen = buff.Read<u16>();
	const wchar* msg = (wchar*)buff.ReadRaw(msgLen * 2);

	NT_LOG("[client%x] Client :: CN_ChannelChatMessage :: chatType=%d msg='%.*S'", clientHd, chatType, msgLen, msg);

	game->OnPlayerChatMessage(clientHd, chatType, msg, msgLen);
}

void HubPacketHandler::HandlePacket_CQ_SetLeaderCharacter(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_SetLeaderCharacter>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_SetLeaderCharacter (size=%d)", clientHd, packetSize);
		return;
	}
	const Cl::CQ_SetLeaderCharacter& leader = SafeCast<Cl::CQ_SetLeaderCharacter>(packetData, packetSize);
	NT_LOG("[client%x] Client :: CQ_SetLeaderCharacter :: characterID=0x%08x skinIndex=%d", clientHd, (u32)leader.characterID, (i32)leader.skinIndex);

	game->OnPlayerSetLeaderCharacter(clientHd, leader.characterID, leader.skinIndex);
}

void HubPacketHandler::HandlePacket_CN_GamePlayerSyncActionStateOnly(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CN_GamePlayerSyncActionStateOnly>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CN_GamePlayerSyncActionStateOnly (size=%d)", clientHd, packetSize);
		return;
	}
	const Cl::CN_GamePlayerSyncActionStateOnly& sync = SafeCast<Cl::CN_GamePlayerSyncActionStateOnly>(packetData, packetSize);

	const char* stateStr = ActionStateToString(sync.state);

	NT_LOG("[client%x] Client :: CN_GamePlayerSyncActionStateOnly :: {", clientHd);
	NT_LOG("	characterID=0x%08x", (u32)sync.characterID);
	NT_LOG("	nState=%d (%s)", (i32)sync.state, stateStr);
	NT_LOG("	bApply=%d", sync.bApply);
	NT_LOG("	param1=%d", sync.param1);
	NT_LOG("	param2=%d", sync.param2);
	NT_LOG("	i4=%d", sync.i4);
	NT_LOG("	rotate=%g", sync.rotate);
	NT_LOG("	upperRotate=%g", sync.upperRotate);
	NT_LOG("}");

	ActorUID actorUID = replication->GetWorldActorUID(clientHd, sync.characterID);
	if(actorUID == ActorUID::INVALID) {
		WARN("Client sent an invalid actor (localActorID=%d)", sync.characterID);
		return;
	}

	game->OnPlayerSyncActionState(clientHd, actorUID, sync.state, sync.param1, sync.param2, sync.rotate, sync.upperRotate);
}

void HubPacketHandler::HandlePacket_CQ_JukeboxQueueSong(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_JukeboxQueueSong>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_JukeboxQueueSong (size=%d)", clientHd, packetSize);
		return;
	}
	const Cl::CQ_JukeboxQueueSong& queue = SafeCast<Cl::CQ_JukeboxQueueSong>(packetData, packetSize);
	NT_LOG("[client%x] Client :: CQ_JukeboxQueueSong :: { songID=%d }", clientHd, (i32)queue.songID);

	game->OnPlayerJukeboxQueueSong(clientHd, queue.songID);
}

void HubPacketHandler::HandlePacket_CN_CommunityChat(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CN_CommunityChat>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CN_CommunityChat (size=%d)", clientHd, packetSize);
		return;
	}
	ConstBuffer buff(packetData, packetSize);
	const u32 cmdType = buff.Read<u32>();
	const u16 accountNameLen = buff.Read<u16>();
	buff.ReadRaw(accountNameLen * sizeof(wchar));
	const u16 textLen = buff.Read<u16>();
	const wchar* text = (wchar*)buff.ReadRaw(textLen * sizeof(wchar));
	eastl::fixed_string<wchar,256,true> textBuff;
	textBuff.assign(text, textLen);
	NT_LOG("[client%x] Client :: CN_CommunityChat :: { cmdType=%u text='%ls' }", clientHd, cmdType, textBuff.data());

	if(cmdType != 4) {
		WARN("[client%x] WARNING: CN_CommunityChat with unknown cmdType %u ignored", clientHd, cmdType);
		return;
	}
	game->OnPlayerGmCommand(clientHd, textBuff.data(), (i32)textBuff.size());
}

void HubPacketHandler::HandlePacket_CQ_WhisperSend(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_WhisperSend>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_WhisperSend (size=%d)", clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", clientHd, PacketSerialize<Cl::CQ_WhisperSend>(packetData, packetSize));
	ConstBuffer buff(packetData, packetSize);
	WideString destNick;
	eastl::fixed_string<wchar,256,true> msg;

	const u16 destNick_len = buff.Read<u16>();
	const wchar* destNick_str = (wchar*)buff.ReadRaw(destNick_len * sizeof(wchar));
	const u16 msg_len = buff.Read<u16>();
	const wchar* msg_str = (wchar*)buff.ReadRaw(msg_len * sizeof(wchar));

	destNick.assign(destNick_str, destNick_len);
	msg.assign(msg_str, msg_len);

	game->OnPlayerChatWhisper(clientHd, destNick.data(), msg.data());
}

void HubPacketHandler::HandlePacket_CQ_SaveSettings(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_SaveSettings>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_SaveSettings (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_SaveSettings>(packetData, packetSize));

	ConstBuffer buff(packetData, packetSize);
	const u8 settingType = buff.Read<u8>();
	const u16 len = buff.Read<u16>();
	const u8* data = (const u8*)buff.ReadRaw(len);

	game->OnPlayerSaveSettings(clientHd, settingType, data, len);
}

void HubPacketHandler::HandlePacket_CQ_ItemDelete(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_ItemDelete>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_ItemDelete (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_ItemDelete>(packetData, packetSize));

	const Cl::CQ_ItemDelete& packet = SafeCast<Cl::CQ_ItemDelete>(packetData, packetSize);
	game->OnPlayerItemDelete(clientHd, InvenType::INVENTORY, packet.itemUID, packet.count);
}

void HubPacketHandler::HandlePacket_CQ_WarehouseItemDelete(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_WarehouseItemDelete>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_WarehouseItemDelete (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_WarehouseItemDelete>(packetData, packetSize));

	const Cl::CQ_WarehouseItemDelete& packet = SafeCast<Cl::CQ_WarehouseItemDelete>(packetData, packetSize);
	game->OnPlayerItemDelete(clientHd, InvenType::WAREHOUSE, packet.itemUID, packet.count);
}

void HubPacketHandler::HandlePacket_CQ_WarehouseItemChange(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_WarehouseItemChange>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_WarehouseItemChange (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_WarehouseItemChange>(packetData, packetSize));

	const Cl::CQ_WarehouseItemChange& packet = SafeCast<Cl::CQ_WarehouseItemChange>(packetData, packetSize);
	game->OnPlayerWarehouseItemChange(clientHd, packet.itemUID, packet.srcInvenType, packet.dstInvenType, packet.dstSlot, packet.count);
}

void HubPacketHandler::HandlePacket_CQ_InventoryExpand(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_InventoryExpand>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_InventoryExpand (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_InventoryExpand>(packetData, packetSize));

	const Cl::CQ_InventoryExpand& packet = SafeCast<Cl::CQ_InventoryExpand>(packetData, packetSize);
	game->OnPlayerInventoryExpand(clientHd, packet.invenTab);
}

void HubPacketHandler::HandlePacket_CN_InventoryRearrange(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CN_InventoryRearrange>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CN_InventoryRearrange (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CN_InventoryRearrange>(packetData, packetSize));

	const Cl::CN_InventoryRearrange& packet = SafeCast<Cl::CN_InventoryRearrange>(packetData, packetSize);
	game->OnPlayerInventoryRearrange(clientHd, packet.invenTab);
}

void HubPacketHandler::HandlePacket_CN_WarehouseRearrange(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CN_WarehouseRearrange>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CN_WarehouseRearrange (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CN_WarehouseRearrange>(packetData, packetSize));

	game->OnPlayerWarehouseRearrange(clientHd);
}

void HubPacketHandler::HandlePacket_CN_RequestShopItemList(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CN_RequestShopItemList>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CN_RequestShopItemList (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CN_RequestShopItemList>(packetData, packetSize));

	const Cl::CN_RequestShopItemList& packet = SafeCast<Cl::CN_RequestShopItemList>(packetData, packetSize);
	game->OnPlayerRequestShopItemList(clientHd, packet.creatureDocIndex);
}

void HubPacketHandler::HandlePacket_CQ_BuyShopItem(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_BuyShopItem>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_BuyShopItem (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_BuyShopItem>(packetData, packetSize));

	const Cl::CQ_BuyShopItem& packet = SafeCast<Cl::CQ_BuyShopItem>(packetData, packetSize);
	game->OnPlayerBuyShopItem(clientHd, packet.localActorID, packet.itemDocIndex, packet.count);
}

void HubPacketHandler::HandlePacket_CQ_ItemChange(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_ItemChange>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_ItemChange (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_ItemChange>(packetData, packetSize));

	const Cl::CQ_ItemChange& packet = SafeCast<Cl::CQ_ItemChange>(packetData, packetSize);
	game->OnPlayerItemChange(clientHd, packet.itemUID, packet.dstSlot);
}

void HubPacketHandler::HandlePacket_CQ_ItemMerge(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_ItemMerge>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_ItemMerge (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_ItemMerge>(packetData, packetSize));

	const Cl::CQ_ItemMerge& packet = SafeCast<Cl::CQ_ItemMerge>(packetData, packetSize);
	game->OnPlayerItemMerge(clientHd, packet.srcUID, packet.dstUID, packet.remainder);
}

void HubPacketHandler::HandlePacket_CQ_WarehouseExpand(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_WarehouseExpand>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_WarehouseExpand (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_WarehouseExpand>(packetData, packetSize));
	game->OnPlayerWarehouseExpand(clientHd);
}

void HubPacketHandler::HandlePacket_CQ_ItemTrade(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_ItemTrade>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_ItemTrade (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_ItemTrade>(packetData, packetSize));

	const Cl::CQ_ItemTrade& packet = SafeCast<Cl::CQ_ItemTrade>(packetData, packetSize);
	game->OnPlayerItemTrade(clientHd, packet.traderActorID, packet.tradeItemID, packet.count);
}

void HubPacketHandler::HandlePacket_CQ_SellShopItem(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_SellShopItem>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_SellShopItem (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_SellShopItem>(packetData, packetSize));

	ConstBuffer buff(packetData, packetSize);
	const LocalActorID npcActorID = buff.Read<LocalActorID>();
	const u16 count = buff.Read<u16>();
	const Cl::CQ_SellShopItem::Entry* entries = (const Cl::CQ_SellShopItem::Entry*)buff.ReadRaw(count * sizeof(Cl::CQ_SellShopItem::Entry));
	game->OnPlayerSellShopItem(clientHd, npcActorID, entries, count);
}

void HubPacketHandler::HandlePacket_CQ_CommunityStatusMessage(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_CommunityStatusMessage>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_CommunityStatusMessage (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_CommunityStatusMessage>(packetData, packetSize));

	ConstBuffer buff(packetData, packetSize);
	const u16 len = buff.Read<u16>();
	const wchar* msg = (const wchar*)buff.ReadRaw(len * sizeof(wchar));

	game->OnPlayerCommunityStatusMessage(clientHd, msg, len);
}

void HubPacketHandler::HandlePacket_CQ_FriendRequest(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_FriendRequest>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_FriendRequest (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_FriendRequest>(packetData, packetSize));

	ConstBuffer buff(packetData, packetSize);
	const u16 len = buff.Read<u16>();
	const wchar* nickname = (const wchar*)buff.ReadRaw(len * sizeof(wchar));
	game->OnPlayerFriendRequest(clientHd, nickname, len);
}

void HubPacketHandler::HandlePacket_CQ_MailShowList(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_MailShowList>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_MailShowList (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_MailShowList>(packetData, packetSize));

	const Cl::CQ_MailShowList& packet = SafeCast<Cl::CQ_MailShowList>(packetData, packetSize);
	game->OnPlayerMailShowList(clientHd, packet.mailboxType);
}

void HubPacketHandler::HandlePacket_CQ_MailWrite(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_MailWrite>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_MailWrite (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_MailWrite>(packetData, packetSize));

	ConstBuffer buff(packetData, packetSize);
	const u16 nicknameLen = buff.Read<u16>();
	const wchar* nickname = (const wchar*)buff.ReadRaw(nicknameLen * sizeof(wchar));
	const u16 subjectLen = buff.Read<u16>();
	const wchar* subject = (const wchar*)buff.ReadRaw(subjectLen * sizeof(wchar));
	const u16 contentLen = buff.Read<u16>();
	const wchar* content = (const wchar*)buff.ReadRaw(contentLen * sizeof(wchar));
	game->OnPlayerMailWrite(clientHd, nickname, nicknameLen, subject, subjectLen, content, contentLen);
}

void HubPacketHandler::HandlePacket_CQ_MailRead(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_MailRead>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_MailRead (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_MailRead>(packetData, packetSize));

	const Cl::CQ_MailRead& packet = SafeCast<Cl::CQ_MailRead>(packetData, packetSize);
	game->OnPlayerMailRead(clientHd, packet.mailUID);
}

void HubPacketHandler::HandlePacket_CQ_MailGetAttachment(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_MailGetAttachment>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_MailGetAttachment (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_MailGetAttachment>(packetData, packetSize));

	const Cl::CQ_MailGetAttachment& packet = SafeCast<Cl::CQ_MailGetAttachment>(packetData, packetSize);
	const u64 mailId = packet.mailUID;
	game->OnPlayerMailGetAttachment(clientHd, &mailId, 1);
}

static void ReadMailIds(ConstBuffer& buff, eastl::vector<u64>* out)
{
	const u16 count = buff.Read<u16>();
	out->resize(count);
	if(count > 0) memmove(out->data(), buff.ReadRaw(count * sizeof(u64)), count * sizeof(u64));
}

void HubPacketHandler::HandlePacket_CQ_MailGetAttachmentMulti(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_MailGetAttachmentMulti>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_MailGetAttachmentMulti (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_MailGetAttachmentMulti>(packetData, packetSize));

	ConstBuffer buff(packetData, packetSize);
	eastl::vector<u64> mailIds;
	ReadMailIds(buff, &mailIds);
	game->OnPlayerMailGetAttachment(clientHd, mailIds.data(), (i32)mailIds.size());
}

void HubPacketHandler::HandlePacket_CQ_MailMove(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_MailMove>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_MailMove (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_MailMove>(packetData, packetSize));

	ConstBuffer buff(packetData, packetSize);
	const u8 moveType = buff.Read<u8>();
	eastl::vector<u64> mailIds;
	ReadMailIds(buff, &mailIds);
	game->OnPlayerMailMove(clientHd, moveType, mailIds.data(), (i32)mailIds.size());
}

void HubPacketHandler::HandlePacket_CQ_MailGetNewMail(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_MailGetNewMail>(packetData, packetSize));
	game->OnPlayerMailGetNewMail(clientHd);
}

void HubPacketHandler::HandlePacket_CQ_MailReportSpam(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_MailReportSpam>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_MailReportSpam (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_MailReportSpam>(packetData, packetSize));

	ConstBuffer buff(packetData, packetSize);
	const u16 senderLen = buff.Read<u16>();
	const wchar* sender = (const wchar*)buff.ReadRaw(senderLen * sizeof(wchar));
	u64 mailId = 0;
	memmove(&mailId, buff.ReadRaw(sizeof(u64)), sizeof(u64));
	game->OnPlayerMailReportSpam(clientHd, sender, senderLen, mailId);
}

void HubPacketHandler::HandlePacket_CQ_FriendRequestRespond(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_FriendRequestRespond>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_FriendRequestRespond (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_FriendRequestRespond>(packetData, packetSize));

	ConstBuffer buff(packetData, packetSize);
	const u16 len = buff.Read<u16>();
	const wchar* nickname = (const wchar*)buff.ReadRaw(len * sizeof(wchar));
	const u8 accept = buff.Read<u8>();
	game->OnPlayerFriendRespond(clientHd, nickname, len, accept != 0);
}

void HubPacketHandler::HandlePacket_CQ_FriendStateChange(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_FriendStateChange>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_FriendStateChange (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_FriendStateChange>(packetData, packetSize));

	const Cl::CQ_FriendStateChange& packet = SafeCast<Cl::CQ_FriendStateChange>(packetData, packetSize);
	game->OnPlayerFriendStateChange(clientHd, packet.state);
}

void HubPacketHandler::HandlePacket_CQ_FriendSetComrade(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_FriendSetComrade>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_FriendSetComrade (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_FriendSetComrade>(packetData, packetSize));

	ConstBuffer buff(packetData, packetSize);
	const u16 len = buff.Read<u16>();
	const wchar* nickname = (const wchar*)buff.ReadRaw(len * sizeof(wchar));
	game->OnPlayerFriendFlag(clientHd, nickname, len, FriendFlag::COMRADE, true);
}

void HubPacketHandler::HandlePacket_CQ_FriendUnsetComrade(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_FriendUnsetComrade>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_FriendUnsetComrade (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_FriendUnsetComrade>(packetData, packetSize));

	ConstBuffer buff(packetData, packetSize);
	const u16 len = buff.Read<u16>();
	const wchar* nickname = (const wchar*)buff.ReadRaw(len * sizeof(wchar));
	game->OnPlayerFriendFlag(clientHd, nickname, len, FriendFlag::COMRADE, false);
}

void HubPacketHandler::HandlePacket_CQ_FriendSetFavorite(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_FriendSetFavorite>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_FriendSetFavorite (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_FriendSetFavorite>(packetData, packetSize));

	ConstBuffer buff(packetData, packetSize);
	const u16 len = buff.Read<u16>();
	const wchar* nickname = (const wchar*)buff.ReadRaw(len * sizeof(wchar));
	game->OnPlayerFriendFlag(clientHd, nickname, len, FriendFlag::FAVORITE, true);
}

void HubPacketHandler::HandlePacket_CQ_FriendUnsetFavorite(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_FriendUnsetFavorite>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_FriendUnsetFavorite (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_FriendUnsetFavorite>(packetData, packetSize));

	ConstBuffer buff(packetData, packetSize);
	const u16 len = buff.Read<u16>();
	const wchar* nickname = (const wchar*)buff.ReadRaw(len * sizeof(wchar));
	game->OnPlayerFriendFlag(clientHd, nickname, len, FriendFlag::FAVORITE, false);
}

void HubPacketHandler::HandlePacket_CQ_FriendRemove(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_FriendRemove>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_FriendRemove (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_FriendRemove>(packetData, packetSize));

	ConstBuffer buff(packetData, packetSize);
	const u16 len = buff.Read<u16>();
	const wchar* nickname = (const wchar*)buff.ReadRaw(len * sizeof(wchar));
	game->OnPlayerFriendRemove(clientHd, nickname, len);
}

void HubPacketHandler::HandlePacket_CheckDupNickname(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CheckDupNickname>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CheckDupNickname (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CheckDupNickname>(packetData, packetSize));

	ConstBuffer buff(packetData, packetSize);
	const u16 len = buff.Read<u16>();
	const wchar* nickname = (const wchar*)buff.ReadRaw(len * sizeof(wchar));
	game->OnPlayerCheckNickname(clientHd, nickname, len);
}

void HubPacketHandler::HandlePacket_SetNickname(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::SetNickname>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid SetNickname (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::SetNickname>(packetData, packetSize));

	ConstBuffer buff(packetData, packetSize);
	const u16 len = buff.Read<u16>();
	const wchar* nickname = (const wchar*)buff.ReadRaw(len * sizeof(wchar));
	game->OnPlayerSetNickname(clientHd, nickname, len);
}

void HubPacketHandler::HandlePacket_CQ_CommunityBlockAdd(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_CommunityBlockAdd>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_CommunityBlockAdd (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_CommunityBlockAdd>(packetData, packetSize));

	ConstBuffer buff(packetData, packetSize);
	const u16 len = buff.Read<u16>();
	const wchar* nickname = (const wchar*)buff.ReadRaw(len * sizeof(wchar));
	game->OnPlayerBlockAdd(clientHd, nickname, len);
}

void HubPacketHandler::HandlePacket_CQ_CommunityBlockRemove(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_CommunityBlockRemove>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_CommunityBlockRemove (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_CommunityBlockRemove>(packetData, packetSize));

	ConstBuffer buff(packetData, packetSize);
	const u16 len = buff.Read<u16>();
	const wchar* nickname = (const wchar*)buff.ReadRaw(len * sizeof(wchar));
	game->OnPlayerBlockRemove(clientHd, nickname, len);
}

void HubPacketHandler::HandlePacket_CQ_RTT_Time(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_RTT_Time>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_RTT_Time (size=%d)", clientHd, packetSize);
		return;
	}
	const Cl::CQ_RTT_Time& rtt = SafeCast<Cl::CQ_RTT_Time>(packetData, packetSize);
	NT_LOG("[client%x] Client :: CQ_RTT_Time :: { time=%u }", clientHd, rtt.time);

	Sv::SA_RTT_Time answer;
	answer.clientTimestamp = rtt.time;
	answer.serverTimestamp = (i64)TimeDiffMs(TimeRelNow());
	SendPacket(clientHd, answer);
}

void HubPacketHandler::HandlePacket_CQ_LoadingProgressData(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_LoadingProgressData>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_LoadingProgressData (size=%d)", clientHd, packetSize);
		return;
	}
	const Cl::CQ_LoadingProgressData& loading = SafeCast<Cl::CQ_LoadingProgressData>(packetData, packetSize);
	NT_LOG("[client%x] Client :: CQ_LoadingProgressData :: { progress=%u }", clientHd, loading.progress);
}

void HubPacketHandler::HandlePacket_CQ_RequestCalendar(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_RequestCalendar>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_RequestCalendar (size=%d)", clientHd, packetSize);
		return;
	}
	const Cl::CQ_RequestCalendar& req = SafeCast<Cl::CQ_RequestCalendar>(packetData, packetSize);
	NT_LOG("[client%x] Client :: CQ_RequestCalendar :: { filetimeUTC=%llu }", clientHd, req.filetimeUTC);

	replication->SendCalendar(clientHd);
}

void HubPacketHandler::HandlePacket_CQ_RequestAreaPopularity(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_RequestAreaPopularity>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_RequestAreaPopularity (size=%d)", clientHd, packetSize);
		return;
	}
	const Cl::CQ_RequestAreaPopularity& req = SafeCast<Cl::CQ_RequestAreaPopularity>(packetData, packetSize);
	NT_LOG("[client%x] Client :: CQ_RequestAreaPopularity :: { area=%d }", clientHd, (i32)req.areaID);

	replication->SendAreaPopularity(clientHd, req.areaID);
}

void HubPacketHandler::HandlePacket_CQ_PartyCreate(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_PartyCreate>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_PartyCreate (size=%d)", clientHd, packetSize);
		return;
	}
	const Cl::CQ_PartyCreate& create = SafeCast<Cl::CQ_PartyCreate>(packetData, packetSize);
	NT_LOG("[client%x] Client :: CQ_PartyCreate :: { entrySysID=%d stageType=%d }", clientHd, create.entrySysID, create.stageType);

	game->OnCreateParty(clientHd, create.entrySysID, create.stageType);
}

void HubPacketHandler::HandlePacket_CQ_PartyModify(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_PartyModify>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_PartyModify (size=%d)", clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", clientHd, PacketSerialize<Cl::CQ_PartyModify>(packetData, packetSize));

	Sv::SA_PartyModify packet;
	packet.retval = 0;
	SendPacket(clientHd, packet);
}

void HubPacketHandler::HandlePacket_CQ_PartyOptionModify(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_PartyOptionModify>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_PartyOptionModify (size=%d)", clientHd, packetSize);
		return;
	}
	const Cl::CQ_PartyOptionModify& req = SafeCast<Cl::CQ_PartyOptionModify>(packetData, packetSize);
	NT_LOG("[client%x] Client :: %s", clientHd, PacketSerialize<Cl::CQ_PartyOptionModify>(packetData, packetSize));

	Sv::SA_PartyOptionModify packet;
	packet.retval = 0;
	packet.option = req.option;
	packet.enable = req.enable;
	SendPacket(clientHd, packet);
}

void HubPacketHandler::HandlePacket_CQ_EnqueueGame(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_EnqueueGame>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_EnqueueGame (size=%d)", clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: CQ_EnqueueGame :: { }", clientHd);

	game->OnEnqueueGame(clientHd);
}

void HubPacketHandler::HandlePacket_CA_SortieRoomFound(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CA_SortieRoomFound>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CA_SortieRoomFound (size=%d)", clientHd, packetSize);
		return;
	}
	const Cl::CA_SortieRoomFound& packet = SafeCast<Cl::CA_SortieRoomFound>(packetData, packetSize);
	NT_LOG("[client%x] Client :: %s", clientHd, PacketSerialize<Cl::CA_SortieRoomFound>(packetData, packetSize));

	game->OnSortieRoomFound(clientHd, packet.sortieID);
}

void HubPacketHandler::HandlePacket_CN_SortieRoomConfirm(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CN_SortieRoomConfirm>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CN_SortieRoomConfirm (size=%d)", clientHd, packetSize);
		return;
	}
	const Cl::CN_SortieRoomConfirm& packet = SafeCast<Cl::CN_SortieRoomConfirm>(packetData, packetSize);
	NT_LOG("[client%x] Client :: %s", clientHd, PacketSerialize<Cl::CN_SortieRoomConfirm>(packetData, packetSize));

	game->OnSortieRoomConfirm(clientHd, packet.confirm);
}

void HubPacketHandler::HandlePacket_CQ_CharacterUnlock(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_CharacterUnlock>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_CharacterUnlock (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_CharacterUnlock>(packetData, packetSize));

	const Cl::CQ_CharacterUnlock& packet = SafeCast<Cl::CQ_CharacterUnlock>(packetData, packetSize);
	game->OnPlayerCharacterUnlock(clientHd, packet.characterDocIndex, packet.payType);
}

void HubPacketHandler::HandlePacket_CQ_NpCharacterUnlock(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_NpCharacterUnlock>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_NpCharacterUnlock (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_NpCharacterUnlock>(packetData, packetSize));

	ConstBuffer buff(packetData, packetSize);
	const u32 goodsId = buff.Read<u32>();
	buff.ReadRaw(sizeof(u32) + sizeof(u64) + sizeof(u16));
	const u32 characterDocIndex = buff.Read<u32>();
	game->OnPlayerNpCharacterUnlock(clientHd, goodsId, characterDocIndex);
}

void HubPacketHandler::HandlePacket_CQ_GetUserInfo(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_GetUserInfo>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_GetUserInfo (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_GetUserInfo>(packetData, packetSize));

	ConstBuffer buff(packetData, packetSize);
	const u16 len = buff.Read<u16>();
	const wchar* nickname = (const wchar*)buff.ReadRaw(len * sizeof(wchar));
	game->OnPlayerGetUserInfo(clientHd, nickname, len);
}

void HubPacketHandler::HandlePacket_CQ_FriendRequestLeaderInfo(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_FriendRequestLeaderInfo>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_FriendRequestLeaderInfo (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_FriendRequestLeaderInfo>(packetData, packetSize));

	ConstBuffer buff(packetData, packetSize);
	const u16 len = buff.Read<u16>();
	const wchar* nickname = (const wchar*)buff.ReadRaw(len * sizeof(wchar));
	game->OnPlayerFriendRequestLeaderInfo(clientHd, nickname, len);
}

void HubPacketHandler::HandlePacket_CQ_TitleSelect(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_TitleSelect>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_TitleSelect (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_TitleSelect>(packetData, packetSize));

	const Cl::CQ_TitleSelect& packet = SafeCast<Cl::CQ_TitleSelect>(packetData, packetSize);
	game->OnPlayerTitleSelect(clientHd, packet.displayTitleIndex, packet.statTitleIndex);
}

void HubPacketHandler::HandlePacket_CQ_SelectBadge(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_SelectBadge>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_SelectBadge (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_SelectBadge>(packetData, packetSize));

	const Cl::CQ_SelectBadge& packet = SafeCast<Cl::CQ_SelectBadge>(packetData, packetSize);
	game->OnPlayerSelectBadge(clientHd, packet.badgeType);
}

void HubPacketHandler::HandlePacket_CQ_SelectSkin(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_SelectSkin>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_SelectSkin (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_SelectSkin>(packetData, packetSize));

	const Cl::CQ_SelectSkin& packet = SafeCast<Cl::CQ_SelectSkin>(packetData, packetSize);
	game->OnPlayerSelectSkin(clientHd, packet.classType, packet.skinIndex);
}

void HubPacketHandler::HandlePacket_CQ_CharacterSkinUnlock(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_CharacterSkinUnlock>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_CharacterSkinUnlock (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_CharacterSkinUnlock>(packetData, packetSize));

	const Cl::CQ_CharacterSkinUnlock& packet = SafeCast<Cl::CQ_CharacterSkinUnlock>(packetData, packetSize);
	game->OnPlayerSkinUnlock(clientHd, packet.classType, packet.skinIndex);
}

void HubPacketHandler::HandlePacket_CQ_NpCharacterSkinUnlock(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_NpCharacterSkinUnlock>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_NpCharacterSkinUnlock (size=%d)", (u32)clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::CQ_NpCharacterSkinUnlock>(packetData, packetSize));

	ConstBuffer buff(packetData, packetSize);
	buff.ReadRaw(sizeof(u32) + sizeof(u32) + sizeof(u64) + sizeof(u16));
	const ClassType classType = buff.Read<ClassType>();
	const SkinIndex skinIndex = buff.Read<SkinIndex>();
	game->OnPlayerNpSkinUnlock(clientHd, classType, skinIndex);
}
