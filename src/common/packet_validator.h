#pragma once
#include <common/base.h>
#include <common/protocol.h>

// ValidatePacket: checks an incoming client packet before it is parsed.
// Each packet type decides what makes it valid (exact wire size, member
// bounds, ...). The default rule is an exact size match; specialize for
// packets whose members need per-field checks.
template<typename T>
inline bool ValidatePacket(const void* packetData, i32 packetSize)
{
	(void)packetData;
	return packetSize == sizeof(T);
}

// CQ_FirstHello: every member is a plain integer (u32 dwProtocolCRC,
// u32 dwErrorCRC, u32 version, u8 unknown) with no specific bound, so a
// valid packet is simply one whose size matches the struct exactly.
template<>
inline bool ValidatePacket<Cl::CQ_FirstHello>(const void* packetData, i32 packetSize)
{
	(void)packetData;
	return packetSize == sizeof(Cl::CQ_FirstHello);
}

inline bool ValidateFireObjectPrefix(ConstBuffer& buff, i32 fireObjectOffset)
{
	if(!buff.CanRead(fireObjectOffset + sizeof(u16))) return false;
	buff.ReadRaw(fireObjectOffset);
	const u16 len = buff.Read<u16>();
	if(!buff.CanRead(len * sizeof(wchar))) return false;
	buff.ReadRaw(len * sizeof(wchar));
	return true;
}

template<>
inline bool ValidatePacket<Cl::CQ_GamePlayerSyncPhy>(const void* packetData, i32 packetSize)
{
	ConstBuffer buff(packetData, packetSize);
	return ValidateFireObjectPrefix(buff, offsetof(Cl::CQ_GamePlayerSyncPhy, charNameLen));
}

template<>
inline bool ValidatePacket<Cl::CQ_RemoteSyncCreateFromRemoteDoc>(const void* packetData, i32 packetSize)
{
	ConstBuffer buff(packetData, packetSize);
	if(!ValidateFireObjectPrefix(buff, offsetof(Cl::CQ_RemoteSyncCreateFromRemoteDoc, FireObject_len))) return false;
	return buff.CanRead(sizeof(u16) + sizeof(f32) + sizeof(u32) * 3 + sizeof(u8));
}

template<>
inline bool ValidatePacket<Cl::CQ_RemoteSyncTarget>(const void* packetData, i32 packetSize)
{
	if(packetSize < (i32)offsetof(Cl::CQ_RemoteSyncTarget, MoveDir)) return false;
	const u8 bits = *(const u8*)packetData;
	return (bits & 8) || packetSize >= (i32)sizeof(Cl::CQ_RemoteSyncTarget);
}

template<>
inline bool ValidatePacket<Cl::CQ_ExecuteSkill>(const void* packetData, i32 packetSize)
{
	ConstBuffer buff(packetData, packetSize);
	const i32 head = sizeof(u32) * 2 + sizeof(float3);
	if(!buff.CanRead(head + sizeof(u16))) return false;
	buff.ReadRaw(head);
	const u16 count = buff.Read<u16>();
	return buff.CanRead(count * sizeof(u32) + sizeof(Cl::CQ_ExecuteSkill::unkParams));
}

// CQ_UserLogin: four wide strings (nick, password, type, extra) followed by
// a u32. Each string is a u16 char count + count*2 bytes, so validation must
// walk each string and verify its length against the remaining packet size.
template<>
inline bool ValidatePacket<Cl::CQ_UserLogin>(const void* packetData, i32 packetSize)
{
	ConstBuffer buff(packetData, packetSize);

	for(int i = 0; i < 4; i++) {
		if(!buff.CanRead(sizeof(u16))) return false;
		const u16 len = buff.Read<u16>();
		if(!buff.CanRead(len * sizeof(wchar))) return false;
		buff.ReadRaw(len * sizeof(wchar));
	}

	// trailing u32 (client-generated token / reserved)
	return buff.CanRead(sizeof(u32));
}

// ConfirmGatewayInfo: two wide strings (builder Send_ConfirmGatewayInfo).
template<>
inline bool ValidatePacket<Cl::CQ_SetIspName>(const void* packetData, i32 packetSize)
{
	ConstBuffer buff(packetData, packetSize);
	for(int i = 0; i < 2; i++) {
		if(!buff.CanRead(sizeof(u16))) return false;
		const u16 len = buff.Read<u16>();
		if(!buff.CanRead(len * sizeof(wchar))) return false;
		buff.ReadRaw(len * sizeof(wchar));
	}
	return true;
}

// EnterQueue: u32 + u32 + VEC<6B wire> + VEC<10B wire> (ping results).
template<>
inline bool ValidatePacket<Cl::CQ_EnterWaitingQueue>(const void* packetData, i32 packetSize)
{
	ConstBuffer buff(packetData, packetSize);
	if(!buff.CanRead(8)) return false;
	buff.ReadRaw(8);
	if(!buff.CanRead(2)) return false;
	const u16 c1 = buff.Read<u16>();
	if(!buff.CanRead(c1 * 6)) return false;
	buff.ReadRaw(c1 * 6);
	if(!buff.CanRead(2)) return false;
	const u16 c2 = buff.Read<u16>();
	if(!buff.CanRead(c2 * 10)) return false;
	buff.ReadRaw(c2 * 10);
	return true;
}
template<>
inline bool ValidatePacket<Cl::CN_ReadyToLoadCharacter>(const void* packetData, i32 packetSize)
{
	(void)packetData;
	return packetSize == 0;
}

template<>
inline bool ValidatePacket<Cl::CN_ReadyToLoadGameMap>(const void* packetData, i32 packetSize)
{
	(void)packetData;
	return packetSize == 0;
}

template<>
inline bool ValidatePacket<Cl::CA_CityLobbyJoinCity>(const void* packetData, i32 packetSize)
{
	(void)packetData;
	return packetSize == 0;
}

template<>
inline bool ValidatePacket<Cl::CQ_EnqueueGame>(const void* packetData, i32 packetSize)
{
	(void)packetData;
	return packetSize == 0;
}

template<>
inline bool ValidatePacket<Cl::CQ_MasterReset>(const void* packetData, i32 packetSize)
{
	(void)packetData;
	return packetSize == 0;
}

template<>
inline bool ValidatePacket<Cl::CQ_GetGuildProfile>(const void* packetData, i32 packetSize)
{
	(void)packetData;
	return packetSize == 0;
}

template<>
inline bool ValidatePacket<Cl::CQ_GetGuildMemberList>(const void* packetData, i32 packetSize)
{
	(void)packetData;
	return packetSize == 0;
}

template<>
inline bool ValidatePacket<Cl::CQ_GetGuildHistoryList>(const void* packetData, i32 packetSize)
{
	(void)packetData;
	return packetSize == 0;
}

template<>
inline bool ValidatePacket<Cl::CQ_GetGuildMemberStatusList>(const void* packetData, i32 packetSize)
{
	(void)packetData;
	return packetSize == 0;
}

template<>
inline bool ValidatePacket<Cl::CQ_Authenticate>(const void* packetData, i32 packetSize)
{
	ConstBuffer buff(packetData, packetSize);
	if(!buff.CanRead(sizeof(u16))) return false;
	const u16 len = buff.Read<u16>();
	if(!buff.CanRead(len * sizeof(wchar))) return false;
	buff.ReadRaw(len * sizeof(wchar));
	return buff.CanRead(sizeof(i32));
}

template<>
inline bool ValidatePacket<Cl::CN_ChannelChatMessage>(const void* packetData, i32 packetSize)
{
	ConstBuffer buff(packetData, packetSize);
	if(!buff.CanRead(sizeof(i32))) return false;
	buff.ReadRaw(sizeof(i32));
	if(!buff.CanRead(sizeof(u16))) return false;
	const u16 len = buff.Read<u16>();
	return buff.CanRead(len * sizeof(wchar));
}

// CN_CommunityChat: u32 cmdType, then two wide strings (account name, empty from the retail client; command text)
template<>
inline bool ValidatePacket<Cl::CN_CommunityChat>(const void* packetData, i32 packetSize)
{
	ConstBuffer buff(packetData, packetSize);
	if(!buff.CanRead(sizeof(u32))) return false;
	buff.ReadRaw(sizeof(u32));
	for(int i = 0; i < 2; i++) {
		if(!buff.CanRead(sizeof(u16))) return false;
		const u16 len = buff.Read<u16>();
		if(!buff.CanRead(len * sizeof(wchar))) return false;
		buff.ReadRaw(len * sizeof(wchar));
	}
	return true;
}

template<>
inline bool ValidatePacket<Cl::CQ_WhisperSend>(const void* packetData, i32 packetSize)
{
	ConstBuffer buff(packetData, packetSize);
	for(int i = 0; i < 2; i++) {
		if(!buff.CanRead(sizeof(u16))) return false;
		const u16 len = buff.Read<u16>();
		if(!buff.CanRead(len * sizeof(wchar))) return false;
		buff.ReadRaw(len * sizeof(wchar));
	}
	return true;
}

template<>
inline bool ValidatePacket<Cl::CQ_PartyModify>(const void* packetData, i32 packetSize)
{
	ConstBuffer buff(packetData, packetSize);
	if(!buff.CanRead(sizeof(u16))) return false;
	const u16 count = buff.Read<u16>();
	if(!buff.CanRead(count * sizeof(i32))) return false;
	buff.ReadRaw(count * sizeof(i32));
	return buff.CanRead(sizeof(i32) + sizeof(i32) + sizeof(u8));
}

template<>
inline bool ValidatePacket<Cl::CN_GameMapLoaded>(const void* packetData, i32 packetSize)
{
	(void)packetData;
	return packetSize == 0;
}

template<>
inline bool ValidatePacket<Cl::CQ_LoadingComplete>(const void* packetData, i32 packetSize)
{
	(void)packetData;
	return packetSize == 0;
}

template<>
inline bool ValidatePacket<Cl::CQ_GameIsReady>(const void* packetData, i32 packetSize)
{
	(void)packetData;
	return packetSize == 0;
}

template<>
inline bool ValidatePacket<Cl::CQ_AuthenticateGameServer>(const void* packetData, i32 packetSize)
{
	ConstBuffer buff(packetData, packetSize);
	if(!buff.CanRead(sizeof(u16))) return false;
	const u16 len = buff.Read<u16>();
	if(!buff.CanRead(len * sizeof(wchar))) return false;
	buff.ReadRaw(len * sizeof(wchar));
	if(!buff.CanRead(sizeof(u32))) return false;
	buff.ReadRaw(sizeof(u32));
	if(!buff.CanRead(sizeof(i32))) return false;
	buff.ReadRaw(sizeof(i32));
	return buff.CanRead(sizeof(u8));
}

template<>
inline bool ValidatePacket<Cl::CQ_PlayerJump>(const void* packetData, i32 packetSize)
{
	ConstBuffer buff(packetData, packetSize);
	if(!buff.CanRead(sizeof(u8))) return false;
	const u8 excludedFieldBits = buff.Read<u8>();
	if(!buff.CanRead(20)) return false;
	buff.ReadRaw(20);
	if(!(excludedFieldBits & 0x10)) {
		if(!buff.CanRead(12)) return false;
		buff.ReadRaw(12);
	}
	return true;
}

template<>
inline bool ValidatePacket<Cl::CQ_PlayerCastSkill>(const void* packetData, i32 packetSize)
{
	ConstBuffer buff(packetData, packetSize);
	if(!buff.CanRead(sizeof(LocalActorID) + sizeof(SkillID) + sizeof(float3) + sizeof(u16))) return false;
	buff.ReadRaw(sizeof(LocalActorID) + sizeof(SkillID) + sizeof(float3));
	const u16 count = buff.Read<u16>();
	if(!buff.CanRead(count * sizeof(LocalActorID))) return false;
	buff.ReadRaw(count * sizeof(LocalActorID));
	return buff.CanRead(sizeof(Cl::CQ_PlayerCastSkill::PosStruct));
}

inline bool ValidateSingleWideString(const void* packetData, i32 packetSize)
{
	ConstBuffer buff(packetData, packetSize);
	if(!buff.CanRead(sizeof(u16))) return false;
	const u16 len = buff.Read<u16>();
	return packetSize == (i32)(sizeof(u16) + len * sizeof(wchar));
}

template<>
inline bool ValidatePacket<Cl::SetNickname>(const void* packetData, i32 packetSize)
{
	return ValidateSingleWideString(packetData, packetSize);
}

template<>
inline bool ValidatePacket<Cl::CheckDupNickname>(const void* packetData, i32 packetSize)
{
	return ValidateSingleWideString(packetData, packetSize);
}

template<>
inline bool ValidatePacket<Cl::CQ_SaveSettings>(const void* packetData, i32 packetSize)
{
	ConstBuffer buff(packetData, packetSize);
	if(!buff.CanRead(sizeof(u8) + sizeof(u16))) return false;
	buff.Read<u8>();
	const u16 len = buff.Read<u16>();
	return packetSize == (i32)(sizeof(u8) + sizeof(u16) + len);
}

template<>
inline bool ValidatePacket<Cl::CQ_CommunityStatusMessage>(const void* packetData, i32 packetSize)
{
	return ValidateSingleWideString(packetData, packetSize);
}

template<>
inline bool ValidatePacket<Cl::CQ_FriendRequest>(const void* packetData, i32 packetSize)
{
	return ValidateSingleWideString(packetData, packetSize);
}

template<>
inline bool ValidatePacket<Cl::CQ_FriendSetComrade>(const void* packetData, i32 packetSize)
{
	return ValidateSingleWideString(packetData, packetSize);
}

template<>
inline bool ValidatePacket<Cl::CQ_FriendUnsetComrade>(const void* packetData, i32 packetSize)
{
	return ValidateSingleWideString(packetData, packetSize);
}

template<>
inline bool ValidatePacket<Cl::CQ_FriendSetFavorite>(const void* packetData, i32 packetSize)
{
	return ValidateSingleWideString(packetData, packetSize);
}

template<>
inline bool ValidatePacket<Cl::CQ_FriendUnsetFavorite>(const void* packetData, i32 packetSize)
{
	return ValidateSingleWideString(packetData, packetSize);
}

template<>
inline bool ValidatePacket<Cl::CQ_FriendRemove>(const void* packetData, i32 packetSize)
{
	return ValidateSingleWideString(packetData, packetSize);
}

template<>
inline bool ValidatePacket<Cl::CQ_CommunityBlockAdd>(const void* packetData, i32 packetSize)
{
	return ValidateSingleWideString(packetData, packetSize);
}

template<>
inline bool ValidatePacket<Cl::CQ_CommunityBlockRemove>(const void* packetData, i32 packetSize)
{
	return ValidateSingleWideString(packetData, packetSize);
}

template<>
inline bool ValidatePacket<Cl::CQ_FriendRequestRespond>(const void* packetData, i32 packetSize)
{
	ConstBuffer buff(packetData, packetSize);
	if(!buff.CanRead(sizeof(u16))) return false;
	const u16 len = buff.Read<u16>();
	return packetSize == (i32)(sizeof(u16) + len * sizeof(wchar) + sizeof(u8));
}

template<>
inline bool ValidatePacket<Cl::CQ_SellShopItem>(const void* packetData, i32 packetSize)
{
	ConstBuffer buff(packetData, packetSize);
	if(!buff.CanRead(sizeof(LocalActorID) + sizeof(u16))) return false;
	buff.Read<LocalActorID>();
	const u16 count = buff.Read<u16>();
	return packetSize == (i32)(sizeof(LocalActorID) + sizeof(u16) + count * sizeof(Cl::CQ_SellShopItem::Entry));
}

inline bool SkipWideString(ConstBuffer& buff)
{
	if(!buff.CanRead(sizeof(u16))) return false;
	const u16 len = buff.Read<u16>();
	if(!buff.CanRead(len * sizeof(wchar))) return false;
	buff.ReadRaw(len * sizeof(wchar));
	return true;
}

inline bool SkipNarrowString(ConstBuffer& buff)
{
	if(!buff.CanRead(sizeof(u16))) return false;
	const u16 len = buff.Read<u16>();
	if(!buff.CanRead(len)) return false;
	buff.ReadRaw(len);
	return true;
}

template<>
inline bool ValidatePacket<Cl::CQ_MailWrite>(const void* packetData, i32 packetSize)
{
	ConstBuffer buff(packetData, packetSize);
	return SkipWideString(buff) && SkipWideString(buff) && SkipWideString(buff) && buff.RemainingDataSize() == 0;
}

template<>
inline bool ValidatePacket<Cl::CQ_MailGetAttachmentMulti>(const void* packetData, i32 packetSize)
{
	ConstBuffer buff(packetData, packetSize);
	if(!buff.CanRead(sizeof(u16))) return false;
	const u16 count = buff.Read<u16>();
	return packetSize == (i32)(sizeof(u16) + count * sizeof(u64));
}

template<>
inline bool ValidatePacket<Cl::CQ_MailMove>(const void* packetData, i32 packetSize)
{
	ConstBuffer buff(packetData, packetSize);
	if(!buff.CanRead(sizeof(u8) + sizeof(u16))) return false;
	buff.Read<u8>();
	const u16 count = buff.Read<u16>();
	return packetSize == (i32)(sizeof(u8) + sizeof(u16) + count * sizeof(u64));
}

template<>
inline bool ValidatePacket<Cl::CQ_MailReportSpam>(const void* packetData, i32 packetSize)
{
	ConstBuffer buff(packetData, packetSize);
	if(!SkipWideString(buff)) return false;
	if(!buff.CanRead(sizeof(u64))) return false;
	buff.Read<u64>();
	return SkipWideString(buff) && SkipWideString(buff) && SkipNarrowString(buff) && buff.RemainingDataSize() == 0;
}

template<>
inline bool ValidatePacket<Cl::CQ_CreateGuild>(const void* packetData, i32 packetSize)
{
	ConstBuffer buff(packetData, packetSize);
	return SkipWideString(buff) && SkipWideString(buff) && buff.RemainingDataSize() == 0;
}

template<>
inline bool ValidatePacket<Cl::CQ_GetGuildPublicProfile>(const void* packetData, i32 packetSize)
{
	return ValidateSingleWideString(packetData, packetSize);
}

template<>
inline bool ValidatePacket<Cl::CQ_GetGuildPublicProfileFromUser>(const void* packetData, i32 packetSize)
{
	return ValidateSingleWideString(packetData, packetSize);
}

template<>
inline bool ValidatePacket<Cl::CQ_DissolveGuild>(const void* packetData, i32 packetSize)
{
	(void)packetData;
	return packetSize == 0;
}

template<>
inline bool ValidatePacket<Cl::CQ_CancelGuildDissolution>(const void* packetData, i32 packetSize)
{
	(void)packetData;
	return packetSize == 0;
}

template<>
inline bool ValidatePacket<Cl::CQ_QuitGuild>(const void* packetData, i32 packetSize)
{
	(void)packetData;
	return packetSize == 0;
}

template<>
inline bool ValidatePacket<Cl::CQ_GetGuildInvitationList>(const void* packetData, i32 packetSize)
{
	(void)packetData;
	return packetSize == 0;
}

template<>
inline bool ValidatePacket<Cl::CQ_GetGuildJoinRequestList>(const void* packetData, i32 packetSize)
{
	(void)packetData;
	return packetSize == 0;
}

template<>
inline bool ValidatePacket<Cl::CQ_KickGuildMember>(const void* packetData, i32 packetSize)
{
	return ValidateSingleWideString(packetData, packetSize);
}

template<>
inline bool ValidatePacket<Cl::CQ_JoinGuild>(const void* packetData, i32 packetSize)
{
	return ValidateSingleWideString(packetData, packetSize);
}

template<>
inline bool ValidatePacket<Cl::CQ_InviteGuildMember>(const void* packetData, i32 packetSize)
{
	return ValidateSingleWideString(packetData, packetSize);
}

template<>
inline bool ValidatePacket<Cl::CQ_SetGuildMaster>(const void* packetData, i32 packetSize)
{
	return ValidateSingleWideString(packetData, packetSize);
}

inline bool ValidateWideStringThenBytes(const void* packetData, i32 packetSize, i32 prefixSize, i32 suffixSize)
{
	ConstBuffer buff(packetData, packetSize);
	if(!buff.CanRead(prefixSize)) return false;
	buff.ReadRaw(prefixSize);
	if(!SkipWideString(buff)) return false;
	return buff.RemainingDataSize() == suffixSize;
}

template<>
inline bool ValidatePacket<Cl::CQ_RespondGuildJoinRequest>(const void* packetData, i32 packetSize)
{
	return ValidateWideStringThenBytes(packetData, packetSize, 0, sizeof(u8));
}

template<>
inline bool ValidatePacket<Cl::CQ_RespondGuildInvitation>(const void* packetData, i32 packetSize)
{
	return ValidateWideStringThenBytes(packetData, packetSize, 0, sizeof(u8));
}

template<>
inline bool ValidatePacket<Cl::CQ_SetGuildMemberClass>(const void* packetData, i32 packetSize)
{
	return ValidateWideStringThenBytes(packetData, packetSize, 0, sizeof(u32) * 2);
}

template<>
inline bool ValidatePacket<Cl::CQ_CreateGuildMembership>(const void* packetData, i32 packetSize)
{
	return ValidateWideStringThenBytes(packetData, packetSize, sizeof(u8), GUILD_RIGHTS_WIRE_SIZE);
}

template<>
inline bool ValidatePacket<Cl::CQ_EditGuildMembership>(const void* packetData, i32 packetSize)
{
	return ValidateWideStringThenBytes(packetData, packetSize, sizeof(u32) + sizeof(u8), GUILD_RIGHTS_WIRE_SIZE);
}

template<>
inline bool ValidatePacket<Cl::CQ_EditGuildNotice>(const void* packetData, i32 packetSize)
{
	return ValidateSingleWideString(packetData, packetSize);
}

template<>
inline bool ValidatePacket<Cl::CQ_EditGuildIntro>(const void* packetData, i32 packetSize)
{
	return ValidateSingleWideString(packetData, packetSize);
}

template<>
inline bool ValidatePacket<Cl::CQ_EditGuildTag>(const void* packetData, i32 packetSize)
{
	return ValidateSingleWideString(packetData, packetSize);
}

template<>
inline bool ValidatePacket<Cl::CQ_GetGuildRank>(const void* packetData, i32 packetSize)
{
	return ValidateWideStringThenBytes(packetData, packetSize, sizeof(u8) + sizeof(u16), 0);
}

template<>
inline bool ValidatePacket<Cl::CQ_SearchGuild>(const void* packetData, i32 packetSize)
{
	return ValidateWideStringThenBytes(packetData, packetSize, 0, sizeof(u8) * 13 + sizeof(u32) + sizeof(u8));
}

inline bool ValidateNpRecord(const void* packetData, i32 packetSize)
{
	ConstBuffer buff(packetData, packetSize);
	const i32 head = sizeof(u32) * 2 + sizeof(u64) + sizeof(u16) + sizeof(u32) * 6;
	if(!buff.CanRead(head)) return false;
	buff.ReadRaw(head);
	if(!SkipWideString(buff) || !SkipWideString(buff)) return false;
	if(!buff.CanRead(sizeof(u16))) return false;
	const u16 count = buff.Read<u16>();
	return buff.RemainingDataSize() == (i32)(count * sizeof(u32) * 3);
}

template<>
inline bool ValidatePacket<Cl::CQ_NpCharacterUnlock>(const void* packetData, i32 packetSize)
{
	return ValidateNpRecord(packetData, packetSize);
}

template<>
inline bool ValidatePacket<Cl::CQ_GetUserInfo>(const void* packetData, i32 packetSize)
{
	return ValidateSingleWideString(packetData, packetSize);
}

template<>
inline bool ValidatePacket<Cl::CQ_FriendRequestLeaderInfo>(const void* packetData, i32 packetSize)
{
	return ValidateSingleWideString(packetData, packetSize);
}

template<>
inline bool ValidatePacket<Cl::CQ_NpCharacterSkinUnlock>(const void* packetData, i32 packetSize)
{
	return ValidateNpRecord(packetData, packetSize);
}
