#include "channel.h"
#include <common/packet_serialize.h>
#include <common/packet_validator.h>


#include "coordinator.h"
#include <mxm/game_content.h>
#include "game.h"

static const f32 SHOT_AIM_SCALE = 10.0f;

bool GamePacketHandler::Init(Game* game_)
{
	game = game_;
	replication = &game->replication;
	server = replication->server;

	clientTime.fill({});
	return true;
}

void GamePacketHandler::Cleanup()
{
	LOG("Channel cleanup...");
}

void GamePacketHandler::OnClientsConnected(const eastl::pair<ClientHandle,AccountUID>* clientList, const i32 count)
{
	for(int i = 0; i < count; i++) {
		auto& it = clientList[i];
		plidMap.Push(it.first);
	}
}

void GamePacketHandler::OnClientsDisconnected(const ClientHandle* clientList, const i32 count)
{
	for(int i = 0; i < count; i++) {
		const ClientHandle clientHd = clientList[i];
		game->OnPlayerDisconnect(clientHd);
		plidMap.Pop(clientHd);
	}
}

void GamePacketHandler::OnNewPacket(ClientHandle clientHd, const NetHeader& header, const u8* packetData)
{
	const i32 packetSize = header.size - sizeof(NetHeader);

#define CASE(PACKET) case Cl::PACKET::NET_ID: { HandlePacket_##PACKET(clientHd, header, packetData, packetSize); } break

	switch(header.netID) {
		CASE(CN_ReadyToLoadGameMap);
		CASE(CA_SetGameGvt);
		CASE(CN_GameMapLoaded);
		CASE(CQ_GetCharacterInfo);
		CASE(CN_GameUpdatePosition);
		CASE(CN_GameUpdateRotation);
		CASE(CN_ChannelChatMessage);
		CASE(CQ_SetLeaderCharacter);
		CASE(CN_GamePlayerSyncActionStateOnly);
		CASE(CQ_WhisperSend);
		CASE(CN_CommunityChat);
		CASE(CQ_RTT_Time);
		CASE(CQ_LoadingProgressData);
		CASE(CQ_LoadingComplete);
		CASE(CQ_GameIsReady);
		CASE(CQ_GamePlayerTag);
		CASE(CQ_PlayerJump);
		CASE(CQ_PlayerCastSkill);
		CASE(CQ_WeaponState);
		CASE(CQ_InteractionCasting);
		CASE(CQ_InteractionCancel);
		CASE(CQ_GamePlayerSyncPhy);
		CASE(CQ_ReturnToCity);
		CASE(CQ_HandoverToChannel);
		CASE(CQ_PreCastSkill);
		CASE(CQ_ExecuteSkill);
		CASE(CQ_SwitchOnToggleSkill);
		CASE(CQ_SwitchOffToggleSkill);
		CASE(CQ_RemoteSyncCreateFromRemoteDoc);
		CASE(CQ_RemoteSyncTarget);

		default: {
			NT_LOG("[client%x] Client :: Unknown packet :: size=%d netID=%d", clientHd, header.size, header.netID);
		} break;
	}

#undef CASE
}

void GamePacketHandler::HandlePacket_CN_ReadyToLoadGameMap(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CN_ReadyToLoadGameMap>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CN_ReadyToLoadGameMap (size=%d)", clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", clientHd, PacketSerialize<Cl::CN_ReadyToLoadGameMap>(packetData, packetSize));
	game->OnPlayerReadyToLoad(clientHd);
}

void GamePacketHandler::HandlePacket_CA_SetGameGvt(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CA_SetGameGvt>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CA_SetGameGvt (size=%d)", clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", clientHd, PacketSerialize<Cl::CA_SetGameGvt>(packetData, packetSize));
	const Cl::CA_SetGameGvt& gvt = SafeCast<Cl::CA_SetGameGvt>(packetData, packetSize);
	(void)gvt;
}

void GamePacketHandler::HandlePacket_CN_GameMapLoaded(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CN_GameMapLoaded>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CN_GameMapLoaded (size=%d)", clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", clientHd, PacketSerialize<Cl::CN_GameMapLoaded>(packetData, packetSize));
	game->OnPlayerGameMapLoaded(clientHd);
	replication->SetPlayerAsInGame(clientHd);
}

void GamePacketHandler::HandlePacket_CQ_GetCharacterInfo(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_GetCharacterInfo>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_GetCharacterInfo (size=%d)", clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", clientHd, PacketSerialize<Cl::CQ_GetCharacterInfo>(packetData, packetSize));
	const Cl::CQ_GetCharacterInfo& req = SafeCast<Cl::CQ_GetCharacterInfo>(packetData, packetSize);

	ActorUID actorUID = replication->GetWorldActorUID(clientHd, req.characterID);
	if(actorUID == ActorUID::INVALID) {
		WARN("Client sent an invalid actor (localActorID=%d)", req.characterID);
		return;
	}

	game->OnPlayerGetCharacterInfo(clientHd, actorUID);
}

void GamePacketHandler::HandlePacket_CN_GameUpdatePosition(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	ProfileFunction();

	if(!ValidatePacket<Cl::CN_GameUpdatePosition>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CN_GameUpdatePosition (size=%d)", clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", clientHd, PacketSerialize<Cl::CN_GameUpdatePosition>(packetData, packetSize));
	Cl::CN_GameUpdatePosition update = SafeCast<Cl::CN_GameUpdatePosition>(packetData, packetSize);

	ActorUID actorUID = replication->GetWorldActorUID(clientHd, update.characterID);
	if(actorUID == ActorUID::INVALID) {
		WARN("Client sent an invalid actor (localActorID=%d)", update.characterID);
		return;
	}

	RotationHumanoid rot = RotConvertToWorld({ update.upperYaw, update.upperPitch, update.bodyYaw });

	game->OnPlayerUpdatePosition(clientHd, actorUID, f2v(update.p3nPos), f2v(update.p3nDir), rot, update.nSpeed, update.actionState, update.localTimeS);
}

void GamePacketHandler::HandlePacket_CN_GameUpdateRotation(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	ProfileFunction();

	if(!ValidatePacket<Cl::CN_GameUpdateRotation>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CN_GameUpdateRotation (size=%d)", clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", clientHd, PacketSerialize<Cl::CN_GameUpdateRotation>(packetData, packetSize));
	Cl::CN_GameUpdateRotation update = SafeCast<Cl::CN_GameUpdateRotation>(packetData, packetSize);

	ActorUID actorUID = replication->GetWorldActorUID(clientHd, update.characterID);
	if(actorUID == ActorUID::INVALID) {
		WARN("Client sent an invalid actor (localActorID=%u)", update.characterID);
		return;
	}

	RotationHumanoid rot;
	rot.upperYaw = MxmYawToWorldYaw(update.upperYaw);
	rot.upperPitch = MxmPitchToWorldPitch(update.upperPitch);
	rot.bodyYaw = MxmYawToWorldYaw(update.bodyYaw);
	game->OnPlayerUpdateRotation(clientHd, actorUID, rot);
}

void GamePacketHandler::HandlePacket_CN_ChannelChatMessage(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CN_ChannelChatMessage>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CN_ChannelChatMessage (size=%d)", clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", clientHd, PacketSerialize<Cl::CN_ChannelChatMessage>(packetData, packetSize));
	ConstBuffer buff(packetData, packetSize);
	i32 chatType = buff.Read<i32>();
	const u16 msgLen = buff.Read<u16>();
	const wchar* msg = (wchar*)buff.ReadRaw(msgLen * 2);

	game->OnPlayerChatMessage(clientHd, chatType, msg, msgLen);
}

void GamePacketHandler::HandlePacket_CQ_SetLeaderCharacter(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_SetLeaderCharacter>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_SetLeaderCharacter (size=%d)", clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", clientHd, PacketSerialize<Cl::CQ_SetLeaderCharacter>(packetData, packetSize));
	const Cl::CQ_SetLeaderCharacter& leader = SafeCast<Cl::CQ_SetLeaderCharacter>(packetData, packetSize);

	game->OnPlayerSetLeaderCharacter(clientHd, leader.characterID, leader.skinIndex);
}

void GamePacketHandler::HandlePacket_CN_GamePlayerSyncActionStateOnly(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CN_GamePlayerSyncActionStateOnly>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CN_GamePlayerSyncActionStateOnly (size=%d)", clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", clientHd, PacketSerialize<Cl::CN_GamePlayerSyncActionStateOnly>(packetData, packetSize));
	Cl::CN_GamePlayerSyncActionStateOnly sync = SafeCast<Cl::CN_GamePlayerSyncActionStateOnly>(packetData, packetSize);

	ActorUID actorUID = replication->GetWorldActorUID(clientHd, sync.characterID);
	if(actorUID == ActorUID::INVALID) {
		WARN("Client sent an invalid actor (localActorID=%d)", sync.characterID);
		return;
	}

	sync.rotate = MxmYawToWorldYaw(sync.rotate);
	sync.upperRotate = MxmYawToWorldYaw(sync.upperRotate);
	game->OnPlayerSyncActionState(clientHd, actorUID, sync.state, sync.param1, sync.param2, sync.rotate, sync.upperRotate);
}

void GamePacketHandler::HandlePacket_CN_CommunityChat(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CN_CommunityChat>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CN_CommunityChat (size=%d)", clientHd, packetSize);
		return;
	}
	ConstBuffer buff(packetData, packetSize);
	const u32 cmdType = buff.Read<u32>();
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

void GamePacketHandler::HandlePacket_CQ_WhisperSend(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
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

void GamePacketHandler::HandlePacket_CQ_RTT_Time(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_RTT_Time>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_RTT_Time (size=%d)", clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", clientHd, PacketSerialize<Cl::CQ_RTT_Time>(packetData, packetSize));
	const Cl::CQ_RTT_Time& rtt = SafeCast<Cl::CQ_RTT_Time>(packetData, packetSize);

	Sv::SA_RTT_Time answer;
	answer.clientTimestamp = rtt.time;
	answer.serverTimestamp = (i64)TimeDiffMs(TimeRelNow());
	SendPacket(clientHd, answer);
}

void GamePacketHandler::HandlePacket_CQ_LoadingProgressData(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_LoadingProgressData>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_LoadingProgressData (size=%d)", clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", clientHd, PacketSerialize<Cl::CQ_LoadingProgressData>(packetData, packetSize));
}

void GamePacketHandler::HandlePacket_CQ_LoadingComplete(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_LoadingComplete>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_LoadingComplete (size=%d)", clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", clientHd, PacketSerialize<Cl::CQ_LoadingComplete>(packetData, packetSize));
	game->OnPlayerLoadingComplete(clientHd);
	replication->SetPlayerLoaded(clientHd);
}

void GamePacketHandler::HandlePacket_CQ_GameIsReady(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_GameIsReady>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_GameIsReady (size=%d)", clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", clientHd, PacketSerialize<Cl::CQ_GameIsReady>(packetData, packetSize));
	game->OnPlayerGameIsReady(clientHd);
}

void GamePacketHandler::HandlePacket_CQ_GamePlayerTag(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_GamePlayerTag>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_GamePlayerTag (size=%d)", clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", clientHd, PacketSerialize<Cl::CQ_GamePlayerTag>(packetData, packetSize));
	const Cl::CQ_GamePlayerTag& tag = SafeCast<Cl::CQ_GamePlayerTag>(packetData, packetSize);
	game->OnPlayerTag(clientHd, replication->GetWorldActorUID(clientHd, tag.characterID));
}

void GamePacketHandler::HandlePacket_CQ_PlayerJump(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_PlayerJump>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_PlayerJump (size=%d)", clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", clientHd, PacketSerialize<Cl::CQ_PlayerJump>(packetData, packetSize));
	ConstBuffer buff(packetData, packetSize);
	const u8 excludedFieldBits = buff.Read<u8>();
	const i32 actionID = buff.Read<i32>();
	(void)excludedFieldBits;
	const LocalActorID actorID = buff.Read<LocalActorID>();
	const f32 rotate = buff.Read<f32>();
	const f32 moveDirX = buff.Read<f32>();
	const f32 moveDirY = buff.Read<f32>();

	game->OnPlayerJump(clientHd, replication->GetWorldActorUID(clientHd, actorID), rotate, moveDirX, moveDirY, actionID);
}

void GamePacketHandler::HandlePacket_CQ_WeaponState(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_WeaponState>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_WeaponState (size=%d)", clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", clientHd, PacketSerialize<Cl::CQ_WeaponState>(packetData, packetSize));

	const Cl::CQ_WeaponState& weapon = SafeCast<Cl::CQ_WeaponState>(packetData, packetSize);
	game->OnPlayerWeaponStateRelay(clientHd, replication->GetWorldActorUID(clientHd, (LocalActorID)weapon.ownerID), (i32)weapon.state, weapon.chargeLevel, weapon.firingCombo);
	if((i32)weapon.state == WEAPON_STATE_FIRE) {
		game->OnPlayerWeaponFire(clientHd, MxmYawToWorldYaw(weapon.aimYaw));
	}
}

void GamePacketHandler::HandlePacket_CQ_InteractionCasting(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_InteractionCasting>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_InteractionCasting (size=%d)", clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", clientHd, PacketSerialize<Cl::CQ_InteractionCasting>(packetData, packetSize));
	ConstBuffer buff(packetData, packetSize);
	const LocalActorID self = buff.Read<LocalActorID>();
	const LocalActorID target = buff.Read<LocalActorID>();
	game->OnPlayerInteraction(clientHd, replication->GetWorldActorUID(clientHd, target), self);
}

void GamePacketHandler::HandlePacket_CQ_InteractionCancel(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_InteractionCancel>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_InteractionCancel (size=%d)", clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", clientHd, PacketSerialize<Cl::CQ_InteractionCancel>(packetData, packetSize));
}

void GamePacketHandler::HandlePacket_CQ_GamePlayerSyncPhy(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_GamePlayerSyncPhy>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_GamePlayerSyncPhy (size=%d)", clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", clientHd, PacketSerialize<Cl::CQ_GamePlayerSyncPhy>(packetData, packetSize));

	const Cl::CQ_GamePlayerSyncPhy& phy = *(const Cl::CQ_GamePlayerSyncPhy*)packetData;
	const vec3 origin = f2v(phy.FirePosition);
	if(!IsFinite(origin.x) || !IsFinite(origin.y) || !IsFinite(origin.z)) {
		WARN("[client%x] WARNING: CQ_GamePlayerSyncPhy with a non finite FirePosition", clientHd);
		return;
	}
	const vec3 aimOffset = vec3((f32)phy.aimOffsetX, (f32)phy.aimOffsetY, (f32)phy.aimOffsetZ) / SHOT_AIM_SCALE;
	const u16 nameLen = phy.charNameLen;
	const wchar* name = phy.charName;
	const bool isWeapon = (nameLen >= 6 && EA::StdC::Strncmp(name, L"Attack", 6) == 0) || game->IsWeaponFireObject(clientHd, name, nameLen);
	if(!isWeapon) return;

	const vec2 dir = vec2(aimOffset);
	const bool aimless = glm::length(dir) < 0.1f;
	if(aimless && !(nameLen == 10 && EA::StdC::Strncmp(name, L"Scene Root", 10) == 0)) return;

	game->OnPlayerWeaponShot(clientHd, origin, aimless ? vec2(0) : glm::normalize(dir), aimless ? 0.0f : glm::length(dir), packetData, packetSize);
}

void GamePacketHandler::HandlePacket_CQ_ReturnToCity(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	NT_LOG("[client%x] Client :: CQ_ReturnToCity", clientHd);
	game->OnPlayerReturnToChannel(clientHd);
}

void GamePacketHandler::HandlePacket_CQ_HandoverToChannel(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	NT_LOG("[client%x] Client :: CQ_HandoverToChannel", clientHd);
	game->OnPlayerReturnToChannel(clientHd);
}

void GamePacketHandler::HandlePacket_CQ_PreCastSkill(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_PreCastSkill>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_PreCastSkill (size=%d)", clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", clientHd, PacketSerialize<Cl::CQ_PreCastSkill>(packetData, packetSize));
}

void GamePacketHandler::HandlePacket_CQ_ExecuteSkill(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_ExecuteSkill>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_ExecuteSkill (size=%d)", clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", clientHd, PacketSerialize<Cl::CQ_ExecuteSkill>(packetData, packetSize));

	ConstBuffer buff(packetData, packetSize);
	buff.Read<u32>();
	const SkillID skillID = SkillID(buff.Read<u32>());
	const vec3 targetPos = f2v(buff.Read<float3>());
	const u16 targetCount = buff.Read<u16>();
	const LocalActorID target = targetCount > 0 ? buff.Read<LocalActorID>() : LocalActorID::INVALID;
	game->OnPlayerExecuteSkill(clientHd, skillID, targetPos, target);
}

void GamePacketHandler::HandlePacket_CQ_SwitchOnToggleSkill(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_SwitchOnToggleSkill>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_SwitchOnToggleSkill (size=%d)", clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", clientHd, PacketSerialize<Cl::CQ_SwitchOnToggleSkill>(packetData, packetSize));
	const Cl::CQ_SwitchOnToggleSkill& toggle = SafeCast<Cl::CQ_SwitchOnToggleSkill>(packetData, packetSize);
	game->OnPlayerToggleSkill(clientHd, SkillID(toggle.skillID), true);
}

void GamePacketHandler::HandlePacket_CQ_SwitchOffToggleSkill(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_SwitchOffToggleSkill>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_SwitchOffToggleSkill (size=%d)", clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", clientHd, PacketSerialize<Cl::CQ_SwitchOffToggleSkill>(packetData, packetSize));
	const Cl::CQ_SwitchOffToggleSkill& toggle = SafeCast<Cl::CQ_SwitchOffToggleSkill>(packetData, packetSize);
	game->OnPlayerToggleSkill(clientHd, SkillID(toggle.skillID), false);
}

void GamePacketHandler::HandlePacket_CQ_RemoteSyncCreateFromRemoteDoc(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_RemoteSyncCreateFromRemoteDoc>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_RemoteSyncCreateFromRemoteDoc (size=%d)", clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", clientHd, PacketSerialize<Cl::CQ_RemoteSyncCreateFromRemoteDoc>(packetData, packetSize));
	replication->RelayRemoteSyncCreateFromRemoteDoc(clientHd, packetData, packetSize);
}

void GamePacketHandler::HandlePacket_CQ_RemoteSyncTarget(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_RemoteSyncTarget>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_RemoteSyncTarget (size=%d)", clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", clientHd, PacketSerialize<Cl::CQ_RemoteSyncTarget>(packetData, packetSize));
	replication->RelayRemoteSyncTarget(clientHd, packetData, packetSize);
}

void GamePacketHandler::HandlePacket_CQ_PlayerCastSkill(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	if(!ValidatePacket<Cl::CQ_PlayerCastSkill>(packetData, packetSize)) {
		WARN("[client%x] WARNING: invalid CQ_PlayerCastSkill (size=%d)", clientHd, packetSize);
		return;
	}
	NT_LOG("[client%x] Client :: %s", clientHd, PacketSerialize<Cl::CQ_PlayerCastSkill>(packetData, packetSize));

	PlayerInputCastSkill cast;
	Cl::CQ_PlayerCastSkill::PosStruct posInfo;

	ConstBuffer buff(packetData, packetSize);
	const ActorUID actorUID = replication->GetWorldActorUID(clientHd, buff.Read<LocalActorID>());

	cast.skillID = buff.Read<SkillID>();
	cast.pos = f2v(buff.Read<float3>());

	const u16 count = buff.Read<u16>();
	for(int i = 0; i < count; i++) {
		cast.targetList.push_back(replication->GetWorldActorUID(clientHd, buff.Read<LocalActorID>()));
	}

	posInfo = buff.Read<Cl::CQ_PlayerCastSkill::PosStruct>();

	RotationHumanoid rot = RotConvertToWorld({ posInfo.rot.x, posInfo.rot.y, posInfo.rot.z });
	posInfo.rot = { rot.upperYaw, rot.upperPitch, rot.bodyYaw };

	game->OnPlayerCastSkill(clientHd, actorUID, cast, posInfo);
}
