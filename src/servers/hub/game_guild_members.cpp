#include "game.h"
#include "coordinator.h"
#include <EASTL/shared_ptr.h>
#include <time.h>

struct GuildInviteLookup
{
	ErrorType result = ErrorType::GUILD_DB_ERROR;
	AccountUID inviteeUID = AccountUID::INVALID;
	WideString inviteeNickname;
};

static const char* JoinTypeName(GuildJoinType joinType)
{
	switch(joinType) {
		case GuildJoinType::PUBLIC: return "PUBLIC";
		case GuildJoinType::APPROVAL: return "APPROVAL";
		case GuildJoinType::PRIVATE: return "PRIVATE";
		default: return "INVALID";
	}
}

GuildMember HubGame::JoiningGuildMember(AccountUID accountUID, const WideString& nickname, i32 masterCount, const SocialPeer& peer, i64 at)
{
	GuildMember member;
	member.accountUID = accountUID;
	member.nickname = nickname;
	member.classId = GUILD_REGULAR_CLASS_ID;
	member.joinedAt = at;
	member.masterCount = masterCount;
	member.peer = peer;
	const Account* online = FindOnlineAccount(accountUID, nullptr);
	if(online) RefreshGuildMemberSnapshot(&member, *online);
	return member;
}

void HubGame::AddGuildMember(u32 guildId, const GuildMember& member, const char* how)
{
	GuildRow* guild = guilds.Find(guildId);
	ASSERT(guild);
	ASSERT(!guilds.GuildOf(member.accountUID));
	ASSERT(member.classId == GUILD_REGULAR_CLASS_ID && guild->FindClass(GUILD_REGULAR_CLASS_ID));

	guild->members.push_back(member);
	guilds.RemoveApplicationsOf(member.accountUID);

	const AccountUID joiner = member.accountUID;
	const WideString nickname = member.nickname;
	const i64 at = member.joinedAt;
	GetGameStore().QueueWrite("JoinGuild", [guildId, joiner, nickname, at](GameStoreBackend& b) {
		ErrorType stored = ErrorType::GUILD_DB_ERROR;
		if(!b.JoinGuild(guildId, joiner, at, &stored) || stored != ErrorType::SUCCESS) return false;
		return b.AddGuildHistory(guildId, GuildManagementEntry(GuildHistoryEvent::JOIN, nickname, at), GetGuildRules().historyMax);
	});

	LOG("HubGame :: account %u '%ls' joined guild %u '%ls' (%s, %d/%d members)", (u32)joiner, nickname.data(), guildId, guild->name.data(), how,
		(i32)guild->members.size(), GetGuildRules().MemberMax(*guild));
	const GuildMemberWire wire = MakeGuildMemberWire(guild->members.back());
	SendToGuild(*guild, joiner, [this, &wire](ClientHandle hd) { replication.SendGuildMemberJoin(hd, wire); });
	BroadcastGuildStatus(*guild);
	SetPlayerGuildTag(joiner, guild->tag);
}

void HubGame::SweepGuildApplications(i64 now)
{
	const i64 createdUpTo = now - GetGuildRules().applicationExpirySec;
	const i32 expired = guilds.ExpireApplications(createdUpTo);
	if(expired == 0) return;
	GetGameStore().QueueWrite("ExpireGuildApplications", [createdUpTo](GameStoreBackend& b) {
		return b.ExpireGuildApplications(createdUpTo);
	});
	LOG("HubGame :: %d guild invitation(s) or join request(s) expired", expired);
}

void HubGame::OnPlayerGuildInvite(ClientHandle clientHd, const wchar* nickname, i32 len)
{
	Account* account = GuildActor(clientHd);
	const WideString typed(nickname, len);
	ErrorType result = guilds.CheckInvite(GetGuildRules(), account->UID);
	if(result == ErrorType::SUCCESS && !IsNicknameWellFormed(nickname, len)) result = ErrorType::GUILD_NOT_FOUND_INVITEE;
	if(result != ErrorType::SUCCESS) {
		LOG("[client%x] HubGame :: guild invite refused (account=%u invitee='%ls' result=%u)", (u32)clientHd, (u32)account->UID, typed.data(), (u32)result);
		replication.SendGuildInviteResult(clientHd, result, typed);
		return;
	}

	const AccountUID inviter = account->UID;
	const u32 guildId = guilds.GuildOf(inviter)->guildId;
	eastl::shared_ptr<GuildInviteLookup> r = eastl::make_shared<GuildInviteLookup>();

	GetGameStore().QueueTask("GuildInviteLookup", [inviter, typed, r](GameStoreBackend& b, AccountDirectory& d) {
		const DirectoryLookup found = d.FindByNickname(typed.data(), (i32)typed.size(), &r->inviteeUID, &r->inviteeNickname);
		if(found == DirectoryLookup::FAILED) return false;
		if(found == DirectoryLookup::NOT_FOUND) {
			r->result = ErrorType::GUILD_NOT_FOUND_INVITEE;
			return true;
		}
		bool blockedByInvitee = false;
		bool blockedByInviter = false;
		if(!b.IsBlocked(r->inviteeUID, inviter, &blockedByInvitee)) return false;
		if(!b.IsBlocked(inviter, r->inviteeUID, &blockedByInviter)) return false;
		r->result = (blockedByInvitee || blockedByInviter) ? ErrorType::GUILD_UNABLE_TO_INVITE_BY_BLOCK : ErrorType::SUCCESS;
		return true;
	}, [this, inviter, guildId, typed, r](bool ok, u64) {
		if(!ok) r->result = ErrorType::GUILD_DB_ERROR;
		const WideString shown = r->inviteeNickname.empty() ? typed : r->inviteeNickname;
		if(r->result == ErrorType::SUCCESS) r->result = guilds.CheckInviteTarget(GetGuildRules(), inviter, r->inviteeUID);
		if(r->result == ErrorType::SUCCESS && guilds.GuildOf(inviter)->guildId != guildId) r->result = ErrorType::GUILD_NOT_JOINED_GUILDUSER;

		ClientHandle inviterHd;
		const bool inviterOnline = FindOnlineAccount(inviter, &inviterHd) != nullptr;
		if(r->result != ErrorType::SUCCESS) {
			LOG("HubGame :: guild invite refused (account=%u invitee='%ls' uid=%u result=%u)", (u32)inviter, shown.data(), (u32)r->inviteeUID, (u32)r->result);
			if(inviterOnline) replication.SendGuildInviteResult(inviterHd, r->result, shown);
			return;
		}

		GuildRow* guild = guilds.Find(guildId);
		const GuildMember* inviterMember = guild->FindMember(inviter);
		ASSERT(inviterMember);
		GuildInvitation invitation;
		invitation.inviteeUID = r->inviteeUID;
		invitation.inviterUID = inviter;
		invitation.inviteeNickname = r->inviteeNickname;
		invitation.inviterNickname = inviterMember->nickname;
		invitation.at = (i64)time(nullptr);
		guild->invitations.push_back(invitation);

		GetGameStore().QueueWrite("AddGuildInvitation", [guildId, invitation](GameStoreBackend& b) {
			ErrorType stored = ErrorType::GUILD_DB_ERROR;
			return b.AddGuildInvitation(guildId, invitation.inviteeUID, invitation.inviterUID, invitation.at, &stored) && stored == ErrorType::SUCCESS;
		});

		ClientHandle inviteeHd;
		const bool inviteeOnline = FindOnlineAccount(invitation.inviteeUID, &inviteeHd) != nullptr;
		LOG("HubGame :: account %u invited '%ls' (uid=%u%s) to guild %u '%ls'", (u32)inviter, shown.data(), (u32)invitation.inviteeUID, inviteeOnline ? ", online" : ", offline, stored", guildId, guild->name.data());
		if(inviterOnline) replication.SendGuildInviteResult(inviterHd, ErrorType::SUCCESS, shown);
		if(inviteeOnline) replication.SendGuildInvitation(inviteeHd, guild->name, invitation.inviterNickname);
	});
}

void HubGame::OnPlayerGuildGetInvitations(ClientHandle clientHd)
{
	Account* account = GuildActor(clientHd);
	eastl::vector<GuildInvitationWire> wires;
	foreach_const(g, guilds.guilds) {
		const GuildInvitation* invitation = g->FindInvitation(account->UID);
		if(!invitation) continue;
		GuildInvitationWire wire;
		wire.guildName = g->name;
		wire.inviterNickname = invitation->inviterNickname;
		wires.push_back(wire);
	}
	replication.SendGuildInvitationList(clientHd, ErrorType::SUCCESS, wires);
}

void HubGame::OnPlayerGuildRespondInvitation(ClientHandle clientHd, const wchar* guildName, i32 len, bool accept)
{
	Account* account = GuildActor(clientHd);
	const WideString typed(guildName, len);
	const ErrorType result = guilds.CheckRespondInvitation(GetGuildRules(), account->UID, guildName, len, accept);
	GuildRow* guild = guilds.FindByName(guildName, len);
	if(result != ErrorType::SUCCESS) {
		LOG("[client%x] HubGame :: guild invitation answer refused (account=%u guild='%ls' accept=%d result=%u)", (u32)clientHd, (u32)account->UID, typed.data(), accept ? 1 : 0, (u32)result);
		replication.SendGuildRespondInvitationResult(clientHd, result, accept, guild ? guild->name : typed, guild ? guild->tag : WideString());
		return;
	}

	const u32 guildId = guild->guildId;
	const AccountUID me = account->UID;
	if(!accept) {
		guild->RemoveInvitation(me);
		GetGameStore().QueueWrite("RemoveGuildInvitation", [guildId, me](GameStoreBackend& b) {
			return b.RemoveGuildInvitation(guildId, me);
		});
		LOG("[client%x] HubGame :: account %u declined the invitation to guild %u", (u32)clientHd, (u32)me, guildId);
		replication.SendGuildRespondInvitationResult(clientHd, ErrorType::SUCCESS, false, guild->name, guild->tag);
		return;
	}

	replication.SendGuildRespondInvitationResult(clientHd, ErrorType::SUCCESS, true, guild->name, guild->tag);
	AddGuildMember(guildId, JoiningGuildMember(me, account->nickname, (i32)account->profile.masters.size(), PeerOf(*account), (i64)time(nullptr)), "accepted an invitation");
}

void HubGame::OnPlayerGuildJoin(ClientHandle clientHd, const wchar* guildName, i32 len)
{
	Account* account = GuildActor(clientHd);
	const WideString typed(guildName, len);
	const ErrorType result = guilds.CheckJoin(GetGuildRules(), account->UID, guildName, len);
	GuildRow* guild = guilds.FindByName(guildName, len);
	if(result != ErrorType::SUCCESS) {
		LOG("[client%x] HubGame :: guild join refused (account=%u guild='%ls' joinType=%s result=%u)", (u32)clientHd, (u32)account->UID, typed.data(), guild ? JoinTypeName(guild->joinType) : "-", (u32)result);
		replication.SendGuildJoinResult(clientHd, result, guild ? guild->name : typed, guild ? guild->joinType : GuildJoinType::INVALID);
		return;
	}

	const u32 guildId = guild->guildId;
	const AccountUID me = account->UID;
	const i64 now = (i64)time(nullptr);
	if(guild->joinType == GuildJoinType::PUBLIC) {
		replication.SendGuildJoinResult(clientHd, ErrorType::SUCCESS, guild->name, guild->joinType);
		replication.SendGuildJoinApproval(clientHd, guild->name, guild->tag);
		AddGuildMember(guildId, JoiningGuildMember(me, account->nickname, (i32)account->profile.masters.size(), PeerOf(*account), now), "public guild");
		return;
	}

	ASSERT(guild->joinType == GuildJoinType::APPROVAL);
	GuildJoinRequest request;
	request.candidateUID = me;
	request.nickname = account->nickname;
	request.at = now;
	request.masterCount = (i32)account->profile.masters.size();
	request.peer = PeerOf(*account);
	guild->joinRequests.push_back(request);
	GetGameStore().QueueWrite("AddGuildJoinRequest", [guildId, me, now](GameStoreBackend& b) {
		ErrorType stored = ErrorType::GUILD_DB_ERROR;
		return b.AddGuildJoinRequest(guildId, me, now, &stored) && stored == ErrorType::SUCCESS;
	});
	LOG("[client%x] HubGame :: account %u asked to join guild %u '%ls' (%d request(s) waiting)", (u32)clientHd, (u32)me, guildId, guild->name.data(), (i32)guild->joinRequests.size());
	replication.SendGuildJoinResult(clientHd, ErrorType::SUCCESS, guild->name, guild->joinType);
}

void HubGame::OnPlayerGuildGetJoinRequests(ClientHandle clientHd)
{
	Account* account = GuildActor(clientHd);
	eastl::vector<GuildMemberWire> wires;
	const ErrorType result = guilds.CheckListJoinRequests(account->UID);
	if(result != ErrorType::SUCCESS) {
		replication.SendGuildJoinRequestList(clientHd, result, wires);
		return;
	}
	const GuildRow* guild = guilds.GuildOf(account->UID);
	foreach_const(it, guild->joinRequests) {
		wires.push_back(MakeGuildMemberWire(JoiningGuildMember(it->candidateUID, it->nickname, it->masterCount, it->peer, it->at)));
	}
	replication.SendGuildJoinRequestList(clientHd, ErrorType::SUCCESS, wires);
}

void HubGame::OnPlayerGuildRespondJoinRequest(ClientHandle clientHd, const wchar* nickname, i32 len, bool accept)
{
	Account* account = GuildActor(clientHd);
	const WideString typed(nickname, len);
	const ErrorType result = guilds.CheckRespondJoinRequest(GetGuildRules(), account->UID, nickname, len, accept);
	if(result != ErrorType::SUCCESS) {
		LOG("[client%x] HubGame :: guild join request answer refused (account=%u candidate='%ls' accept=%d result=%u)", (u32)clientHd, (u32)account->UID, typed.data(), accept ? 1 : 0, (u32)result);
		GuildMemberWire wire;
		wire.nickname = typed;
		replication.SendGuildRespondJoinRequestResult(clientHd, result, accept, wire);
		return;
	}

	GuildRow* guild = guilds.GuildOf(account->UID);
	const u32 guildId = guild->guildId;
	const GuildJoinRequest request = *guild->FindJoinRequestByNickname(nickname, len);
	const AccountUID candidate = request.candidateUID;
	const GuildMember member = JoiningGuildMember(candidate, request.nickname, request.masterCount, request.peer, (i64)time(nullptr));

	if(!accept) {
		guild->RemoveJoinRequest(candidate);
		GetGameStore().QueueWrite("RemoveGuildJoinRequest", [guildId, candidate](GameStoreBackend& b) {
			return b.RemoveGuildJoinRequest(guildId, candidate);
		});
		LOG("[client%x] HubGame :: account %u refused the join request of %u to guild %u", (u32)clientHd, (u32)account->UID, (u32)candidate, guildId);
		replication.SendGuildRespondJoinRequestResult(clientHd, ErrorType::SUCCESS, false, MakeGuildMemberWire(member));
		return;
	}

	replication.SendGuildRespondJoinRequestResult(clientHd, ErrorType::SUCCESS, true, MakeGuildMemberWire(member));
	ClientHandle candidateHd;
	if(FindOnlineAccount(candidate, &candidateHd)) replication.SendGuildJoinApproval(candidateHd, guild->name, guild->tag);
	AddGuildMember(guildId, member, "join request approved");
}

void HubGame::OnPlayerGuildKick(ClientHandle clientHd, const wchar* nickname, i32 len)
{
	Account* account = GuildActor(clientHd);
	const WideString typed(nickname, len);
	const ErrorType result = guilds.CheckKick(account->UID, nickname, len);
	if(result != ErrorType::SUCCESS) {
		LOG("[client%x] HubGame :: guild kick refused (account=%u target='%ls' result=%u)", (u32)clientHd, (u32)account->UID, typed.data(), (u32)result);
		replication.SendGuildKickResult(clientHd, result, typed);
		return;
	}

	GuildRow* guild = guilds.GuildOf(account->UID);
	const u32 guildId = guild->guildId;
	const GuildMember* target = guild->FindMemberByNickname(nickname, len);
	const AccountUID kicked = target->accountUID;
	const WideString kickedNickname = target->nickname;
	const WideString kickerNickname = account->nickname;
	const i64 now = (i64)time(nullptr);
	guild->RemoveMember(kicked);
	GetGameStore().QueueWrite("KickGuildMember", [guildId, kicked, kickedNickname, kickerNickname, now](GameStoreBackend& b) {
		ErrorType stored = ErrorType::GUILD_DB_ERROR;
		if(!b.LeaveGuild(guildId, kicked, now, &stored) || stored != ErrorType::SUCCESS) return false;
		GuildHistoryEntry entry = GuildManagementEntry(GuildHistoryEvent::KICK, kickedNickname, now);
		entry.strParam2 = kickerNickname;
		return b.AddGuildHistory(guildId, entry, GetGuildRules().historyMax);
	});

	LOG("[client%x] HubGame :: account %u kicked %u '%ls' from guild %u", (u32)clientHd, (u32)account->UID, (u32)kicked, kickedNickname.data(), guildId);
	replication.SendGuildKickResult(clientHd, ErrorType::SUCCESS, kickedNickname);
	ClientHandle kickedHd;
	if(FindOnlineAccount(kicked, &kickedHd)) replication.SendGuildMemberQuit(kickedHd, kickedNickname, true);
	SendToGuild(*guild, account->UID, [this, &kickedNickname](ClientHandle hd) { replication.SendGuildMemberQuit(hd, kickedNickname, true); });
	BroadcastGuildStatus(*guild);
	SetPlayerGuildTag(kicked, WideString());
}

void HubGame::OnPlayerGuildSetJoinType(ClientHandle clientHd, u8 joinType)
{
	Account* account = GuildActor(clientHd);
	const ErrorType result = guilds.CheckSetJoinType(account->UID, joinType);
	GuildRow* guild = guilds.GuildOf(account->UID);
	if(result != ErrorType::SUCCESS) {
		LOG("[client%x] HubGame :: guild join type refused (account=%u joinType=%u result=%u)", (u32)clientHd, (u32)account->UID, joinType, (u32)result);
		replication.SendGuildJoinTypeResult(clientHd, result, guild ? guild->joinType : GuildJoinType::INVALID);
		return;
	}

	const u32 guildId = guild->guildId;
	const GuildJoinType type = (GuildJoinType)joinType;
	guild->joinType = type;
	GetGameStore().QueueWrite("SetGuildJoinType", [guildId, type](GameStoreBackend& b) {
		return b.SetGuildJoinType(guildId, type);
	});
	LOG("[client%x] HubGame :: guild %u join type is now %s", (u32)clientHd, guildId, JoinTypeName(type));
	replication.SendGuildJoinTypeResult(clientHd, ErrorType::SUCCESS, type);
}

void HubGame::OnPlayerGuildCreateClass(ClientHandle clientHd, u8 iconIndex, const wchar* name, i32 len, const u8* rightBytes)
{
	Account* account = GuildActor(clientHd);
	GuildClass c;
	c.classId = 0;
	c.type = GuildRankType::Custom;
	c.iconIndex = iconIndex;
	c.name.assign(name, len);
	ErrorType result = GuildRightsFromBytes(rightBytes, &c.rights) ? ErrorType::SUCCESS : ErrorType::GUILD_PARAMETER_ERROR;
	if(result == ErrorType::SUCCESS) result = guilds.CheckCreateClass(GetGuildRules(), account->UID, name, len, c.rights);
	if(result != ErrorType::SUCCESS) {
		LOG("[client%x] HubGame :: guild class create refused (account=%u name='%ls' rights=0x%x result=%u)", (u32)clientHd, (u32)account->UID, c.name.data(), c.rights, (u32)result);
		replication.SendGuildClassCreateResult(clientHd, result, c);
		return;
	}

	GuildRow* guild = guilds.GuildOf(account->UID);
	const u32 guildId = guild->guildId;
	c.classId = GuildFreeClassId(*guild);
	guild->classes.push_back(c);
	GetGameStore().QueueWrite("AddGuildClass", [guildId, c](GameStoreBackend& b) {
		return b.AddGuildClass(guildId, c);
	});
	LOG("[client%x] HubGame :: guild %u class %d '%ls' created (icon=%u rights=0x%x, %d classes)", (u32)clientHd, guildId, c.classId, c.name.data(), c.iconIndex, c.rights, (i32)guild->classes.size());
	replication.SendGuildClassCreateResult(clientHd, ErrorType::SUCCESS, c);
	SendToGuild(*guild, account->UID, [this, &c](ClientHandle hd) { replication.SendGuildClassAdded(hd, c); });
}

void HubGame::OnPlayerGuildEditClass(ClientHandle clientHd, i32 classId, u8 iconIndex, const wchar* name, i32 len, const u8* rightBytes)
{
	Account* account = GuildActor(clientHd);
	GuildClass edited;
	edited.classId = classId;
	edited.type = GuildRankType::Custom;
	edited.iconIndex = iconIndex;
	edited.name.assign(name, len);
	ErrorType result = GuildRightsFromBytes(rightBytes, &edited.rights) ? ErrorType::SUCCESS : ErrorType::GUILD_PARAMETER_ERROR;
	if(result == ErrorType::SUCCESS) result = guilds.CheckEditClass(GetGuildRules(), account->UID, classId, name, len, edited.rights);
	if(result != ErrorType::SUCCESS) {
		LOG("[client%x] HubGame :: guild class edit refused (account=%u class=%d name='%ls' rights=0x%x result=%u)", (u32)clientHd, (u32)account->UID, classId, edited.name.data(), edited.rights, (u32)result);
		replication.SendGuildClassEditResult(clientHd, result, edited);
		return;
	}

	GuildRow* guild = guilds.GuildOf(account->UID);
	const u32 guildId = guild->guildId;
	GuildClass* c = guild->FindClass(classId);
	c->iconIndex = edited.iconIndex;
	c->name = edited.name;
	c->rights = edited.rights;
	const GuildClass stored = *c;
	GetGameStore().QueueWrite("EditGuildClass", [guildId, stored](GameStoreBackend& b) {
		return b.EditGuildClass(guildId, stored);
	});
	LOG("[client%x] HubGame :: guild %u class %d is now '%ls' (icon=%u rights=0x%x)", (u32)clientHd, guildId, classId, stored.name.data(), stored.iconIndex, stored.rights);
	replication.SendGuildClassEditResult(clientHd, ErrorType::SUCCESS, stored);
	SendToGuild(*guild, account->UID, [this, &stored](ClientHandle hd) { replication.SendGuildClassModified(hd, stored); });
}

void HubGame::OnPlayerGuildDeleteClass(ClientHandle clientHd, i32 classId)
{
	Account* account = GuildActor(clientHd);
	const ErrorType result = guilds.CheckDeleteClass(account->UID, classId);
	GuildRow* guild = guilds.GuildOf(account->UID);
	const GuildClass* regular = guild ? guild->FindClass(GUILD_REGULAR_CLASS_ID) : nullptr;
	const GuildClass regularClass = regular ? *regular : GetGuildRules().RegularClass();
	eastl::vector<WideString> moved;
	if(result != ErrorType::SUCCESS) {
		LOG("[client%x] HubGame :: guild class delete refused (account=%u class=%d result=%u)", (u32)clientHd, (u32)account->UID, classId, (u32)result);
		replication.SendGuildClassDeleteResult(clientHd, result, classId, regularClass, moved);
		return;
	}

	const u32 guildId = guild->guildId;
	foreach(it, guild->members) {
		if(it->classId != classId) continue;
		it->classId = GUILD_REGULAR_CLASS_ID;
		moved.push_back(it->nickname);
	}
	const bool removed = guild->RemoveClass(classId);
	ASSERT(removed);
	GetGameStore().QueueWrite("DeleteGuildClass", [guildId, classId](GameStoreBackend& b) {
		return b.DeleteGuildClass(guildId, classId);
	});
	LOG("[client%x] HubGame :: guild %u class %d deleted, %d member(s) back in the regular class", (u32)clientHd, guildId, classId, (i32)moved.size());
	replication.SendGuildClassDeleteResult(clientHd, ErrorType::SUCCESS, classId, regularClass, moved);
	SendToGuild(*guild, account->UID, [this, classId, &regularClass, &moved](ClientHandle hd) {
		foreach_const(it, moved) {
			replication.SendGuildMemberClassChanged(hd, classId, regularClass.classId, regularClass.name, *it);
		}
		replication.SendGuildClassRemoved(hd, classId);
	});
}

void HubGame::OnPlayerGuildAssignClass(ClientHandle clientHd, const wchar* nickname, i32 len, i32 oldClassId, i32 newClassId)
{
	Account* account = GuildActor(clientHd);
	const WideString typed(nickname, len);
	const ErrorType result = guilds.CheckAssignClass(account->UID, nickname, len, oldClassId, newClassId);
	if(result != ErrorType::SUCCESS) {
		LOG("[client%x] HubGame :: guild class assign refused (account=%u target='%ls' %d -> %d result=%u)", (u32)clientHd, (u32)account->UID, typed.data(), oldClassId, newClassId, (u32)result);
		replication.SendGuildMemberClassResult(clientHd, result, typed, oldClassId, newClassId, WideString());
		return;
	}

	GuildRow* guild = guilds.GuildOf(account->UID);
	const u32 guildId = guild->guildId;
	GuildMember* target = guild->FindMemberByNickname(nickname, len);
	target->classId = newClassId;
	const AccountUID targetUID = target->accountUID;
	const WideString targetNickname = target->nickname;
	const WideString className = guild->FindClass(newClassId)->name;
	GuildHistoryEntry entry = GuildManagementEntry(GuildHistoryEvent::ASSIGN, account->nickname, (i64)time(nullptr));
	entry.strParam2 = targetNickname;
	entry.lParam1 = oldClassId;
	entry.lParam2 = newClassId;
	GetGameStore().QueueWrite("SetGuildMemberClass", [guildId, targetUID, newClassId, entry](GameStoreBackend& b) {
		return b.SetGuildMemberClass(guildId, targetUID, newClassId) && b.AddGuildHistory(guildId, entry, GetGuildRules().historyMax);
	});
	LOG("[client%x] HubGame :: guild %u: account %u moved '%ls' from class %d to %d", (u32)clientHd, guildId, (u32)account->UID, targetNickname.data(), oldClassId, newClassId);
	replication.SendGuildMemberClassResult(clientHd, ErrorType::SUCCESS, targetNickname, oldClassId, newClassId, className);
	SendToGuild(*guild, account->UID, [this, oldClassId, newClassId, &className, &targetNickname](ClientHandle hd) {
		replication.SendGuildMemberClassChanged(hd, oldClassId, newClassId, className, targetNickname);
	});
}

void HubGame::OnPlayerGuildDelegateMaster(ClientHandle clientHd, const wchar* nickname, i32 len)
{
	Account* account = GuildActor(clientHd);
	const WideString typed(nickname, len);
	const ErrorType result = guilds.CheckDelegate(account->UID, nickname, len);
	if(result != ErrorType::SUCCESS) {
		LOG("[client%x] HubGame :: guild master delegation refused (account=%u target='%ls' result=%u)", (u32)clientHd, (u32)account->UID, typed.data(), (u32)result);
		replication.SendGuildMasterResult(clientHd, result, GUILD_MASTER_CLASS_ID, typed);
		return;
	}

	GuildRow* guild = guilds.GuildOf(account->UID);
	const u32 guildId = guild->guildId;
	const AccountUID former = account->UID;
	GuildMember* heir = guild->FindMemberByNickname(nickname, len);
	GuildMember* me = guild->FindMember(former);
	ASSERT(me && me->classId == GUILD_MASTER_CLASS_ID);
	const AccountUID heirUID = heir->accountUID;
	const WideString heirNickname = heir->nickname;
	const WideString formerNickname = me->nickname;
	const i32 formerClassId = heir->classId;
	heir->classId = GUILD_MASTER_CLASS_ID;
	me->classId = formerClassId;
	guild->ownerUID = heirUID;

	GuildHistoryEntry entry = GuildManagementEntry(GuildHistoryEvent::DELEGATION, formerNickname, (i64)time(nullptr));
	entry.strParam2 = heirNickname;
	GetGameStore().QueueWrite("DelegateGuildMaster", [guildId, former, heirUID, formerClassId, entry](GameStoreBackend& b) {
		return b.DelegateGuildMaster(guildId, former, heirUID, formerClassId) && b.AddGuildHistory(guildId, entry, GetGuildRules().historyMax);
	});
	LOG("[client%x] HubGame :: guild %u master is now %u '%ls', former master %u takes class %d", (u32)clientHd, guildId, (u32)heirUID, heirNickname.data(), (u32)former, formerClassId);
	replication.SendGuildMasterResult(clientHd, ErrorType::SUCCESS, formerClassId, heirNickname);
	SendToGuild(*guild, former, [this, &formerNickname, formerClassId, &heirNickname](ClientHandle hd) {
		replication.SendGuildMasterDelegation(hd, formerNickname, formerClassId, heirNickname);
	});
}
