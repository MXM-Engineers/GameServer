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
		"p.leader_class, p.account_level, p.last_logout_at, p.status_message, (SELECT COUNT(*) FROM player_masters pm WHERE pm.account_uid=m.account_uid), m.last_rollcall_day "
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
		m.lastRollCallDay = select.ColumnInt(12);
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
			"rp, pvp_win, pvp_draw, pvp_lose, created_at, dissolve_at, season_point FROM guilds WHERE dissolved_at IS NULL ORDER BY guild_id");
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
			g.seasonPoint = select.ColumnInt(18);
			if(!GuildTextFits(g.name, GUILD_NAME_MIN_LEN, GUILD_NAME_MAX_LEN) || !GuildTextFits(g.tag, GUILD_TAG_MIN_LEN, GUILD_TAG_MAX_LEN)) {
				LOG("ERROR(GameStore): guild %u has a name or tag of the wrong length", g.guildId);
				return false;
			}
			if(g.fund < 0 || g.fund > GUILD_FUND_MAX || g.guildPoint < 0 || g.guildPoint > GUILD_POINT_MAX || g.level < 1 || g.level > GUILD_LEVEL_MAX || g.seasonPoint < 0 || g.seasonPoint > g.guildPoint) {
				LOG("ERROR(GameStore): guild %u has fund %lld, points %lld or level %d out of range", g.guildId, (long long)g.fund, (long long)g.guildPoint, g.level);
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
		if(!LoadGuildSkills(&*it)) return false;
		if(!LoadGuildDaily(&*it)) return false;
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

static bool GuildSkillRowValid(const GuildSkill& skill)
{
	if(skill.level < 1 || skill.level > GUILD_SKILL_LEVEL_MAX || skill.extensionCount < 0 || skill.extensionCount > 0xFFFF) return false;
	if(GuildSkillIsPassive(skill.type)) return skill.expireAt == 0 && skill.extensionCount == 0;
	if(GuildSkillIsLimited(skill.type)) return skill.expireAt > 0;
	return false;
}

bool SqliteGameStore::LoadGuildSkills(GuildRow* guild)
{
	Statement select(db, "SELECT skill_type, level, expire_at, extension_count FROM guild_skills WHERE guild_id=?1 ORDER BY skill_type");
	select.BindInt(1, guild->guildId);
	StepResult r;
	while((r = select.Step()) == StepResult::ROW) {
		GuildSkill skill;
		skill.type = (GuildSkillType)select.ColumnInt(0);
		skill.level = (i32)select.ColumnInt(1);
		skill.expireAt = select.ColumnIsNull(2) ? 0 : select.ColumnInt(2);
		skill.extensionCount = (i32)select.ColumnInt(3);
		if(!GuildSkillRowValid(skill)) {
			LOG("ERROR(GameStore): guild %u has a bad skill row (type=%d level=%d expire=%lld extensions=%d)", guild->guildId, (i32)skill.type, skill.level, (long long)skill.expireAt, skill.extensionCount);
			return false;
		}
		guild->skills.push_back(skill);
	}
	return r == StepResult::DONE;
}

bool SqliteGameStore::LoadGuildDaily(GuildRow* guild)
{
	Statement select(db, "SELECT day, stage_point, arena_point, rollcall_count FROM guild_daily WHERE guild_id=?1 ORDER BY day DESC LIMIT 1");
	select.BindInt(1, guild->guildId);
	const StepResult r = select.Step();
	if(r == StepResult::FAILED) return false;
	if(r == StepResult::DONE) return true;
	guild->dailyDay = select.ColumnInt(0);
	guild->dailyStagePoint = (i32)select.ColumnInt(1);
	guild->dailyArenaPoint = (i32)select.ColumnInt(2);
	guild->dailyRollCallCount = (i32)select.ColumnInt(3);
	if(guild->dailyStagePoint < 0 || guild->dailyArenaPoint < 0 || guild->dailyRollCallCount < 0) {
		LOG("ERROR(GameStore): guild %u has negative daily counters on day %lld", guild->guildId, (long long)guild->dailyDay);
		return false;
	}
	return true;
}

bool SqliteGameStore::EnsureGuildDaily(u32 guildId, i64 day)
{
	Statement insert(db, "INSERT OR IGNORE INTO guild_daily(guild_id, day) VALUES(?1, ?2)");
	insert.BindInt(1, guildId);
	insert.BindInt(2, day);
	return insert.Step() == StepResult::DONE;
}

bool SqliteGameStore::ChangeGuildFund(u32 guildId, i64 delta, AssetChangeReason reason, AccountUID accountUID, i64 at)
{
	i64 balance = 0;
	{
		Statement select(db, "SELECT fund FROM guilds WHERE guild_id=?1 AND dissolved_at IS NULL");
		select.BindInt(1, guildId);
		if(select.Step() != StepResult::ROW) return false;
		balance = select.ColumnInt(0);
	}
	const i64 after = balance + delta;
	if(delta == 0 || after < 0 || after > GUILD_FUND_MAX) {
		LOG("ERROR(GameStore): guild %u fund change refused (balance=%lld delta=%lld)", guildId, (long long)balance, (long long)delta);
		return false;
	}
	{
		Statement update(db, "UPDATE guilds SET fund=?2 WHERE guild_id=?1");
		update.BindInt(1, guildId);
		update.BindInt(2, after);
		if(update.Step() != StepResult::DONE || db.Changes() != 1) return false;
	}
	Statement insert(db, "INSERT INTO guild_fund_ledger(guild_id, at, delta, balance, reason, account_uid) VALUES(?1, ?2, ?3, ?4, ?5, ?6)");
	insert.BindInt(1, guildId);
	insert.BindInt(2, at);
	insert.BindInt(3, delta);
	insert.BindInt(4, after);
	insert.BindInt(5, (i32)reason);
	if(accountUID != AccountUID::INVALID) insert.BindInt(6, (u32)accountUID);
	else insert.BindNull(6);
	return insert.Step() == StepResult::DONE;
}

bool SqliteGameStore::DonateToGuild(u32 guildId, AccountUID donor, i64 gold, i64 fund, i64 at, ErrorType* out)
{
	ASSERT(donor != AccountUID::INVALID);
	*out = ErrorType::GUILD_DB_ERROR;
	if(gold <= 0 || gold > CURRENCY_MAX || fund <= 0 || fund > gold) return false;

	bool active = false;
	if(!ActiveGuildExists(guildId, &active)) return false;
	if(!active) {
		*out = ErrorType::GUILD_NOT_FOUND_GUILD;
		return true;
	}
	u32 donorGuild = 0;
	if(!GuildOfAccount(donor, &donorGuild)) return false;
	if(donorGuild != guildId) {
		*out = ErrorType::GUILD_NOT_JOINED_GUILDUSER;
		return true;
	}
	{
		Statement select(db, "SELECT w.gold, g.fund FROM wallets w, guilds g WHERE w.account_uid=?1 AND g.guild_id=?2");
		select.BindInt(1, (u32)donor);
		select.BindInt(2, guildId);
		if(select.Step() != StepResult::ROW) return false;
		if(select.ColumnInt(0) < gold) {
			*out = ErrorType::ITEM_BUY_NOT_ENOUGH_MONEY;
			return true;
		}
		if(select.ColumnInt(1) + fund > GUILD_FUND_MAX) {
			*out = ErrorType::GUILD_PARAMETER_ERROR;
			return true;
		}
	}

	LedgerNote note;
	note.reason = AssetChangeReason::GUILD_DONATION;
	note.at = at;
	if(!SpendCurrency(donor, Currency::GOLD, gold, note)) return false;
	if(!ChangeGuildFund(guildId, fund, AssetChangeReason::GUILD_DONATION, donor, at)) return false;

	Statement update(db, "UPDATE guild_members SET contributed_fund=contributed_fund+?3 WHERE account_uid=?1 AND guild_id=?2");
	update.BindInt(1, (u32)donor);
	update.BindInt(2, guildId);
	update.BindInt(3, fund);
	if(update.Step() != StepResult::DONE || db.Changes() != 1) return false;
	*out = ErrorType::SUCCESS;
	return true;
}

bool SqliteGameStore::AddGuildPoints(u32 guildId, AccountUID member, i64 points, GuildPointSource source, i64 day, i32 level)
{
	if(points < 0 || points > GUILD_POINT_MAX || day <= 0 || level < 1 || level > GUILD_LEVEL_MAX) return false;
	if(source < GuildPointSource::ROLLCALL || source > GuildPointSource::GM) return false;
	if(source == GuildPointSource::ROLLCALL && member == AccountUID::INVALID) return false;
	if(points == 0 && source != GuildPointSource::ROLLCALL) return false;

	{
		Statement update(db, "UPDATE guilds SET guild_point=guild_point+?2, season_point=season_point+?2, level=?3 WHERE guild_id=?1 AND dissolved_at IS NULL AND level<=?3 AND guild_point+?2<=?4");
		update.BindInt(1, guildId);
		update.BindInt(2, points);
		update.BindInt(3, level);
		update.BindInt(4, (i64)GUILD_POINT_MAX);
		if(update.Step() != StepResult::DONE || db.Changes() != 1) return false;
	}

	if(member != AccountUID::INVALID) {
		const bool rollCall = source == GuildPointSource::ROLLCALL;
		Statement update(db, rollCall ?
			"UPDATE guild_members SET contributed_point=contributed_point+?3, last_rollcall_day=?4 WHERE account_uid=?1 AND guild_id=?2 AND last_rollcall_day<?4" :
			"UPDATE guild_members SET contributed_point=contributed_point+?3 WHERE account_uid=?1 AND guild_id=?2");
		update.BindInt(1, (u32)member);
		update.BindInt(2, guildId);
		update.BindInt(3, points);
		if(rollCall) update.BindInt(4, day);
		if(update.Step() != StepResult::DONE || db.Changes() != 1) return false;
	}

	if(source == GuildPointSource::GM) return true;
	if(!EnsureGuildDaily(guildId, day)) return false;
	const char* sql = "UPDATE guild_daily SET rollcall_count=rollcall_count+1 WHERE guild_id=?1 AND day=?2";
	if(source == GuildPointSource::STAGE) sql = "UPDATE guild_daily SET stage_point=stage_point+?3 WHERE guild_id=?1 AND day=?2";
	if(source == GuildPointSource::ARENA) sql = "UPDATE guild_daily SET arena_point=arena_point+?3 WHERE guild_id=?1 AND day=?2";
	Statement update(db, sql);
	update.BindInt(1, guildId);
	update.BindInt(2, day);
	if(source != GuildPointSource::ROLLCALL) update.BindInt(3, points);
	return update.Step() == StepResult::DONE && db.Changes() == 1;
}

bool SqliteGameStore::ResetGuildRollCall(u32 guildId, AccountUID member, i64 day)
{
	{
		Statement update(db, "UPDATE guild_members SET last_rollcall_day=0 WHERE account_uid=?1 AND guild_id=?2 AND last_rollcall_day=?3");
		update.BindInt(1, (u32)member);
		update.BindInt(2, guildId);
		update.BindInt(3, day);
		if(update.Step() != StepResult::DONE || db.Changes() != 1) return false;
	}
	Statement update(db, "UPDATE guild_daily SET rollcall_count=MAX(rollcall_count-1, 0) WHERE guild_id=?1 AND day=?2");
	update.BindInt(1, guildId);
	update.BindInt(2, day);
	return update.Step() == StepResult::DONE;
}

bool SqliteGameStore::BuyGuildSkill(u32 guildId, AccountUID buyer, const GuildSkill& skill, i64 cost, i64 at)
{
	if(!GuildSkillRowValid(skill) || skill.extensionCount != 0 || cost <= 0 || cost > GUILD_FUND_MAX) return false;
	bool active = false;
	if(!ActiveGuildExists(guildId, &active) || !active) return false;

	if(GuildSkillIsLimited(skill.type)) {
		Statement remove(db, "DELETE FROM guild_skills WHERE guild_id=?1 AND skill_type>?2 AND skill_type<?3 AND skill_type<>?4");
		remove.BindInt(1, guildId);
		remove.BindInt(2, (i32)GuildSkillType::LIMITED_START);
		remove.BindInt(3, (i32)GuildSkillType::LIMITED_END);
		remove.BindInt(4, (i32)skill.type);
		if(remove.Step() != StepResult::DONE) return false;
	}
	{
		Statement select(db, "SELECT level FROM guild_skills WHERE guild_id=?1 AND skill_type=?2");
		select.BindInt(1, guildId);
		select.BindInt(2, (i32)skill.type);
		const StepResult r = select.Step();
		if(r == StepResult::FAILED) return false;
		if(r == StepResult::ROW && select.ColumnInt(0) >= skill.level) return false;
	}
	{
		Statement upsert(db, "INSERT OR REPLACE INTO guild_skills(guild_id, skill_type, level, expire_at, extension_count) VALUES(?1, ?2, ?3, ?4, 0)");
		upsert.BindInt(1, guildId);
		upsert.BindInt(2, (i32)skill.type);
		upsert.BindInt(3, skill.level);
		if(skill.expireAt > 0) upsert.BindInt(4, skill.expireAt);
		else upsert.BindNull(4);
		if(upsert.Step() != StepResult::DONE) return false;
	}
	return ChangeGuildFund(guildId, -cost, AssetChangeReason::BUY_GUILDSKILL, buyer, at);
}

bool SqliteGameStore::ExtendGuildSkill(u32 guildId, AccountUID buyer, const GuildSkill& skill, i64 cost, i64 at)
{
	if(!GuildSkillIsLimited(skill.type) || !GuildSkillRowValid(skill) || skill.extensionCount < 1 || cost <= 0 || cost > GUILD_FUND_MAX) return false;
	{
		Statement update(db, "UPDATE guild_skills SET expire_at=?4, extension_count=?5 WHERE guild_id=?1 AND skill_type=?2 AND level=?3 AND extension_count=?5-1 AND expire_at<?4 "
			"AND EXISTS(SELECT 1 FROM guilds g WHERE g.guild_id=?1 AND g.dissolved_at IS NULL)");
		update.BindInt(1, guildId);
		update.BindInt(2, (i32)skill.type);
		update.BindInt(3, skill.level);
		update.BindInt(4, skill.expireAt);
		update.BindInt(5, skill.extensionCount);
		if(update.Step() != StepResult::DONE || db.Changes() != 1) return false;
	}
	return ChangeGuildFund(guildId, -cost, AssetChangeReason::EXTEND_GUILDSKILL, buyer, at);
}

bool SqliteGameStore::ExpireGuildSkills(i64 now)
{
	Statement remove(db, "DELETE FROM guild_skills WHERE expire_at IS NOT NULL AND expire_at<=?1");
	remove.BindInt(1, now);
	return remove.Step() == StepResult::DONE;
}

bool SqliteGameStore::RemoveGuildLimitedSkills(u32 guildId)
{
	Statement remove(db, "DELETE FROM guild_skills WHERE guild_id=?1 AND skill_type>?2 AND skill_type<?3");
	remove.BindInt(1, guildId);
	remove.BindInt(2, (i32)GuildSkillType::LIMITED_START);
	remove.BindInt(3, (i32)GuildSkillType::LIMITED_END);
	return remove.Step() == StepResult::DONE;
}

bool SqliteGameStore::ChangeGuildTag(u32 guildId, const WideString& tag, i64 cost, AccountUID master, i64 at)
{
	if(!GuildTextFits(tag, GUILD_TAG_MIN_LEN, GUILD_TAG_MAX_LEN) || cost < 0 || cost > GUILD_FUND_MAX) return false;
	{
		Statement update(db, "UPDATE guilds SET tag=?3 WHERE guild_id=?1 AND owner_uid=?2 AND dissolved_at IS NULL");
		update.BindInt(1, guildId);
		update.BindInt(2, (u32)master);
		update.BindWide(3, tag.data(), (i32)tag.size());
		if(update.Step() != StepResult::DONE || db.Changes() != 1) return false;
	}
	if(cost == 0) return true;
	return ChangeGuildFund(guildId, -cost, AssetChangeReason::UNKNOWN, master, at);
}

bool GuildRankingTypeValid(u8 type)
{
	return type == (u8)GuildRankingType::GUILDPOINT || type == (u8)GuildRankingType::GUILDRP;
}

static bool GuildRankSeasonValid(const GuildRankSeason& season)
{
	return GuildRankingTypeValid((u8)season.type) && season.seasonNo >= 1 && season.seasonNo <= GUILD_RANK_SEASON_NO_MAX && season.beginAt > 0 && season.endAt >= season.beginAt;
}

bool SqliteGameStore::LoadGuildRankSeasons(eastl::vector<GuildRankSeason>* out)
{
	out->clear();
	{
		Statement select(db, "SELECT ranking_type, season_no, begin_at, end_at, closed FROM guild_rank_seasons ORDER BY ranking_type, season_no");
		StepResult r;
		while((r = select.Step()) == StepResult::ROW) {
			GuildRankSeason season;
			season.type = (GuildRankingType)select.ColumnInt(0);
			season.seasonNo = (i32)select.ColumnInt(1);
			season.beginAt = select.ColumnInt(2);
			season.endAt = select.ColumnInt(3);
			season.closed = select.ColumnInt(4) != 0;
			if(!GuildRankSeasonValid(season)) {
				LOG("ERROR(GameStore): guild ranking season (type=%lld no=%lld) has bad values", (long long)select.ColumnInt(0), (long long)select.ColumnInt(1));
				return false;
			}
			if(!out->empty() && out->back().type == season.type && (out->back().seasonNo + 1 != season.seasonNo || !out->back().closed)) {
				LOG("ERROR(GameStore): guild ranking type %d: season %d follows season %d that is not closed or not the one before", (i32)season.type, season.seasonNo, out->back().seasonNo);
				return false;
			}
			out->push_back(season);
		}
		if(r != StepResult::DONE) return false;
	}

	Statement select(db, "SELECT ranking_type, season_no, guild_id, rank_no, prev_rank_no, value, guild_tag, guild_name, owner_nickname FROM guild_rank_entries ORDER BY ranking_type, season_no, rank_no");
	StepResult r;
	while((r = select.Step()) == StepResult::ROW) {
		const GuildRankingType type = (GuildRankingType)select.ColumnInt(0);
		const i32 seasonNo = (i32)select.ColumnInt(1);
		GuildRankSeason* season = nullptr;
		for(auto it = out->begin(); it != out->end(); ++it) {
			if(it->type == type && it->seasonNo == seasonNo) season = &*it;
		}
		GuildRankEntry entry;
		entry.guildId = (u32)select.ColumnInt(2);
		entry.rankNo = (i32)select.ColumnInt(3);
		entry.prevRankNo = (i32)select.ColumnInt(4);
		entry.value = select.ColumnInt(5);
		ReadWide(select, 6, &entry.tag);
		ReadWide(select, 7, &entry.name);
		ReadWide(select, 8, &entry.ownerNickname);
		if(!season || !season->closed || entry.rankNo != (i32)season->entries.size() + 1 || entry.prevRankNo < 0 || entry.value < 0) {
			LOG("ERROR(GameStore): guild ranking entry (type=%d season=%d guild=%u rank=%d) has no closed season or is out of order", (i32)type, seasonNo, entry.guildId, entry.rankNo);
			return false;
		}
		season->entries.push_back(entry);
	}
	return r == StepResult::DONE;
}

bool SqliteGameStore::InsertGuildRankSeason(const GuildRankSeason& season)
{
	if(!GuildRankSeasonValid(season) || season.closed || !season.entries.empty()) return false;
	{
		Statement select(db, "SELECT COALESCE(MAX(season_no), 0), COALESCE(MIN(closed), 1) FROM guild_rank_seasons WHERE ranking_type=?1");
		select.BindInt(1, (i32)season.type);
		if(select.Step() != StepResult::ROW) return false;
		if(select.ColumnInt(0) + 1 != season.seasonNo || select.ColumnInt(1) != 1) return false;
	}
	Statement insert(db, "INSERT INTO guild_rank_seasons(ranking_type, season_no, begin_at, end_at, closed) VALUES(?1, ?2, ?3, ?4, 0)");
	insert.BindInt(1, (i32)season.type);
	insert.BindInt(2, season.seasonNo);
	insert.BindInt(3, season.beginAt);
	insert.BindInt(4, season.endAt);
	return insert.Step() == StepResult::DONE;
}

bool SqliteGameStore::OpenGuildRankSeason(const GuildRankSeason& season)
{
	return InsertGuildRankSeason(season);
}

bool SqliteGameStore::CloseGuildRankSeason(const GuildRankSeason& closed, const GuildRankSeason& next)
{
	if(!GuildRankSeasonValid(closed) || !closed.closed || next.type != closed.type || next.seasonNo != closed.seasonNo + 1 || next.beginAt < closed.endAt) return false;
	{
		Statement update(db, "UPDATE guild_rank_seasons SET end_at=?3, closed=1 WHERE ranking_type=?1 AND season_no=?2 AND closed=0");
		update.BindInt(1, (i32)closed.type);
		update.BindInt(2, closed.seasonNo);
		update.BindInt(3, closed.endAt);
		if(update.Step() != StepResult::DONE || db.Changes() != 1) return false;
	}
	for(i32 i = 0; i < (i32)closed.entries.size(); i++) {
		const GuildRankEntry& e = closed.entries[i];
		if(e.rankNo != i + 1 || e.prevRankNo < 0 || e.value <= 0 || e.guildId == 0) return false;
		Statement insert(db, "INSERT INTO guild_rank_entries(ranking_type, season_no, guild_id, rank_no, prev_rank_no, value, guild_tag, guild_name, owner_nickname) VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9)");
		insert.BindInt(1, (i32)closed.type);
		insert.BindInt(2, closed.seasonNo);
		insert.BindInt(3, e.guildId);
		insert.BindInt(4, e.rankNo);
		insert.BindInt(5, e.prevRankNo);
		insert.BindInt(6, e.value);
		BindWideOrEmpty(insert, 7, e.tag);
		BindWideOrEmpty(insert, 8, e.name);
		BindWideOrEmpty(insert, 9, e.ownerNickname);
		if(insert.Step() != StepResult::DONE) return false;
	}
	if(!InsertGuildRankSeason(next)) return false;
	Statement reset(db, closed.type == GuildRankingType::GUILDPOINT ? "UPDATE guilds SET season_point=0 WHERE season_point<>0" : "UPDATE guilds SET rp=0 WHERE rp<>0");
	return reset.Step() == StepResult::DONE;
}

bool SqliteGameStore::RecordGuildPvpResult(u32 guildId, const GuildPvpOutcome& outcome, i32 historyKeep)
{
	if(outcome.result < GuildPvpResultType::WIN || outcome.result > GuildPvpResultType::NOGAME) return false;
	if(outcome.history.eventType != GuildHistoryEvent::GUILDPVPPLAY || outcome.history.lParam1 != (i32)outcome.result) return false;
	const bool counted = outcome.result != GuildPvpResultType::NOGAME;
	if(!counted && (outcome.rpDelta != 0 || !outcome.members.empty())) return false;
	{
		Statement update(db, "UPDATE guilds SET rp=rp+?2, pvp_win=pvp_win+?3, pvp_draw=pvp_draw+?4, pvp_lose=pvp_lose+?5 WHERE guild_id=?1 AND dissolved_at IS NULL AND rp+?2>=0");
		update.BindInt(1, guildId);
		update.BindInt(2, outcome.rpDelta);
		update.BindInt(3, outcome.result == GuildPvpResultType::WIN ? 1 : 0);
		update.BindInt(4, outcome.result == GuildPvpResultType::DRAW ? 1 : 0);
		update.BindInt(5, outcome.result == GuildPvpResultType::LOSE ? 1 : 0);
		if(update.Step() != StepResult::DONE || db.Changes() != 1) return false;
	}
	foreach_const(it, outcome.members) {
		Statement update(db, "UPDATE guild_members SET pvp_play=pvp_play+1, pvp_win=pvp_win+?3 WHERE account_uid=?1 AND guild_id=?2");
		update.BindInt(1, (u32)*it);
		update.BindInt(2, guildId);
		update.BindInt(3, outcome.result == GuildPvpResultType::WIN ? 1 : 0);
		if(update.Step() != StepResult::DONE || db.Changes() != 1) return false;
	}
	return AddGuildHistory(guildId, outcome.history, historyKeep);
}
