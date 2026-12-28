#include <common/base.h>
#include <storage/account_db.h>
#include <common/name_filter.h>
#include <storage/game_db.h>

#define CHECK(cond) do { if(!(cond)) { LOG("FAILED: %s (line %d)", #cond, __LINE__); failures++; } } while(0)

static i32 failures = 0;

static LoginOutcome Login(AccountDB& db, const wchar* name, const wchar* password, const LoginRules& rules, LoginSession* out)
{
	return db.Login(name, (i32)EA::StdC::Strlen(name), password, (i32)EA::StdC::Strlen(password), "127.0.0.1", rules, out);
}

static void TestPasswordRules()
{
	AccountDB db;
	CHECK(db.Open(":memory:"));

	LoginRules strict;
	LoginSession created;
	CHECK(Login(db, L"delta", L"hunter2", strict, &created) == LoginOutcome::SUCCESS);
	CHECK(created.created);
	CHECK(created.accountUID != AccountUID::INVALID);
	CHECK(created.instantKey != 0);

	LoginSession again;
	CHECK(Login(db, L"delta", L"hunter2", strict, &again) == LoginOutcome::SUCCESS);
	CHECK(!again.created);
	CHECK(again.accountUID == created.accountUID);
	CHECK(again.instantKey != created.instantKey);

	LoginSession caseInsensitive;
	CHECK(Login(db, L"DELTA", L"hunter2", strict, &caseInsensitive) == LoginOutcome::SUCCESS);
	CHECK(caseInsensitive.accountUID == created.accountUID);

	LoginSession refused;
	CHECK(Login(db, L"delta", L"hunter3", strict, &refused) == LoginOutcome::INCORRECT_PASSWORD);
	CHECK(refused.accountUID == AccountUID::INVALID);
	CHECK(Login(db, L"delta", L"", strict, &refused) == LoginOutcome::INCORRECT_PASSWORD);
	CHECK(Login(db, L"", L"hunter2", strict, &refused) == LoginOutcome::NOT_REGISTERED);
	CHECK(Login(db, L"two words", L"hunter2", strict, &refused) == LoginOutcome::NOT_REGISTERED);
	CHECK(Login(db, L"0123456789012345678901234567890123", L"hunter2", strict, &refused) == LoginOutcome::NOT_REGISTERED);

	LoginSession found;
	CHECK(db.FindSession(L"delta", 5, &found));
	CHECK(found.accountUID == created.accountUID);
	CHECK(found.instantKey == caseInsensitive.instantKey);
	CHECK(!db.FindSession(L"nobody", 6, &found));

	LoginSession other;
	CHECK(Login(db, L"other", L"pw", strict, &other) == LoginOutcome::SUCCESS);
	CHECK(other.accountUID != created.accountUID);

	LoginRules closed;
	closed.autoCreateAccounts = false;
	CHECK(Login(db, L"stranger", L"pw", closed, &refused) == LoginOutcome::NOT_REGISTERED);
	CHECK(Login(db, L"delta", L"hunter2", closed, &again) == LoginOutcome::SUCCESS);

	CHECK(db.SetBanned(L"delta", 5, true));
	CHECK(Login(db, L"delta", L"hunter2", strict, &refused) == LoginOutcome::BANNED);
	CHECK(db.SetBanned(L"delta", 5, false));
	CHECK(Login(db, L"delta", L"hunter2", strict, &again) == LoginOutcome::SUCCESS);

	db.Close();
}

static void TestDevRules()
{
	AccountDB db;
	CHECK(db.Open(":memory:"));

	LoginRules dev;
	dev.requirePassword = false;
	LoginRules strict;

	LoginSession first;
	CHECK(Login(db, L"test", L"", dev, &first) == LoginOutcome::SUCCESS);
	CHECK(first.created);

	LoginSession second;
	CHECK(Login(db, L"test", L"anything", dev, &second) == LoginOutcome::SUCCESS);
	CHECK(second.accountUID == first.accountUID);

	LoginSession refused;
	CHECK(Login(db, L"test", L"anything", strict, &refused) == LoginOutcome::INCORRECT_PASSWORD);

	db.Close();
}

static void TestPersistence()
{
	const char* path = "test_accounts.db";
	remove(path);
	remove("test_accounts.db-wal");
	remove("test_accounts.db-shm");

	LoginRules strict;
	LoginSession before;
	{
		AccountDB db;
		CHECK(db.Open(path));
		CHECK(db.db.SchemaVersion() == 3);
		CHECK(Login(db, L"keeper", L"pw", strict, &before) == LoginOutcome::SUCCESS);
		db.Close();
	}

	{
		AccountDB db;
		CHECK(db.Open(path));
		CHECK(db.db.SchemaVersion() == 3);
		LoginSession after;
		CHECK(Login(db, L"keeper", L"pw", strict, &after) == LoginOutcome::SUCCESS);
		CHECK(!after.created);
		CHECK(after.accountUID == before.accountUID);
		LoginSession refused;
		CHECK(Login(db, L"keeper", L"wrong", strict, &refused) == LoginOutcome::INCORRECT_PASSWORD);
		db.Close();
	}

	remove(path);
	remove("test_accounts.db-wal");
	remove("test_accounts.db-shm");
}

static void TestNicknames()
{
	AccountDB db;
	CHECK(db.Open(":memory:"));

	LoginRules strict;
	LoginSession first;
	LoginSession second;
	CHECK(Login(db, L"one", L"pw", strict, &first) == LoginOutcome::SUCCESS);
	CHECK(Login(db, L"two", L"pw", strict, &second) == LoginOutcome::SUCCESS);
	CHECK(first.nickname.empty());

	CHECK(db.CheckNickname(L"Delta", 5) == NicknameResult::OK);
	CHECK(db.CheckNickname(L"D", 1) == NicknameResult::INVALID_FORMAT);
	CHECK(db.CheckNickname(L"two words", 9) == NicknameResult::INVALID_FORMAT);
	CHECK(db.CheckNickname(L"name@host", 9) == NicknameResult::INVALID_FORMAT);
	CHECK(db.CheckNickname(L"01234567890123456", 17) == NicknameResult::INVALID_FORMAT);

	CHECK(db.SetNickname(first.accountUID, L"Delta", 5) == NicknameResult::OK);
	CHECK(db.CheckNickname(L"delta", 5) == NicknameResult::TAKEN);
	CHECK(db.SetNickname(first.accountUID, L"Delta", 5) == NicknameResult::OK);
	CHECK(db.SetNickname(second.accountUID, L"DELTA", 5) == NicknameResult::TAKEN);
	CHECK(db.SetNickname(second.accountUID, L"Ark", 3) == NicknameResult::OK);

	LoginSession again;
	CHECK(Login(db, L"one", L"pw", strict, &again) == LoginOutcome::SUCCESS);
	CHECK(again.nickname == L"Delta");

	LoginSession found;
	CHECK(db.FindSession(L"two", 3, &found));
	CHECK(found.nickname == L"Ark");
	CHECK(db.FindSessionByNickname(L"ark", 3, &found));
	CHECK(found.accountUID == second.accountUID);
	CHECK(!db.FindSessionByNickname(L"nobody", 6, &found));

	LoginRules dev;
	dev.requirePassword = false;
	dev.loginNameAsNickname = true;
	LoginSession named;
	CHECK(Login(db, L"devuser", L"", dev, &named) == LoginOutcome::SUCCESS);
	CHECK(named.nickname == L"devuser");
	LoginSession clash;
	CHECK(Login(db, L"ark", L"", dev, &clash) == LoginOutcome::SUCCESS);
	CHECK(clash.nickname.empty());

	db.Close();
}

static void TestGamePlayers()
{
	SqliteGameStore db;
	CHECK(db.Open(":memory:"));

	const ProfileSeed seed;
	PlayerProfile profile;
	CHECK(db.Begin());
	CHECK(db.LoadProfile(AccountUID(7), 1000, seed, &profile));
	CHECK(db.Commit());
	CHECK(profile.firstEntry);
	CHECK(profile.createdAt == 1000);

	CHECK(db.Begin());
	CHECK(db.LoadProfile(AccountUID(7), 2000, seed, &profile));
	CHECK(db.Commit());
	CHECK(!profile.firstEntry);
	CHECK(profile.createdAt == 1000);
	CHECK(profile.lastLoginAt == 2000);

	db.Close();
}

static void TestSessionReadOnly()
{
	const char* path = "test_sessions.db";
	remove(path);
	remove("test_sessions.db-wal");
	remove("test_sessions.db-shm");

	{
		AccountDB writer;
		CHECK(writer.Open(path));

		AccountDB reader;
		CHECK(reader.OpenReadOnly(path));

		LoginRules strict;
		LoginSession session;
		CHECK(Login(writer, L"delta", L"pw", strict, &session) == LoginOutcome::SUCCESS);

		LoginSession seen;
		CHECK(reader.FindSession(L"delta", 5, &seen));
		CHECK(seen.accountUID == session.accountUID);
		CHECK(seen.instantKey == session.instantKey);

		LoginSession next;
		CHECK(Login(writer, L"delta", L"pw", strict, &next) == LoginOutcome::SUCCESS);
		CHECK(reader.FindSession(L"delta", 5, &seen));
		CHECK(seen.instantKey == next.instantKey);

		reader.Close();
		writer.Close();
	}

	remove(path);
	remove("test_sessions.db-wal");
	remove("test_sessions.db-shm");
}

static void TestOfflineNicknameLookup()
{
	const char* path = "test_directory.db";
	remove(path);
	remove("test_directory.db-wal");
	remove("test_directory.db-shm");

	AccountDBDirectory directory;
	directory.SetPath(path);
	AccountUID uid = AccountUID::INVALID;
	WideString nickname;
	CHECK(directory.FindByNickname(L"Delta", 5, &uid, &nickname) == DirectoryLookup::FAILED);

	{
		AccountDB writer;
		CHECK(writer.Open(path));
		LoginRules strict;
		LoginSession session;
		LoginSession other;
		CHECK(Login(writer, L"one", L"pw", strict, &session) == LoginOutcome::SUCCESS);
		CHECK(Login(writer, L"two", L"pw", strict, &other) == LoginOutcome::SUCCESS);
		CHECK(writer.SetNickname(session.accountUID, L"Delta", 5) == NicknameResult::OK);
		CHECK(writer.db.Exec("DELETE FROM login_sessions"));

		LoginSession seen;
		CHECK(!writer.FindSessionByNickname(L"Delta", 5, &seen));
		CHECK(writer.FindAccountByNickname(L"delta", 5, &uid, &nickname) == DirectoryLookup::FOUND);
		CHECK(uid == session.accountUID && nickname == L"Delta");
		CHECK(writer.FindAccountByNickname(L"nobody", 6, &uid, &nickname) == DirectoryLookup::NOT_FOUND);
		CHECK(uid == AccountUID::INVALID && nickname.empty());
		CHECK(writer.FindAccountByNickname(L"x", 1, &uid, &nickname) == DirectoryLookup::NOT_FOUND);
		CHECK(writer.FindNickname(session.accountUID, &nickname) == DirectoryLookup::FOUND && nickname == L"Delta");
		CHECK(writer.FindNickname(other.accountUID, &nickname) == DirectoryLookup::NOT_FOUND);
		CHECK(writer.FindNickname(AccountUID(999), &nickname) == DirectoryLookup::NOT_FOUND);

		CHECK(directory.FindByNickname(L"DELTA", 5, &uid, &nickname) == DirectoryLookup::FOUND);
		CHECK(uid == session.accountUID && nickname == L"Delta");
		CHECK(directory.FindNickname(session.accountUID, &nickname) == DirectoryLookup::FOUND && nickname == L"Delta");
		CHECK(writer.SetNickname(other.accountUID, L"Ark", 3) == NicknameResult::OK);
		CHECK(directory.FindByNickname(L"ark", 3, &uid, &nickname) == DirectoryLookup::FOUND && uid == other.accountUID);

		directory.Close();
		writer.Close();
	}

	remove(path);
	remove("test_directory.db-wal");
	remove("test_directory.db-shm");
}

static void TestNicknameRename()
{
	AccountDB db;
	CHECK(db.Open(":memory:"));
	NameFilter filter;
	const char* words = "103 1 1 NONE\n109 2 1 NONE\n105 0 0 WORD\n";
	CHECK(filter.LoadFromText(words, (i32)strlen(words)));
	db.nameFilter = &filter;
	db.nicknameReserveSec = 7 * 86400;
	WideString old;

	LoginRules strict;
	LoginSession a, b;
	CHECK(Login(db, L"ren1", L"pw", strict, &a) == LoginOutcome::SUCCESS);
	CHECK(Login(db, L"ren2", L"pw", strict, &b) == LoginOutcome::SUCCESS);
	CHECK(db.SetNickname(a.accountUID, L"Alpha", 5) == NicknameResult::OK);
	CHECK(db.SetNickname(b.accountUID, L"Bravo", 5) == NicknameResult::OK);

	CHECK(db.CheckNickname(L"gmi", 3) == NicknameResult::BANNED_WORD);
	CHECK(db.CheckNickname(L"GMI", 3) == NicknameResult::BANNED_WORD);
	CHECK(db.CheckNickname(L"gmix", 4) == NicknameResult::OK);
	CHECK(db.CheckNickname(L"g", 1) == NicknameResult::INVALID_FORMAT);
	CHECK(db.SetNickname(b.accountUID, L"gmi", 3) == NicknameResult::BANNED_WORD);
	CHECK(db.RenameNickname(a.accountUID, L"Gmi", 3, 1000, &old) == NicknameResult::BANNED_WORD);

	CHECK(db.RenameNickname(a.accountUID, L"Alpha", 5, 1000, &old) == NicknameResult::TAKEN && old == L"Alpha");
	CHECK(db.RenameNickname(a.accountUID, L"ALPHA", 5, 1000, &old) == NicknameResult::TAKEN);
	CHECK(db.RenameNickname(a.accountUID, L"bravo", 5, 1000, &old) == NicknameResult::TAKEN);
	CHECK(db.RenameNickname(a.accountUID, L"a b", 3, 1000, &old) == NicknameResult::INVALID_FORMAT);
	CHECK(db.RenameNickname(a.accountUID, L"Golf", 4, 1000, &old) == NicknameResult::OK && old == L"Alpha");

	WideString nickname;
	AccountUID uid;
	CHECK(db.FindAccountByNickname(L"golf", 4, &uid, &nickname) == DirectoryLookup::FOUND && uid == a.accountUID && nickname == L"Golf");
	CHECK(db.FindAccountByNickname(L"Alpha", 5, &uid, &nickname) == DirectoryLookup::NOT_FOUND);

	CHECK(db.CheckNickname(L"alpha", 5, b.accountUID, 1000 + 86400) == NicknameResult::RESERVED);
	CHECK(db.CheckNickname(L"alpha", 5, a.accountUID, 1000 + 86400) == NicknameResult::OK);
	CHECK(db.CheckNickname(L"alpha", 5, b.accountUID, 1000 + 8 * 86400) == NicknameResult::OK);
	CHECK(db.RenameNickname(b.accountUID, L"Alpha", 5, 1000 + 86400, &old) == NicknameResult::RESERVED && old == L"Bravo");
	CHECK(db.RenameNickname(a.accountUID, L"Alpha", 5, 2000, &old) == NicknameResult::OK && old == L"Golf");
	CHECK(db.RenameNickname(b.accountUID, L"Golf", 4, 3000, &old) == NicknameResult::RESERVED);

	LoginSession none;
	CHECK(Login(db, L"ren3", L"pw", strict, &none) == LoginOutcome::SUCCESS);
	CHECK(db.RenameNickname(none.accountUID, L"Charlie", 7, 1000, &old) == NicknameResult::DATABASE_FAILURE);

	Statement rows(db.db, "SELECT COUNT(*) FROM nickname_history");
	CHECK(rows.Step() == StepResult::ROW && rows.ColumnInt(0) == 2);
}

static void TestNicknameFilter(const wchar* clientDataDir)
{
	AccountDB db;
	CHECK(db.Open(":memory:"));
	NameFilter filter;
	Path filterPath = clientDataDir;
	PathAppend(filterPath, L"/Design/STRING/mbaFilterName.txt");
	CHECK(filter.Load(filterPath.data()));
	db.nameFilter = &filter;
	CHECK(db.CheckNickname(L"admin", 5) == NicknameResult::BANNED_WORD);
	CHECK(db.CheckNickname(L"Masterful", 9) == NicknameResult::OK);
	LoginRules strict;
	LoginSession a;
	CHECK(Login(db, L"filt", L"pw", strict, &a) == LoginOutcome::SUCCESS);
	CHECK(db.SetNickname(a.accountUID, L"GM", 2) == NicknameResult::BANNED_WORD);
}

static void TestDirectoryRename()
{
	const char* path = "test_accounts_rename.db";
	remove(path);
	AccountDB db;
	CHECK(db.Open(path));
	LoginRules rules;
	rules.loginNameAsNickname = true;
	LoginSession a, b;
	CHECK(Login(db, L"Anna", L"pw", rules, &a) == LoginOutcome::SUCCESS);
	CHECK(Login(db, L"Bert", L"pw", rules, &b) == LoginOutcome::SUCCESS);

	AccountDBDirectory directory;
	directory.SetPath(path);
	directory.SetNicknameRules(nullptr, 100);
	CHECK(directory.CheckNickname(a.accountUID, L"Bert", 4, 1000) == NicknameResult::TAKEN);
	CHECK(directory.CheckNickname(a.accountUID, L"Clara", 5, 1000) == NicknameResult::OK);
	CHECK(directory.RenameNickname(a.accountUID, L"Bert", 4, 1000) == NicknameResult::TAKEN);
	CHECK(directory.RenameNickname(a.accountUID, L"Clara", 5, 1000) == NicknameResult::OK);
	CHECK(directory.CheckNickname(b.accountUID, L"Anna", 4, 1050) == NicknameResult::RESERVED);
	CHECK(directory.CheckNickname(b.accountUID, L"Anna", 4, 1200) == NicknameResult::OK);

	WideString nickname;
	CHECK(directory.FindNickname(a.accountUID, &nickname) == DirectoryLookup::FOUND && nickname == L"Clara");
	CHECK(NicknameErrorType(NicknameResult::RESERVED) == ErrorType::NICKNAME_PENDING);
	directory.Close();
	db.Close();
	CHECK(remove(path) == 0);
}

static void TestReadForcedRename()
{
	const char* path = "test_accounts_forced.db";
	remove(path);
	Database game;
	CHECK(game.Open(path));
	CHECK(game.Exec("CREATE TABLE players(account_uid INTEGER PRIMARY KEY); INSERT INTO players VALUES(7); PRAGMA user_version=11"));
	CHECK(!ReadForcedRename(path, AccountUID(7), L"Anna"));
	CHECK(game.Exec("ALTER TABLE players ADD COLUMN rename_pending INTEGER NOT NULL DEFAULT 0; ALTER TABLE players ADD COLUMN rename_from TEXT NOT NULL DEFAULT ''; INSERT INTO players VALUES(8, 1, 'Bert'); PRAGMA user_version=12"));
	CHECK(!ReadForcedRename(path, AccountUID(7), L"Anna"));
	CHECK(ReadForcedRename(path, AccountUID(8), L"Bert"));
	CHECK(!ReadForcedRename(path, AccountUID(8), L"Clara"));
	CHECK(!ReadForcedRename(path, AccountUID(9), L"Dora"));
	game.Close();
	CHECK(remove(path) == 0);
}

int main(int argc, char** argv)
{
	PlatformInit();
	LogInit("test_accounts.log");

	TestPasswordRules();
	TestDevRules();
	TestPersistence();
	TestNicknames();
	TestGamePlayers();
	TestSessionReadOnly();
	TestOfflineNicknameLookup();
	TestNicknameRename();
	TestDirectoryRename();
	TestReadForcedRename();

	const char* clientData = argc > 1 ? argv[1] : getenv("MXM_CLIENT_DATA");
	if(!clientData || !clientData[0]) {
		LOG("FAILED: pass the retail client's data folder (the one that holds Design/STRING/mbaFilterName.txt) as the first argument or in MXM_CLIENT_DATA");
		return 1;
	}
	Path clientDataDir;
	clientDataDir.append_convert(clientData);
	TestNicknameFilter(clientDataDir.data());

	if(failures > 0) {
		LOG("test_accounts: %d check(s) failed", failures);
		return 1;
	}
	LOG("test_accounts: all checks passed");
	return 0;
}
