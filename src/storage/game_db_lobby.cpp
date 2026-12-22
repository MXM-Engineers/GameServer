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
