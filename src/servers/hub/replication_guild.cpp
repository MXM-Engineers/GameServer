#include "replication.h"
#include "game.h"
#include <common/protocol.h>
#include <common/packet_serialize.h>

enum {
	GUILD_MEMBER_WIRE_MAX = 100
};

template<typename Writer>
static void WriteText(Writer& packet, const WideString& text)
{
	packet.WriteStringObj(text.data(), (i32)text.size());
}

template<typename Writer>
static void WriteInterest(Writer& packet, u8 interest)
{
	for(i32 i = 0; i < GUILD_INTEREST_BITS; i++) {
		packet.template Write<u8>((interest >> i) & 1);
	}
}

template<typename Writer>
static void WriteRights(Writer& packet, u16 rights)
{
	for(i32 i = 0; i < GUILD_RIGHTS_BITS; i++) {
		packet.template Write<u8>((rights >> i) & 1);
	}
}

template<typename Writer>
static void WritePublicProfile(Writer& packet, ErrorType result, const GuildRow* guild, const GuildProfileWire& extra)
{
	const GuildRow empty;
	const GuildRow& g = guild ? *guild : empty;
	packet.template Write<u32>((u32)result);
	WriteText(packet, g.name);
	WriteText(packet, g.tag);
	packet.template Write<u32>((u32)g.emblemIndex);
	packet.template Write<u8>(guild ? extra.level : 0);
	packet.template Write<u8>(guild ? extra.memberMax : 0);
	WriteText(packet, guild ? extra.ownerNickname : WideString());
	packet.template Write<i64>(guild ? FriendWireTime(g.createdAt) : 0);
	packet.template Write<i64>(guild ? FriendWireTime(g.dissolveAt) : 0);
	packet.template Write<u8>(guild ? (u8)g.joinType : 0);
	WriteInterest(packet, g.interest);
	WriteText(packet, g.intro);
	packet.template Write<u8>((u8)g.members.size());
}

void HubReplication::SendMyGuild(ClientHandle clientHd, const WideString& tag, i64 dissolutionDate)
{
	PacketWriter<Sv::SN_MyGuild,1024> packet;
	WriteText(packet, tag);
	packet.Write<i64>(dissolutionDate);
	packet.Write<u8>(0);
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildCreateResult(ClientHandle clientHd, ErrorType result, const WideString& name, const WideString& tag)
{
	PacketWriter<Sv::SA_CreateGuild,1024> packet;
	packet.Write<u32>((u32)result);
	WriteText(packet, name);
	WriteText(packet, tag);
	packet.Write<u8>(0);
	packet.Write<u16>(0);
	packet.Write<u32>(0);
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildDissolveResult(ClientHandle clientHd, ErrorType result, i64 dissolutionDate)
{
	Sv::SA_DissolveGuild packet;
	packet.result = (u32)result;
	packet.dissolutionDate = dissolutionDate;
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildCancelDissolutionResult(ClientHandle clientHd, ErrorType result)
{
	Sv::SA_CancelGuilddissolution packet;
	packet.result = (u32)result;
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildQuitResult(ClientHandle clientHd, ErrorType result)
{
	Sv::SA_QuitGuild packet;
	packet.result = (u32)result;
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildMemberQuit(ClientHandle clientHd, const WideString& nickname, bool kickedOut)
{
	PacketWriter<Sv::SN_GuildmemberQuit,1024> packet;
	WriteText(packet, nickname);
	packet.Write<u8>(kickedOut ? 1 : 0);
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildEmblemResult(ClientHandle clientHd, ErrorType result, i32 emblemIndex)
{
	Sv::SA_SetGuildemblem packet;
	packet.result = (u32)result;
	packet.emblemIndex = (u32)emblemIndex;
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildEmblemChanged(ClientHandle clientHd, i32 emblemIndex)
{
	PacketWriter<Sv::SN_GuildemblemChange> packet;
	packet.Write<u32>((u32)emblemIndex);
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildProfile(ClientHandle clientHd, ErrorType result, const GuildRow* guild, const GuildProfileWire& extra)
{
	const GuildRow empty;
	const GuildRow& g = guild ? *guild : empty;

	PacketWriter<Sv::SA_GetGuildProfile,4096> packet;
	packet.Write<i32>((i32)result);
	WriteText(packet, g.name);
	WriteText(packet, g.tag);
	packet.Write<i32>(g.emblemIndex);
	packet.Write<u8>(guild ? extra.level : 0);
	packet.Write<u8>(guild ? extra.memberMax : 0);
	WriteText(packet, guild ? extra.ownerNickname : WideString());
	packet.Write<i64>(guild ? FriendWireTime(g.createdAt) : 0);
	packet.Write<i64>(guild ? FriendWireTime(g.dissolveAt) : 0);
	packet.Write<u8>(guild ? (u8)g.joinType : 0);
	WriteInterest(packet, g.interest);
	WriteText(packet, g.intro);
	WriteText(packet, g.notice);
	packet.Write<i32>((i32)g.guildPoint);
	packet.Write<i32>((i32)g.fund);
	packet.Write<i32>(g.rp);
	packet.Write<u16>((u16)g.pvpWin);
	packet.Write<u16>((u16)g.pvpDraw);
	packet.Write<u16>((u16)g.pvpLose);
	packet.Write<i32>(-1);

	packet.Write<u16>((u16)g.classes.size());
	foreach_const(it, g.classes) {
		packet.Write<i32>(it->classId);
		packet.Write<u8>((u8)it->type);
		packet.Write<u8>(it->iconIndex);
		WriteText(packet, it->name);
		WriteRights(packet, it->rights);
	}

	packet.Write<u16>(0);

	packet.Write<i32>(0);
	packet.Write<i32>(guild ? extra.maxDailyStageGuildPoint : 0);
	packet.Write<i32>(0);
	packet.Write<i32>(guild ? extra.maxDailyArenaGuildPoint : 0);
	packet.Write<u8>(0);

	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildMemberList(ClientHandle clientHd, ErrorType result, const eastl::vector<GuildMemberWire>& members)
{
	ASSERT(members.size() <= GUILD_MEMBER_WIRE_MAX);
	PacketWriter<Sv::SA_GetGuildMemberList,8192> packet;
	packet.Write<i32>((i32)result);
	packet.Write<u16>((u16)members.size());
	foreach_const(it, members) {
		WriteText(packet, it->nickname);
		packet.Write<i32>(it->membershipId);
		packet.Write<u16>(it->level);
		packet.Write<u16>(it->leaderClassType);
		packet.Write<u16>(it->masterCount);
		packet.Write<i32>(it->achievementScore);
		packet.Write<u8>(0);
		packet.Write<u16>(0);
		packet.Write<i32>(it->contributedGuildPoint);
		packet.Write<i32>(it->contributedGuildFund);
		packet.Write<u16>(it->guildPvpWin);
		packet.Write<u16>(it->guildPvpPlay);
		packet.Write<i64>(it->lastLogoutDate);
	}
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildMemberStatus(ClientHandle clientHd, const eastl::vector<GuildStatusRow>& statuses)
{
	ASSERT(statuses.size() <= GUILD_MEMBER_WIRE_MAX);
	PacketWriter<Sv::SN_GuildMemberStatus,4096> packet;
	packet.Write<u16>((u16)statuses.size());
	foreach_const(it, statuses) {
		WriteText(packet, it->nickname);
		packet.Write<u8>(it->onlineStatus);
	}
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildPublicProfile(ClientHandle clientHd, ErrorType result, const GuildRow* guild, const GuildProfileWire& extra)
{
	PacketWriter<Sv::SA_GetGuildpublicprofile,2048> packet;
	WritePublicProfile(packet, result, guild, extra);
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildPublicProfileFromUser(ClientHandle clientHd, ErrorType result, const GuildRow* guild, const GuildProfileWire& extra, const WideString& memberNickname)
{
	PacketWriter<Sv::SA_GetGuildpublicprofileFromUser,2048> packet;
	WritePublicProfile(packet, result, guild, extra);
	WriteText(packet, memberNickname);
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildInvitationList(ClientHandle clientHd, ErrorType result)
{
	PacketWriter<Sv::SA_GetGuildinvitationlist> packet;
	packet.Write<u32>((u32)result);
	packet.Write<u16>(0);
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildHistoryList(ClientHandle clientHd, ErrorType result, const eastl::vector<GuildHistoryEntry>& entries)
{
	ASSERT(entries.size() <= GUILD_HISTORY_LIST_MAX);
	PacketWriter<Sv::SA_GetGuildHistoryList,16384> packet;
	packet.Write<i32>((i32)result);
	packet.Write<u16>((u16)entries.size());
	foreach_const(it, entries) {
		packet.Write<u8>((u8)it->historyType);
		packet.Write<u8>((u8)it->eventType);
		packet.Write<i64>(FriendWireTime(it->at));
		WriteText(packet, it->strParam1);
		WriteText(packet, it->strParam2);
		packet.Write<i32>(it->lParam1);
		packet.Write<i32>(it->lParam2);
	}
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildChannelEnter(ClientHandle clientHd, const WideString& guildName, const WideString& nickname, u8 onlineStatus)
{
	PacketWriter<Sv::SN_GuildChannelEnter,1024> packet;
	WriteText(packet, guildName);
	WriteText(packet, nickname);
	packet.Write<u8>(onlineStatus);
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildChannelLeave(ClientHandle clientHd, const WideString& guildName, const WideString& nickname)
{
	PacketWriter<Sv::SN_GuildchannelLeave,1024> packet;
	WriteText(packet, guildName);
	WriteText(packet, nickname);
	SendPacket(clientHd, packet);
}
