#include "game_db.h"

static void ReadPeerColumns(Statement& st, i32 first, SocialPeer* out)
{
	*out = SocialPeer();
	out->leaderClass = st.ColumnIsNull(first) ? ClassType::NONE : (ClassType)st.ColumnInt(first);
	out->lastLogoutAt = st.ColumnIsNull(first + 1) ? 0 : st.ColumnInt(first + 1);
	if(!st.ColumnIsNull(first + 3)) out->accountLevel = (i32)st.ColumnInt(first + 3);
	if(st.ColumnIsNull(first + 2)) return;
	i32 len = 0;
	const wchar* msg = st.ColumnWide(first + 2, &len);
	if(msg && len > 0) out->statusMessage.assign(msg, len);
}

bool SqliteGameStore::LoadSocial(AccountUID accountUID, PlayerProfile* out)
{
	out->friends.clear();

	{
		Statement select(db, "SELECT f.friend_uid, f.is_favorite, f.is_comrade, f.added_at, p.leader_class, p.last_logout_at, p.status_message, p.account_level "
			"FROM friendships f LEFT JOIN players p ON p.account_uid=f.friend_uid WHERE f.owner_uid=?1 ORDER BY f.added_at, f.friend_uid");
		select.BindInt(1, (u32)accountUID);
		StepResult r;
		while((r = select.Step()) == StepResult::ROW) {
			ProfileFriend entry;
			entry.accountUID = (AccountUID)select.ColumnInt(0);
			entry.favorite = select.ColumnInt(1) != 0;
			entry.comrade = select.ColumnInt(2) != 0;
			entry.addedAt = select.ColumnInt(3);
			ReadPeerColumns(select, 4, &entry.peer);
			out->friends.push_back(entry);
		}
		if(r != StepResult::DONE) return false;
	}

	return LoadContacts("SELECT r.from_uid, r.created_at, p.leader_class, p.last_logout_at, p.status_message, p.account_level "
			"FROM friend_requests r LEFT JOIN players p ON p.account_uid=r.from_uid WHERE r.to_uid=?1 ORDER BY r.created_at, r.from_uid", accountUID, &out->requestsIn) &&
		LoadContacts("SELECT r.to_uid, r.created_at, p.leader_class, p.last_logout_at, p.status_message, p.account_level "
			"FROM friend_requests r LEFT JOIN players p ON p.account_uid=r.to_uid WHERE r.from_uid=?1 ORDER BY r.created_at, r.to_uid", accountUID, &out->requestsOut) &&
		LoadContacts("SELECT b.blocked_uid, b.created_at, p.leader_class, p.last_logout_at, p.status_message, p.account_level "
			"FROM blocks b LEFT JOIN players p ON p.account_uid=b.blocked_uid WHERE b.owner_uid=?1 ORDER BY b.created_at, b.blocked_uid", accountUID, &out->blocks);
}

bool SqliteGameStore::LoadContacts(const char* sql, AccountUID accountUID, eastl::vector<ProfileContact>* out)
{
	out->clear();
	Statement select(db, sql);
	select.BindInt(1, (u32)accountUID);
	StepResult r;
	while((r = select.Step()) == StepResult::ROW) {
		ProfileContact entry;
		entry.accountUID = (AccountUID)select.ColumnInt(0);
		entry.at = select.ColumnInt(1);
		ReadPeerColumns(select, 2, &entry.peer);
		out->push_back(entry);
	}
	return r == StepResult::DONE;
}

bool SqliteGameStore::PairExists(const char* sql, AccountUID a, AccountUID b, bool* out)
{
	Statement select(db, sql);
	select.BindInt(1, (u32)a);
	select.BindInt(2, (u32)b);
	const StepResult r = select.Step();
	if(r == StepResult::FAILED) return false;
	*out = r == StepResult::ROW;
	return true;
}

bool SqliteGameStore::CountFor(const char* sql, AccountUID accountUID, i64* out)
{
	Statement select(db, sql);
	select.BindInt(1, (u32)accountUID);
	if(select.Step() != StepResult::ROW) return false;
	*out = select.ColumnInt(0);
	return true;
}

static const char* SQL_FRIEND_EXISTS = "SELECT 1 FROM friendships WHERE owner_uid=?1 AND friend_uid=?2";
static const char* SQL_REQUEST_EXISTS = "SELECT 1 FROM friend_requests WHERE from_uid=?1 AND to_uid=?2";
static const char* SQL_BLOCK_EXISTS = "SELECT 1 FROM blocks WHERE owner_uid=?1 AND blocked_uid=?2";
static const char* SQL_BLOCK_EITHER = "SELECT 1 FROM blocks WHERE (owner_uid=?1 AND blocked_uid=?2) OR (owner_uid=?2 AND blocked_uid=?1)";
static const char* SQL_COUNT_FRIENDS = "SELECT COUNT(*) FROM friendships WHERE owner_uid=?1";
static const char* SQL_COUNT_REQUESTS_TO = "SELECT COUNT(*) FROM friend_requests WHERE to_uid=?1";
static const char* SQL_COUNT_BLOCKS = "SELECT COUNT(*) FROM blocks WHERE owner_uid=?1";

bool SqliteGameStore::ReadPeer(AccountUID accountUID, SocialPeer* out)
{
	*out = SocialPeer();
	Statement select(db, "SELECT leader_class, last_logout_at, status_message, account_level FROM players WHERE account_uid=?1");
	select.BindInt(1, (u32)accountUID);
	const StepResult r = select.Step();
	if(r == StepResult::FAILED) return false;
	if(r == StepResult::ROW) ReadPeerColumns(select, 0, out);
	return true;
}

bool SqliteGameStore::AddFriendRequest(AccountUID from, AccountUID to, i64 at, const SocialLimits& limits, ErrorType* out)
{
	ASSERT(from != AccountUID::INVALID && to != AccountUID::INVALID);
	*out = ErrorType::FRIEND_REQUEST_DB_ERROR;

	if(from == to) {
		*out = ErrorType::FRIEND_REQUEST_YOURSELF;
		return true;
	}

	bool found = false;
	if(!PairExists(SQL_FRIEND_EXISTS, from, to, &found)) return false;
	if(found) {
		*out = ErrorType::FRIEND_REQUEST_ALREADY_FRIEND;
		return true;
	}

	if(!PairExists(SQL_BLOCK_EITHER, from, to, &found)) return false;
	if(found) {
		*out = ErrorType::FRIEND_REQUEST_ALREADY_BLOCKED;
		return true;
	}

	bool sent = false, received = false;
	if(!PairExists(SQL_REQUEST_EXISTS, from, to, &sent)) return false;
	if(!PairExists(SQL_REQUEST_EXISTS, to, from, &received)) return false;
	if(sent || received) {
		*out = ErrorType::FRIEND_REQUEST_ALREADY_SENT;
		return true;
	}

	i64 count = 0;
	if(!CountFor(SQL_COUNT_FRIENDS, from, &count)) return false;
	if(count >= limits.maxFriends) {
		*out = ErrorType::FRIEND_RESPONSE_MY_LIST_IS_FULL;
		return true;
	}

	if(!CountFor(SQL_COUNT_REQUESTS_TO, to, &count)) return false;
	if(count >= limits.maxPendingRequests) {
		*out = ErrorType::FRIEND_REQUEST_OVERFLOW;
		return true;
	}

	Statement insert(db, "INSERT INTO friend_requests(from_uid, to_uid, created_at) VALUES(?1, ?2, ?3)");
	insert.BindInt(1, (u32)from);
	insert.BindInt(2, (u32)to);
	insert.BindInt(3, at);
	if(insert.Step() != StepResult::DONE) return false;

	*out = ErrorType::SUCCESS;
	return true;
}

bool SqliteGameStore::RespondFriendRequest(AccountUID accountUID, AccountUID requester, bool accept, i64 at, const SocialLimits& limits, ErrorType* out)
{
	ASSERT(accountUID != AccountUID::INVALID && requester != AccountUID::INVALID);
	*out = ErrorType::FRIEND_RESPONSE_DB_ERROR;

	bool found = false;
	if(!PairExists(SQL_REQUEST_EXISTS, requester, accountUID, &found)) return false;
	if(!found) {
		*out = ErrorType::FRIEND_RESPONSE_NOT_FOUND;
		return true;
	}

	if(accept) {
		if(!PairExists(SQL_BLOCK_EITHER, accountUID, requester, &found)) return false;
		if(found) {
			*out = ErrorType::FRIEND_RESPONSE_ALREADY_BLOCKED;
			return true;
		}

		i64 count = 0;
		if(!CountFor(SQL_COUNT_FRIENDS, accountUID, &count)) return false;
		if(count >= limits.maxFriends) {
			*out = ErrorType::FRIEND_RESPONSE_MY_LIST_IS_FULL;
			return true;
		}
		if(!CountFor(SQL_COUNT_FRIENDS, requester, &count)) return false;
		if(count >= limits.maxFriends) {
			*out = ErrorType::FRIEND_RESPONSE_TARGET_LIST_IS_FULL;
			return true;
		}

		const AccountUID pair[2][2] = { { accountUID, requester }, { requester, accountUID } };
		for(i32 i = 0; i < 2; i++) {
			Statement insert(db, "INSERT INTO friendships(owner_uid, friend_uid, added_at) VALUES(?1, ?2, ?3)");
			insert.BindInt(1, (u32)pair[i][0]);
			insert.BindInt(2, (u32)pair[i][1]);
			insert.BindInt(3, at);
			if(insert.Step() != StepResult::DONE) return false;
		}
	}

	Statement remove(db, "DELETE FROM friend_requests WHERE (from_uid=?1 AND to_uid=?2) OR (from_uid=?2 AND to_uid=?1)");
	remove.BindInt(1, (u32)requester);
	remove.BindInt(2, (u32)accountUID);
	if(remove.Step() != StepResult::DONE || db.Changes() < 1) return false;

	*out = ErrorType::SUCCESS;
	return true;
}

bool SqliteGameStore::RemoveFriend(AccountUID accountUID, AccountUID friendUID, ErrorType* out)
{
	ASSERT(accountUID != AccountUID::INVALID && friendUID != AccountUID::INVALID);
	*out = ErrorType::FRIEND_REMOVE_DB_ERROR;

	bool found = false;
	if(!PairExists(SQL_FRIEND_EXISTS, accountUID, friendUID, &found)) return false;
	if(!found) {
		*out = ErrorType::FRIEND_REMOVE_NOT_FOUND;
		return true;
	}

	Statement remove(db, "DELETE FROM friendships WHERE (owner_uid=?1 AND friend_uid=?2) OR (owner_uid=?2 AND friend_uid=?1)");
	remove.BindInt(1, (u32)accountUID);
	remove.BindInt(2, (u32)friendUID);
	if(remove.Step() != StepResult::DONE || db.Changes() < 1) return false;

	*out = ErrorType::SUCCESS;
	return true;
}

bool SqliteGameStore::SetFriendFlag(AccountUID accountUID, AccountUID friendUID, FriendFlag flag, bool on, ErrorType* out)
{
	ASSERT(accountUID != AccountUID::INVALID && friendUID != AccountUID::INVALID);
	const bool comrade = flag == FriendFlag::COMRADE;
	*out = comrade ? ErrorType::FRIEND_COMRADE_DB_ERROR : ErrorType::FRIEND_FAVORITE_DB_ERROR;

	if(accountUID == friendUID) {
		*out = comrade ? ErrorType::FRIEND_COMRADE_YOURSELF : ErrorType::FRIEND_FAVORITE_PARAMETER;
		return true;
	}

	Statement update(db, comrade ?
		"UPDATE friendships SET is_comrade=?3 WHERE owner_uid=?1 AND friend_uid=?2" :
		"UPDATE friendships SET is_favorite=?3 WHERE owner_uid=?1 AND friend_uid=?2");
	update.BindInt(1, (u32)accountUID);
	update.BindInt(2, (u32)friendUID);
	update.BindInt(3, on ? 1 : 0);
	if(update.Step() != StepResult::DONE) return false;
	if(db.Changes() != 1) {
		*out = comrade ? ErrorType::FRIEND_COMRADE_NOT_FRIEND : ErrorType::FRIEND_FAVORITE_NOT_FOUND;
		return true;
	}

	*out = ErrorType::SUCCESS;
	return true;
}

bool SqliteGameStore::AddBlock(AccountUID accountUID, AccountUID blockedUID, i64 at, const SocialLimits& limits, ErrorType* out)
{
	ASSERT(accountUID != AccountUID::INVALID && blockedUID != AccountUID::INVALID);
	*out = ErrorType::BLOCK_USER_DB_ERROR;

	if(accountUID == blockedUID) {
		*out = ErrorType::BLOCK_USER_YOURSELF;
		return true;
	}

	bool found = false;
	if(!PairExists(SQL_BLOCK_EXISTS, accountUID, blockedUID, &found)) return false;
	if(found) {
		*out = ErrorType::BLOCK_USER_ALREADY_BLOCKED;
		return true;
	}

	if(!PairExists(SQL_REQUEST_EXISTS, accountUID, blockedUID, &found)) return false;
	if(found) {
		*out = ErrorType::BLOCK_USER_FRIEND_REQUESTED;
		return true;
	}

	i64 count = 0;
	if(!CountFor(SQL_COUNT_BLOCKS, accountUID, &count)) return false;
	if(count >= limits.maxBlocks) {
		*out = ErrorType::BLOCK_USER_MAX_LIMIT;
		return true;
	}

	{
		Statement insert(db, "INSERT INTO blocks(owner_uid, blocked_uid, created_at) VALUES(?1, ?2, ?3)");
		insert.BindInt(1, (u32)accountUID);
		insert.BindInt(2, (u32)blockedUID);
		insert.BindInt(3, at);
		if(insert.Step() != StepResult::DONE) return false;
	}

	Statement remove(db, "DELETE FROM friend_requests WHERE from_uid=?1 AND to_uid=?2");
	remove.BindInt(1, (u32)blockedUID);
	remove.BindInt(2, (u32)accountUID);
	if(remove.Step() != StepResult::DONE) return false;

	Statement unfriend(db, "DELETE FROM friendships WHERE (owner_uid=?1 AND friend_uid=?2) OR (owner_uid=?2 AND friend_uid=?1)");
	unfriend.BindInt(1, (u32)accountUID);
	unfriend.BindInt(2, (u32)blockedUID);
	if(unfriend.Step() != StepResult::DONE) return false;

	*out = ErrorType::SUCCESS;
	return true;
}

bool SqliteGameStore::RemoveBlock(AccountUID accountUID, AccountUID blockedUID, ErrorType* out)
{
	ASSERT(accountUID != AccountUID::INVALID && blockedUID != AccountUID::INVALID);
	*out = ErrorType::BLOCK_USER_DB_ERROR;

	Statement remove(db, "DELETE FROM blocks WHERE owner_uid=?1 AND blocked_uid=?2");
	remove.BindInt(1, (u32)accountUID);
	remove.BindInt(2, (u32)blockedUID);
	if(remove.Step() != StepResult::DONE) return false;

	*out = db.Changes() == 1 ? ErrorType::SUCCESS : ErrorType::BLOCK_USER_NOT_BLOCKED;
	return true;
}

bool SqliteGameStore::IsBlocked(AccountUID owner, AccountUID other, bool* out)
{
	*out = false;
	return PairExists(SQL_BLOCK_EXISTS, owner, other, out);
}
