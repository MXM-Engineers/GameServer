#include "account_db.h"
#include <common/platform.h>
#include <argon2.h>
#include <common/name_filter.h>
#include <time.h>

static const char* const g_AccountMigrations[] = {
	"CREATE TABLE accounts("
	"	account_uid INTEGER PRIMARY KEY AUTOINCREMENT,"
	"	login_name TEXT NOT NULL UNIQUE COLLATE NOCASE,"
	"	password_hash TEXT,"
	"	banned INTEGER NOT NULL DEFAULT 0,"
	"	created_at INTEGER NOT NULL,"
	"	last_login_at INTEGER"
	");"
	"CREATE TABLE login_sessions("
	"	account_uid INTEGER PRIMARY KEY REFERENCES accounts(account_uid),"
	"	instant_key INTEGER NOT NULL,"
	"	client_ip TEXT NOT NULL,"
	"	created_at INTEGER NOT NULL"
	");",

	"ALTER TABLE accounts ADD COLUMN nickname TEXT COLLATE NOCASE;"
	"CREATE UNIQUE INDEX accounts_nickname ON accounts(nickname);",

	"CREATE TABLE nickname_history("
	"	account_uid INTEGER NOT NULL REFERENCES accounts(account_uid),"
	"	old_nickname TEXT NOT NULL COLLATE NOCASE,"
	"	new_nickname TEXT NOT NULL COLLATE NOCASE,"
	"	changed_at INTEGER NOT NULL"
	");"
	"CREATE INDEX nickname_history_old ON nickname_history(old_nickname);"
};

enum {
	ARGON2_TIME_COST = 2,
	ARGON2_MEMORY_KIB = 19456,
	ARGON2_PARALLELISM = 1,
	ARGON2_SALT_LEN = 16,
	ARGON2_HASH_LEN = 32,
	ARGON2_ENCODED_LEN = 128
};

typedef eastl::fixed_string<char,ARGON2_ENCODED_LEN,false> PasswordHash;

static bool IsLoginNameValid(const wchar* loginName, i32 loginNameLen)
{
	if(loginNameLen < 1 || loginNameLen > AccountDB::MAX_LOGIN_NAME_LEN) return false;
	for(i32 i = 0; i < loginNameLen; i++) {
		if(loginName[i] <= 0x20 || loginName[i] == 0x7F) return false;
	}
	return true;
}

static bool IsNicknameValid(const wchar* nickname, i32 nicknameLen)
{
	return IsNicknameWellFormed(nickname, nicknameLen);
}

static void ReadNickname(Statement& st, i32 column, WideString* out)
{
	out->clear();
	if(st.ColumnIsNull(column)) return;
	i32 len = 0;
	const wchar* text = st.ColumnWide(column, &len);
	out->assign(text, len);
}

static bool HashPassword(const wchar* password, i32 passwordLen, PasswordHash* out)
{
	u8 salt[ARGON2_SALT_LEN];
	if(!PlatformRandomBytes(salt, sizeof(salt))) return false;

	char encoded[ARGON2_ENCODED_LEN];
	const i32 r = argon2id_hash_encoded(ARGON2_TIME_COST, ARGON2_MEMORY_KIB, ARGON2_PARALLELISM, password, passwordLen * sizeof(wchar), salt, sizeof(salt), ARGON2_HASH_LEN, encoded, sizeof(encoded));
	if(r != ARGON2_OK) {
		LOG("ERROR(HashPassword): %s", argon2_error_message(r));
		return false;
	}

	out->assign(encoded);
	return true;
}

static bool VerifyPassword(const char* encoded, const wchar* password, i32 passwordLen)
{
	return argon2id_verify(encoded, password, passwordLen * sizeof(wchar)) == ARGON2_OK;
}

static u32 NewInstantKey()
{
	u32 key = 0;
	while(key == 0) {
		const bool r = PlatformRandomBytes(&key, sizeof(key));
		ASSERT(r);
		key &= 0x7FFFFFFF;
	}
	return key;
}

bool AccountDB::Open(const char* path)
{
	if(!db.Open(path)) return false;
	return db.Migrate(g_AccountMigrations, ARRAY_COUNT(g_AccountMigrations));
}

bool AccountDB::OpenReadOnly(const char* path)
{
	return db.OpenReadOnly(path);
}

void AccountDB::Close()
{
	db.Close();
}

LoginOutcome AccountDB::Login(const wchar* loginName, i32 loginNameLen, const wchar* password, i32 passwordLen, const char* clientIp, const LoginRules& rules, LoginSession* out)
{
	*out = LoginSession();

	if(!IsLoginNameValid(loginName, loginNameLen)) return LoginOutcome::NOT_REGISTERED;
	if(passwordLen < 0 || passwordLen > MAX_PASSWORD_LEN) return LoginOutcome::INCORRECT_PASSWORD;
	if(rules.requirePassword && passwordLen == 0) return LoginOutcome::INCORRECT_PASSWORD;

	LOCK_MUTEX(mutex);

	const i64 now = (i64)time(nullptr);
	i64 accountUID = 0;
	bool created = false;

	WideString nickname;

	{
		Statement find(db, "SELECT account_uid, password_hash, banned, nickname FROM accounts WHERE login_name=?1");
		find.BindWide(1, loginName, loginNameLen);
		const StepResult r = find.Step();
		if(r == StepResult::FAILED) return LoginOutcome::DATABASE_FAILURE;

		if(r == StepResult::ROW) {
			accountUID = find.ColumnInt(0);
			if(find.ColumnInt(2) != 0) return LoginOutcome::BANNED;

			if(rules.requirePassword) {
				if(find.ColumnIsNull(1)) return LoginOutcome::INCORRECT_PASSWORD;
				if(!VerifyPassword(find.ColumnText(1), password, passwordLen)) return LoginOutcome::INCORRECT_PASSWORD;
			}

			ReadNickname(find, 3, &nickname);
		}
	}

	if(accountUID == 0) {
		if(!rules.autoCreateAccounts) return LoginOutcome::NOT_REGISTERED;

		PasswordHash hash;
		if(passwordLen > 0 && !HashPassword(password, passwordLen, &hash)) return LoginOutcome::DATABASE_FAILURE;

		Statement insert(db, "INSERT INTO accounts(login_name, password_hash, created_at) VALUES(?1, ?2, ?3)");
		insert.BindWide(1, loginName, loginNameLen);
		if(passwordLen > 0) insert.BindText(2, hash.c_str());
		else insert.BindNull(2);
		insert.BindInt(3, now);
		if(insert.Step() != StepResult::DONE) return LoginOutcome::DATABASE_FAILURE;

		accountUID = db.LastInsertRowID();
		created = true;
	}

	ASSERT(accountUID > 0 && accountUID <= 0xFFFFFFFFLL);
	const u32 instantKey = NewInstantKey();

	{
		Statement session(db, "INSERT OR REPLACE INTO login_sessions(account_uid, instant_key, client_ip, created_at) VALUES(?1, ?2, ?3, ?4)");
		session.BindInt(1, accountUID);
		session.BindInt(2, instantKey);
		session.BindText(3, clientIp);
		session.BindInt(4, now);
		if(session.Step() != StepResult::DONE) return LoginOutcome::DATABASE_FAILURE;
	}

	{
		Statement touch(db, "UPDATE accounts SET last_login_at=?2 WHERE account_uid=?1");
		touch.BindInt(1, accountUID);
		touch.BindInt(2, now);
		if(touch.Step() != StepResult::DONE) return LoginOutcome::DATABASE_FAILURE;
	}

	if(nickname.empty() && rules.loginNameAsNickname) {
		if(SetNicknameLocked((AccountUID)(u32)accountUID, loginName, loginNameLen) == NicknameResult::OK) {
			nickname.assign(loginName, loginNameLen);
		}
	}

	out->accountUID = (AccountUID)(u32)accountUID;
	out->instantKey = instantKey;
	out->created = created;
	out->nickname = nickname;
	return LoginOutcome::SUCCESS;
}

static bool ReadSession(Statement& find, LoginSession* out)
{
	if(find.Step() != StepResult::ROW) return false;
	out->accountUID = (AccountUID)(u32)find.ColumnInt(0);
	out->instantKey = (u32)find.ColumnInt(1);
	ReadNickname(find, 2, &out->nickname);
	return true;
}

bool AccountDB::FindSession(const wchar* loginName, i32 loginNameLen, LoginSession* out)
{
	*out = LoginSession();
	if(!IsLoginNameValid(loginName, loginNameLen)) return false;

	LOCK_MUTEX(mutex);

	Statement find(db, "SELECT a.account_uid, s.instant_key, a.nickname FROM accounts a JOIN login_sessions s ON s.account_uid=a.account_uid WHERE a.login_name=?1");
	find.BindWide(1, loginName, loginNameLen);
	return ReadSession(find, out);
}

bool AccountDB::FindSessionByNickname(const wchar* nickname, i32 nicknameLen, LoginSession* out)
{
	*out = LoginSession();
	if(!IsNicknameValid(nickname, nicknameLen)) return false;

	LOCK_MUTEX(mutex);

	Statement find(db, "SELECT a.account_uid, s.instant_key, a.nickname FROM accounts a JOIN login_sessions s ON s.account_uid=a.account_uid WHERE a.nickname=?1");
	find.BindWide(1, nickname, nicknameLen);
	return ReadSession(find, out);
}

DirectoryLookup AccountDB::FindAccountByNickname(const wchar* nickname, i32 nicknameLen, AccountUID* outUID, WideString* outNickname)
{
	*outUID = AccountUID::INVALID;
	outNickname->clear();
	if(!IsNicknameValid(nickname, nicknameLen)) return DirectoryLookup::NOT_FOUND;

	LOCK_MUTEX(mutex);

	Statement find(db, "SELECT account_uid, nickname FROM accounts WHERE nickname=?1");
	find.BindWide(1, nickname, nicknameLen);
	const StepResult r = find.Step();
	if(r == StepResult::FAILED) return DirectoryLookup::FAILED;
	if(r == StepResult::DONE) return DirectoryLookup::NOT_FOUND;
	*outUID = (AccountUID)find.ColumnInt(0);
	ReadNickname(find, 1, outNickname);
	return DirectoryLookup::FOUND;
}

DirectoryLookup AccountDB::FindNickname(AccountUID accountUID, WideString* outNickname)
{
	outNickname->clear();

	LOCK_MUTEX(mutex);

	Statement find(db, "SELECT nickname FROM accounts WHERE account_uid=?1");
	find.BindInt(1, (u32)accountUID);
	const StepResult r = find.Step();
	if(r == StepResult::FAILED) return DirectoryLookup::FAILED;
	if(r == StepResult::DONE || find.ColumnIsNull(0)) return DirectoryLookup::NOT_FOUND;
	ReadNickname(find, 0, outNickname);
	return DirectoryLookup::FOUND;
}

void AccountDBDirectory::SetPath(const char* path_)
{
	ASSERT(!open);
	path = path_;
}

void AccountDBDirectory::SetNicknameRules(const NameFilter* nameFilter, i64 nicknameReserveSec)
{
	writer.nameFilter = nameFilter;
	writer.nicknameReserveSec = nicknameReserveSec;
}

bool AccountDBDirectory::EnsureWriterOpen()
{
	if(writerOpen) return true;
	writerOpen = writer.Open(path.c_str());
	if(!writerOpen) LOG("ERROR(AccountDirectory): cannot open '%s' for writing", path.c_str());
	return writerOpen;
}

bool AccountDBDirectory::EnsureOpen()
{
	if(open) return true;
	open = accounts.OpenReadOnly(path.c_str());
	if(!open) LOG("ERROR(AccountDirectory): cannot open '%s' read-only", path.c_str());
	return open;
}

void AccountDBDirectory::Close()
{
	if(open) accounts.Close();
	open = false;
	if(writerOpen) writer.Close();
	writerOpen = false;
}

DirectoryLookup AccountDBDirectory::FindByNickname(const wchar* nickname, i32 nicknameLen, AccountUID* outUID, WideString* outNickname)
{
	*outUID = AccountUID::INVALID;
	outNickname->clear();
	if(!EnsureOpen()) return DirectoryLookup::FAILED;
	return accounts.FindAccountByNickname(nickname, nicknameLen, outUID, outNickname);
}

DirectoryLookup AccountDBDirectory::FindNickname(AccountUID accountUID, WideString* outNickname)
{
	outNickname->clear();
	if(!EnsureOpen()) return DirectoryLookup::FAILED;
	return accounts.FindNickname(accountUID, outNickname);
}

NicknameResult AccountDBDirectory::CheckNickname(AccountUID requester, const wchar* nickname, i32 nicknameLen, i64 now)
{
	if(!EnsureWriterOpen()) return NicknameResult::DATABASE_FAILURE;
	return writer.CheckNickname(nickname, nicknameLen, requester, now);
}

NicknameResult AccountDBDirectory::RenameNickname(AccountUID accountUID, const wchar* nickname, i32 nicknameLen, i64 now)
{
	if(!EnsureWriterOpen()) return NicknameResult::DATABASE_FAILURE;
	WideString previous;
	return writer.RenameNickname(accountUID, nickname, nicknameLen, now, &previous);
}

ErrorType NicknameErrorType(NicknameResult result)
{
	switch(result) {
		case NicknameResult::OK: return ErrorType::SUCCESS;
		case NicknameResult::INVALID_FORMAT: return ErrorType::NICKNAME_USES_INVALID_FORMAT;
		case NicknameResult::TAKEN: return ErrorType::NICKNAME_OVERLAP;
		case NicknameResult::BANNED_WORD: return ErrorType::NICKNAME_INCLUDES_BANNED_WORD;
		case NicknameResult::RESERVED: return ErrorType::NICKNAME_PENDING;
		case NicknameResult::DATABASE_FAILURE: break;
	}
	return ErrorType::NICKNAME_SYSTEM_ERROR;
}

bool AccountDB::SetBanned(const wchar* loginName, i32 loginNameLen, bool banned)
{
	if(!IsLoginNameValid(loginName, loginNameLen)) return false;

	LOCK_MUTEX(mutex);

	Statement update(db, "UPDATE accounts SET banned=?2 WHERE login_name=?1");
	update.BindWide(1, loginName, loginNameLen);
	update.BindInt(2, banned ? 1 : 0);
	return update.Step() == StepResult::DONE;
}

NicknameResult AccountDB::NicknameRulesLocked(AccountUID requester, const wchar* nickname, i32 nicknameLen, i64 now)
{
	if(!IsNicknameValid(nickname, nicknameLen)) return NicknameResult::INVALID_FORMAT;
	if(nameFilter && nameFilter->Contains(nickname, nicknameLen)) return NicknameResult::BANNED_WORD;

	{
		Statement find(db, "SELECT 1 FROM accounts WHERE nickname=?1 AND account_uid!=?2");
		find.BindWide(1, nickname, nicknameLen);
		find.BindInt(2, (u32)requester);
		const StepResult r = find.Step();
		if(r == StepResult::FAILED) return NicknameResult::DATABASE_FAILURE;
		if(r == StepResult::ROW) return NicknameResult::TAKEN;
	}

	Statement reserved(db, "SELECT 1 FROM nickname_history WHERE old_nickname=?1 AND account_uid!=?2 AND changed_at>?3");
	reserved.BindWide(1, nickname, nicknameLen);
	reserved.BindInt(2, (u32)requester);
	reserved.BindInt(3, now - nicknameReserveSec);
	const StepResult r = reserved.Step();
	if(r == StepResult::FAILED) return NicknameResult::DATABASE_FAILURE;
	return r == StepResult::ROW ? NicknameResult::RESERVED : NicknameResult::OK;
}

NicknameResult AccountDB::CheckNickname(const wchar* nickname, i32 nicknameLen, AccountUID requester, i64 now)
{
	LOCK_MUTEX(mutex);
	return NicknameRulesLocked(requester, nickname, nicknameLen, now != 0 ? now : (i64)time(nullptr));
}

NicknameResult AccountDB::SetNickname(AccountUID accountUID, const wchar* nickname, i32 nicknameLen)
{
	LOCK_MUTEX(mutex);
	return SetNicknameLocked(accountUID, nickname, nicknameLen);
}

NicknameResult AccountDB::SetNicknameLocked(AccountUID accountUID, const wchar* nickname, i32 nicknameLen)
{
	ASSERT(accountUID != AccountUID::INVALID);
	const NicknameResult rules = NicknameRulesLocked(accountUID, nickname, nicknameLen, (i64)time(nullptr));
	if(rules != NicknameResult::OK) return rules;

	Statement update(db, "UPDATE accounts SET nickname=?2 WHERE account_uid=?1");
	update.BindInt(1, (u32)accountUID);
	update.BindWide(2, nickname, nicknameLen);
	if(update.Step() != StepResult::DONE) return NicknameResult::DATABASE_FAILURE;
	if(db.Changes() != 1) return NicknameResult::DATABASE_FAILURE;
	return NicknameResult::OK;
}

NicknameResult AccountDB::RenameNickname(AccountUID accountUID, const wchar* nickname, i32 nicknameLen, i64 now, WideString* outOld)
{
	ASSERT(accountUID != AccountUID::INVALID);
	LOCK_MUTEX(mutex);
	outOld->clear();

	{
		Statement current(db, "SELECT nickname FROM accounts WHERE account_uid=?1");
		current.BindInt(1, (u32)accountUID);
		const StepResult r = current.Step();
		if(r == StepResult::FAILED) return NicknameResult::DATABASE_FAILURE;
		if(r != StepResult::ROW) return NicknameResult::DATABASE_FAILURE;
		ReadNickname(current, 0, outOld);
	}
	if(outOld->empty()) return NicknameResult::DATABASE_FAILURE;
	if(SameNickname(outOld->data(), (i32)outOld->size(), nickname, nicknameLen)) return NicknameResult::TAKEN;

	const NicknameResult rules = NicknameRulesLocked(accountUID, nickname, nicknameLen, now);
	if(rules != NicknameResult::OK) return rules;

	if(!db.Exec("BEGIN IMMEDIATE")) return NicknameResult::DATABASE_FAILURE;
	Statement update(db, "UPDATE accounts SET nickname=?2 WHERE account_uid=?1");
	update.BindInt(1, (u32)accountUID);
	update.BindWide(2, nickname, nicknameLen);
	Statement history(db, "INSERT INTO nickname_history(account_uid, old_nickname, new_nickname, changed_at) VALUES(?1, ?2, ?3, ?4)");
	history.BindInt(1, (u32)accountUID);
	history.BindWide(2, outOld->data(), (i32)outOld->size());
	history.BindWide(3, nickname, nicknameLen);
	history.BindInt(4, now);
	if(update.Step() != StepResult::DONE || db.Changes() != 1 || history.Step() != StepResult::DONE || !db.Exec("COMMIT")) {
		db.Exec("ROLLBACK");
		return NicknameResult::DATABASE_FAILURE;
	}
	return NicknameResult::OK;
}
