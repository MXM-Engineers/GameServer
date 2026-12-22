#include "channel.h"
#include "game.h"
#include <common/packet_validator.h>
#include <common/packet_serialize.h>

#define GUILD_PACKET_PROLOGUE(PACKET)\
	if(!ValidatePacket<Cl::PACKET>(packetData, packetSize)) {\
		WARN("[client%x] WARNING: invalid " #PACKET " (size=%d)", (u32)clientHd, packetSize);\
		return;\
	}\
	NT_LOG("[client%x] Client :: %s", (u32)clientHd, PacketSerialize<Cl::PACKET>(packetData, packetSize));\
	ConstBuffer buff(packetData, packetSize)

static const wchar* ReadText(ConstBuffer& buff, i32* outLen)
{
	const u16 len = buff.Read<u16>();
	*outLen = len;
	return (const wchar*)buff.ReadRaw(len * sizeof(wchar));
}

void HubPacketHandler::HandlePacket_CQ_KickGuildMember(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	GUILD_PACKET_PROLOGUE(CQ_KickGuildMember);
	i32 len;
	const wchar* nickname = ReadText(buff, &len);
	game->OnPlayerGuildKick(clientHd, nickname, len);
}

void HubPacketHandler::HandlePacket_CQ_JoinGuild(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	GUILD_PACKET_PROLOGUE(CQ_JoinGuild);
	i32 len;
	const wchar* guildName = ReadText(buff, &len);
	game->OnPlayerGuildJoin(clientHd, guildName, len);
}

void HubPacketHandler::HandlePacket_CQ_GetGuildJoinRequestList(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	GUILD_PACKET_PROLOGUE(CQ_GetGuildJoinRequestList);
	(void)buff;
	game->OnPlayerGuildGetJoinRequests(clientHd);
}

void HubPacketHandler::HandlePacket_CQ_RespondGuildJoinRequest(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	GUILD_PACKET_PROLOGUE(CQ_RespondGuildJoinRequest);
	i32 len;
	const wchar* nickname = ReadText(buff, &len);
	const u8 accept = buff.Read<u8>();
	game->OnPlayerGuildRespondJoinRequest(clientHd, nickname, len, accept != 0);
}

void HubPacketHandler::HandlePacket_CQ_InviteGuildMember(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	GUILD_PACKET_PROLOGUE(CQ_InviteGuildMember);
	i32 len;
	const wchar* nickname = ReadText(buff, &len);
	game->OnPlayerGuildInvite(clientHd, nickname, len);
}

void HubPacketHandler::HandlePacket_CQ_RespondGuildInvitation(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	GUILD_PACKET_PROLOGUE(CQ_RespondGuildInvitation);
	i32 len;
	const wchar* guildName = ReadText(buff, &len);
	const u8 accept = buff.Read<u8>();
	game->OnPlayerGuildRespondInvitation(clientHd, guildName, len, accept != 0);
}

void HubPacketHandler::HandlePacket_CQ_SetGuildJoinType(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	GUILD_PACKET_PROLOGUE(CQ_SetGuildJoinType);
	const u8 joinType = buff.Read<u8>();
	game->OnPlayerGuildSetJoinType(clientHd, joinType);
}

void HubPacketHandler::HandlePacket_CQ_SetGuildMemberClass(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	GUILD_PACKET_PROLOGUE(CQ_SetGuildMemberClass);
	i32 len;
	const wchar* nickname = ReadText(buff, &len);
	const u32 oldClassId = buff.Read<u32>();
	const u32 newClassId = buff.Read<u32>();
	if(oldClassId > GUILD_CLASS_ID_MAX || newClassId > GUILD_CLASS_ID_MAX) {
		replication->SendGuildMemberClassResult(clientHd, ErrorType::GUILD_PARAMETER_ERROR, WideString(nickname, len), 0, 0, WideString());
		return;
	}
	game->OnPlayerGuildAssignClass(clientHd, nickname, len, (i32)oldClassId, (i32)newClassId);
}

void HubPacketHandler::HandlePacket_CQ_SetGuildMaster(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	GUILD_PACKET_PROLOGUE(CQ_SetGuildMaster);
	i32 len;
	const wchar* nickname = ReadText(buff, &len);
	game->OnPlayerGuildDelegateMaster(clientHd, nickname, len);
}

void HubPacketHandler::HandlePacket_CQ_CreateGuildMembership(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	GUILD_PACKET_PROLOGUE(CQ_CreateGuildMembership);
	const u8 iconIndex = buff.Read<u8>();
	i32 len;
	const wchar* name = ReadText(buff, &len);
	const u8* rights = buff.ReadRaw(GUILD_RIGHTS_WIRE_SIZE);
	game->OnPlayerGuildCreateClass(clientHd, iconIndex, name, len, rights);
}

void HubPacketHandler::HandlePacket_CQ_DeleteGuildMembership(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	GUILD_PACKET_PROLOGUE(CQ_DeleteGuildMembership);
	const u32 classId = buff.Read<u32>();
	if(classId > GUILD_CLASS_ID_MAX) {
		replication->SendGuildClassDeleteResult(clientHd, ErrorType::GUILD_PARAMETER_ERROR, 0, GetGuildRules().RegularClass(), eastl::vector<WideString>());
		return;
	}
	game->OnPlayerGuildDeleteClass(clientHd, (i32)classId);
}

void HubPacketHandler::HandlePacket_CQ_EditGuildMembership(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	GUILD_PACKET_PROLOGUE(CQ_EditGuildMembership);
	const u32 classId = buff.Read<u32>();
	const u8 iconIndex = buff.Read<u8>();
	i32 len;
	const wchar* name = ReadText(buff, &len);
	const u8* rights = buff.ReadRaw(GUILD_RIGHTS_WIRE_SIZE);
	if(classId > GUILD_CLASS_ID_MAX) {
		GuildClass refused;
		refused.classId = 0;
		refused.name.assign(name, len);
		replication->SendGuildClassEditResult(clientHd, ErrorType::GUILD_PARAMETER_ERROR, refused);
		return;
	}
	game->OnPlayerGuildEditClass(clientHd, (i32)classId, iconIndex, name, len, rights);
}

void HubPacketHandler::HandlePacket_CQ_EditGuildNotice(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	GUILD_PACKET_PROLOGUE(CQ_EditGuildNotice);
	i32 len;
	const wchar* notice = ReadText(buff, &len);
	game->OnPlayerGuildEditNotice(clientHd, notice, len);
}

void HubPacketHandler::HandlePacket_CQ_EditGuildIntro(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	GUILD_PACKET_PROLOGUE(CQ_EditGuildIntro);
	i32 len;
	const wchar* intro = ReadText(buff, &len);
	game->OnPlayerGuildEditIntro(clientHd, intro, len);
}

void HubPacketHandler::HandlePacket_CQ_SetGuildInterest(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	GUILD_PACKET_PROLOGUE(CQ_SetGuildInterest);
	const u8* interest = buff.ReadRaw(GUILD_INTEREST_BITS);
	game->OnPlayerGuildSetInterest(clientHd, interest);
}

void HubPacketHandler::HandlePacket_CQ_DonateToGuild(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	GUILD_PACKET_PROLOGUE(CQ_DonateToGuild);
	const u32 gold = buff.Read<u32>();
	game->OnPlayerGuildDonate(clientHd, (i64)gold);
}

void HubPacketHandler::HandlePacket_CQ_BuyGuildSkill(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	GUILD_PACKET_PROLOGUE(CQ_BuyGuildSkill);
	const u8 type = buff.Read<u8>();
	const u8 currentLevel = buff.Read<u8>();
	const u8 level = buff.Read<u8>();
	game->OnPlayerGuildBuySkill(clientHd, type, currentLevel, level);
}

void HubPacketHandler::HandlePacket_CQ_ExtendGuildLimitedSkill(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	GUILD_PACKET_PROLOGUE(CQ_ExtendGuildLimitedSkill);
	const u8 type = buff.Read<u8>();
	const u16 extensionCount = buff.Read<u16>();
	const u8 level = buff.Read<u8>();
	game->OnPlayerGuildExtendSkill(clientHd, type, extensionCount, level);
}

void HubPacketHandler::HandlePacket_CQ_EditGuildTag(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	GUILD_PACKET_PROLOGUE(CQ_EditGuildTag);
	i32 len;
	const wchar* tag = ReadText(buff, &len);
	game->OnPlayerGuildEditTag(clientHd, tag, len);
}

void HubPacketHandler::HandlePacket_CQ_GetGuildRankingSeasonList(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	GUILD_PACKET_PROLOGUE(CQ_GetGuildRankingSeasonList);
	const u8 rankingType = buff.Read<u8>();
	game->OnPlayerGuildGetRankSeasons(clientHd, rankingType);
}

void HubPacketHandler::HandlePacket_CQ_GetGuildRankList(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	GUILD_PACKET_PROLOGUE(CQ_GetGuildRankList);
	const u8 rankingType = buff.Read<u8>();
	const u16 seasonNo = buff.Read<u16>();
	const u32 pageNo = buff.Read<u32>();
	const u8 rowsPerPage = buff.Read<u8>();
	game->OnPlayerGuildGetRankList(clientHd, rankingType, seasonNo, pageNo, rowsPerPage);
}

void HubPacketHandler::HandlePacket_CQ_GetGuildRank(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	GUILD_PACKET_PROLOGUE(CQ_GetGuildRank);
	const u8 rankingType = buff.Read<u8>();
	const u16 seasonNo = buff.Read<u16>();
	i32 len;
	const wchar* guildName = ReadText(buff, &len);
	game->OnPlayerGuildGetRank(clientHd, rankingType, seasonNo, guildName, len);
}

void HubPacketHandler::HandlePacket_CQ_GetGuildRankRewardInfo(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	GUILD_PACKET_PROLOGUE(CQ_GetGuildRankRewardInfo);
	const u8 rankingType = buff.Read<u8>();
	game->OnPlayerGuildGetRankRewards(clientHd, rankingType);
}

void HubPacketHandler::HandlePacket_CQ_GetRecommendedGuildList(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	GUILD_PACKET_PROLOGUE(CQ_GetRecommendedGuildList);
	const u8 requestedCount = buff.Read<u8>();
	game->OnPlayerGuildGetRecommended(clientHd, requestedCount);
}

void HubPacketHandler::HandlePacket_CQ_SearchGuild(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	GUILD_PACKET_PROLOGUE(CQ_SearchGuild);
	GuildSearchRequest req;
	req.word = ReadText(buff, &req.wordLen);
	req.useLevel = buff.Read<u8>();
	req.useMember = buff.Read<u8>();
	req.useInterest = buff.Read<u8>();
	req.minLevel = buff.Read<u8>();
	req.maxLevel = buff.Read<u8>();
	req.memberFilter = buff.Read<u8>();
	req.interest = buff.ReadRaw(GUILD_INTEREST_BITS);
	req.pageNo = buff.Read<u32>();
	req.rowsPerPage = buff.Read<u8>();
	game->OnPlayerGuildSearch(clientHd, req);
}

void HubPacketHandler::HandlePacket_CQ_GetPlayingGuildPvpList(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	GUILD_PACKET_PROLOGUE(CQ_GetPlayingGuildPvpList);
	const u16 pageNo = buff.Read<u16>();
	const u8 rowsPerPage = buff.Read<u8>();
	game->OnPlayerGuildGetPlayingPvpList(clientHd, pageNo, rowsPerPage);
}

void HubPacketHandler::HandlePacket_CQ_WatchGuildPvp(ClientHandle clientHd, const NetHeader& header, const u8* packetData, const i32 packetSize)
{
	GUILD_PACKET_PROLOGUE(CQ_WatchGuildPvp);
	const u32 instanceId = buff.Read<u32>();
	game->OnPlayerGuildWatchPvp(clientHd, instanceId);
}

#undef GUILD_PACKET_PROLOGUE
