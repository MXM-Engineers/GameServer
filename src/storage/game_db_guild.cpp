#include "game_db.h"

static void BindWideOrEmpty(Statement& st, i32 index, const WideString& text)
{
	if(text.empty()) st.BindText(index, "");
	else st.BindWide(index, text.data(), (i32)text.size());
}

static void ReadWide(Statement& st, i32 column, WideString* out)
{
	out->clear();
	if(st.ColumnIsNull(column)) return;
	i32 len = 0;
	const wchar* text = st.ColumnWide(column, &len);
	if(text && len > 0) out->assign(text, len);
}

static bool GuildTextFits(const WideString& text, i32 minLen, i32 maxLen)
{
	return (i32)text.size() >= minLen && (i32)text.size() <= maxLen;
}

bool SqliteGameStore::LoadGuildClasses(GuildRow* guild)
{
	Statement select(db, "SELECT class_id, class_type, icon_index, name, rights FROM guild_classes WHERE guild_id=?1 ORDER BY class_id");
	select.BindInt(1, guild->guildId);
	StepResult r;
	while((r = select.Step()) == StepResult::ROW) {
		GuildClass c;
		c.classId = (i32)select.ColumnInt(0);
		c.type = (GuildRankType)select.ColumnInt(1);
		c.iconIndex = (u8)select.ColumnInt(2);
		ReadWide(select, 3, &c.name);
		c.rights = (u16)select.ColumnInt(4);
		guild->classes.push_back(c);
	}
	return r == StepResult::DONE;
}

bool SqliteGameStore::LoadGuildMembers(GuildRow* guild)
{
	Statement select(db, "SELECT m.account_uid, m.class_id, m.joined_at, m.contributed_point, m.contributed_fund, m.pvp_win, m.pvp_play, "
		"p.leader_class, p.account_level, p.last_logout_at, p.status_message, (SELECT COUNT(*) FROM player_masters pm WHERE pm.account_uid=m.account_uid) "
		"FROM guild_members m LEFT JOIN players p ON p.account_uid=m.account_uid WHERE m.guild_id=?1 ORDER BY m.joined_at, m.account_uid");
	select.BindInt(1, guild->guildId);
	StepResult r;
	while((r = select.Step()) == StepResult::ROW) {
		GuildMember m;
		m.accountUID = (AccountUID)(u32)select.ColumnInt(0);
		m.classId = (i32)select.ColumnInt(1);
		m.joinedAt = select.ColumnInt(2);
		m.contributedPoint = select.ColumnInt(3);
		m.contributedFund = select.ColumnInt(4);
		m.pvpWin = (i32)select.ColumnInt(5);
		m.pvpPlay = (i32)select.ColumnInt(6);
		m.peer.leaderClass = select.ColumnIsNull(7) ? ClassType::NONE : (ClassType)select.ColumnInt(7);
		m.peer.accountLevel = select.ColumnIsNull(8) ? ACCOUNT_LEVEL_MIN : (i32)select.ColumnInt(8);
		m.peer.lastLogoutAt = select.ColumnIsNull(9) ? 0 : select.ColumnInt(9);
		ReadWide(select, 10, &m.peer.statusMessage);
		m.masterCount = (i32)select.ColumnInt(11);
		if(m.classId != GUILD_MASTER_CLASS_ID && !guild->FindClass(m.classId)) {
			LOG("ERROR(GameStore): guild %u: member %u has the unknown class %d", guild->guildId, (u32)m.accountUID, m.classId);
			return false;
		}
		if((m.classId == GUILD_MASTER_CLASS_ID) != (m.accountUID == guild->ownerUID)) {
			LOG("ERROR(GameStore): guild %u: member %u has class %d but the master is %u", guild->guildId, (u32)m.accountUID, m.classId, (u32)guild->ownerUID);
			return false;
		}
		guild->members.push_back(m);
	}
	return r == StepResult::DONE;
}

bool SqliteGameStore::LoadGuilds(eastl::vector<GuildRow>* out)
{
	out->clear();
	{
		Statement select(db, "SELECT guild_id, name, tag, emblem_index, owner_uid, join_type, interest, intro, notice, guild_point, level, fund, "
			"rp, pvp_win, pvp_draw, pvp_lose, created_at, dissolve_at FROM guilds WHERE dissolved_at IS NULL ORDER BY guild_id");
		StepResult r;
		while((r = select.Step()) == StepResult::ROW) {
			GuildRow g;
			g.guildId = (u32)select.ColumnInt(0);
			ReadWide(select, 1, &g.name);
			ReadWide(select, 2, &g.tag);
			g.emblemIndex = (i32)select.ColumnInt(3);
			g.ownerUID = (AccountUID)(u32)select.ColumnInt(4);
			g.joinType = (GuildJoinType)select.ColumnInt(5);
			g.interest = (u8)select.ColumnInt(6);
			ReadWide(select, 7, &g.intro);
			ReadWide(select, 8, &g.notice);
			g.guildPoint = select.ColumnInt(9);
			g.level = (i32)select.ColumnInt(10);
			g.fund = select.ColumnInt(11);
			g.rp = (i32)select.ColumnInt(12);
			g.pvpWin = (i32)select.ColumnInt(13);
			g.pvpDraw = (i32)select.ColumnInt(14);
			g.pvpLose = (i32)select.ColumnInt(15);
			g.createdAt = select.ColumnInt(16);
			g.dissolveAt = select.ColumnIsNull(17) ? 0 : select.ColumnInt(17);
			if(!GuildTextFits(g.name, GUILD_NAME_MIN_LEN, GUILD_NAME_MAX_LEN) || !GuildTextFits(g.tag, GUILD_TAG_MIN_LEN, GUILD_TAG_MAX_LEN)) {
				LOG("ERROR(GameStore): guild %u has a name or tag of the wrong length", g.guildId);
				return false;
			}
			if(!GuildTextFits(g.notice, 0, GUILD_NOTICE_MAX_LEN) || !GuildTextFits(g.intro, 0, GUILD_INTRO_MAX_LEN)) {
				LOG("ERROR(GameStore): guild %u has a notice or intro longer than %d", g.guildId, (i32)GUILD_NOTICE_MAX_LEN);
				return false;
			}
			out->push_back(g);
		}
		if(r != StepResult::DONE) return false;
	}

	for(auto it = out->begin(); it != out->end(); ++it) {
		if(!LoadGuildClasses(&*it)) return false;
		if(!LoadGuildMembers(&*it)) return false;
		if(!LoadGuildApplications(&*it)) return false;
		if(!LoadGuildEmblems(&*it)) return false;
		if(!it->FindMember(it->ownerUID)) {
			LOG("ERROR(GameStore): guild %u: its master %u is not a member", it->guildId, (u32)it->ownerUID);
			return false;
		}
	}
	return true;
}

bool SqliteGameStore::ActiveGuildExists(u32 guildId, bool* out)
{
	Statement select(db, "SELECT 1 FROM guilds WHERE guild_id=?1 AND dissolved_at IS NULL");
	select.BindInt(1, guildId);
	const StepResult r = select.Step();
	if(r == StepResult::FAILED) return false;
	*out = r == StepResult::ROW;
	return true;
}

bool SqliteGameStore::CreateGuild(AccountUID master, const GuildCreation& creation, u32* outGuildId, ErrorType* out)
{
	ASSERT(master != AccountUID::INVALID);
	*out = ErrorType::GUILD_DB_ERROR;
	*outGuildId = 0;
	if(!GuildTextFits(creation.name, GUILD_NAME_MIN_LEN, GUILD_NAME_MAX_LEN) || !GuildTextFits(creation.tag, GUILD_TAG_MIN_LEN, GUILD_TAG_MAX_LEN)) return false;
	if(creation.nameKey.size() != creation.name.size() || creation.cost < 0 || creation.cost > CURRENCY_MAX) return false;
	if(creation.regularClass.classId != GUILD_REGULAR_CLASS_ID || creation.regularClass.type != GuildRankType::Default) return false;

	{
		Statement select(db, "SELECT 1 FROM guild_members WHERE account_uid=?1");
		select.BindInt(1, (u32)master);
		const StepResult r = select.Step();
		if(r == StepResult::FAILED) return false;
		if(r == StepResult::ROW) {
			*out = ErrorType::GUILD_ALREADY_JOINED;
			return true;
		}
	}

	{
		Statement select(db, "SELECT 1 FROM guilds WHERE name_key=?1");
		select.BindWide(1, creation.nameKey.data(), (i32)creation.nameKey.size());
		const StepResult r = select.Step();
		if(r == StepResult::FAILED) return false;
		if(r == StepResult::ROW) {
			*out = ErrorType::GUILD_CREATE_DUPLICATED_NAME;
			return true;
		}
	}

	{
		Statement select(db, "SELECT gold FROM wallets WHERE account_uid=?1");
		select.BindInt(1, (u32)master);
		if(select.Step() != StepResult::ROW) return false;
		if(select.ColumnInt(0) < creation.cost) {
			*out = ErrorType::GUILD_NOT_ENOUGH_GOLD_TO_CREATE;
			return true;
		}
	}

	u32 guildId = 0;
	{
		Statement select(db, "SELECT COALESCE(MAX(guild_id), 0) FROM guilds");
		if(select.Step() != StepResult::ROW) return false;
		const i64 last = select.ColumnInt(0);
		if(last < 0 || last >= 0x7FFFFFFF) return false;
		guildId = (u32)last + 1;
	}

	{
		Statement insert(db, "INSERT INTO guilds(guild_id, name, name_key, tag, emblem_index, owner_uid, created_at) VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7)");
		insert.BindInt(1, guildId);
		insert.BindWide(2, creation.name.data(), (i32)creation.name.size());
		insert.BindWide(3, creation.nameKey.data(), (i32)creation.nameKey.size());
		insert.BindWide(4, creation.tag.data(), (i32)creation.tag.size());
		insert.BindInt(5, creation.emblemIndex);
		insert.BindInt(6, (u32)master);
		insert.BindInt(7, creation.at);
		if(insert.Step() != StepResult::DONE) return false;
	}

	{
		const GuildClass& c = creation.regularClass;
		Statement insert(db, "INSERT INTO guild_classes(guild_id, class_id, class_type, icon_index, name, rights) VALUES(?1, ?2, ?3, ?4, ?5, ?6)");
		insert.BindInt(1, guildId);
		insert.BindInt(2, c.classId);
		insert.BindInt(3, (i32)c.type);
		insert.BindInt(4, c.iconIndex);
		BindWideOrEmpty(insert, 5, c.name);
		insert.BindInt(6, c.rights);
		if(insert.Step() != StepResult::DONE) return false;
	}

	{
		Statement insert(db, "INSERT INTO guild_members(account_uid, guild_id, class_id, joined_at) VALUES(?1, ?2, ?3, ?4)");
		insert.BindInt(1, (u32)master);
		insert.BindInt(2, guildId);
		insert.BindInt(3, GUILD_MASTER_CLASS_ID);
		insert.BindInt(4, creation.at);
		if(insert.Step() != StepResult::DONE) return false;
	}

	if(!RemoveApplicationsOf(master)) return false;

	LedgerNote note;
	note.reason = AssetChangeReason::GUILD_CREATION;
	note.at = creation.at;
	if(!SpendCurrency(master, Currency::GOLD, creation.cost, note)) return false;

	*outGuildId = guildId;
	*out = ErrorType::SUCCESS;
	return true;
}

bool SqliteGameStore::SetGuildEmblem(u32 guildId, i32 emblemIndex)
{
	Statement update(db, "UPDATE guilds SET emblem_index=?2 WHERE guild_id=?1 AND dissolved_at IS NULL");
	update.BindInt(1, guildId);
	update.BindInt(2, emblemIndex);
	return update.Step() == StepResult::DONE && db.Changes() == 1;
}

bool SqliteGameStore::LeaveGuild(u32 guildId, AccountUID accountUID, i64 at, ErrorType* out)
{
	ASSERT(accountUID != AccountUID::INVALID);
	*out = ErrorType::GUILD_DB_ERROR;
	(void)at;

	bool active = false;
	if(!ActiveGuildExists(guildId, &active)) return false;
	if(!active) {
		*out = ErrorType::GUILD_NOT_FOUND_GUILD;
		return true;
	}

	{
		Statement select(db, "SELECT m.guild_id, g.owner_uid FROM guild_members m JOIN guilds g ON g.guild_id=m.guild_id WHERE m.account_uid=?1");
		select.BindInt(1, (u32)accountUID);
		const StepResult r = select.Step();
		if(r == StepResult::FAILED) return false;
		if(r == StepResult::DONE || (u32)select.ColumnInt(0) != guildId) {
			*out = ErrorType::GUILD_NOT_JOINED_GUILDUSER;
			return true;
		}
		if((AccountUID)(u32)select.ColumnInt(1) == accountUID) {
			*out = ErrorType::GUILD_INCORRECT_GUILDMASTER_DELEGATION;
			return true;
		}
	}

	Statement remove(db, "DELETE FROM guild_members WHERE account_uid=?1 AND guild_id=?2");
	remove.BindInt(1, (u32)accountUID);
	remove.BindInt(2, guildId);
	if(remove.Step() != StepResult::DONE || db.Changes() != 1) return false;
	*out = ErrorType::SUCCESS;
	return true;
}

bool SqliteGameStore::SetGuildDissolution(u32 guildId, i64 dissolveAt)
{
	if(dissolveAt < 0) return false;
	Statement update(db, "UPDATE guilds SET dissolve_at=?2 WHERE guild_id=?1 AND dissolved_at IS NULL");
	update.BindInt(1, guildId);
	if(dissolveAt > 0) update.BindInt(2, dissolveAt);
	else update.BindNull(2);
	return update.Step() == StepResult::DONE && db.Changes() == 1;
}

bool SqliteGameStore::DissolveGuild(u32 guildId, i64 at)
{
	{
		Statement update(db, "UPDATE guilds SET dissolved_at=?2, dissolve_at=NULL, name_key=NULL WHERE guild_id=?1 AND dissolved_at IS NULL");
		update.BindInt(1, guildId);
		update.BindInt(2, at);
		if(update.Step() != StepResult::DONE || db.Changes() != 1) return false;
	}

	const char* const cleanups[] = {
		"DELETE FROM guild_members WHERE guild_id=?1",
		"DELETE FROM guild_invitations WHERE guild_id=?1",
		"DELETE FROM guild_join_requests WHERE guild_id=?1"
	};
	for(i32 i = 0; i < ARRAY_COUNT(cleanups); i++) {
		Statement remove(db, cleanups[i]);
		remove.BindInt(1, guildId);
		if(remove.Step() != StepResult::DONE) return false;
	}
	return true;
}

static bool GuildHistoryEntryValid(const GuildHistoryEntry& entry)
{
	GuildHistoryType expected;
	return GuildHistoryTypeOf(entry.eventType, &expected) && expected == entry.historyType;
}

bool SqliteGameStore::AddGuildHistory(u32 guildId, const GuildHistoryEntry& entry, i32 keep)
{
	if(keep < 1 || keep > GUILD_HISTORY_KEEP_MAX || !GuildHistoryEntryValid(entry)) return false;
	i64 historyId = 0;
	{
		Statement select(db, "SELECT COALESCE(MAX(history_id), 0) FROM guild_history");
		if(select.Step() != StepResult::ROW) return false;
		historyId = select.ColumnInt(0) + 1;
	}

	{
		Statement insert(db, "INSERT INTO guild_history(history_id, guild_id, history_type, event_type, event_at, str_param1, str_param2, l_param1, l_param2) "
			"VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9)");
		insert.BindInt(1, historyId);
		insert.BindInt(2, guildId);
		insert.BindInt(3, (i32)entry.historyType);
		insert.BindInt(4, (i32)entry.eventType);
		insert.BindInt(5, entry.at);
		BindWideOrEmpty(insert, 6, entry.strParam1);
		BindWideOrEmpty(insert, 7, entry.strParam2);
		insert.BindInt(8, entry.lParam1);
		insert.BindInt(9, entry.lParam2);
		if(insert.Step() != StepResult::DONE) return false;
	}

	Statement prune(db, "DELETE FROM guild_history WHERE guild_id=?1 AND history_id NOT IN "
		"(SELECT history_id FROM guild_history WHERE guild_id=?1 ORDER BY event_at DESC, history_id DESC LIMIT ?2)");
	prune.BindInt(1, guildId);
	prune.BindInt(2, keep);
	return prune.Step() == StepResult::DONE;
}

bool SqliteGameStore::LoadGuildHistory(u32 guildId, i32 limit, eastl::vector<GuildHistoryEntry>* out)
{
	ASSERT(limit > 0);
	out->clear();
	Statement select(db, "SELECT history_type, event_type, event_at, str_param1, str_param2, l_param1, l_param2 FROM guild_history "
		"WHERE guild_id=?1 ORDER BY event_at DESC, history_id DESC LIMIT ?2");
	select.BindInt(1, guildId);
	select.BindInt(2, limit);
	StepResult r;
	while((r = select.Step()) == StepResult::ROW) {
		GuildHistoryEntry e;
		e.historyType = (GuildHistoryType)select.ColumnInt(0);
		e.eventType = (GuildHistoryEvent)select.ColumnInt(1);
		e.at = select.ColumnInt(2);
		ReadWide(select, 3, &e.strParam1);
		ReadWide(select, 4, &e.strParam2);
		e.lParam1 = (i32)select.ColumnInt(5);
		e.lParam2 = (i32)select.ColumnInt(6);
		if(!GuildHistoryEntryValid(e)) {
			LOG("ERROR(GameStore): guild %u has a history row with type %d and event %d", guildId, (i32)e.historyType, (i32)e.eventType);
			return false;
		}
		out->push_back(e);
	}
	return r == StepResult::DONE;
}

bool SqliteGameStore::LoadGuildApplications(GuildRow* guild)
{
	{
		Statement select(db, "SELECT invitee_uid, inviter_uid, created_at FROM guild_invitations WHERE guild_id=?1 ORDER BY created_at, invitee_uid");
		select.BindInt(1, guild->guildId);
		StepResult r;
		while((r = select.Step()) == StepResult::ROW) {
			GuildInvitation invitation;
			invitation.inviteeUID = (AccountUID)(u32)select.ColumnInt(0);
			invitation.inviterUID = (AccountUID)(u32)select.ColumnInt(1);
			invitation.at = select.ColumnInt(2);
			guild->invitations.push_back(invitation);
		}
		if(r != StepResult::DONE) return false;
	}

	Statement select(db, "SELECT j.candidate_uid, j.created_at, p.leader_class, p.account_level, p.last_logout_at, p.status_message, "
		"(SELECT COUNT(*) FROM player_masters pm WHERE pm.account_uid=j.candidate_uid) "
		"FROM guild_join_requests j LEFT JOIN players p ON p.account_uid=j.candidate_uid WHERE j.guild_id=?1 ORDER BY j.created_at, j.candidate_uid");
	select.BindInt(1, guild->guildId);
	StepResult r;
	while((r = select.Step()) == StepResult::ROW) {
		GuildJoinRequest request;
		request.candidateUID = (AccountUID)(u32)select.ColumnInt(0);
		request.at = select.ColumnInt(1);
		request.peer.leaderClass = select.ColumnIsNull(2) ? ClassType::NONE : (ClassType)select.ColumnInt(2);
		request.peer.accountLevel = select.ColumnIsNull(3) ? ACCOUNT_LEVEL_MIN : (i32)select.ColumnInt(3);
		request.peer.lastLogoutAt = select.ColumnIsNull(4) ? 0 : select.ColumnInt(4);
		ReadWide(select, 5, &request.peer.statusMessage);
		request.masterCount = (i32)select.ColumnInt(6);
		guild->joinRequests.push_back(request);
	}
	return r == StepResult::DONE;
}

bool SqliteGameStore::GuildOfAccount(AccountUID accountUID, u32* outGuildId)
{
	*outGuildId = 0;
	Statement select(db, "SELECT guild_id FROM guild_members WHERE account_uid=?1");
	select.BindInt(1, (u32)accountUID);
	const StepResult r = select.Step();
	if(r == StepResult::FAILED) return false;
	if(r == StepResult::ROW) *outGuildId = (u32)select.ColumnInt(0);
	return true;
}

bool SqliteGameStore::RemoveApplicationsOf(AccountUID accountUID)
{
	const char* const cleanups[] = {
		"DELETE FROM guild_invitations WHERE invitee_uid=?1",
		"DELETE FROM guild_join_requests WHERE candidate_uid=?1"
	};
	for(i32 i = 0; i < ARRAY_COUNT(cleanups); i++) {
		Statement remove(db, cleanups[i]);
		remove.BindInt(1, (u32)accountUID);
		if(remove.Step() != StepResult::DONE) return false;
	}
	return true;
}

static bool PairRowExists(Database& db, const char* sql, u32 guildId, AccountUID accountUID, bool* out)
{
	Statement select(db, sql);
	select.BindInt(1, guildId);
	select.BindInt(2, (u32)accountUID);
	const StepResult r = select.Step();
	if(r == StepResult::FAILED) return false;
	*out = r == StepResult::ROW;
	return true;
}

bool SqliteGameStore::AddGuildInvitation(u32 guildId, AccountUID invitee, AccountUID inviter, i64 at, ErrorType* out)
{
	ASSERT(invitee != AccountUID::INVALID && inviter != AccountUID::INVALID);
	*out = ErrorType::GUILD_DB_ERROR;

	bool active = false;
	if(!ActiveGuildExists(guildId, &active)) return false;
	if(!active) {
		*out = ErrorType::GUILD_NOT_FOUND_GUILD;
		return true;
	}
	u32 inviterGuild = 0;
	if(!GuildOfAccount(inviter, &inviterGuild)) return false;
	if(inviterGuild != guildId) {
		*out = ErrorType::GUILD_NOT_JOINED_GUILDUSER;
		return true;
	}
	u32 inviteeGuild = 0;
	if(!GuildOfAccount(invitee, &inviteeGuild)) return false;
	if(inviteeGuild != 0) {
		*out = ErrorType::GUILD_ALREADY_JOINED;
		return true;
	}
	bool duplicate = false;
	if(!PairRowExists(db, "SELECT 1 FROM guild_invitations WHERE guild_id=?1 AND invitee_uid=?2", guildId, invitee, &duplicate)) return false;
	if(duplicate) {
		*out = ErrorType::GUILD_DUPLICATED_INVITATION;
		return true;
	}

	Statement insert(db, "INSERT INTO guild_invitations(guild_id, invitee_uid, inviter_uid, created_at) VALUES(?1, ?2, ?3, ?4)");
	insert.BindInt(1, guildId);
	insert.BindInt(2, (u32)invitee);
	insert.BindInt(3, (u32)inviter);
	insert.BindInt(4, at);
	if(insert.Step() != StepResult::DONE) return false;
	*out = ErrorType::SUCCESS;
	return true;
}

bool SqliteGameStore::RemoveGuildInvitation(u32 guildId, AccountUID invitee)
{
	Statement remove(db, "DELETE FROM guild_invitations WHERE guild_id=?1 AND invitee_uid=?2");
	remove.BindInt(1, guildId);
	remove.BindInt(2, (u32)invitee);
	return remove.Step() == StepResult::DONE && db.Changes() == 1;
}

bool SqliteGameStore::AddGuildJoinRequest(u32 guildId, AccountUID candidate, i64 at, ErrorType* out)
{
	ASSERT(candidate != AccountUID::INVALID);
	*out = ErrorType::GUILD_DB_ERROR;

	bool active = false;
	if(!ActiveGuildExists(guildId, &active)) return false;
	if(!active) {
		*out = ErrorType::GUILD_NOT_FOUND_GUILD;
		return true;
	}
	u32 candidateGuild = 0;
	if(!GuildOfAccount(candidate, &candidateGuild)) return false;
	if(candidateGuild != 0) {
		*out = ErrorType::GUILD_ALREADY_JOINED;
		return true;
	}
	bool duplicate = false;
	if(!PairRowExists(db, "SELECT 1 FROM guild_join_requests WHERE guild_id=?1 AND candidate_uid=?2", guildId, candidate, &duplicate)) return false;
	if(duplicate) {
		*out = ErrorType::GUILD_DUPLICATED_JOINREQUEST;
		return true;
	}

	Statement insert(db, "INSERT INTO guild_join_requests(guild_id, candidate_uid, created_at) VALUES(?1, ?2, ?3)");
	insert.BindInt(1, guildId);
	insert.BindInt(2, (u32)candidate);
	insert.BindInt(3, at);
	if(insert.Step() != StepResult::DONE) return false;
	*out = ErrorType::SUCCESS;
	return true;
}

bool SqliteGameStore::RemoveGuildJoinRequest(u32 guildId, AccountUID candidate)
{
	Statement remove(db, "DELETE FROM guild_join_requests WHERE guild_id=?1 AND candidate_uid=?2");
	remove.BindInt(1, guildId);
	remove.BindInt(2, (u32)candidate);
	return remove.Step() == StepResult::DONE && db.Changes() == 1;
}

bool SqliteGameStore::ExpireGuildApplications(i64 createdUpTo)
{
	const char* const cleanups[] = {
		"DELETE FROM guild_invitations WHERE created_at<=?1",
		"DELETE FROM guild_join_requests WHERE created_at<=?1"
	};
	for(i32 i = 0; i < ARRAY_COUNT(cleanups); i++) {
		Statement remove(db, cleanups[i]);
		remove.BindInt(1, createdUpTo);
		if(remove.Step() != StepResult::DONE) return false;
	}
	return true;
}

bool SqliteGameStore::JoinGuild(u32 guildId, AccountUID accountUID, i64 at, ErrorType* out)
{
	ASSERT(accountUID != AccountUID::INVALID);
	*out = ErrorType::GUILD_DB_ERROR;

	bool active = false;
	if(!ActiveGuildExists(guildId, &active)) return false;
	if(!active) {
		*out = ErrorType::GUILD_NOT_FOUND_GUILD;
		return true;
	}
	u32 current = 0;
	if(!GuildOfAccount(accountUID, &current)) return false;
	if(current != 0) {
		*out = ErrorType::GUILD_ALREADY_JOINED;
		return true;
	}

	Statement insert(db, "INSERT INTO guild_members(account_uid, guild_id, class_id, joined_at) VALUES(?1, ?2, ?3, ?4)");
	insert.BindInt(1, (u32)accountUID);
	insert.BindInt(2, guildId);
	insert.BindInt(3, GUILD_REGULAR_CLASS_ID);
	insert.BindInt(4, at);
	if(insert.Step() != StepResult::DONE) return false;
	if(!RemoveApplicationsOf(accountUID)) return false;
	*out = ErrorType::SUCCESS;
	return true;
}

bool SqliteGameStore::SetGuildJoinType(u32 guildId, GuildJoinType joinType)
{
	if(joinType < GuildJoinType::PUBLIC || joinType > GuildJoinType::PRIVATE) return false;
	Statement update(db, "UPDATE guilds SET join_type=?2 WHERE guild_id=?1 AND dissolved_at IS NULL");
	update.BindInt(1, guildId);
	update.BindInt(2, (i32)joinType);
	return update.Step() == StepResult::DONE && db.Changes() == 1;
}

static bool GuildClassFits(const GuildClass& c)
{
	if(c.classId < GUILD_REGULAR_CLASS_ID || c.classId > GUILD_CLASS_ID_MAX) return false;
	if((c.classId == GUILD_REGULAR_CLASS_ID) != (c.type == GuildRankType::Default)) return false;
	if(c.type != GuildRankType::Default && c.type != GuildRankType::Custom) return false;
	return c.rights <= GUILD_RIGHTS_ALL && !c.name.empty();
}

bool SqliteGameStore::AddGuildClass(u32 guildId, const GuildClass& guildClass)
{
	if(!GuildClassFits(guildClass) || guildClass.type != GuildRankType::Custom) return false;
	bool active = false;
	if(!ActiveGuildExists(guildId, &active) || !active) return false;

	Statement insert(db, "INSERT INTO guild_classes(guild_id, class_id, class_type, icon_index, name, rights) VALUES(?1, ?2, ?3, ?4, ?5, ?6)");
	insert.BindInt(1, guildId);
	insert.BindInt(2, guildClass.classId);
	insert.BindInt(3, (i32)guildClass.type);
	insert.BindInt(4, guildClass.iconIndex);
	insert.BindWide(5, guildClass.name.data(), (i32)guildClass.name.size());
	insert.BindInt(6, guildClass.rights);
	return insert.Step() == StepResult::DONE;
}

bool SqliteGameStore::EditGuildClass(u32 guildId, const GuildClass& guildClass)
{
	if(!GuildClassFits(guildClass)) return false;
	Statement update(db, "UPDATE guild_classes SET icon_index=?3, name=?4, rights=?5 WHERE guild_id=?1 AND class_id=?2 AND class_type=?6 "
		"AND EXISTS(SELECT 1 FROM guilds g WHERE g.guild_id=?1 AND g.dissolved_at IS NULL)");
	update.BindInt(1, guildId);
	update.BindInt(2, guildClass.classId);
	update.BindInt(3, guildClass.iconIndex);
	update.BindWide(4, guildClass.name.data(), (i32)guildClass.name.size());
	update.BindInt(5, guildClass.rights);
	update.BindInt(6, (i32)guildClass.type);
	return update.Step() == StepResult::DONE && db.Changes() == 1;
}

bool SqliteGameStore::DeleteGuildClass(u32 guildId, i32 classId)
{
	if(classId <= GUILD_REGULAR_CLASS_ID) return false;
	bool active = false;
	if(!ActiveGuildExists(guildId, &active) || !active) return false;
	{
		Statement update(db, "UPDATE guild_members SET class_id=?3 WHERE guild_id=?1 AND class_id=?2");
		update.BindInt(1, guildId);
		update.BindInt(2, classId);
		update.BindInt(3, GUILD_REGULAR_CLASS_ID);
		if(update.Step() != StepResult::DONE) return false;
	}
	Statement remove(db, "DELETE FROM guild_classes WHERE guild_id=?1 AND class_id=?2 AND class_type=?3");
	remove.BindInt(1, guildId);
	remove.BindInt(2, classId);
	remove.BindInt(3, (i32)GuildRankType::Custom);
	return remove.Step() == StepResult::DONE && db.Changes() == 1;
}

bool SqliteGameStore::SetGuildMemberClass(u32 guildId, AccountUID accountUID, i32 classId)
{
	if(classId < GUILD_REGULAR_CLASS_ID) return false;
	Statement update(db, "UPDATE guild_members SET class_id=?3 WHERE guild_id=?1 AND account_uid=?2 AND class_id<>0 "
		"AND EXISTS(SELECT 1 FROM guild_classes c WHERE c.guild_id=?1 AND c.class_id=?3) "
		"AND EXISTS(SELECT 1 FROM guilds g WHERE g.guild_id=?1 AND g.dissolved_at IS NULL)");
	update.BindInt(1, guildId);
	update.BindInt(2, (u32)accountUID);
	update.BindInt(3, classId);
	return update.Step() == StepResult::DONE && db.Changes() == 1;
}

bool SqliteGameStore::DelegateGuildMaster(u32 guildId, AccountUID formerMaster, AccountUID newMaster, i32 formerMasterClassId)
{
	if(formerMaster == newMaster || formerMasterClassId < GUILD_REGULAR_CLASS_ID) return false;
	{
		Statement update(db, "UPDATE guilds SET owner_uid=?3 WHERE guild_id=?1 AND owner_uid=?2 AND dissolved_at IS NULL");
		update.BindInt(1, guildId);
		update.BindInt(2, (u32)formerMaster);
		update.BindInt(3, (u32)newMaster);
		if(update.Step() != StepResult::DONE || db.Changes() != 1) return false;
	}
	{
		Statement update(db, "UPDATE guild_members SET class_id=0 WHERE guild_id=?1 AND account_uid=?2 AND class_id<>0");
		update.BindInt(1, guildId);
		update.BindInt(2, (u32)newMaster);
		if(update.Step() != StepResult::DONE || db.Changes() != 1) return false;
	}
	Statement update(db, "UPDATE guild_members SET class_id=?3 WHERE guild_id=?1 AND account_uid=?2 AND class_id=0 "
		"AND EXISTS(SELECT 1 FROM guild_classes c WHERE c.guild_id=?1 AND c.class_id=?3)");
	update.BindInt(1, guildId);
	update.BindInt(2, (u32)formerMaster);
	update.BindInt(3, formerMasterClassId);
	return update.Step() == StepResult::DONE && db.Changes() == 1;
}

bool SqliteGameStore::LoadGuildEmblems(GuildRow* guild)
{
	Statement select(db, "SELECT emblem_index FROM guild_emblems WHERE guild_id=?1 ORDER BY acquired_at, emblem_index");
	select.BindInt(1, guild->guildId);
	StepResult r;
	while((r = select.Step()) == StepResult::ROW) {
		guild->acquiredEmblems.push_back((i32)select.ColumnInt(0));
	}
	return r == StepResult::DONE;
}

bool SqliteGameStore::SetGuildText(u32 guildId, const char* sql, const WideString& text, i32 maxLen)
{
	if((i32)text.size() > maxLen) return false;
	bool active = false;
	if(!ActiveGuildExists(guildId, &active) || !active) return false;
	Statement update(db, sql);
	update.BindInt(1, guildId);
	BindWideOrEmpty(update, 2, text);
	return update.Step() == StepResult::DONE;
}

bool SqliteGameStore::SetGuildNotice(u32 guildId, const WideString& notice)
{
	return SetGuildText(guildId, "UPDATE guilds SET notice=?2 WHERE guild_id=?1", notice, GUILD_NOTICE_MAX_LEN);
}

bool SqliteGameStore::SetGuildIntro(u32 guildId, const WideString& intro)
{
	return SetGuildText(guildId, "UPDATE guilds SET intro=?2 WHERE guild_id=?1", intro, GUILD_INTRO_MAX_LEN);
}

bool SqliteGameStore::SetGuildInterest(u32 guildId, u8 interest)
{
	if(interest > GUILD_INTEREST_ALL) return false;
	bool active = false;
	if(!ActiveGuildExists(guildId, &active) || !active) return false;
	Statement update(db, "UPDATE guilds SET interest=?2 WHERE guild_id=?1");
	update.BindInt(1, guildId);
	update.BindInt(2, interest);
	return update.Step() == StepResult::DONE;
}

bool SqliteGameStore::AddGuildEmblem(u32 guildId, i32 emblemIndex, GuildAssetChangeReason reason, i64 at, ErrorType* out)
{
	*out = ErrorType::GUILD_DB_ERROR;
	if(emblemIndex <= 0 || reason == GuildAssetChangeReason::INVALID || reason > GuildAssetChangeReason::DONATION) return false;
	bool active = false;
	if(!ActiveGuildExists(guildId, &active)) return false;
	if(!active) {
		*out = ErrorType::GUILD_NOT_FOUND_GUILD;
		return true;
	}
	{
		Statement select(db, "SELECT 1 FROM guild_emblems WHERE guild_id=?1 AND emblem_index=?2");
		select.BindInt(1, guildId);
		select.BindInt(2, emblemIndex);
		const StepResult r = select.Step();
		if(r == StepResult::FAILED) return false;
		if(r == StepResult::ROW) {
			*out = ErrorType::GUILD_DUPLICATED_GUILDEMBLEM;
			return true;
		}
	}
	Statement insert(db, "INSERT INTO guild_emblems(guild_id, emblem_index, reason, acquired_at) VALUES(?1, ?2, ?3, ?4)");
	insert.BindInt(1, guildId);
	insert.BindInt(2, emblemIndex);
	insert.BindInt(3, (i32)reason);
	insert.BindInt(4, at);
	if(insert.Step() != StepResult::DONE) return false;
	*out = ErrorType::SUCCESS;
	return true;
}
