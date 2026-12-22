#include "replication.h"
#include "game.h"
#include "guild_rank.h"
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
static void WriteSkill(Writer& packet, const GuildSkill& skill)
{
	packet.template Write<u8>((u8)skill.type);
	packet.template Write<u8>((u8)skill.level);
	packet.template Write<i64>(FriendWireTime(skill.expireAt));
	packet.template Write<u16>((u16)skill.extensionCount);
}

static u32 WireAmount(i64 amount)
{
	ASSERT(amount >= 0 && amount <= GUILD_FUND_MAX);
	return (u32)amount;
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

void HubReplication::SendMyGuild(ClientHandle clientHd, const WideString& tag, i64 dissolutionDate, bool firstTodayRollCall)
{
	PacketWriter<Sv::SN_MyGuild,1024> packet;
	WriteText(packet, tag);
	packet.Write<i64>(dissolutionDate);
	packet.Write<u8>(firstTodayRollCall ? 1 : 0);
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
	packet.Write<i32>(guild ? extra.rpRankNo : -1);

	packet.Write<u16>((u16)g.classes.size());
	foreach_const(it, g.classes) {
		packet.Write<i32>(it->classId);
		packet.Write<u8>((u8)it->type);
		packet.Write<u8>(it->iconIndex);
		WriteText(packet, it->name);
		WriteRights(packet, it->rights);
	}

	packet.Write<u16>((u16)g.skills.size());
	foreach_const(it, g.skills) {
		WriteSkill(packet, *it);
	}

	packet.Write<i32>(guild ? extra.curDailyStageGuildPoint : 0);
	packet.Write<i32>(guild ? extra.maxDailyStageGuildPoint : 0);
	packet.Write<i32>(guild ? extra.curDailyArenaGuildPoint : 0);
	packet.Write<i32>(guild ? extra.maxDailyArenaGuildPoint : 0);
	packet.Write<u8>(guild ? extra.todayRollCallCount : 0);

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

void HubReplication::SendGuildDonateResult(ClientHandle clientHd, ErrorType result, i64 donatedGold, i64 fundGain, i64 totalFund)
{
	Sv::SA_DonateToGuild packet;
	packet.result = (u32)result;
	packet.donatedGold = (u32)eastl::clamp(donatedGold, (i64)0, (i64)0xFFFFFFFFll);
	packet.guildFundGain = WireAmount(fundGain);
	packet.totalGuildFund = WireAmount(totalFund);
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildFundAdded(ClientHandle clientHd, const WideString& nickname, i64 fundGain, i64 totalFund)
{
	PacketWriter<Sv::SN_GuildfundAdded,1024> packet;
	WriteText(packet, nickname);
	packet.Write<u32>(WireAmount(fundGain));
	packet.Write<u32>(WireAmount(totalFund));
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildPointAndFund(ClientHandle clientHd, i64 changeDate, i64 totalPoint, i64 seasonalPoint, i64 totalFund)
{
	Sv::SN_GuildpointandfundChange packet;
	packet.changeDate = changeDate;
	packet.totalGuildPoint = WireAmount(totalPoint);
	packet.seasonalGuildPoint = WireAmount(seasonalPoint);
	packet.totalGuildFund = WireAmount(totalFund);
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildLevelUp(ClientHandle clientHd, i32 prevLevel, i32 level)
{
	Sv::SN_GuildLevelup packet;
	packet.prevGuildLvl = (u8)prevLevel;
	packet.currGuildLvl = (u8)level;
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildConstraint(ClientHandle clientHd, i64 changeDate, const GuildConstraint& constraint)
{
	Sv::SN_GuildconstraintChange packet;
	packet.changeDate = changeDate;
	packet.constraint.maxMember = constraint.maxMember;
	packet.constraint.maxEmblemLevel = constraint.maxEmblemLevel;
	packet.constraint.maxGuildMissionLevel = constraint.maxGuildMissionLevel;
	packet.constraint.maxDailyStagePlayGuildPoint = constraint.maxDailyStagePoint;
	packet.constraint.maxDailyArenaPlayGuildPoint = constraint.maxDailyArenaPoint;
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildSkillList(ClientHandle clientHd, ErrorType result, const eastl::vector<GuildSkill>& skills)
{
	PacketWriter<Sv::SA_GetGuildskilllist,1024> packet;
	packet.Write<u32>((u32)result);
	packet.Write<u16>((u16)skills.size());
	foreach_const(it, skills) {
		WriteSkill(packet, *it);
	}
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildBuySkillResult(ClientHandle clientHd, ErrorType result, u8 type, u8 level, i64 expiryDate, u16 timeLimitHour, i64 cost, i64 totalFund)
{
	Sv::SA_BuyGuildskill packet;
	packet.result = (u32)result;
	packet.guildSkillType = type;
	packet.guildSkillLvl = level;
	packet.expiryDate = expiryDate;
	packet.timeLimitHour = timeLimitHour;
	packet.guildFundCost = WireAmount(cost);
	packet.totalGuildFund = WireAmount(totalFund);
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildSkillBought(ClientHandle clientHd, bool upgraded, const WideString& nickname, u8 type, u8 level, u16 timeLimitHour, i64 expiryDate, i64 cost, i64 totalFund)
{
	PacketWriter<Sv::SN_GuildskillAcquired,1024> acquired;
	PacketWriter<Sv::SN_GuildskillUpgraded,1024> upgrade;
	if(upgraded) {
		WriteText(upgrade, nickname);
		upgrade.Write<u8>(type);
		upgrade.Write<u8>(level);
		upgrade.Write<u16>(timeLimitHour);
		upgrade.Write<i64>(expiryDate);
		upgrade.Write<u32>(WireAmount(cost));
		upgrade.Write<u32>(WireAmount(totalFund));
		SendPacket(clientHd, upgrade);
		return;
	}
	WriteText(acquired, nickname);
	acquired.Write<u8>(type);
	acquired.Write<u8>(level);
	acquired.Write<u16>(timeLimitHour);
	acquired.Write<i64>(expiryDate);
	acquired.Write<u32>(WireAmount(cost));
	acquired.Write<u32>(WireAmount(totalFund));
	SendPacket(clientHd, acquired);
}

void HubReplication::SendGuildExtendSkillResult(ClientHandle clientHd, ErrorType result, u8 type, u8 level, u16 extensionCount, i64 expiryDate, i64 cost, i64 totalFund)
{
	Sv::SA_ExtendGuildlimitedskill packet;
	packet.result = (u32)result;
	packet.guildSkillType = type;
	packet.guildSkillLvl = level;
	packet.extensionCount = extensionCount;
	packet.expiryDate = expiryDate;
	packet.guildFundCost = WireAmount(cost);
	packet.totalGuildFund = WireAmount(totalFund);
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildSkillExtended(ClientHandle clientHd, const WideString& nickname, u8 type, u8 level, u16 extensionCount, u16 extensionHour, i64 expiryDate, i64 cost, i64 totalFund)
{
	PacketWriter<Sv::SN_GuildskillExtended,1024> packet;
	WriteText(packet, nickname);
	packet.Write<u8>(type);
	packet.Write<u8>(level);
	packet.Write<u16>(extensionCount);
	packet.Write<u16>(extensionHour);
	packet.Write<i64>(expiryDate);
	packet.Write<u32>(WireAmount(cost));
	packet.Write<u32>(WireAmount(totalFund));
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildTagResult(ClientHandle clientHd, ErrorType result, const WideString& tag, i64 cost, i64 totalFund)
{
	PacketWriter<Sv::SA_EditGuildtag,1024> packet;
	packet.Write<u32>((u32)result);
	WriteText(packet, tag);
	packet.Write<u32>(WireAmount(cost));
	packet.Write<u32>(WireAmount(totalFund));
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildTagChanged(ClientHandle clientHd, const WideString& tag, i64 cost, i64 totalFund)
{
	PacketWriter<Sv::SN_GuildtagChanged,1024> packet;
	WriteText(packet, tag);
	packet.Write<u32>(WireAmount(cost));
	packet.Write<u32>(WireAmount(totalFund));
	SendPacket(clientHd, packet);
}

static i32 WireRankValue(i64 value)
{
	ASSERT(value >= 0);
	return (i32)eastl::min(value, (i64)0x7FFFFFFF);
}

template<typename Writer>
static void WriteRankInfo(Writer& packet, const GuildRankEntry& e)
{
	packet.template Write<i32>(e.rankNo);
	packet.template Write<i32>(e.prevRankNo);
	WriteText(packet, e.tag);
	WriteText(packet, e.name);
	WriteText(packet, e.ownerNickname);
	packet.template Write<i32>(WireRankValue(e.value));
}

template<typename Writer>
static void WriteSearchInfo(Writer& packet, const GuildSearchWire& g)
{
	WriteText(packet, g.name);
	WriteText(packet, g.tag);
	packet.template Write<u32>((u32)g.emblemIndex);
	packet.template Write<u8>(g.level);
	packet.template Write<u8>(g.joinType);
	packet.template Write<u8>(g.memberNum);
	packet.template Write<u8>(g.memberMax);
	WriteInterest(packet, g.interest);
}

void HubReplication::SendGuildRankSeasons(ClientHandle clientHd, ErrorType result, u8 rankingType, const eastl::vector<const GuildRankSeason*>& seasons)
{
	PacketWriter<Sv::SA_GetGuildRankingSeasonList,1024> packet;
	packet.Write<u32>((u32)result);
	packet.Write<u8>(rankingType);
	packet.Write<u16>((u16)seasons.size());
	foreach_const(it, seasons) {
		packet.Write<u16>((u16)(*it)->seasonNo);
		packet.Write<i64>(FriendWireTime((*it)->beginAt));
		packet.Write<i64>(FriendWireTime((*it)->endAt));
	}
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildRankList(ClientHandle clientHd, ErrorType result, u8 rankingType, u16 seasonNo, i32 pageNo, u8 rowsPerPage, i32 maxPage, i64 latestUpdateTime, const GuildRankEntry* entries, i32 count)
{
	ASSERT(count >= 0 && count <= GUILD_RANK_ROWS_MAX);
	PacketWriter<Sv::SA_GetGuildranklist,4096> packet;
	packet.Write<u32>((u32)result);
	packet.Write<u8>(rankingType);
	packet.Write<u16>(seasonNo);
	packet.Write<i32>(pageNo);
	packet.Write<u8>(rowsPerPage);
	packet.Write<i32>(maxPage);
	packet.Write<i64>(latestUpdateTime);
	packet.Write<u16>((u16)count);
	for(i32 i = 0; i < count; i++) {
		WriteRankInfo(packet, entries[i]);
	}
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildRank(ClientHandle clientHd, ErrorType result, u8 rankingType, u16 seasonNo, const GuildRankEntry& entry)
{
	PacketWriter<Sv::SA_GetGuildrank,1024> packet;
	packet.Write<u32>((u32)result);
	packet.Write<u8>(rankingType);
	packet.Write<u16>(seasonNo);
	WriteRankInfo(packet, entry);
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildRankRewards(ClientHandle clientHd, ErrorType result, u8 rankingType, const eastl::vector<GuildRankRewardBand>& bands)
{
	PacketWriter<Sv::SA_GetGuildrankrewardinfo,2048> packet;
	packet.Write<u32>((u32)result);
	packet.Write<u8>(rankingType);
	packet.Write<u16>((u16)bands.size());
	foreach_const(band, bands) {
		packet.Write<i32>(band->firstRank);
		packet.Write<i32>(band->lastRank);
		packet.Write<u16>((u16)band->items.size());
		foreach_const(it, band->items) {
			packet.Write<u32>((u32)it->type);
			packet.Write<u32>(it->itemIndex);
			packet.Write<u32>((u32)it->amount);
		}
	}
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildRecommended(ClientHandle clientHd, ErrorType result, const eastl::vector<GuildSearchWire>& guilds)
{
	ASSERT((i32)guilds.size() <= GUILD_RECOMMEND_MAX);
	PacketWriter<Sv::SA_GetRecommendedguildlist,4096> packet;
	packet.Write<u32>((u32)result);
	packet.Write<u16>((u16)guilds.size());
	foreach_const(it, guilds) {
		WriteSearchInfo(packet, *it);
	}
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildSearchResult(ClientHandle clientHd, ErrorType result, i32 pageNo, u8 rowsPerPage, i32 maxPage, const eastl::vector<GuildSearchWire>& guilds)
{
	ASSERT((i32)guilds.size() <= GUILD_RANK_ROWS_MAX);
	PacketWriter<Sv::SA_SearchGuild,4096> packet;
	packet.Write<u32>((u32)result);
	packet.Write<i32>(pageNo);
	packet.Write<u8>(rowsPerPage);
	packet.Write<i32>(maxPage);
	packet.Write<u16>((u16)guilds.size());
	foreach_const(it, guilds) {
		WriteSearchInfo(packet, *it);
	}
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildPlayingPvpList(ClientHandle clientHd, ErrorType result, u16 pageNo, u8 rowsPerPage, u16 maxPageNo)
{
	PacketWriter<Sv::SA_GetPlayingGuildpvplist,256> packet;
	packet.Write<u32>((u32)result);
	packet.Write<u16>(pageNo);
	packet.Write<u8>(rowsPerPage);
	packet.Write<u16>(maxPageNo);
	packet.Write<u16>(0);
	SendPacket(clientHd, packet);
}

void HubReplication::SendGuildWatchPvpResult(ClientHandle clientHd, ErrorType result, u32 instanceId)
{
	Sv::SA_WatchGuildpvp packet;
	packet.result = (u32)result;
	packet.guildPvpInstanceId = instanceId;
	SendPacket(clientHd, packet);
}
