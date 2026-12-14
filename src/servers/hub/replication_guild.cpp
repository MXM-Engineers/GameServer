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
static void WriteMemberProfile(Writer& packet, const GuildMemberWire& m)
{
	WriteText(packet, m.nickname);
	packet.template Write<i32>(m.membershipId);
	packet.template Write<u16>(m.level);
	packet.template Write<u16>(m.leaderClassType);
	packet.template Write<u16>(m.masterCount);
	packet.template Write<i32>(m.achievementScore);
	packet.template Write<u8>(0);
	packet.template Write<u16>(0);
	packet.template Write<i32>(m.contributedGuildPoint);
	packet.template Write<i32>(m.contributedGuildFund);
	packet.template Write<u16>(m.guildPvpWin);
	packet.template Write<u16>(m.guildPvpPlay);
	packet.template Write<i64>(m.lastLogoutDate);
}

template<typename Writer>
static void WriteClass(Writer& packet, const GuildClass& c)
{
	packet.template Write<u32>((u32)c.classId);
	packet.template Write<u8>(c.iconIndex);
	WriteText(packet, c.name);
	WriteRights(packet, c.rights);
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
		WriteMemberProfile(packet, *it);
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

void HubReplication::SendGuildInvitationList(ClientHandle clientHd, ErrorType result, const eastl::vector<GuildInvitationWire>& invitations)
{
	ASSERT(invitations.size() <= GUILD_MEMBER_WIRE_MAX);
	PacketWriter<Sv::SA_GetGuildinvitationlist,4096> packet;
	packet.Write<u32>((u32)result);
	packet.Write<u16>((u16)invitations.size());
	foreach_const(it, invitations) {
		WriteText(packet, it->guildName);
		WriteText(packet, it->inviterNickname);
	}
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildInviteResult(ClientHandle clientHd, ErrorType result, const WideString& inviteeNickname)
{
	PacketWriter<Sv::SA_InviteGuildmember,1024> packet;
	packet.Write<u32>((u32)result);
	WriteText(packet, inviteeNickname);
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildInvitation(ClientHandle clientHd, const WideString& guildName, const WideString& inviterNickname)
{
	PacketWriter<Sv::SN_GuildInvitation,1024> packet;
	WriteText(packet, guildName);
	WriteText(packet, inviterNickname);
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildRespondInvitationResult(ClientHandle clientHd, ErrorType result, bool accept, const WideString& guildName, const WideString& guildTag)
{
	PacketWriter<Sv::SA_RespondGuildinvitation,1024> packet;
	packet.Write<u32>((u32)result);
	packet.Write<u8>(accept ? 1 : 0);
	WriteText(packet, guildName);
	WriteText(packet, guildTag);
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildJoinResult(ClientHandle clientHd, ErrorType result, const WideString& guildName, GuildJoinType joinType)
{
	PacketWriter<Sv::SA_JoinGuild,1024> packet;
	packet.Write<u32>((u32)result);
	WriteText(packet, guildName);
	packet.Write<u8>((u8)joinType);
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildJoinRequestList(ClientHandle clientHd, ErrorType result, const eastl::vector<GuildMemberWire>& candidates)
{
	ASSERT(candidates.size() <= GUILD_MEMBER_WIRE_MAX);
	PacketWriter<Sv::SA_GetGuildjoinrequestlist,8192> packet;
	packet.Write<u32>((u32)result);
	packet.Write<u16>((u16)candidates.size());
	foreach_const(it, candidates) {
		WriteText(packet, it->nickname);
		packet.Write<u16>(it->level);
		packet.Write<u16>(it->leaderClassType);
		packet.Write<u16>(it->masterCount);
		packet.Write<u32>((u32)it->achievementScore);
		packet.Write<u8>(0);
		packet.Write<u16>(0);
	}
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildRespondJoinRequestResult(ClientHandle clientHd, ErrorType result, bool approve, const GuildMemberWire& candidate)
{
	PacketWriter<Sv::SA_RespondGuildjoinrequest,1024> packet;
	packet.Write<u32>((u32)result);
	packet.Write<u8>(approve ? 1 : 0);
	WriteMemberProfile(packet, candidate);
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildJoinApproval(ClientHandle clientHd, const WideString& guildName, const WideString& guildTag)
{
	PacketWriter<Sv::SN_GuildJoinapproval,1024> packet;
	WriteText(packet, guildName);
	WriteText(packet, guildTag);
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildMemberJoin(ClientHandle clientHd, const GuildMemberWire& member)
{
	PacketWriter<Sv::SN_GuildmemberJoin,1024> packet;
	WriteMemberProfile(packet, member);
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildKickResult(ClientHandle clientHd, ErrorType result, const WideString& nickname)
{
	PacketWriter<Sv::SA_KickGuildmember,1024> packet;
	packet.Write<u32>((u32)result);
	WriteText(packet, nickname);
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildJoinTypeResult(ClientHandle clientHd, ErrorType result, GuildJoinType joinType)
{
	PacketWriter<Sv::SA_SetGuildjointype> packet;
	packet.Write<u32>((u32)result);
	packet.Write<u8>((u8)joinType);
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildClassCreateResult(ClientHandle clientHd, ErrorType result, const GuildClass& guildClass)
{
	PacketWriter<Sv::SA_CreateGuildmembership,1024> packet;
	packet.Write<u32>((u32)result);
	WriteClass(packet, guildClass);
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildClassEditResult(ClientHandle clientHd, ErrorType result, const GuildClass& guildClass)
{
	PacketWriter<Sv::SA_EditGuildmembership,1024> packet;
	packet.Write<u32>((u32)result);
	WriteClass(packet, guildClass);
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildClassDeleteResult(ClientHandle clientHd, ErrorType result, i32 classId, const GuildClass& regularClass, const eastl::vector<WideString>& movedNicknames)
{
	ASSERT(movedNicknames.size() <= GUILD_MEMBER_WIRE_MAX);
	PacketWriter<Sv::SA_DeleteGuildmembership,4096> packet;
	packet.Write<u32>((u32)result);
	packet.Write<u32>((u32)classId);
	packet.Write<u32>((u32)regularClass.classId);
	WriteText(packet, regularClass.name);
	packet.Write<u16>((u16)movedNicknames.size());
	foreach_const(it, movedNicknames) {
		WriteText(packet, *it);
	}
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildClassAdded(ClientHandle clientHd, const GuildClass& guildClass)
{
	PacketWriter<Sv::SN_GuildmembershipAdded,1024> packet;
	WriteClass(packet, guildClass);
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildClassModified(ClientHandle clientHd, const GuildClass& guildClass)
{
	PacketWriter<Sv::SN_GuildmembershipModified,1024> packet;
	WriteClass(packet, guildClass);
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildClassRemoved(ClientHandle clientHd, i32 classId)
{
	PacketWriter<Sv::SN_GuildmembershipRemoved> packet;
	packet.Write<u32>((u32)classId);
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildMemberClassResult(ClientHandle clientHd, ErrorType result, const WideString& nickname, i32 oldClassId, i32 newClassId, const WideString& className)
{
	PacketWriter<Sv::SA_SetGuildmemberclass,1024> packet;
	packet.Write<u32>((u32)result);
	WriteText(packet, nickname);
	packet.Write<u32>((u32)oldClassId);
	packet.Write<u32>((u32)newClassId);
	WriteText(packet, className);
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildMemberClassChanged(ClientHandle clientHd, i32 oldClassId, i32 newClassId, const WideString& className, const WideString& nickname)
{
	PacketWriter<Sv::SN_GuildmemberChgclass,1024> packet;
	packet.Write<u32>((u32)oldClassId);
	packet.Write<u32>((u32)newClassId);
	WriteText(packet, className);
	WriteText(packet, nickname);
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildMasterResult(ClientHandle clientHd, ErrorType result, i32 myClassId, const WideString& newMasterNickname)
{
	PacketWriter<Sv::SA_SetGuildmaster,1024> packet;
	packet.Write<u32>((u32)result);
	packet.Write<u32>((u32)myClassId);
	WriteText(packet, newMasterNickname);
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildMasterDelegation(ClientHandle clientHd, const WideString& formerMasterNickname, i32 formerMasterClassId, const WideString& newMasterNickname)
{
	PacketWriter<Sv::SN_GuildmasterDelegation,1024> packet;
	WriteText(packet, formerMasterNickname);
	packet.Write<u32>((u32)formerMasterClassId);
	WriteText(packet, newMasterNickname);
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildHistoryList(ClientHandle clientHd, ErrorType result, const eastl::vector<GuildHistoryEntry>& entries)
{
	ASSERT(entries.size() <= GUILD_HISTORY_KEEP_MAX);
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

void HubReplication::SendGuildNoticeResult(ClientHandle clientHd, ErrorType result, const WideString& notice)
{
	PacketWriter<Sv::SA_EditGuildnotice,1024> packet;
	packet.Write<u32>((u32)result);
	WriteText(packet, notice);
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildIntroResult(ClientHandle clientHd, ErrorType result, const WideString& intro)
{
	PacketWriter<Sv::SA_EditGuildintro,1024> packet;
	packet.Write<u32>((u32)result);
	WriteText(packet, intro);
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildInterestResult(ClientHandle clientHd, ErrorType result, u8 interest)
{
	PacketWriter<Sv::SA_SetGuildinterest> packet;
	packet.Write<u32>((u32)result);
	WriteInterest(packet, interest);
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildNotice(ClientHandle clientHd, const WideString& notice)
{
	PacketWriter<Sv::SN_GuildNotice,1024> packet;
	WriteText(packet, notice);
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildEmblemList(ClientHandle clientHd, ErrorType result, const eastl::vector<i32>& emblems)
{
	PacketWriter<Sv::SA_GetGuildemblemlist,1024> packet;
	ASSERT(emblems.size() <= 200);
	packet.Write<u32>((u32)result);
	packet.Write<u16>((u16)emblems.size());
	foreach_const(it, emblems) {
		packet.Write<u32>((u32)*it);
	}
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildEmblemAdded(ClientHandle clientHd, i32 emblemIndex, GuildAssetChangeReason reason)
{
	PacketWriter<Sv::SN_GuildemblemAdded> packet;
	packet.Write<u32>((u32)emblemIndex);
	packet.Write<u8>((u8)reason);
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildMemberLeaderClass(ClientHandle clientHd, const WideString& nickname, u16 leaderClass)
{
	PacketWriter<Sv::SN_GuildmemberChgleaderclass> packet;
	WriteText(packet, nickname);
	packet.Write<u16>(leaderClass);
	SendPacket(clientHd, packet);
}

void HubReplication::SendChatMessageFrom(ClientHandle toClientHd, i32 chatType, const WideString& senderName, u8 senderStaffType, const wchar* msg, i32 msgLen)
{
	PacketWriter<Sv::SN_ChatChannelMessage,1024> packet;
	packet.Write<i32>(chatType);
	WriteText(packet, senderName);
	packet.Write<u8>(senderStaffType);
	packet.WriteStringObj(msg, msgLen);
	SendPacket(toClientHd, packet);
}
