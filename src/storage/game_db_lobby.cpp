#include "game_db.h"

bool SqliteGameStore::AddMaster(AccountUID accountUID, ClassType classType, i64 at)
{
	ASSERT(accountUID != AccountUID::INVALID);
	if((i32)classType <= 0) return false;

	{
		Statement player(db, "SELECT 1 FROM players WHERE account_uid=?1");
		player.BindInt(1, (u32)accountUID);
		if(player.Step() != StepResult::ROW) return false;
	}

	{
		Statement insert(db, "INSERT INTO player_masters(account_uid, class_type, skin_index, unlocked_at) VALUES(?1, ?2, ?3, ?4) ON CONFLICT(account_uid, class_type) DO NOTHING");
		insert.BindInt(1, (u32)accountUID);
		insert.BindInt(2, (i32)classType);
		insert.BindInt(3, (i32)SkinIndex::DEFAULT);
		insert.BindInt(4, at);
		if(insert.Step() != StepResult::DONE || db.Changes() != 1) return false;
	}

	Statement skin(db, "INSERT INTO player_skins(account_uid, class_type, skin_index, unlocked_at) VALUES(?1, ?2, ?3, ?4) ON CONFLICT(account_uid, class_type, skin_index) DO NOTHING");
	skin.BindInt(1, (u32)accountUID);
	skin.BindInt(2, (i32)classType);
	skin.BindInt(3, (i32)SkinIndex::DEFAULT);
	skin.BindInt(4, at);
	return skin.Step() == StepResult::DONE;
}

bool SqliteGameStore::ReadPlayerCard(AccountUID accountUID, PlayerCard* out)
{
	*out = PlayerCard();
	Statement select(db, "SELECT leader_class, leader_skin, account_level, status_message FROM players WHERE account_uid=?1");
	select.BindInt(1, (u32)accountUID);
	const StepResult r = select.Step();
	if(r == StepResult::FAILED) return false;
	if(r != StepResult::ROW) return true;

	out->stored = true;
	out->leaderClass = select.ColumnIsNull(0) ? ClassType::NONE : (ClassType)select.ColumnInt(0);
	out->leaderSkin = (SkinIndex)select.ColumnInt(1);
	out->accountLevel = (i32)select.ColumnInt(2);
	if(!select.ColumnIsNull(3)) {
		i32 len = 0;
		const wchar* msg = select.ColumnWide(3, &len);
		if(msg && len > 0) out->statusMessage.assign(msg, len);
	}
	return true;
}

bool SqliteGameStore::LoadTitles(AccountUID accountUID, PlayerProfile* out)
{
	out->titles.clear();
	out->badges.clear();

	{
		Statement select(db, "SELECT title_index FROM player_titles WHERE account_uid=?1 ORDER BY title_index");
		select.BindInt(1, (u32)accountUID);
		StepResult r;
		while((r = select.Step()) == StepResult::ROW) {
			out->titles.push_back((i32)select.ColumnInt(0));
		}
		if(r != StepResult::DONE) return false;
	}

	{
		Statement select(db, "SELECT badge_type, tier_level FROM player_badges WHERE account_uid=?1 ORDER BY badge_type");
		select.BindInt(1, (u32)accountUID);
		StepResult r;
		while((r = select.Step()) == StepResult::ROW) {
			ProfileBadge badge;
			badge.badgeType = (u8)select.ColumnInt(0);
			badge.tierLevel = (u8)select.ColumnInt(1);
			out->badges.push_back(badge);
		}
		if(r != StepResult::DONE) return false;
	}

	if((!IsNoTitle(out->displayTitle) && !out->OwnsTitle(out->displayTitle)) || (!IsNoTitle(out->statTitle) && !out->OwnsTitle(out->statTitle)) ||
	   (out->badgeType != BADGE_TYPE_NONE && !out->FindBadge(out->badgeType))) {
		LOG("ERROR(GameStore): account %u shows a title or badge it does not own (display=%d stat=%d badge=%u)", (u32)accountUID, out->displayTitle, out->statTitle, (u32)out->badgeType);
		return false;
	}
	return true;
}

static bool OwnsTitleRow(Database& db, AccountUID accountUID, i32 titleIndex, bool* out)
{
	Statement select(db, "SELECT 1 FROM player_titles WHERE account_uid=?1 AND title_index=?2");
	select.BindInt(1, (u32)accountUID);
	select.BindInt(2, titleIndex);
	const StepResult r = select.Step();
	if(r == StepResult::FAILED) return false;
	*out = r == StepResult::ROW;
	return true;
}

bool SqliteGameStore::AddTitle(AccountUID accountUID, i32 titleIndex, i64 at)
{
	ASSERT(accountUID != AccountUID::INVALID);
	if(titleIndex <= 0) return false;
	Statement insert(db, "INSERT INTO player_titles(account_uid, title_index, acquired_at) SELECT ?1, ?2, ?3 WHERE EXISTS(SELECT 1 FROM players WHERE account_uid=?1) ON CONFLICT(account_uid, title_index) DO NOTHING");
	insert.BindInt(1, (u32)accountUID);
	insert.BindInt(2, titleIndex);
	insert.BindInt(3, at);
	return insert.Step() == StepResult::DONE && db.Changes() == 1;
}

bool SqliteGameStore::SetTitles(AccountUID accountUID, i32 displayTitle, i32 statTitle)
{
	ASSERT(accountUID != AccountUID::INVALID);
	const i32 titles[2] = { displayTitle, statTitle };
	for(i32 i = 0; i < 2; i++) {
		if(IsNoTitle(titles[i])) continue;
		bool owned = false;
		if(!OwnsTitleRow(db, accountUID, titles[i], &owned) || !owned) return false;
	}
	Statement update(db, "UPDATE players SET display_title=?2, stat_title=?3 WHERE account_uid=?1");
	update.BindInt(1, (u32)accountUID);
	update.BindInt(2, displayTitle);
	update.BindInt(3, statTitle);
	return update.Step() == StepResult::DONE && db.Changes() == 1;
}

bool SqliteGameStore::AddBadge(AccountUID accountUID, u8 badgeType, u8 tierLevel, i64 at)
{
	ASSERT(accountUID != AccountUID::INVALID);
	if(!IsBadgeType(badgeType)) return false;
	Statement insert(db, "INSERT INTO player_badges(account_uid, badge_type, tier_level, acquired_at) SELECT ?1, ?2, ?3, ?4 WHERE EXISTS(SELECT 1 FROM players WHERE account_uid=?1) "
		"ON CONFLICT(account_uid, badge_type) DO UPDATE SET tier_level=excluded.tier_level");
	insert.BindInt(1, (u32)accountUID);
	insert.BindInt(2, badgeType);
	insert.BindInt(3, tierLevel);
	insert.BindInt(4, at);
	return insert.Step() == StepResult::DONE && db.Changes() == 1;
}

bool SqliteGameStore::SetBadge(AccountUID accountUID, u8 badgeType)
{
	ASSERT(accountUID != AccountUID::INVALID);
	if(badgeType != BADGE_TYPE_NONE) {
		Statement owned(db, "SELECT 1 FROM player_badges WHERE account_uid=?1 AND badge_type=?2");
		owned.BindInt(1, (u32)accountUID);
		owned.BindInt(2, badgeType);
		if(owned.Step() != StepResult::ROW) return false;
	}
	Statement update(db, "UPDATE players SET badge_type=?2 WHERE account_uid=?1");
	update.BindInt(1, (u32)accountUID);
	update.BindInt(2, badgeType);
	return update.Step() == StepResult::DONE && db.Changes() == 1;
}

bool SqliteGameStore::AddSkin(AccountUID accountUID, ClassType classType, SkinIndex skinIndex, i64 at)
{
	ASSERT(accountUID != AccountUID::INVALID);
	if((i32)skinIndex < 0) return false;
	Statement insert(db, "INSERT INTO player_skins(account_uid, class_type, skin_index, unlocked_at) SELECT ?1, ?2, ?3, ?4 WHERE EXISTS(SELECT 1 FROM player_masters WHERE account_uid=?1 AND class_type=?2) "
		"ON CONFLICT(account_uid, class_type, skin_index) DO NOTHING");
	insert.BindInt(1, (u32)accountUID);
	insert.BindInt(2, (i32)classType);
	insert.BindInt(3, (i32)skinIndex);
	insert.BindInt(4, at);
	return insert.Step() == StepResult::DONE && db.Changes() == 1;
}

bool SqliteGameStore::SetMasterSkin(AccountUID accountUID, ClassType classType, SkinIndex skinIndex)
{
	ASSERT(accountUID != AccountUID::INVALID);

	{
		Statement owned(db, "SELECT 1 FROM player_skins WHERE account_uid=?1 AND class_type=?2 AND skin_index=?3");
		owned.BindInt(1, (u32)accountUID);
		owned.BindInt(2, (i32)classType);
		owned.BindInt(3, (i32)skinIndex);
		if(owned.Step() != StepResult::ROW) return false;
	}

	{
		Statement master(db, "UPDATE player_masters SET skin_index=?3 WHERE account_uid=?1 AND class_type=?2");
		master.BindInt(1, (u32)accountUID);
		master.BindInt(2, (i32)classType);
		master.BindInt(3, (i32)skinIndex);
		if(master.Step() != StepResult::DONE || db.Changes() != 1) return false;
	}

	Statement leader(db, "UPDATE players SET leader_skin=?3 WHERE account_uid=?1 AND leader_class=?2");
	leader.BindInt(1, (u32)accountUID);
	leader.BindInt(2, (i32)classType);
	leader.BindInt(3, (i32)skinIndex);
	return leader.Step() == StepResult::DONE;
}

bool SqliteGameStore::SetComradeUse(AccountUID accountUID, i64 day, i32 used)
{
	ASSERT(accountUID != AccountUID::INVALID);
	if(used < 0 || used > 255) return false;
	Statement update(db, "UPDATE players SET comrade_day=?2, comrade_used=?3 WHERE account_uid=?1");
	update.BindInt(1, (u32)accountUID);
	update.BindInt(2, day);
	update.BindInt(3, used);
	return update.Step() == StepResult::DONE && db.Changes() == 1;
}

bool SqliteGameStore::SetRenamePending(AccountUID accountUID, const WideString& fromNickname, bool* outSet)
{
	*outSet = false;
	ASSERT(accountUID != AccountUID::INVALID);
	if(fromNickname.empty()) return false;
	Statement update(db, "UPDATE players SET rename_pending=1, rename_from=?2 WHERE account_uid=?1 AND rename_pending=0");
	update.BindInt(1, (u32)accountUID);
	update.BindWide(2, fromNickname.data(), (i32)fromNickname.size());
	if(update.Step() != StepResult::DONE) return false;
	*outSet = db.Changes() == 1;
	return true;
}

bool SqliteGameStore::ClearRenamePending(AccountUID accountUID)
{
	ASSERT(accountUID != AccountUID::INVALID);
	Statement update(db, "UPDATE players SET rename_pending=0, rename_from='' WHERE account_uid=?1 AND rename_pending=1");
	update.BindInt(1, (u32)accountUID);
	return update.Step() == StepResult::DONE && db.Changes() == 1;
}

bool ReadForcedRename(const char* gameDatabasePath, AccountUID accountUID, const WideString& nickname)
{
	Database game;
	if(!game.OpenReadOnly(gameDatabasePath)) return false;

	bool pending = false;
	const i32 version = game.SchemaVersion();
	if(version < GAME_DB_RENAME_VERSION) {
		LOG("WARNING(ReadForcedRename): '%s' is version %d, nickname changes need %d; start the hub once to migrate it", gameDatabasePath, version, GAME_DB_RENAME_VERSION);
	}
	else {
		Statement select(game, "SELECT 1 FROM players WHERE account_uid=?1 AND rename_pending=1 AND rename_from=?2");
		select.BindInt(1, (u32)accountUID);
		select.BindWide(2, nickname.data(), (i32)nickname.size());
		pending = select.Step() == StepResult::ROW;
	}
	game.Close();
	return pending;
}
