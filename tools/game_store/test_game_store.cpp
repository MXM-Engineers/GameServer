#include <common/base.h>
#include <storage/game_store.h>
#include <storage/game_db.h>
#include <mxm/item_content.h>
#include <servers/hub/shop.h>
#include <servers/hub/mail.h>
#include <servers/hub/level.h>
#include <servers/hub/guild.h>
#include <servers/hub/guild_rank.h>
#include <servers/hub/master_unlock.h>
#include <servers/hub/title.h>
#include <servers/hub/skin.h>
#include <EASTL/vector.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(cond) do { if(!(cond)) { LOG("FAILED: %s (line %d)", #cond, __LINE__); failures++; } } while(0)

static i32 failures = 0;

static GameStoreOptions TestOptions()
{
	GameStoreOptions options;
	options.assertOnFailure = false;
	return options;
}

static bool WaitLoaded(GameStore& store, ProfileLoaded* out)
{
	GameStore::LoadedList list;
	for(i32 i = 0; i < 5000; i++) {
		store.TransferLoaded(&list);
		if(!list.empty()) {
			ASSERT(list.size() == 1);
			*out = list[0];
			return true;
		}
		EA::Thread::ThreadSleep(1);
	}
	return false;
}

static bool CreatePlayer(GameStoreBackend& backend, AccountUID accountUID)
{
	PlayerProfile ignored;
	return backend.LoadProfile(accountUID, 1000, ProfileSeed(), &ignored);
}

static void RemoveDatabase(const char* path)
{
	remove(path);
	remove(FMT("%s-wal", path));
	remove(FMT("%s-shm", path));
}

static void TestJobsRunInOrder()
{
	SqliteGameStore backend;
	GameStore store;
	CHECK(store.Start(&backend, ":memory:", TestOptions()));

	eastl::vector<i32> order;
	for(i32 i = 0; i < 200; i++) {
		store.QueueWrite("Order", [&order, i](GameStoreBackend&) {
			order.push_back(i);
			return true;
		});
	}
	store.Shutdown();

	CHECK(order.size() == 200);
	for(i32 i = 0; i < (i32)order.size(); i++) {
		CHECK(order[i] == i);
	}
	CHECK(store.FailedJobCount() == 0);
}

static void TestLoadSeesEarlierWrites()
{
	SqliteGameStore backend;
	GameStore store;
	CHECK(store.Start(&backend, ":memory:", TestOptions()));

	store.QueueWrite("Slow", [](GameStoreBackend& b) {
		EA::Thread::ThreadSleep(50);
		return CreatePlayer(b, AccountUID(5));
	});
	store.QueueLoadProfile(42, AccountUID(5));

	ProfileLoaded loaded;
	CHECK(WaitLoaded(store, &loaded));
	CHECK(loaded.tag == 42);
	CHECK(loaded.profile.accountUID == AccountUID(5));
	CHECK(!loaded.profile.firstEntry);
	CHECK(loaded.profile.createdAt == 1000);
	CHECK(loaded.profile.lastLoginAt > 1000);

	store.QueueLoadProfile(43, AccountUID(6));
	CHECK(WaitLoaded(store, &loaded));
	CHECK(loaded.tag == 43);
	CHECK(loaded.profile.firstEntry);

	store.Shutdown();
}

static void TestFailedJobRollsBack()
{
	SqliteGameStore backend;
	GameStore store;
	CHECK(store.Start(&backend, ":memory:", TestOptions()));

	store.QueueWrite("Fails", [](GameStoreBackend& b) {
		const bool created = CreatePlayer(b, AccountUID(9));
		ASSERT(created);
		return false;
	});
	store.QueueLoadProfile(1, AccountUID(9));

	ProfileLoaded loaded;
	CHECK(WaitLoaded(store, &loaded));
	CHECK(loaded.profile.firstEntry);
	CHECK(loaded.profile.createdAt != 1000);
	CHECK(store.FailedJobCount() == 1);

	store.QueueWrite("AfterFailure", [](GameStoreBackend& b) {
		return CreatePlayer(b, AccountUID(10));
	});
	store.Shutdown();
	CHECK(store.FailedJobCount() == 1);
}

static void TestShutdownDrains()
{
	const char* path = "test_game_store.db";
	RemoveDatabase(path);

	{
		SqliteGameStore backend;
		GameStore store;
		CHECK(store.Start(&backend, path, TestOptions()));

		i32 ran = 0;
		store.QueueWrite("Slow", [&ran](GameStoreBackend&) {
			EA::Thread::ThreadSleep(50);
			ran++;
			return true;
		});
		for(i32 i = 1; i <= 50; i++) {
			store.QueueWrite("Create", [&ran, i](GameStoreBackend& b) {
				ran++;
				return CreatePlayer(b, AccountUID(i));
			});
		}
		store.QueueLoadProfile(7, AccountUID(50));
		store.Shutdown();

		CHECK(ran == 51);

		GameStore::LoadedList list;
		store.TransferLoaded(&list);
		CHECK(list.size() == 1);
		CHECK(list.size() == 1 && list[0].tag == 7 && !list[0].profile.firstEntry);
	}

	{
		SqliteGameStore reopened;
		CHECK(reopened.Open(path));
		for(i32 i = 1; i <= 50; i++) {
			PlayerProfile profile;
			CHECK(reopened.Begin());
			CHECK(reopened.LoadProfile(AccountUID(i), 3000, ProfileSeed(), &profile));
			CHECK(reopened.Commit());
			CHECK(!profile.firstEntry);
			CHECK(profile.createdAt == 1000);
		}
		reopened.Close();
	}

	RemoveDatabase(path);
}

static void TestRestartAfterShutdown()
{
	SqliteGameStore backend;
	GameStore store;
	CHECK(store.Start(&backend, ":memory:", TestOptions()));
	store.Shutdown();
	CHECK(store.Start(&backend, ":memory:", TestOptions()));
	store.QueueLoadProfile(3, AccountUID(3));
	store.Shutdown();

	GameStore::LoadedList list;
	store.TransferLoaded(&list);
	CHECK(list.size() == 1);
}

static ProfileSeed RetailSeed()
{
	ProfileSeed seed;
	seed.leaderClass = ClassType::LAUNCHER;
	seed.masters.push_back(ClassType::LAUNCHER);
	seed.masters.push_back(ClassType::ASSASSIN);
	seed.skins.push_back(ProfileSeed::Skin{ ClassType::LAUNCHER, SkinIndex::DEFAULT });
	seed.skins.push_back(ProfileSeed::Skin{ ClassType::ASSASSIN, SkinIndex::DEFAULT });
	seed.gold = 1000;
	seed.ccoin = 30;
	seed.items.push_back(ProfileSeed::Item{ (ItemDocIndex)132199998, 1, 723002202, 0 });
	seed.items.push_back(ProfileSeed::Item{ (ItemDocIndex)132199998, 1, 723002202, 0 });
	return seed;
}

static ProfileSeed DevSeed()
{
	ProfileSeed seed;
	seed.dev = true;
	seed.leaderClass = ClassType::LAUNCHER;
	for(i32 c = 1; c <= 40; c++) {
		seed.masters.push_back((ClassType)c);
		for(i32 s = 0; s < 3; s++) {
			seed.skins.push_back(ProfileSeed::Skin{ (ClassType)c, (SkinIndex)s });
		}
	}
	return seed;
}

static bool LoadIn(SqliteGameStore& backend, AccountUID accountUID, const ProfileSeed& seed, PlayerProfile* out)
{
	if(!backend.Begin()) return false;
	if(!backend.LoadProfile(accountUID, 2000, seed, out)) {
		backend.Rollback();
		return false;
	}
	return backend.Commit();
}

static bool SetLeaderIn(SqliteGameStore& backend, AccountUID accountUID, ClassType classType, SkinIndex skinIndex)
{
	if(!backend.Begin()) return false;
	if(!backend.SetLeader(accountUID, classType, skinIndex)) {
		backend.Rollback();
		return false;
	}
	return backend.Commit();
}

static void TestRetailSeed()
{
	SqliteGameStore backend;
	CHECK(backend.Open(":memory:"));

	PlayerProfile profile;
	CHECK(LoadIn(backend, AccountUID(1), RetailSeed(), &profile));
	CHECK(profile.firstEntry);
	CHECK(profile.leaderClass == ClassType::LAUNCHER);
	CHECK(profile.leaderSkin == SkinIndex::DEFAULT);
	CHECK(profile.masters.size() == 2);
	CHECK(profile.skins.size() == 2);
	CHECK(profile.FindMaster(ClassType::LAUNCHER) && profile.FindMaster(ClassType::ASSASSIN));
	CHECK(!profile.FindMaster(ClassType::STRIKER));
	CHECK(profile.OwnsSkin(ClassType::ASSASSIN, SkinIndex::DEFAULT));
	CHECK(!profile.OwnsSkin(ClassType::ASSASSIN, (SkinIndex)1));

	PlayerProfile again;
	CHECK(LoadIn(backend, AccountUID(1), DevSeed(), &again));
	CHECK(!again.firstEntry);
	CHECK(again.masters.size() == 2);
	CHECK(again.skins.size() == 2);

	backend.Close();
}

static void TestDevSeed()
{
	SqliteGameStore backend;
	CHECK(backend.Open(":memory:"));

	PlayerProfile profile;
	CHECK(LoadIn(backend, AccountUID(2), DevSeed(), &profile));
	CHECK(profile.masters.size() == 40);
	CHECK(profile.skins.size() == 120);
	CHECK(profile.leaderClass == ClassType::LAUNCHER);
	CHECK(profile.OwnsSkin((ClassType)17, (SkinIndex)2));

	backend.Close();
}

static void TestExistingPlayerWithoutMastersIsSeeded()
{
	SqliteGameStore backend;
	CHECK(backend.Open(":memory:"));

	PlayerProfile profile;
	CHECK(LoadIn(backend, AccountUID(3), ProfileSeed(), &profile));
	CHECK(profile.firstEntry);
	CHECK(profile.masters.empty());
	CHECK(profile.leaderClass == ClassType::NONE);

	CHECK(LoadIn(backend, AccountUID(3), RetailSeed(), &profile));
	CHECK(!profile.firstEntry);
	CHECK(profile.masters.size() == 2);
	CHECK(profile.leaderClass == ClassType::LAUNCHER);

	backend.Close();
}

static void TestSetLeaderAndRefuseUnowned()
{
	SqliteGameStore backend;
	CHECK(backend.Open(":memory:"));

	ProfileSeed seed = RetailSeed();
	seed.skins.push_back(ProfileSeed::Skin{ ClassType::ASSASSIN, (SkinIndex)4 });

	PlayerProfile profile;
	CHECK(LoadIn(backend, AccountUID(4), seed, &profile));

	CHECK(SetLeaderIn(backend, AccountUID(4), ClassType::ASSASSIN, (SkinIndex)4));
	CHECK(!SetLeaderIn(backend, AccountUID(4), ClassType::STRIKER, SkinIndex::DEFAULT));
	CHECK(!SetLeaderIn(backend, AccountUID(4), ClassType::LAUNCHER, (SkinIndex)4));
	CHECK(!SetLeaderIn(backend, AccountUID(5), ClassType::ASSASSIN, SkinIndex::DEFAULT));

	CHECK(LoadIn(backend, AccountUID(4), seed, &profile));
	CHECK(profile.leaderClass == ClassType::ASSASSIN);
	CHECK(profile.leaderSkin == (SkinIndex)4);
	const ProfileMaster* assassin = profile.FindMaster(ClassType::ASSASSIN);
	CHECK(assassin && assassin->skinIndex == (SkinIndex)4);
	const ProfileMaster* launcher = profile.FindMaster(ClassType::LAUNCHER);
	CHECK(launcher && launcher->skinIndex == SkinIndex::DEFAULT);

	backend.Close();
}

static void TestLeaderSurvivesRestart()
{
	const char* path = "test_game_store_leader.db";
	RemoveDatabase(path);

	GameStoreOptions options = TestOptions();
	options.seed = RetailSeed();

	{
		SqliteGameStore backend;
		GameStore store;
		CHECK(store.Start(&backend, path, options));
		store.QueueLoadProfile(1, AccountUID(8));
		ProfileLoaded loaded;
		CHECK(WaitLoaded(store, &loaded));
		CHECK(loaded.profile.leaderClass == ClassType::LAUNCHER);
		CHECK(loaded.profile.masters.size() == 2);

		store.QueueWrite("SetLeader", [](GameStoreBackend& b) {
			return b.SetLeader(AccountUID(8), ClassType::ASSASSIN, SkinIndex::DEFAULT);
		});
		store.QueueWrite("SetLeaderUnowned", [](GameStoreBackend& b) {
			return b.SetLeader(AccountUID(8), ClassType::STRIKER, SkinIndex::DEFAULT);
		});
		store.Shutdown();
		CHECK(store.FailedJobCount() == 1);
	}

	{
		SqliteGameStore backend;
		GameStore store;
		CHECK(store.Start(&backend, path, options));
		store.QueueLoadProfile(2, AccountUID(8));
		ProfileLoaded loaded;
		CHECK(WaitLoaded(store, &loaded));
		CHECK(!loaded.profile.firstEntry);
		CHECK(loaded.profile.leaderClass == ClassType::ASSASSIN);
		CHECK(loaded.profile.leaderSkin == SkinIndex::DEFAULT);
		CHECK(loaded.profile.masters.size() == 2);
		store.Shutdown();
	}

	RemoveDatabase(path);
}

static void TestSeedInMemory()
{
	PlayerProfile profile;
	ItemUIDAllocator uids;
	uids.Reset(0);
	SeedProfileInMemory(RetailSeed(), uids, &profile);
	CHECK(profile.gold == 1000);
	CHECK(profile.ccoin == 30);
	CHECK(profile.items.size() == 2);
	CHECK(profile.items.size() == 2 && profile.items[0].uid == (ItemUID)0x40000001 && profile.items[1].slot == 101);
	CHECK(profile.leaderClass == ClassType::LAUNCHER);
	CHECK(profile.masters.size() == 2);
	CHECK(profile.OwnsSkin(ClassType::LAUNCHER, SkinIndex::DEFAULT));
}

static eastl::vector<u8> MakeBlob(u8 seed, i32 size)
{
	eastl::vector<u8> blob;
	for(i32 i = 0; i < size; i++) blob.push_back((u8)(seed + i * 7));
	return blob;
}

static bool SameBlob(const ProfileSettings& slot, const eastl::vector<u8>& blob)
{
	return slot.present && slot.data.size() == blob.size() && memcmp(slot.data.data(), blob.data(), blob.size()) == 0;
}

static void TestSettingsDefaultWhenAbsent()
{
	SqliteGameStore backend;
	CHECK(backend.Open(":memory:"));

	PlayerProfile profile;
	CHECK(LoadIn(backend, AccountUID(20), RetailSeed(), &profile));
	for(i32 i = 0; i < PROFILE_SETTINGS_SLOTS; i++) {
		CHECK(!profile.settings[i].present);
		CHECK(profile.settings[i].data.empty());
	}
	CHECK(profile.tutorialState == TUTORIAL_STATE_TOWN);
	CHECK(profile.statusMessage.empty());
	CHECK(profile.statusMessageAt == 0);
	CHECK(profile.lastLogoutAt == 0);

	PlayerProfile inMemory;
	CHECK(inMemory.tutorialState == -1);
	CHECK(!inMemory.settings[0].present);

	backend.Close();
}

static void TestSettingsSurviveRestart()
{
	const char* path = "test_game_store_settings.db";
	RemoveDatabase(path);

	GameStoreOptions options = TestOptions();
	options.seed = RetailSeed();

	eastl::vector<u8> blobs[PROFILE_SETTINGS_SLOTS] = {
		MakeBlob(0x78, 300),
		MakeBlob(0x10, 1),
		MakeBlob(0x55, 2048),
		MakeBlob(0x99, PROFILE_SETTINGS_MAX_SIZE),
	};
	const eastl::vector<u8> replaced = MakeBlob(0x20, 900);

	{
		SqliteGameStore backend;
		GameStore store;
		CHECK(store.Start(&backend, path, options));
		store.QueueLoadProfile(1, AccountUID(21));
		ProfileLoaded loaded;
		CHECK(WaitLoaded(store, &loaded));
		store.QueueLoadProfile(2, AccountUID(22));
		CHECK(WaitLoaded(store, &loaded));

		for(i32 i = 0; i < PROFILE_SETTINGS_SLOTS; i++) {
			const eastl::vector<u8> blob = blobs[i];
			store.QueueWrite("SaveSettings", [i, blob](GameStoreBackend& b) {
				return b.SaveSettings(AccountUID(21), i, blob.data(), (i32)blob.size(), 3000 + i);
			});
		}
		store.QueueWrite("SaveSettings", [replaced](GameStoreBackend& b) {
			return b.SaveSettings(AccountUID(21), 0, replaced.data(), (i32)replaced.size(), 4000);
		});
		store.QueueWrite("SaveSettings", [](GameStoreBackend& b) {
			const eastl::vector<u8> blob = MakeBlob(1, 10);
			return b.SaveSettings(AccountUID(22), 2, blob.data(), (i32)blob.size(), 4000);
		});
		store.Shutdown();
		CHECK(store.FailedJobCount() == 0);
	}

	{
		SqliteGameStore backend;
		GameStore store;
		CHECK(store.Start(&backend, path, options));
		store.QueueLoadProfile(3, AccountUID(21));
		ProfileLoaded loaded;
		CHECK(WaitLoaded(store, &loaded));
		CHECK(SameBlob(loaded.profile.settings[0], replaced));
		CHECK(SameBlob(loaded.profile.settings[1], blobs[1]));
		CHECK(SameBlob(loaded.profile.settings[2], blobs[2]));
		CHECK(SameBlob(loaded.profile.settings[3], blobs[3]));

		store.QueueLoadProfile(4, AccountUID(22));
		CHECK(WaitLoaded(store, &loaded));
		CHECK(!loaded.profile.settings[0].present);
		CHECK(!loaded.profile.settings[1].present);
		CHECK(SameBlob(loaded.profile.settings[2], MakeBlob(1, 10)));
		CHECK(!loaded.profile.settings[3].present);
		store.Shutdown();
	}

	RemoveDatabase(path);
}

static void TestSettingsRefused()
{
	CHECK(PlayerProfile::CheckSettingsSave(0, 1) == SettingsSaveCheck::OK);
	CHECK(PlayerProfile::CheckSettingsSave(3, PROFILE_SETTINGS_MAX_SIZE) == SettingsSaveCheck::OK);
	CHECK(PlayerProfile::CheckSettingsSave(0, PROFILE_SETTINGS_MAX_SIZE + 1) == SettingsSaveCheck::TOO_LARGE);
	CHECK(PlayerProfile::CheckSettingsSave(2, 0xFFFF) == SettingsSaveCheck::TOO_LARGE);
	CHECK(PlayerProfile::CheckSettingsSave(1, 0) == SettingsSaveCheck::EMPTY);
	CHECK(PlayerProfile::CheckSettingsSave(4, 10) == SettingsSaveCheck::BAD_SLOT);
	CHECK(PlayerProfile::CheckSettingsSave(255, 10) == SettingsSaveCheck::BAD_SLOT);
	CHECK(PlayerProfile::CheckSettingsSave(-1, 10) == SettingsSaveCheck::BAD_SLOT);

	SqliteGameStore backend;
	GameStore store;
	GameStoreOptions options = TestOptions();
	options.seed = RetailSeed();
	CHECK(store.Start(&backend, ":memory:", options));
	store.QueueLoadProfile(1, AccountUID(23));
	ProfileLoaded loaded;
	CHECK(WaitLoaded(store, &loaded));

	store.QueueWrite("SaveSettingsOversize", [](GameStoreBackend& b) {
		const eastl::vector<u8> blob = MakeBlob(0, PROFILE_SETTINGS_MAX_SIZE + 1);
		return b.SaveSettings(AccountUID(23), 0, blob.data(), (i32)blob.size(), 5000);
	});
	store.QueueWrite("SaveSettingsBadSlot", [](GameStoreBackend& b) {
		const eastl::vector<u8> blob = MakeBlob(0, 10);
		return b.SaveSettings(AccountUID(23), 4, blob.data(), (i32)blob.size(), 5000);
	});
	store.QueueLoadProfile(2, AccountUID(23));
	CHECK(WaitLoaded(store, &loaded));
	for(i32 i = 0; i < PROFILE_SETTINGS_SLOTS; i++) {
		CHECK(!loaded.profile.settings[i].present);
	}
	store.Shutdown();
	CHECK(store.FailedJobCount() == 2);
}

static void TestStatusMessageRule()
{
	PlayerProfile profile;
	CHECK(profile.CheckStatusMessage(10, 1000) == ErrorType::SUCCESS);
	CHECK(profile.CheckStatusMessage(STATUS_MESSAGE_MAX_LEN, 1000) == ErrorType::SUCCESS);
	CHECK(profile.CheckStatusMessage(STATUS_MESSAGE_MAX_LEN + 1, 1000) == ErrorType::STATUS_MESSAGE_TOO_LONG);
	CHECK((u32)ErrorType::STATUS_MESSAGE_TOO_LONG == 378);
	CHECK((u32)ErrorType::STATUS_MESSAGE_TOO_OFTEN == 379);

	profile.SetStatusMessage(L"hello", 5, 1000);
	CHECK(profile.statusMessage == L"hello");
	CHECK(profile.statusMessageAt == 1000);
	CHECK(profile.CheckStatusMessage(3, 1000) == ErrorType::STATUS_MESSAGE_TOO_OFTEN);
	CHECK(profile.CheckStatusMessage(3, 1059) == ErrorType::STATUS_MESSAGE_TOO_OFTEN);
	CHECK(profile.CheckStatusMessage(0, 1059) == ErrorType::STATUS_MESSAGE_TOO_OFTEN);
	CHECK(profile.CheckStatusMessage(3, 1060) == ErrorType::SUCCESS);
	CHECK(profile.CheckStatusMessage(STATUS_MESSAGE_MAX_LEN + 1, 1060) == ErrorType::STATUS_MESSAGE_TOO_LONG);

	SqliteGameStore backend;
	CHECK(backend.Open(":memory:"));
	PlayerProfile stored;
	CHECK(LoadIn(backend, AccountUID(24), RetailSeed(), &stored));

	const wchar text[] = L"été 你好";
	const i32 textLen = (i32)(sizeof(text) / sizeof(wchar)) - 1;
	CHECK(backend.Begin());
	CHECK(backend.SetStatusMessage(AccountUID(24), text, textLen, 7000));
	CHECK(!backend.SetStatusMessage(AccountUID(25), text, textLen, 7000));
	CHECK(!backend.SetStatusMessage(AccountUID(24), text, STATUS_MESSAGE_MAX_LEN + 1, 7000));
	CHECK(backend.Commit());

	CHECK(LoadIn(backend, AccountUID(24), RetailSeed(), &stored));
	CHECK((i32)stored.statusMessage.size() == textLen);
	CHECK(memcmp(stored.statusMessage.data(), text, textLen * sizeof(wchar)) == 0);
	CHECK(stored.statusMessageAt == 7000);
	CHECK(stored.CheckStatusMessage(1, 7030) == ErrorType::STATUS_MESSAGE_TOO_OFTEN);
	CHECK(stored.CheckStatusMessage(1, 7060) == ErrorType::SUCCESS);

	CHECK(backend.Begin());
	CHECK(backend.SetStatusMessage(AccountUID(24), L"", 0, 7100));
	CHECK(backend.Commit());
	CHECK(LoadIn(backend, AccountUID(24), RetailSeed(), &stored));
	CHECK(stored.statusMessage.empty());
	CHECK(stored.statusMessageAt == 7100);

	backend.Close();
}

static void TestLastLogout()
{
	SqliteGameStore backend;
	CHECK(backend.Open(":memory:"));
	PlayerProfile profile;
	CHECK(LoadIn(backend, AccountUID(26), RetailSeed(), &profile));
	CHECK(profile.lastLogoutAt == 0);

	CHECK(backend.Begin());
	CHECK(backend.SetLastLogout(AccountUID(26), 8000));
	CHECK(!backend.SetLastLogout(AccountUID(27), 8000));
	CHECK(backend.Commit());

	CHECK(LoadIn(backend, AccountUID(26), RetailSeed(), &profile));
	CHECK(profile.lastLogoutAt == 8000);
	CHECK(profile.lastLoginAt == 2000);

	backend.Close();
}

static void TestTutorialState()
{
	SqliteGameStore backend;
	CHECK(backend.Open(":memory:"));
	PlayerProfile profile;
	CHECK(LoadIn(backend, AccountUID(28), RetailSeed(), &profile));
	CHECK(profile.tutorialState == TUTORIAL_STATE_TOWN);

	ProfileSeed pending = RetailSeed();
	pending.tutorialState = TUTORIAL_STATE_PVE_PENDING;
	CHECK(LoadIn(backend, AccountUID(29), pending, &profile));
	CHECK(profile.tutorialState == TUTORIAL_STATE_PVE_PENDING);
	CHECK(LoadIn(backend, AccountUID(28), pending, &profile));
	CHECK(profile.tutorialState == TUTORIAL_STATE_TOWN);

	CHECK(backend.Begin());
	CHECK(backend.SetTutorialState(AccountUID(29), TUTORIAL_STATE_TOWN));
	CHECK(!backend.SetTutorialState(AccountUID(30), TUTORIAL_STATE_TOWN));
	CHECK(backend.Commit());
	CHECK(LoadIn(backend, AccountUID(29), pending, &profile));
	CHECK(profile.tutorialState == TUTORIAL_STATE_TOWN);

	backend.Close();
}

static void TestStaffType()
{
	SqliteGameStore backend;
	CHECK(backend.Open(":memory:"));
	PlayerProfile profile;
	CHECK(LoadIn(backend, AccountUID(31), RetailSeed(), &profile));
	CHECK(profile.staffType == STAFF_TYPE_NONE);

	{
		Statement update(backend.db, "UPDATE players SET staff_type=2 WHERE account_uid=31");
		CHECK(update.Step() == StepResult::DONE);
	}
	CHECK(LoadIn(backend, AccountUID(31), RetailSeed(), &profile));
	CHECK(profile.staffType == STAFF_TYPE_NC);

	{
		Statement update(backend.db, "UPDATE players SET staff_type=3 WHERE account_uid=31");
		CHECK(update.Step() != StepResult::DONE);
	}

	backend.Close();
}

static i64 CountLedger(SqliteGameStore& backend, AccountUID accountUID)
{
	Statement select(backend.db, "SELECT COUNT(*) FROM asset_ledger WHERE account_uid=?1");
	select.BindInt(1, (u32)accountUID);
	if(select.Step() != StepResult::ROW) return -1;
	return select.ColumnInt(0);
}

struct LedgerRow
{
	i64 asset, delta, balance, reason, docIndex, quantity, itemUID;
};

static bool LastLedger(SqliteGameStore& backend, AccountUID accountUID, LedgerRow* out)
{
	Statement select(backend.db, "SELECT asset, delta, balance, reason, doc_index, quantity, item_uid FROM asset_ledger WHERE account_uid=?1 ORDER BY rowid DESC LIMIT 1");
	select.BindInt(1, (u32)accountUID);
	if(select.Step() != StepResult::ROW) return false;
	out->asset = select.ColumnInt(0);
	out->delta = select.ColumnInt(1);
	out->balance = select.ColumnInt(2);
	out->reason = select.ColumnInt(3);
	out->docIndex = select.ColumnInt(4);
	out->quantity = select.ColumnInt(5);
	out->itemUID = select.ColumnInt(6);
	return true;
}

template<typename F>
static bool InJob(SqliteGameStore& backend, F f)
{
	if(!backend.Begin()) return false;
	if(!f()) {
		backend.Rollback();
		return false;
	}
	return backend.Commit();
}

static LedgerNote Note(AssetChangeReason reason, u32 docIndex = 0, i32 quantity = 0)
{
	LedgerNote note;
	note.reason = reason;
	note.docIndex = (ItemDocIndex)docIndex;
	note.quantity = quantity;
	note.at = 3000;
	return note;
}

static ProfileItem MakeItem(ItemUID uid, InvenType invenType, i32 slot, u32 docIndex, i32 count)
{
	ProfileItem item;
	item.uid = uid;
	item.invenType = invenType;
	item.slot = slot;
	item.docIndex = (ItemDocIndex)docIndex;
	item.count = count;
	return item;
}

static void TestWalletSeed()
{
	SqliteGameStore backend;
	CHECK(backend.Open(":memory:"));

	PlayerProfile profile;
	CHECK(LoadIn(backend, AccountUID(40), RetailSeed(), &profile));
	CHECK(profile.gold == 1000);
	CHECK(profile.ccoin == 30);
	CHECK(profile.lines[0] == 4 && profile.lines[1] == 4 && profile.lines[2] == 4 && profile.lines[CONTAINER_WAREHOUSE] == 1);
	CHECK(profile.items.size() == 2);
	foreach_const(it, profile.items) {
		CHECK(ItemUIDAllocator::IsItemUID(it->uid));
		CHECK(it->invenType == InvenType::INVENTORY);
		CHECK(it->docIndex == (ItemDocIndex)132199998);
		CHECK(it->count == 1);
		CHECK(it->propertyGroup == 723002202);
		CHECK(ItemContainer(it->invenType, it->slot) == 0);
	}
	CHECK(profile.items.size() == 2 && profile.items[0].slot == 100 && profile.items[1].slot == 101);
	CHECK(CountLedger(backend, AccountUID(40)) == 4);
	LedgerRow row;
	CHECK(LastLedger(backend, AccountUID(40), &row));
	CHECK(row.asset == (i64)LedgerAsset::ITEM && row.reason == (i64)AssetChangeReason::INITIALIZE && row.delta == 1);

	PlayerProfile again;
	CHECK(LoadIn(backend, AccountUID(40), RetailSeed(), &again));
	CHECK(again.gold == 1000 && again.items.size() == 2);
	CHECK(again.items.size() == 2 && again.items[0].uid == profile.items[0].uid && again.items[1].uid == profile.items[1].uid);
	CHECK(CountLedger(backend, AccountUID(40)) == 4);

	PlayerProfile empty;
	CHECK(LoadIn(backend, AccountUID(41), ProfileSeed(), &empty));
	CHECK(empty.gold == 0 && empty.ccoin == 0 && empty.items.empty());

	backend.Close();
}

static void TestGrantAndSpend()
{
	SqliteGameStore backend;
	CHECK(backend.Open(":memory:"));
	const AccountUID uid = AccountUID(42);

	PlayerProfile profile;
	CHECK(LoadIn(backend, uid, RetailSeed(), &profile));
	const i64 ledgerStart = CountLedger(backend, uid);

	CHECK(InJob(backend, [&]() { return backend.GrantCurrency(uid, Currency::GOLD, 500, Note(AssetChangeReason::SHOP_SELL_ITEM, 132199191, 1)); }));
	LedgerRow row;
	CHECK(LastLedger(backend, uid, &row));
	CHECK(row.asset == (i64)LedgerAsset::GOLD && row.delta == 500 && row.balance == 1500 && row.reason == (i64)AssetChangeReason::SHOP_SELL_ITEM && row.docIndex == 132199191 && row.quantity == 1);

	CHECK(InJob(backend, [&]() { return backend.GrantCurrency(uid, Currency::CCOIN, 70, Note(AssetChangeReason::BUILDER_COMMAND)); }));
	CHECK(!InJob(backend, [&]() { return backend.SpendCurrency(uid, Currency::GOLD, 1501, Note(AssetChangeReason::SHOP_BUY_ITEM)); }));
	CHECK(!InJob(backend, [&]() { return backend.SpendCurrency(uid, Currency::CCOIN, 101, Note(AssetChangeReason::SHOP_BUY_ITEM)); }));
	CHECK(!InJob(backend, [&]() { return backend.SpendCurrency(uid, Currency::GOLD, -5, Note(AssetChangeReason::SHOP_BUY_ITEM)); }));
	CHECK(!InJob(backend, [&]() { return backend.GrantCurrency(uid, Currency::GOLD, -5, Note(AssetChangeReason::SHOP_BUY_ITEM)); }));
	CHECK(!InJob(backend, [&]() { return backend.GrantCurrency(uid, Currency::GOLD, CURRENCY_MAX, Note(AssetChangeReason::BUILDER_COMMAND)); }));
	CHECK(!InJob(backend, [&]() { return backend.GrantCurrency(AccountUID(999), Currency::GOLD, 1, Note(AssetChangeReason::BUILDER_COMMAND)); }));
	CHECK(CountLedger(backend, uid) == ledgerStart + 2);

	CHECK(InJob(backend, [&]() { return backend.SpendCurrency(uid, Currency::GOLD, 1500, Note(AssetChangeReason::SHOP_BUY_ITEM, 132199391, 1)); }));
	CHECK(LastLedger(backend, uid, &row));
	CHECK(row.delta == -1500 && row.balance == 0 && row.reason == (i64)AssetChangeReason::SHOP_BUY_ITEM);

	PlayerProfile reloaded;
	CHECK(LoadIn(backend, uid, RetailSeed(), &reloaded));
	CHECK(reloaded.gold == 0);
	CHECK(reloaded.ccoin == 100);

	CHECK(reloaded.CanSpend(Currency::CCOIN, 100));
	CHECK(!reloaded.CanSpend(Currency::CCOIN, 101));
	CHECK(!reloaded.CanSpend(Currency::GOLD, 1));
	CHECK(!reloaded.CanSpend(Currency::GOLD, -1));
	CHECK(reloaded.CanGrant(Currency::GOLD, 10));
	CHECK(!reloaded.CanGrant(Currency::GOLD, -1));
	reloaded.Grant(Currency::GOLD, 10);
	reloaded.Spend(Currency::GOLD, 4);
	CHECK(reloaded.gold == 6);

	backend.Close();
}

static void TestLedgerInSameTransaction()
{
	SqliteGameStore backend;
	GameStore store;
	GameStoreOptions options = TestOptions();
	options.seed = RetailSeed();
	CHECK(store.Start(&backend, ":memory:", options));
	const AccountUID uid = AccountUID(43);

	store.QueueLoadProfile(1, uid);
	ProfileLoaded loaded;
	CHECK(WaitLoaded(store, &loaded));
	CHECK(loaded.profile.gold == 1000);
	const i32 takenSlot = loaded.profile.items.empty() ? 100 : loaded.profile.items[0].slot;

	i64 ledgerBefore = -1;
	store.QueueWrite("Count", [&](GameStoreBackend&) { ledgerBefore = CountLedger(backend, uid); return true; });

	const ProfileItem clash = MakeItem(store.AllocateItemUID(), InvenType::INVENTORY, takenSlot, 132199391, 1);
	store.QueueWrite("BuyClash", [uid, clash](GameStoreBackend& b) {
		const LedgerNote note = Note(AssetChangeReason::SHOP_BUY_ITEM, 132199391, 1);
		return b.SpendCurrency(uid, Currency::GOLD, 250, note) && b.AddItem(uid, clash, note);
	});

	i64 ledgerAfterFail = -1;
	store.QueueWrite("Count", [&](GameStoreBackend&) { ledgerAfterFail = CountLedger(backend, uid); return true; });

	const ProfileItem bought = MakeItem(store.AllocateItemUID(), InvenType::INVENTORY, 102, 132199391, 1);
	store.QueueWrite("Buy", [uid, bought](GameStoreBackend& b) {
		const LedgerNote note = Note(AssetChangeReason::SHOP_BUY_ITEM, 132199391, 1);
		return b.SpendCurrency(uid, Currency::GOLD, 250, note) && b.AddItem(uid, bought, note);
	});

	i64 ledgerAfterBuy = -1;
	store.QueueWrite("Count", [&](GameStoreBackend&) { ledgerAfterBuy = CountLedger(backend, uid); return true; });

	store.QueueLoadProfile(2, uid);
	CHECK(WaitLoaded(store, &loaded));
	CHECK(store.FailedJobCount() == 1);
	CHECK(ledgerBefore >= 0 && ledgerAfterFail == ledgerBefore);
	CHECK(ledgerAfterBuy == ledgerBefore + 2);
	CHECK(loaded.profile.gold == 750);
	CHECK(loaded.profile.items.size() == 3);
	CHECK(loaded.profile.FindItem(bought.uid) && loaded.profile.FindItem(bought.uid)->slot == 102);
	CHECK(!loaded.profile.FindItem(clash.uid));

	store.Shutdown();
}

static void TestItemAddRemoveMove()
{
	SqliteGameStore backend;
	CHECK(backend.Open(":memory:"));
	const AccountUID uid = AccountUID(44);

	PlayerProfile profile;
	CHECK(LoadIn(backend, uid, RetailSeed(), &profile));

	ProfileItem stack = MakeItem(backend.itemUIDs.Next(), InvenType::INVENTORY, 200, 137120001, 5);
	stack.lifeAbsolute = 1;
	stack.lifeEndUTC = 123456789;
	ItemProperty prop;
	prop.type = 1;
	prop.typeDetail = 7;
	prop.valueType = 2;
	prop.value = 2.4f;
	prop.fixed = 1;
	stack.properties.push_back(prop);

	CHECK(profile.CheckAddItem(stack) == ItemCheck::OK);
	profile.AddItem(stack);
	CHECK(profile.CheckAddItem(stack) == ItemCheck::UID_TAKEN);
	CHECK(InJob(backend, [&]() { return backend.AddItem(uid, stack, Note(AssetChangeReason::MAIL_ATTACHMENT, 137120001, 5)); }));
	CHECK(!InJob(backend, [&]() { return backend.AddItem(uid, stack, Note(AssetChangeReason::MAIL_ATTACHMENT)); }));

	const ProfileItem sameSlot = MakeItem(backend.itemUIDs.Next(), InvenType::INVENTORY, 200, 137120001, 1);
	CHECK(profile.CheckAddItem(sameSlot) == ItemCheck::SLOT_TAKEN);
	CHECK(!InJob(backend, [&]() { return backend.AddItem(uid, sameSlot, Note(AssetChangeReason::MAIL_ATTACHMENT)); }));

	const ProfileItem lockedSlot = MakeItem(backend.itemUIDs.Next(), InvenType::INVENTORY, 124, 137120001, 1);
	CHECK(profile.CheckAddItem(lockedSlot) == ItemCheck::BAD_SLOT);
	CHECK(!InJob(backend, [&]() { return backend.AddItem(uid, lockedSlot, Note(AssetChangeReason::MAIL_ATTACHMENT)); }));

	const ProfileItem badSlot = MakeItem(backend.itemUIDs.Next(), InvenType::INVENTORY, 50, 137120001, 1);
	CHECK(profile.CheckAddItem(badSlot) == ItemCheck::BAD_SLOT);
	const ProfileItem zero = MakeItem(backend.itemUIDs.Next(), InvenType::INVENTORY, 201, 137120001, 0);
	CHECK(profile.CheckAddItem(zero) == ItemCheck::BAD_COUNT);
	CHECK(!InJob(backend, [&]() { return backend.AddItem(uid, zero, Note(AssetChangeReason::MAIL_ATTACHMENT)); }));
	const ProfileItem untagged = MakeItem((ItemUID)77, InvenType::INVENTORY, 201, 137120001, 1);
	CHECK(profile.CheckAddItem(untagged) == ItemCheck::BAD_UID);
	CHECK(!InJob(backend, [&]() { return backend.AddItem(uid, untagged, Note(AssetChangeReason::MAIL_ATTACHMENT)); }));

	CHECK(profile.CheckRemoveItem(stack.uid, 6) == ItemCheck::BAD_COUNT);
	CHECK(profile.CheckRemoveItem(stack.uid, 0) == ItemCheck::BAD_COUNT);
	CHECK(profile.CheckRemoveItem((ItemUID)0x40001234, 1) == ItemCheck::NOT_FOUND);
	CHECK(!InJob(backend, [&]() { return backend.RemoveItem(uid, stack.uid, 6, Note(AssetChangeReason::UNKNOWN)); }));
	CHECK(!InJob(backend, [&]() { return backend.RemoveItem(AccountUID(45), stack.uid, 1, Note(AssetChangeReason::UNKNOWN)); }));

	CHECK(profile.CheckRemoveItem(stack.uid, 2) == ItemCheck::OK);
	profile.RemoveItem(stack.uid, 2);
	CHECK(InJob(backend, [&]() { return backend.RemoveItem(uid, stack.uid, 2, Note(AssetChangeReason::UNKNOWN, 137120001, 2)); }));
	LedgerRow row;
	CHECK(LastLedger(backend, uid, &row));
	CHECK(row.asset == (i64)LedgerAsset::ITEM && row.delta == -2 && row.balance == 3 && row.itemUID == (u32)stack.uid && row.docIndex == 137120001);

	const ItemUID gear = profile.items[0].uid;
	CHECK(profile.CheckMoveItem(stack.uid, InvenType::INVENTORY, 100) == ItemCheck::SLOT_TAKEN);
	CHECK(!InJob(backend, [&]() { return backend.MoveItem(uid, stack.uid, InvenType::INVENTORY, 100, Note(AssetChangeReason::UNKNOWN)); }));
	CHECK(profile.CheckMoveItem(stack.uid, InvenType::WAREHOUSE, 6) == ItemCheck::BAD_SLOT);
	CHECK(!InJob(backend, [&]() { return backend.MoveItem(uid, stack.uid, InvenType::WAREHOUSE, 6, Note(AssetChangeReason::UNKNOWN)); }));
	CHECK(profile.CheckMoveItem(stack.uid, InvenType::WAREHOUSE, 5) == ItemCheck::OK);
	profile.MoveItem(stack.uid, InvenType::WAREHOUSE, 5);
	CHECK(InJob(backend, [&]() { return backend.MoveItem(uid, stack.uid, InvenType::WAREHOUSE, 5, Note(AssetChangeReason::UNKNOWN)); }));
	CHECK(profile.CheckMoveItem(gear, InvenType::INVENTORY, 200) == ItemCheck::OK);
	profile.MoveItem(gear, InvenType::INVENTORY, 200);
	CHECK(InJob(backend, [&]() { return backend.MoveItem(uid, gear, InvenType::INVENTORY, 200, Note(AssetChangeReason::UNKNOWN)); }));

	PlayerProfile reloaded;
	CHECK(LoadIn(backend, uid, RetailSeed(), &reloaded));
	CHECK(reloaded.items.size() == profile.items.size());
	const ProfileItem* stored = reloaded.FindItem(stack.uid);
	CHECK(stored && stored->invenType == InvenType::WAREHOUSE && stored->slot == 5 && stored->count == 3);
	CHECK(stored && stored->lifeAbsolute == 1 && stored->lifeEndUTC == 123456789);
	CHECK(stored && stored->properties.size() == 1 && stored->properties[0].typeDetail == 7 && stored->properties[0].value == 2.4f && stored->properties[0].fixed == 1);
	CHECK(reloaded.FindItem(gear) && reloaded.FindItem(gear)->slot == 200);

	profile.RemoveItem(stack.uid, 3);
	CHECK(!profile.FindItem(stack.uid));
	CHECK(InJob(backend, [&]() { return backend.RemoveItem(uid, stack.uid, 3, Note(AssetChangeReason::SHOP_SELL_ITEM, 137120001, 3)); }));
	{
		Statement select(backend.db, "SELECT COUNT(*) FROM item_properties WHERE item_uid=?1");
		select.BindInt(1, (u32)stack.uid);
		CHECK(select.Step() == StepResult::ROW && select.ColumnInt(0) == 0);
	}
	CHECK(LoadIn(backend, uid, RetailSeed(), &reloaded));
	CHECK(!reloaded.FindItem(stack.uid));
	CHECK(reloaded.items.size() == 2);

	CHECK(!InJob(backend, [&]() { return backend.SetInventoryLines(uid, 0, 3); }));
	CHECK(!InJob(backend, [&]() { return backend.SetInventoryLines(uid, 0, 17); }));
	CHECK(!InJob(backend, [&]() { return backend.SetInventoryLines(uid, CONTAINER_WAREHOUSE, 10); }));
	CHECK(!InJob(backend, [&]() { return backend.SetInventoryLines(uid, 4, 5); }));
	CHECK(InJob(backend, [&]() { return backend.SetInventoryLines(uid, 0, 5); }));
	CHECK(LoadIn(backend, uid, RetailSeed(), &reloaded));
	CHECK(reloaded.lines[0] == 5);
	CHECK(reloaded.SlotUsable(InvenType::INVENTORY, 129));
	CHECK(!reloaded.SlotUsable(InvenType::INVENTORY, 130));
	CHECK(reloaded.FreeSlotCount(0) == 29);

	backend.Close();
}

static void TestItemArrange()
{
	SqliteGameStore backend;
	CHECK(backend.Open(":memory:"));
	const AccountUID uid = AccountUID(48);
	PlayerProfile profile;
	CHECK(LoadIn(backend, uid, RetailSeed(), &profile));

	eastl::vector<ProfileItem> added;
	added.push_back(MakeItem(backend.itemUIDs.Next(), InvenType::INVENTORY, 302, 138000391, 7));
	added.push_back(MakeItem(backend.itemUIDs.Next(), InvenType::INVENTORY, 305, 137120001, 40));
	added.push_back(MakeItem(backend.itemUIDs.Next(), InvenType::INVENTORY, 300, 138000903, 1));
	added.push_back(MakeItem(backend.itemUIDs.Next(), InvenType::INVENTORY, 309, 137120001, 90));
	const ProfileItem otherTab = MakeItem(backend.itemUIDs.Next(), InvenType::INVENTORY, 205, 137120001, 3);
	const ProfileItem stored = MakeItem(backend.itemUIDs.Next(), InvenType::WAREHOUSE, 3, 137120001, 4);
	eastl::vector<ProfileItem> all = added;
	all.push_back(otherTab);
	all.push_back(stored);
	foreach_const(it, all) {
		const ProfileItem item = *it;
		profile.AddItem(item);
		CHECK(InJob(backend, [&]() { return backend.AddItem(uid, item, Note(AssetChangeReason::BUILDER_COMMAND)); }));
	}

	eastl::vector<ItemArrangeStep> steps;
	eastl::vector<ProfileItem> moved;
	ArrangeItems(&profile, 2, &steps, &moved);
	CHECK(moved.size() == 3 && !steps.empty());
	CHECK(InJob(backend, [&]() { return WriteItemArrange(backend, uid, steps, 5000); }));

	PlayerProfile reloaded;
	CHECK(LoadIn(backend, uid, RetailSeed(), &reloaded));
	const PlayerProfile* both[2] = { &profile, &reloaded };
	for(i32 i = 0; i < 2; i++) {
		CHECK(both[i]->FindItem(added[3].uid)->slot == 300 && both[i]->FindItem(added[1].uid)->slot == 301);
		CHECK(both[i]->FindItem(added[0].uid)->slot == 302 && both[i]->FindItem(added[2].uid)->slot == 303);
		CHECK(both[i]->FindItem(added[3].uid)->count == 90 && both[i]->FindItem(added[1].uid)->count == 40);
		CHECK(both[i]->FindItem(otherTab.uid)->slot == 205);
		CHECK(both[i]->FindItem(stored.uid)->slot == 3 && both[i]->FindItem(stored.uid)->invenType == InvenType::WAREHOUSE);
		CHECK(both[i]->items.size() == profile.items.size());
	}

	ArrangeItems(&profile, 2, &steps, &moved);
	CHECK(steps.empty() && moved.empty());

	const ProfileItem storedLow = MakeItem(backend.itemUIDs.Next(), InvenType::WAREHOUSE, 5, 137120000, 2);
	profile.AddItem(storedLow);
	CHECK(InJob(backend, [&]() { return backend.AddItem(uid, storedLow, Note(AssetChangeReason::BUILDER_COMMAND)); }));
	ArrangeItems(&profile, CONTAINER_WAREHOUSE, &steps, &moved);
	CHECK(moved.size() == 2);
	CHECK(InJob(backend, [&]() { return WriteItemArrange(backend, uid, steps, 5001); }));
	CHECK(LoadIn(backend, uid, RetailSeed(), &reloaded));
	for(i32 i = 0; i < 2; i++) {
		CHECK(both[i]->FindItem(storedLow.uid)->slot == 0 && both[i]->FindItem(storedLow.uid)->invenType == InvenType::WAREHOUSE);
		CHECK(both[i]->FindItem(stored.uid)->slot == 1 && both[i]->FindItem(stored.uid)->invenType == InvenType::WAREHOUSE);
		CHECK(both[i]->FindItem(added[3].uid)->slot == 300 && both[i]->FindItem(otherTab.uid)->slot == 205);
	}
	backend.Close();
}

static void TestItemSwapAndMerge()
{
	SqliteGameStore backend;
	CHECK(backend.Open(":memory:"));
	const AccountUID uid = AccountUID(46);

	PlayerProfile profile;
	CHECK(LoadIn(backend, uid, RetailSeed(), &profile));

	const ProfileItem a = MakeItem(backend.itemUIDs.Next(), InvenType::INVENTORY, 300, 137120001, 40);
	const ProfileItem b = MakeItem(backend.itemUIDs.Next(), InvenType::INVENTORY, 301, 137120001, 90);
	const ProfileItem other = MakeItem(backend.itemUIDs.Next(), InvenType::INVENTORY, 302, 138000391, 7);
	const ProfileItem foreign = MakeItem(backend.itemUIDs.Next(), InvenType::INVENTORY, 300, 137120001, 1);
	profile.AddItem(a);
	profile.AddItem(b);
	profile.AddItem(other);
	CHECK(InJob(backend, [&]() { return backend.AddItem(uid, a, Note(AssetChangeReason::BUILDER_COMMAND)) && backend.AddItem(uid, b, Note(AssetChangeReason::BUILDER_COMMAND)) && backend.AddItem(uid, other, Note(AssetChangeReason::BUILDER_COMMAND)); }));
	PlayerProfile foreignProfile;
	CHECK(LoadIn(backend, AccountUID(47), RetailSeed(), &foreignProfile));
	CHECK(InJob(backend, [&]() { return backend.AddItem(AccountUID(47), foreign, Note(AssetChangeReason::BUILDER_COMMAND)); }));

	profile.SwapItems(a.uid, other.uid);
	CHECK(profile.FindItem(a.uid)->slot == 302 && profile.FindItem(other.uid)->slot == 300);
	CHECK(InJob(backend, [&]() { return backend.SwapItems(uid, a.uid, other.uid, Note(AssetChangeReason::UNKNOWN)); }));
	CHECK(!InJob(backend, [&]() { return backend.SwapItems(uid, a.uid, a.uid, Note(AssetChangeReason::UNKNOWN)); }));
	CHECK(!InJob(backend, [&]() { return backend.SwapItems(uid, a.uid, foreign.uid, Note(AssetChangeReason::UNKNOWN)); }));

	CHECK(!InJob(backend, [&]() { return backend.MergeItems(uid, other.uid, b.uid, 1, Note(AssetChangeReason::UNKNOWN)); }));
	CHECK(!InJob(backend, [&]() { return backend.MergeItems(uid, a.uid, b.uid, 41, Note(AssetChangeReason::UNKNOWN)); }));
	CHECK(InJob(backend, [&]() { return backend.MergeItems(uid, a.uid, b.uid, 9, Note(AssetChangeReason::UNKNOWN)); }));
	profile.RemoveItem(a.uid, 9);
	profile.GrowItem(b.uid, 9);
	CHECK(InJob(backend, [&]() { return backend.MergeItems(uid, a.uid, b.uid, 31, Note(AssetChangeReason::UNKNOWN)); }));
	profile.RemoveItem(a.uid, 31);
	profile.GrowItem(b.uid, 31);
	CHECK(!profile.FindItem(a.uid));

	PlayerProfile reloaded;
	CHECK(LoadIn(backend, uid, RetailSeed(), &reloaded));
	CHECK(!reloaded.FindItem(a.uid));
	CHECK(reloaded.FindItem(b.uid) && reloaded.FindItem(b.uid)->count == 130);
	CHECK(reloaded.FindItem(other.uid) && reloaded.FindItem(other.uid)->slot == 300);
	CHECK(reloaded.items.size() == profile.items.size());

	backend.Close();
}

static void TestItemSplitInOneJob()
{
	SqliteGameStore backend;
	GameStore store;
	GameStoreOptions options = TestOptions();
	options.seed = RetailSeed();
	CHECK(store.Start(&backend, ":memory:", options));
	const AccountUID uid = AccountUID(46);

	store.QueueLoadProfile(1, uid);
	ProfileLoaded loaded;
	CHECK(WaitLoaded(store, &loaded));
	PlayerProfile& profile = loaded.profile;

	ProfileItem stack = MakeItem(store.AllocateItemUID(), InvenType::INVENTORY, 200, 137120001, 5);
	stack.lifeAbsolute = 1;
	stack.lifeEndUTC = 987654321;
	ItemProperty prop;
	prop.type = 3;
	prop.typeDetail = 11;
	prop.value = 1.5f;
	stack.properties.push_back(prop);
	profile.AddItem(stack);
	store.QueueWrite("Add", [uid, stack](GameStoreBackend& b) {
		return b.AddItem(uid, stack, Note(AssetChangeReason::MAIL_ATTACHMENT, 137120001, 5));
	});

	ProfileItem split = stack;
	split.uid = store.AllocateItemUID();
	split.invenType = InvenType::WAREHOUSE;
	split.slot = 2;
	split.count = 2;

	ProfileItem clash = split;
	clash.slot = 200;
	clash.invenType = InvenType::INVENTORY;
	CHECK(profile.CheckAddItem(clash) == ItemCheck::SLOT_TAKEN);
	store.QueueWrite("SplitClash", [uid, stack, clash](GameStoreBackend& b) {
		const LedgerNote note = Note(AssetChangeReason::UNKNOWN, 137120001, 2);
		return b.RemoveItem(uid, stack.uid, 2, note) && b.AddItem(uid, clash, note);
	});

	CHECK(profile.CheckAddItem(split) == ItemCheck::OK);
	profile.RemoveItem(stack.uid, 2);
	profile.AddItem(split);
	store.QueueWrite("Split", [uid, stack, split](GameStoreBackend& b) {
		const LedgerNote note = Note(AssetChangeReason::UNKNOWN, 137120001, 2);
		return b.RemoveItem(uid, stack.uid, 2, note) && b.AddItem(uid, split, note);
	});

	store.QueueLoadProfile(2, uid);
	PlayerProfile reloaded;
	CHECK(WaitLoaded(store, &loaded));
	reloaded = loaded.profile;
	CHECK(store.FailedJobCount() == 1);
	const ProfileItem* source = reloaded.FindItem(stack.uid);
	const ProfileItem* moved = reloaded.FindItem(split.uid);
	CHECK(source && source->invenType == InvenType::INVENTORY && source->slot == 200 && source->count == 3);
	CHECK(moved && moved->invenType == InvenType::WAREHOUSE && moved->slot == 2 && moved->count == 2);
	CHECK(moved && moved->docIndex == (ItemDocIndex)137120001 && moved->lifeAbsolute == 1 && moved->lifeEndUTC == 987654321);
	CHECK(moved && moved->properties.size() == 1 && moved->properties[0].typeDetail == 11 && moved->properties[0].value == 1.5f);
	CHECK(reloaded.items.size() == 4);

	store.Shutdown();
}

static void TestInventoryExpandJob()
{
	SqliteGameStore backend;
	GameStore store;
	GameStoreOptions options = TestOptions();
	options.seed = RetailSeed();
	CHECK(store.Start(&backend, ":memory:", options));
	const AccountUID uid = AccountUID(47);

	store.QueueLoadProfile(1, uid);
	ProfileLoaded loaded;
	CHECK(WaitLoaded(store, &loaded));
	CHECK(loaded.profile.gold == 1000 && loaded.profile.lines[1] == 4);

	store.QueueWrite("Grant", [uid](GameStoreBackend& b) {
		return b.GrantCurrency(uid, Currency::GOLD, 1000, Note(AssetChangeReason::BUILDER_COMMAND));
	});
	store.QueueWrite("ExpandTooDear", [uid](GameStoreBackend& b) {
		return b.SpendCurrency(uid, Currency::GOLD, 5000, Note(AssetChangeReason::INVENTORY_EXPAND, 0, 1)) && b.SetInventoryLines(uid, 1, 5);
	});
	store.QueueWrite("Expand", [uid](GameStoreBackend& b) {
		return b.SpendCurrency(uid, Currency::GOLD, 1800, Note(AssetChangeReason::INVENTORY_EXPAND, 0, 1)) && b.SetInventoryLines(uid, 1, 5);
	});
	LedgerRow row;
	bool rowRead = false;
	store.QueueWrite("Ledger", [&](GameStoreBackend&) { rowRead = LastLedger(backend, uid, &row); return true; });

	store.QueueLoadProfile(2, uid);
	CHECK(WaitLoaded(store, &loaded));
	CHECK(store.FailedJobCount() == 1);
	CHECK(loaded.profile.gold == 200);
	CHECK(loaded.profile.lines[0] == 4 && loaded.profile.lines[1] == 5 && loaded.profile.lines[2] == 4);
	CHECK(loaded.profile.SlotUsable(InvenType::INVENTORY, 229));
	CHECK(!loaded.profile.SlotUsable(InvenType::INVENTORY, 230));
	CHECK(rowRead && row.asset == (i64)LedgerAsset::GOLD && row.delta == -1800 && row.balance == 200 && row.reason == (i64)AssetChangeReason::INVENTORY_EXPAND && row.quantity == 1);

	store.Shutdown();
}

static void TestItemUIDsUniqueAcrossRestart()
{
	const char* path = "test_game_store_uids.db";
	RemoveDatabase(path);

	eastl::vector<ItemUID> seen;
	ItemUID highest = ItemUID::INVALID;

	{
		SqliteGameStore backend;
		GameStore store;
		GameStoreOptions options = TestOptions();
		options.seed = RetailSeed();
		CHECK(store.Start(&backend, path, options));
		CHECK(backend.itemUIDs.LastSeq() == 0);

		for(i32 i = 0; i < 2; i++) {
			store.QueueLoadProfile(1 + i, AccountUID(50 + i));
			ProfileLoaded loaded;
			CHECK(WaitLoaded(store, &loaded));
			foreach_const(it, loaded.profile.items) seen.push_back(it->uid);
		}

		for(i32 i = 0; i < 3; i++) {
			const ProfileItem item = MakeItem(store.AllocateItemUID(), InvenType::INVENTORY, 200 + i, 137120001, 1);
			seen.push_back(item.uid);
			highest = item.uid;
			store.QueueWrite("Add", [item](GameStoreBackend& b) {
				return b.AddItem(AccountUID(50), item, Note(AssetChangeReason::MAIL_ATTACHMENT));
			});
		}
		store.QueueWrite("RemoveHighest", [highest](GameStoreBackend& b) {
			return b.RemoveItem(AccountUID(50), highest, 1, Note(AssetChangeReason::UNKNOWN));
		});
		store.Shutdown();
		CHECK(store.FailedJobCount() == 0);
	}

	CHECK(seen.size() == 7);
	for(i32 i = 0; i < (i32)seen.size(); i++) {
		CHECK(ItemUIDAllocator::IsItemUID(seen[i]));
		for(i32 j = i + 1; j < (i32)seen.size(); j++) CHECK(seen[i] != seen[j]);
	}

	{
		SqliteGameStore backend;
		CHECK(backend.Open(path));
		CHECK(backend.itemUIDs.LastSeq() == ItemUIDAllocator::Seq(highest));
		const ItemUID next = backend.itemUIDs.Next();
		foreach_const(it, seen) CHECK(*it != next);
		CHECK(ItemUIDAllocator::Seq(next) == ItemUIDAllocator::Seq(highest) + 1);

		PlayerProfile profile;
		CHECK(LoadIn(backend, AccountUID(52), RetailSeed(), &profile));
		foreach_const(it, profile.items) {
			foreach_const(s, seen) CHECK(*s != it->uid);
			CHECK(it->uid != next);
		}
		backend.Close();
	}

	RemoveDatabase(path);
}

static const i32 GEAR_SHOP = 170000001;
static const u32 NORMAL_ATT_GEAR = 132199191;
static const u32 UNIQUE_ATT_GEAR = 132199391;
static const u32 JUKEBOX_COIN = 137120001;

static ItemCatalogue g_Catalogue;

static bool LoadCatalogue()
{
	return g_Catalogue.Load(L"gamedata");
}

static PlayerProfile ShopProfile(i64 gold)
{
	PlayerProfile profile;
	profile.accountUID = AccountUID(60);
	profile.gold = gold;
	return profile;
}

static void TestShopCatalogue()
{
	CHECK(g_Catalogue.items.size() == 754);
	CHECK(g_Catalogue.propertyGroups.size() == 238);

	const ShopInfo* shop = g_Catalogue.FindShop(GEAR_SHOP);
	CHECK(shop && shop->items.size() == 18);
	if(shop && shop->items.size() == 18) {
		CHECK(shop->items[0] == (ItemDocIndex)NORMAL_ATT_GEAR);
		CHECK(shop->items[17] == (ItemDocIndex)132399394);
		CHECK(shop->Position((ItemDocIndex)UNIQUE_ATT_GEAR) == 9);
	}
	CHECK(g_Catalogue.NpcShop(100036891) == GEAR_SHOP);
	CHECK(g_Catalogue.NpcShop(100036954) == GEAR_SHOP);
	CHECK(g_Catalogue.NpcShop(100036894) == 0);

	const ItemInfo* gear = g_Catalogue.FindItem((ItemDocIndex)NORMAL_ATT_GEAR);
	CHECK(gear && gear->kind == ItemKind::GEAR && gear->inventoryTab == 0 && gear->maxStack == 1);
	CHECK(gear && gear->buyWithGold && gear->buyValue == 250 && gear->sellValue == 50 && gear->sellableToShop);
	CHECK(gear && gear->optionGroup == 721003101);

	const ItemPropertyGroup* group = g_Catalogue.FindPropertyGroup(721003101);
	CHECK(group && group->property.type == ItemPropertyType::STAT_TYPE);
	CHECK(group && group->property.typeDetail == StatTypeFromName("STAT_TYPE_ATTACK") && group->property.typeDetail == 6);
	CHECK(group && group->property.valueType == ItemValueType::MUL && group->property.value == 0.8f);

	const ItemInfo* coin = g_Catalogue.FindItem((ItemDocIndex)JUKEBOX_COIN);
	CHECK(coin && coin->kind == ItemKind::ETC && coin->inventoryTab == 1 && coin->maxStack == 99);
	CHECK(coin && !coin->buyWithGold && !coin->sellableToShop);
}

static void TestShopBuyRefusals()
{
	ItemUIDAllocator uids;
	uids.Reset(500);
	ShopBuyPlan plan;

	PlayerProfile poor = ShopProfile(750);
	CHECK(PlanShopBuy(g_Catalogue, poor, GEAR_SHOP, (ItemDocIndex)UNIQUE_ATT_GEAR, 1, uids, &plan) == ErrorType::ITEM_BUY_NOT_ENOUGH_MONEY);
	CHECK(PlanShopBuy(g_Catalogue, poor, GEAR_SHOP, (ItemDocIndex)NORMAL_ATT_GEAR, 4, uids, &plan) == ErrorType::ITEM_BUY_NOT_ENOUGH_MONEY);
	CHECK(PlanShopBuy(g_Catalogue, poor, GEAR_SHOP, (ItemDocIndex)132199998, 1, uids, &plan) == ErrorType::ITEM_BUY_INVALID_ITEM);
	CHECK(PlanShopBuy(g_Catalogue, poor, 0, (ItemDocIndex)NORMAL_ATT_GEAR, 1, uids, &plan) == ErrorType::ITEM_BUY_INVALID_ITEM);
	CHECK(PlanShopBuy(g_Catalogue, poor, 170000022, (ItemDocIndex)NORMAL_ATT_GEAR, 1, uids, &plan) == ErrorType::ITEM_BUY_INVALID_ITEM);
	CHECK(PlanShopBuy(g_Catalogue, poor, 170000022, (ItemDocIndex)137110005, 1, uids, &plan) == ErrorType::ITEM_BUY_CANNOT_BUY);
	CHECK(PlanShopBuy(g_Catalogue, poor, GEAR_SHOP, (ItemDocIndex)NORMAL_ATT_GEAR, 0, uids, &plan) == ErrorType::ITEM_BUY_CANNOT_BUY);
	CHECK(PlanShopBuy(g_Catalogue, poor, GEAR_SHOP, (ItemDocIndex)NORMAL_ATT_GEAR, SHOP_BUY_MAX_COUNT + 1, uids, &plan) == ErrorType::ITEM_BUY_CANNOT_BUY);
	CHECK(uids.LastSeq() == 500);

	PlayerProfile full = ShopProfile(100000);
	for(i32 i = 0; i < 23; i++) {
		full.AddItem(MakeItem(uids.Next(), InvenType::INVENTORY, InventorySlot(0, i), NORMAL_ATT_GEAR, 1));
	}
	const u32 seqBefore = uids.LastSeq();
	CHECK(PlanShopBuy(g_Catalogue, full, GEAR_SHOP, (ItemDocIndex)NORMAL_ATT_GEAR, 2, uids, &plan) == ErrorType::ITEM_BUY_INVEN_FULL);
	CHECK(uids.LastSeq() == seqBefore);
	CHECK(PlanShopBuy(g_Catalogue, full, GEAR_SHOP, (ItemDocIndex)NORMAL_ATT_GEAR, 1, uids, &plan) == ErrorType::SUCCESS);
	CHECK(plan.items.size() == 1 && plan.items[0].slot == InventorySlot(0, 23));
	ApplyShopBuy(&full, plan);
	CHECK(full.gold == 100000 - 250);
	CHECK(PlanShopBuy(g_Catalogue, full, GEAR_SHOP, (ItemDocIndex)NORMAL_ATT_GEAR, 1, uids, &plan) == ErrorType::ITEM_BUY_INVEN_FULL);
	full.lines[0] = 5;
	CHECK(PlanShopBuy(g_Catalogue, full, GEAR_SHOP, (ItemDocIndex)NORMAL_ATT_GEAR, 6, uids, &plan) == ErrorType::SUCCESS);
	CHECK(plan.items.size() == 6 && plan.price == 1500 && plan.items[5].slot == InventorySlot(0, 29));
}

static void TestItemGrantTopsUpStacks()
{
	const ItemInfo* info = g_Catalogue.FindItem((ItemDocIndex)137120001);
	CHECK(info && info->maxStack == 99 && info->inventoryTab >= 0);
	if(!info || info->inventoryTab < 0) return;
	const i32 tab = info->inventoryTab;

	SqliteGameStore backend;
	CHECK(backend.Open(":memory:"));
	const AccountUID uid = AccountUID(61);
	PlayerProfile profile;
	CHECK(LoadIn(backend, uid, RetailSeed(), &profile));

	const ProfileItem full = MakeItem(backend.itemUIDs.Next(), InvenType::INVENTORY, InventorySlot(tab, 0), 137120001, 99);
	const ProfileItem low = MakeItem(backend.itemUIDs.Next(), InvenType::INVENTORY, InventorySlot(tab, 2), 137120001, 90);
	const ProfileItem stored = MakeItem(backend.itemUIDs.Next(), InvenType::WAREHOUSE, 0, 137120001, 5);
	profile.AddItem(full);
	profile.AddItem(low);
	profile.AddItem(stored);
	CHECK(InJob(backend, [&]() { return backend.AddItem(uid, full, Note(AssetChangeReason::BUILDER_COMMAND)) && backend.AddItem(uid, low, Note(AssetChangeReason::BUILDER_COMMAND)) && backend.AddItem(uid, stored, Note(AssetChangeReason::BUILDER_COMMAND)); }));

	eastl::vector<ProfileItem> added;
	eastl::vector<ItemStackGrow> grown;
	CHECK(PlanItemGrant(g_Catalogue, profile, (ItemDocIndex)137120001, 5, backend.itemUIDs, &added, &grown) == ErrorType::SUCCESS);
	CHECK(added.empty() && grown.size() == 1 && grown[0].uid == low.uid && grown[0].count == 5);

	CHECK(PlanItemGrant(g_Catalogue, profile, (ItemDocIndex)137120001, 15, backend.itemUIDs, &added, &grown) == ErrorType::SUCCESS);
	CHECK(grown.size() == 1 && grown[0].uid == low.uid && grown[0].count == 9);
	CHECK(added.size() == 1 && added[0].count == 6 && added[0].slot == InventorySlot(tab, 1));
	ApplyItemGrant(&profile, added, grown);
	CHECK(InJob(backend, [&]() { return WriteItemGrant(backend, uid, added, grown, AssetChangeReason::TRADE, 3000); }));

	eastl::vector<ProfileItem> notices;
	ItemGrantNotices(profile, added, grown, &notices);
	CHECK(notices.size() == 2 && notices[0].uid == low.uid && notices[0].count == 99 && notices[1].count == 6);

	PlayerProfile reloaded;
	CHECK(LoadIn(backend, uid, RetailSeed(), &reloaded));
	CHECK(reloaded.FindItem(low.uid) && reloaded.FindItem(low.uid)->count == 99);
	CHECK(reloaded.FindItem(full.uid) && reloaded.FindItem(full.uid)->count == 99);
	CHECK(reloaded.FindItem(stored.uid) && reloaded.FindItem(stored.uid)->count == 5);
	CHECK(added.size() == 1 && reloaded.FindItem(added[0].uid) && reloaded.FindItem(added[0].uid)->count == 6);

	PlayerProfile packed = ShopProfile(0);
	for(i32 i = 0; i < packed.lines[tab] * ContainerSlotsPerLine(tab); i++) {
		packed.AddItem(MakeItem(backend.itemUIDs.Next(), InvenType::INVENTORY, InventorySlot(tab, i), 137120001, i == 3 ? 97 : 99));
	}
	CHECK(PlanItemGrant(g_Catalogue, packed, (ItemDocIndex)137120001, 2, backend.itemUIDs, &added, &grown) == ErrorType::SUCCESS);
	CHECK(added.empty() && grown.size() == 1 && grown[0].count == 2);
	CHECK(PlanItemGrant(g_Catalogue, packed, (ItemDocIndex)137120001, 3, backend.itemUIDs, &added, &grown) == ErrorType::ITEM_BUY_INVEN_FULL);
	CHECK(grown.empty() && added.empty());

	backend.Close();
}

static void TestShopSellRefusals()
{
	ItemUIDAllocator uids;
	uids.Reset(700);
	ShopSellPlan plan;

	PlayerProfile profile = ShopProfile(0);
	const ItemUID gear = uids.Next();
	const ItemUID coin = uids.Next();
	const ItemUID stored = uids.Next();
	const ItemUID unknown = uids.Next();
	profile.AddItem(MakeItem(gear, InvenType::INVENTORY, InventorySlot(0, 0), NORMAL_ATT_GEAR, 1));
	profile.AddItem(MakeItem(coin, InvenType::INVENTORY, InventorySlot(1, 0), JUKEBOX_COIN, 5));
	profile.AddItem(MakeItem(stored, InvenType::WAREHOUSE, 0, NORMAL_ATT_GEAR, 1));
	profile.AddItem(MakeItem(unknown, InvenType::INVENTORY, InventorySlot(1, 1), 999, 1));

	ShopSellRequest requests[2];
	requests[0] = ShopSellRequest{ coin, 1 };
	CHECK(PlanShopSell(g_Catalogue, profile, requests, 1, &plan) == ErrorType::ITEM_SELL_CANNOT_SELL);
	requests[0] = ShopSellRequest{ unknown, 1 };
	CHECK(PlanShopSell(g_Catalogue, profile, requests, 1, &plan) == ErrorType::ITEM_SELL_INVALID_ITEM);
	requests[0] = ShopSellRequest{ stored, 1 };
	CHECK(PlanShopSell(g_Catalogue, profile, requests, 1, &plan) == ErrorType::ITEM_SELL_DONOT_HAVE);
	requests[0] = ShopSellRequest{ (ItemUID)(ITEM_UID_TAG | 9999), 1 };
	CHECK(PlanShopSell(g_Catalogue, profile, requests, 1, &plan) == ErrorType::ITEM_SELL_DONOT_HAVE);
	requests[0] = ShopSellRequest{ gear, 2 };
	CHECK(PlanShopSell(g_Catalogue, profile, requests, 1, &plan) == ErrorType::ITEM_SELL_DONOT_HAVE);
	requests[0] = ShopSellRequest{ gear, 0 };
	CHECK(PlanShopSell(g_Catalogue, profile, requests, 1, &plan) == ErrorType::ITEM_SELL_DONOT_HAVE);
	requests[0] = ShopSellRequest{ gear, 1 };
	requests[1] = ShopSellRequest{ gear, 1 };
	CHECK(PlanShopSell(g_Catalogue, profile, requests, 2, &plan) == ErrorType::ITEM_SELL_DONOT_HAVE);
	requests[1] = ShopSellRequest{ coin, 1 };
	CHECK(PlanShopSell(g_Catalogue, profile, requests, 2, &plan) == ErrorType::ITEM_SELL_CANNOT_SELL);
	CHECK(PlanShopSell(g_Catalogue, profile, requests, 0, &plan) == ErrorType::ITEM_SELL_DONOT_HAVE);
	CHECK(profile.items.size() == 4 && profile.gold == 0);

	CHECK(PlanShopSell(g_Catalogue, profile, requests, 1, &plan) == ErrorType::SUCCESS);
	CHECK(plan.amount == 50 && plan.lines.size() == 1);
	ApplyShopSell(&profile, plan);
	CHECK(profile.gold == 50 && !profile.FindItem(gear));
}

static bool LoadVia(GameStore& store, u32 tag, AccountUID accountUID, PlayerProfile* out)
{
	store.QueueLoadProfile(tag, accountUID);
	ProfileLoaded loaded;
	if(!WaitLoaded(store, &loaded)) return false;
	*out = loaded.profile;
	return true;
}

static void TestShopBuyAndSellPersist()
{
	const char* path = "test_game_store_shop.db";
	RemoveDatabase(path);
	const AccountUID uid = AccountUID(61);
	ItemUID bought = ItemUID::INVALID;

	{
		SqliteGameStore backend;
		GameStore store;
		GameStoreOptions options = TestOptions();
		options.seed = RetailSeed();
		CHECK(store.Start(&backend, path, options));

		PlayerProfile profile;
		CHECK(LoadVia(store, 1, uid, &profile));
		CHECK(profile.gold == 1000 && profile.items.size() == 2);

		i64 ledgerBefore = -1;
		store.QueueWrite("Count", [&](GameStoreBackend&) { ledgerBefore = CountLedger(backend, uid); return true; });

		ShopBuyPlan buy;
		CHECK(PlanShopBuy(g_Catalogue, profile, GEAR_SHOP, (ItemDocIndex)NORMAL_ATT_GEAR, 1, store.ItemUIDs(), &buy) == ErrorType::SUCCESS);
		CHECK(buy.price == 250 && buy.items.size() == 1);
		if(buy.items.size() != 1) return;
		bought = buy.items[0].uid;
		CHECK(buy.items[0].slot == InventorySlot(0, 2) && buy.items[0].propertyGroup == 721003101);
		CHECK(buy.items[0].properties.size() == 1 && buy.items[0].properties[0].fixed == 1 && buy.items[0].properties[0].value == 0.8f);
		ApplyShopBuy(&profile, buy);
		CHECK(profile.gold == 750);
		store.QueueWrite("ShopBuy", [uid, buy](GameStoreBackend& b) { return WriteShopBuy(b, uid, buy, 3000); });

		i64 ledgerAfterBuy = -1;
		LedgerRow lastBuy = {};
		store.QueueWrite("Count", [&](GameStoreBackend&) { ledgerAfterBuy = CountLedger(backend, uid); return LastLedger(backend, uid, &lastBuy); });

		ShopBuyPlan tooDear;
		CHECK(PlanShopBuy(g_Catalogue, profile, GEAR_SHOP, (ItemDocIndex)UNIQUE_ATT_GEAR, 1, store.ItemUIDs(), &tooDear) == ErrorType::ITEM_BUY_NOT_ENOUGH_MONEY);

		PlayerProfile reloaded;
		CHECK(LoadVia(store, 2, uid, &reloaded));
		CHECK(ledgerAfterBuy == ledgerBefore + 2);
		CHECK(lastBuy.asset == (i64)LedgerAsset::ITEM && lastBuy.reason == (i64)AssetChangeReason::SHOP_BUY_ITEM && lastBuy.docIndex == NORMAL_ATT_GEAR && lastBuy.itemUID == (i64)(u32)bought);
		CHECK(reloaded.gold == 750 && reloaded.items.size() == 3);
		const ProfileItem* row = reloaded.FindItem(bought);
		CHECK(row && row->docIndex == (ItemDocIndex)NORMAL_ATT_GEAR && row->propertyGroup == 721003101 && row->properties.size() == 1);
		if(row && row->properties.size() == 1) {
			CHECK(row->properties[0].type == (u8)ItemPropertyType::STAT_TYPE && row->properties[0].typeDetail == 6);
			CHECK(row->properties[0].valueType == (u8)ItemValueType::MUL && row->properties[0].value == 0.8f && row->properties[0].fixed == 1);
		}

		ShopSellRequest request{ bought, 1 };
		ShopSellPlan sell;
		CHECK(PlanShopSell(g_Catalogue, reloaded, &request, 1, &sell) == ErrorType::SUCCESS);
		CHECK(sell.amount == 50);
		ApplyShopSell(&reloaded, sell);
		CHECK(reloaded.gold == 800 && !reloaded.FindItem(bought));
		store.QueueWrite("ShopSell", [uid, sell](GameStoreBackend& b) { return WriteShopSell(b, uid, sell, 3100); });

		LedgerRow lastSell = {};
		store.QueueWrite("Last", [&](GameStoreBackend&) { return LastLedger(backend, uid, &lastSell); });
		store.Shutdown();
		CHECK(store.FailedJobCount() == 0);
		CHECK(lastSell.asset == (i64)LedgerAsset::GOLD && lastSell.delta == 50 && lastSell.balance == 800 && lastSell.reason == (i64)AssetChangeReason::SHOP_SELL_ITEM);
	}

	{
		SqliteGameStore backend;
		CHECK(backend.Open(path));
		PlayerProfile profile;
		CHECK(LoadIn(backend, uid, RetailSeed(), &profile));
		CHECK(profile.gold == 800);
		CHECK(profile.items.size() == 2 && !profile.FindItem(bought));
		backend.Close();
	}

	RemoveDatabase(path);
}

static void TestShopBuyRollsBackWhenItemInsertFails()
{
	SqliteGameStore backend;
	GameStore store;
	GameStoreOptions options = TestOptions();
	options.seed = RetailSeed();
	CHECK(store.Start(&backend, ":memory:", options));
	const AccountUID uid = AccountUID(62);

	PlayerProfile profile;
	CHECK(LoadVia(store, 1, uid, &profile));

	ShopBuyPlan buy;
	CHECK(PlanShopBuy(g_Catalogue, profile, GEAR_SHOP, (ItemDocIndex)NORMAL_ATT_GEAR, 2, store.ItemUIDs(), &buy) == ErrorType::SUCCESS);
	CHECK(buy.items.size() == 2);
	if(buy.items.size() != 2) return;

	const ProfileItem squatter = MakeItem(store.AllocateItemUID(), InvenType::INVENTORY, buy.items[1].slot, UNIQUE_ATT_GEAR, 1);
	store.QueueWrite("Squat", [uid, squatter](GameStoreBackend& b) { return b.AddItem(uid, squatter, Note(AssetChangeReason::MAIL_ATTACHMENT)); });

	i64 ledgerBefore = -1;
	store.QueueWrite("Count", [&](GameStoreBackend&) { ledgerBefore = CountLedger(backend, uid); return true; });
	store.QueueWrite("ShopBuy", [uid, buy](GameStoreBackend& b) { return WriteShopBuy(b, uid, buy, 3000); });
	i64 ledgerAfter = -1;
	store.QueueWrite("Count", [&](GameStoreBackend&) { ledgerAfter = CountLedger(backend, uid); return true; });

	PlayerProfile reloaded;
	CHECK(LoadVia(store, 2, uid, &reloaded));
	CHECK(store.FailedJobCount() == 1);
	CHECK(ledgerBefore >= 0 && ledgerAfter == ledgerBefore);
	CHECK(reloaded.gold == 1000);
	CHECK(reloaded.items.size() == 3);
	CHECK(!reloaded.FindItem(buy.items[0].uid) && !reloaded.FindItem(buy.items[1].uid));
	CHECK(reloaded.FindItem(squatter.uid));

	store.Shutdown();
}

static void TestShopSellRollsBackWhenGrantFails()
{
	SqliteGameStore backend;
	GameStore store;
	GameStoreOptions options = TestOptions();
	options.seed = RetailSeed();
	CHECK(store.Start(&backend, ":memory:", options));
	const AccountUID uid = AccountUID(63);

	PlayerProfile profile;
	CHECK(LoadVia(store, 1, uid, &profile));
	CHECK(profile.items.size() == 2);
	if(profile.items.size() != 2) return;

	ShopSellRequest request{ profile.items[0].uid, 1 };
	ShopSellPlan sell;
	CHECK(PlanShopSell(g_Catalogue, profile, &request, 1, &sell) == ErrorType::SUCCESS);
	CHECK(sell.amount == 100);

	store.QueueWrite("Rich", [uid](GameStoreBackend& b) { return b.GrantCurrency(uid, Currency::GOLD, CURRENCY_MAX - 1000 - 50, Note(AssetChangeReason::BUILDER_COMMAND)); });
	store.QueueWrite("ShopSell", [uid, sell](GameStoreBackend& b) { return WriteShopSell(b, uid, sell, 3000); });

	PlayerProfile reloaded;
	CHECK(LoadVia(store, 2, uid, &reloaded));
	CHECK(store.FailedJobCount() == 1);
	CHECK(reloaded.gold == CURRENCY_MAX - 50);
	CHECK(reloaded.items.size() == 2 && reloaded.FindItem(request.uid));

	store.Shutdown();
}

struct FakeDirectory: AccountDirectory
{
	struct Entry
	{
		AccountUID uid;
		WideString nickname;
	};

	eastl::vector<Entry> entries;
	bool failing = false;

	void Add(u32 uid, const wchar* nickname)
	{
		entries.push_back(Entry{ (AccountUID)uid, WideString(nickname) });
	}

	DirectoryLookup FindByNickname(const wchar* nickname, i32 nicknameLen, AccountUID* outUID, WideString* outNickname) override
	{
		if(failing) return DirectoryLookup::FAILED;
		foreach_const(it, entries) {
			if(SameNickname(it->nickname.data(), (i32)it->nickname.size(), nickname, nicknameLen)) {
				*outUID = it->uid;
				*outNickname = it->nickname;
				return DirectoryLookup::FOUND;
			}
		}
		return DirectoryLookup::NOT_FOUND;
	}

	NicknameResult CheckNickname(AccountUID, const wchar*, i32, i64) override { return NicknameResult::DATABASE_FAILURE; }
	NicknameResult RenameNickname(AccountUID, const wchar*, i32, i64) override { return NicknameResult::DATABASE_FAILURE; }

	DirectoryLookup FindNickname(AccountUID accountUID, WideString* outNickname) override
	{
		if(failing) return DirectoryLookup::FAILED;
		foreach_const(it, entries) {
			if(it->uid == accountUID) {
				*outNickname = it->nickname;
				return DirectoryLookup::FOUND;
			}
		}
		return DirectoryLookup::NOT_FOUND;
	}
};

static const AccountUID ALICE = AccountUID(101);
static const AccountUID BOB = AccountUID(102);
static const AccountUID CAROL = AccountUID(103);
static const AccountUID DAVE = AccountUID(104);

static void FillDirectory(FakeDirectory* directory)
{
	directory->Add(101, L"Alice");
	directory->Add(102, L"Bob");
	directory->Add(103, L"Carol");
	directory->Add(104, L"Dave");
}

static GameStoreOptions SocialOptions(AccountDirectory* directory)
{
	GameStoreOptions options = TestOptions();
	options.seed = RetailSeed();
	options.directory = directory;
	return options;
}

static ErrorType Request(SqliteGameStore& backend, AccountUID from, AccountUID to, const SocialLimits& limits = SocialLimits())
{
	ErrorType r = ErrorType::SUCCESS;
	if(!InJob(backend, [&]() { return backend.AddFriendRequest(from, to, 4000, limits, &r); })) return ErrorType::FRIEND_REQUEST_DB_ERROR;
	return r;
}

static ErrorType Respond(SqliteGameStore& backend, AccountUID me, AccountUID requester, bool accept, const SocialLimits& limits = SocialLimits())
{
	ErrorType r = ErrorType::SUCCESS;
	if(!InJob(backend, [&]() { return backend.RespondFriendRequest(me, requester, accept, 4100, limits, &r); })) return ErrorType::FRIEND_RESPONSE_DB_ERROR;
	return r;
}

static ErrorType Unfriend(SqliteGameStore& backend, AccountUID me, AccountUID other)
{
	ErrorType r = ErrorType::SUCCESS;
	if(!InJob(backend, [&]() { return backend.RemoveFriend(me, other, &r); })) return ErrorType::FRIEND_REMOVE_DB_ERROR;
	return r;
}

static ErrorType Flag(SqliteGameStore& backend, AccountUID me, AccountUID other, FriendFlag flag, bool on)
{
	ErrorType r = ErrorType::SUCCESS;
	if(!InJob(backend, [&]() { return backend.SetFriendFlag(me, other, flag, on, &r); })) return ErrorType::FRIEND_FAVORITE_DB_ERROR;
	return r;
}

static ErrorType Block(SqliteGameStore& backend, AccountUID me, AccountUID other, const SocialLimits& limits = SocialLimits())
{
	ErrorType r = ErrorType::SUCCESS;
	if(!InJob(backend, [&]() { return backend.AddBlock(me, other, 4200, limits, &r); })) return ErrorType::BLOCK_USER_DB_ERROR;
	return r;
}

static ErrorType Unblock(SqliteGameStore& backend, AccountUID me, AccountUID other)
{
	ErrorType r = ErrorType::SUCCESS;
	if(!InJob(backend, [&]() { return backend.RemoveBlock(me, other, &r); })) return ErrorType::BLOCK_USER_DB_ERROR;
	return r;
}

static void OpenSocial(SqliteGameStore* backend)
{
	CHECK(backend->Open(":memory:"));
	PlayerProfile ignored;
	for(u32 uid = 101; uid <= 104; uid++) {
		CHECK(LoadIn(*backend, (AccountUID)uid, RetailSeed(), &ignored));
	}
}

static void TestFriendRequestAcceptRoundTrip()
{
	SqliteGameStore backend;
	OpenSocial(&backend);

	CHECK(Request(backend, ALICE, BOB) == ErrorType::SUCCESS);
	CHECK(Request(backend, ALICE, BOB) == ErrorType::FRIEND_REQUEST_ALREADY_SENT);
	CHECK(Request(backend, BOB, ALICE) == ErrorType::FRIEND_REQUEST_ALREADY_SENT);
	CHECK(Request(backend, ALICE, ALICE) == ErrorType::FRIEND_REQUEST_YOURSELF);

	PlayerProfile alice, bob;
	CHECK(LoadIn(backend, ALICE, RetailSeed(), &alice));
	CHECK(LoadIn(backend, BOB, RetailSeed(), &bob));
	CHECK(alice.requestsOut.size() == 1 && alice.requestsOut[0].accountUID == BOB && alice.requestsOut[0].at == 4000);
	CHECK(alice.requestsIn.empty());
	CHECK(bob.requestsIn.size() == 1 && bob.requestsIn[0].accountUID == ALICE);
	CHECK(bob.requestsIn[0].peer.leaderClass == ClassType::LAUNCHER);

	CHECK(Respond(backend, ALICE, BOB, true) == ErrorType::FRIEND_RESPONSE_NOT_FOUND);
	CHECK(Respond(backend, BOB, ALICE, true) == ErrorType::SUCCESS);
	CHECK(Respond(backend, BOB, ALICE, true) == ErrorType::FRIEND_RESPONSE_NOT_FOUND);
	CHECK(Request(backend, BOB, ALICE) == ErrorType::FRIEND_REQUEST_ALREADY_FRIEND);

	CHECK(LoadIn(backend, ALICE, RetailSeed(), &alice));
	CHECK(LoadIn(backend, BOB, RetailSeed(), &bob));
	CHECK(alice.friends.size() == 1 && alice.friends[0].accountUID == BOB && alice.friends[0].addedAt == 4100);
	CHECK(!alice.friends[0].favorite && !alice.friends[0].comrade);
	CHECK(bob.friends.size() == 1 && bob.friends[0].accountUID == ALICE);
	CHECK(alice.requestsOut.empty() && bob.requestsIn.empty());
	CHECK(alice.FindFriend(BOB) && !alice.FindFriend(CAROL));

	backend.Close();
}

static void TestFriendRefuse()
{
	SqliteGameStore backend;
	OpenSocial(&backend);

	CHECK(Request(backend, CAROL, DAVE) == ErrorType::SUCCESS);
	CHECK(Respond(backend, DAVE, CAROL, false) == ErrorType::SUCCESS);
	CHECK(Respond(backend, DAVE, CAROL, false) == ErrorType::FRIEND_RESPONSE_NOT_FOUND);

	PlayerProfile carol, dave;
	CHECK(LoadIn(backend, CAROL, RetailSeed(), &carol));
	CHECK(LoadIn(backend, DAVE, RetailSeed(), &dave));
	CHECK(carol.friends.empty() && dave.friends.empty());
	CHECK(carol.requestsOut.empty() && dave.requestsIn.empty());
	CHECK(Request(backend, CAROL, DAVE) == ErrorType::SUCCESS);

	backend.Close();
}

static void TestFriendRemove()
{
	SqliteGameStore backend;
	OpenSocial(&backend);

	CHECK(Unfriend(backend, ALICE, BOB) == ErrorType::FRIEND_REMOVE_NOT_FOUND);
	CHECK(Request(backend, ALICE, BOB) == ErrorType::SUCCESS);
	CHECK(Respond(backend, BOB, ALICE, true) == ErrorType::SUCCESS);
	CHECK(Unfriend(backend, BOB, ALICE) == ErrorType::SUCCESS);
	CHECK(Unfriend(backend, ALICE, BOB) == ErrorType::FRIEND_REMOVE_NOT_FOUND);

	PlayerProfile alice, bob;
	CHECK(LoadIn(backend, ALICE, RetailSeed(), &alice));
	CHECK(LoadIn(backend, BOB, RetailSeed(), &bob));
	CHECK(alice.friends.empty() && bob.friends.empty());

	backend.Close();
}

static void TestFriendFavoriteAndComrade()
{
	SqliteGameStore backend;
	OpenSocial(&backend);

	CHECK(Flag(backend, ALICE, BOB, FriendFlag::FAVORITE, true) == ErrorType::FRIEND_FAVORITE_NOT_FOUND);
	CHECK(Flag(backend, ALICE, BOB, FriendFlag::COMRADE, true) == ErrorType::FRIEND_COMRADE_NOT_FRIEND);
	CHECK(Flag(backend, ALICE, ALICE, FriendFlag::COMRADE, true) == ErrorType::FRIEND_COMRADE_YOURSELF);
	CHECK(Request(backend, ALICE, BOB) == ErrorType::SUCCESS);
	CHECK(Respond(backend, BOB, ALICE, true) == ErrorType::SUCCESS);
	CHECK(Flag(backend, ALICE, BOB, FriendFlag::FAVORITE, true) == ErrorType::SUCCESS);
	CHECK(Flag(backend, ALICE, BOB, FriendFlag::FAVORITE, true) == ErrorType::SUCCESS);
	CHECK(Flag(backend, BOB, ALICE, FriendFlag::COMRADE, true) == ErrorType::SUCCESS);

	PlayerProfile alice, bob;
	CHECK(LoadIn(backend, ALICE, RetailSeed(), &alice));
	CHECK(LoadIn(backend, BOB, RetailSeed(), &bob));
	CHECK(alice.friends.size() == 1 && alice.friends[0].favorite && !alice.friends[0].comrade);
	CHECK(bob.friends.size() == 1 && !bob.friends[0].favorite && bob.friends[0].comrade);

	CHECK(Flag(backend, ALICE, BOB, FriendFlag::FAVORITE, false) == ErrorType::SUCCESS);
	CHECK(LoadIn(backend, ALICE, RetailSeed(), &alice));
	CHECK(!alice.friends[0].favorite);

	alice.SetFriendFlag(BOB, FriendFlag::COMRADE, true);
	CHECK(alice.FindFriend(BOB)->comrade);

	backend.Close();
}

static void TestBlockPreventsRequest()
{
	SqliteGameStore backend;
	OpenSocial(&backend);

	CHECK(Request(backend, BOB, ALICE) == ErrorType::SUCCESS);
	CHECK(Block(backend, ALICE, BOB) == ErrorType::SUCCESS);
	CHECK(Block(backend, ALICE, BOB) == ErrorType::BLOCK_USER_ALREADY_BLOCKED);
	CHECK(Block(backend, ALICE, ALICE) == ErrorType::BLOCK_USER_YOURSELF);

	PlayerProfile alice;
	CHECK(LoadIn(backend, ALICE, RetailSeed(), &alice));
	CHECK(alice.requestsIn.empty());
	CHECK(alice.blocks.size() == 1 && alice.blocks[0].accountUID == BOB && alice.IsBlocking(BOB));

	CHECK(Request(backend, BOB, ALICE) == ErrorType::FRIEND_REQUEST_ALREADY_BLOCKED);
	CHECK(Request(backend, ALICE, BOB) == ErrorType::FRIEND_REQUEST_ALREADY_BLOCKED);

	bool blocked = false;
	CHECK(InJob(backend, [&]() { return backend.IsBlocked(ALICE, BOB, &blocked); }));
	CHECK(blocked);
	CHECK(InJob(backend, [&]() { return backend.IsBlocked(BOB, ALICE, &blocked); }));
	CHECK(!blocked);

	CHECK(Request(backend, CAROL, ALICE) == ErrorType::SUCCESS);
	CHECK(Block(backend, CAROL, ALICE) == ErrorType::BLOCK_USER_FRIEND_REQUESTED);
	CHECK(Block(backend, BOB, CAROL) == ErrorType::SUCCESS);
	CHECK(Respond(backend, ALICE, CAROL, true) == ErrorType::SUCCESS);

	CHECK(Request(backend, DAVE, CAROL) == ErrorType::SUCCESS);
	CHECK(Block(backend, DAVE, CAROL) == ErrorType::BLOCK_USER_FRIEND_REQUESTED);
	CHECK(Block(backend, CAROL, DAVE) == ErrorType::SUCCESS);
	CHECK(Respond(backend, CAROL, DAVE, true) == ErrorType::FRIEND_RESPONSE_NOT_FOUND);

	CHECK(Unblock(backend, ALICE, BOB) == ErrorType::SUCCESS);
	CHECK(Unblock(backend, ALICE, BOB) == ErrorType::BLOCK_USER_NOT_BLOCKED);
	CHECK(Request(backend, BOB, ALICE) == ErrorType::SUCCESS);

	// Blocking a friend ends the friendship on both sides.
	CHECK(Block(backend, ALICE, CAROL) == ErrorType::SUCCESS);
	CHECK(LoadIn(backend, ALICE, RetailSeed(), &alice));
	CHECK(!alice.FindFriend(CAROL) && alice.IsBlocking(CAROL));
	PlayerProfile carol;
	CHECK(LoadIn(backend, CAROL, RetailSeed(), &carol));
	CHECK(!carol.FindFriend(ALICE) && !carol.IsBlocking(ALICE));
	CHECK(Unblock(backend, ALICE, CAROL) == ErrorType::SUCCESS);
	CHECK(LoadIn(backend, ALICE, RetailSeed(), &alice));
	CHECK(!alice.FindFriend(CAROL));

	backend.Close();
}

static void TestSocialLimits()
{
	SqliteGameStore backend;
	OpenSocial(&backend);
	SocialLimits limits;
	limits.maxFriends = 1;
	limits.maxBlocks = 1;
	limits.maxPendingRequests = 1;

	CHECK(Request(backend, BOB, ALICE, limits) == ErrorType::SUCCESS);
	CHECK(Request(backend, CAROL, ALICE, limits) == ErrorType::FRIEND_REQUEST_OVERFLOW);
	CHECK(Request(backend, CAROL, DAVE, limits) == ErrorType::SUCCESS);
	CHECK(Respond(backend, ALICE, BOB, true, limits) == ErrorType::SUCCESS);

	CHECK(Request(backend, ALICE, CAROL, limits) == ErrorType::FRIEND_RESPONSE_MY_LIST_IS_FULL);
	CHECK(Request(backend, CAROL, ALICE, limits) == ErrorType::SUCCESS);
	CHECK(Respond(backend, ALICE, CAROL, true, limits) == ErrorType::FRIEND_RESPONSE_MY_LIST_IS_FULL);
	CHECK(Request(backend, BOB, DAVE, limits) == ErrorType::FRIEND_RESPONSE_MY_LIST_IS_FULL);
	CHECK(Respond(backend, DAVE, CAROL, false, limits) == ErrorType::SUCCESS);
	CHECK(Request(backend, DAVE, BOB, limits) == ErrorType::SUCCESS);
	CHECK(Respond(backend, BOB, DAVE, true, limits) == ErrorType::FRIEND_RESPONSE_MY_LIST_IS_FULL);

	SocialLimits wide = limits;
	wide.maxFriends = 2;
	CHECK(Respond(backend, ALICE, CAROL, true, wide) == ErrorType::SUCCESS);
	CHECK(Request(backend, DAVE, ALICE, wide) == ErrorType::SUCCESS);
	CHECK(Respond(backend, DAVE, ALICE, false, wide) == ErrorType::FRIEND_RESPONSE_NOT_FOUND);
	CHECK(Request(backend, ALICE, DAVE, wide) == ErrorType::FRIEND_REQUEST_ALREADY_SENT);
	CHECK(Respond(backend, ALICE, DAVE, false, wide) == ErrorType::SUCCESS);

	SqliteGameStore other;
	OpenSocial(&other);
	CHECK(Request(other, ALICE, BOB) == ErrorType::SUCCESS);
	CHECK(Respond(other, BOB, ALICE, true) == ErrorType::SUCCESS);
	CHECK(Request(other, ALICE, DAVE, wide) == ErrorType::SUCCESS);
	CHECK(Respond(other, DAVE, ALICE, true, limits) == ErrorType::FRIEND_RESPONSE_TARGET_LIST_IS_FULL);
	CHECK(Respond(other, DAVE, ALICE, true, wide) == ErrorType::SUCCESS);
	other.Close();

	CHECK(Block(backend, BOB, CAROL, limits) == ErrorType::SUCCESS);
	CHECK(Block(backend, BOB, ALICE, limits) == ErrorType::BLOCK_USER_MAX_LIMIT);

	backend.Close();
}

static bool RunTask(GameStore& store, const char* name, GameStoreTask task)
{
	bool finished = false, result = false;
	store.QueueTask(name, task, [&finished, &result](bool ok, u64) {
		finished = true;
		result = ok;
	});
	for(i32 i = 0; i < 5000 && !finished; i++) {
		store.RunFinishedTasks();
		if(!finished) EA::Thread::ThreadSleep(1);
	}
	return finished && result;
}

static void TestSocialReloadAcrossRestart()
{
	const char* path = "test_game_store_social.db";
	RemoveDatabase(path);
	FakeDirectory directory;
	FillDirectory(&directory);

	{
		SqliteGameStore backend;
		GameStore store;
		CHECK(store.Start(&backend, path, SocialOptions(&directory)));

		PlayerProfile ignored;
		for(u32 uid = 101; uid <= 104; uid++) CHECK(LoadVia(store, uid, (AccountUID)uid, &ignored));

		ErrorType result = ErrorType::SUCCESS;
		AccountUID found = AccountUID::INVALID;
		CHECK(RunTask(store, "Request", [&](GameStoreBackend& b, AccountDirectory& d) {
			WideString nickname;
			if(d.FindByNickname(L"bob", 3, &found, &nickname) != DirectoryLookup::FOUND) return false;
			return b.AddFriendRequest(ALICE, found, 5000, SocialLimits(), &result);
		}));
		CHECK(found == BOB && result == ErrorType::SUCCESS);
		CHECK(RunTask(store, "Accept", [&](GameStoreBackend& b, AccountDirectory&) { return b.RespondFriendRequest(BOB, ALICE, true, 5001, SocialLimits(), &result); }));
		CHECK(result == ErrorType::SUCCESS);
		CHECK(RunTask(store, "Favorite", [&](GameStoreBackend& b, AccountDirectory&) { return b.SetFriendFlag(ALICE, BOB, FriendFlag::FAVORITE, true, &result); }));
		CHECK(RunTask(store, "Block", [&](GameStoreBackend& b, AccountDirectory&) { return b.AddBlock(ALICE, DAVE, 5002, SocialLimits(), &result); }));
		CHECK(RunTask(store, "Request", [&](GameStoreBackend& b, AccountDirectory&) { return b.AddFriendRequest(CAROL, ALICE, 5003, SocialLimits(), &result); }));
		CHECK(RunTask(store, "Logout", [&](GameStoreBackend& b, AccountDirectory&) { return b.SetLastLogout(BOB, 4444) && b.SetStatusMessage(BOB, L"hi", 2, 4000); }));

		store.QueueTask("Fails", [](GameStoreBackend&, AccountDirectory&) { return false; }, [](bool ok, u64 seq) { CHECK(!ok && seq > 0); });
		store.Shutdown();
		CHECK(store.RunFinishedTasks() == 1);
		CHECK(store.FailedJobCount() == 1);
	}

	SqliteGameStore backend;
	GameStore store;
	CHECK(store.Start(&backend, path, SocialOptions(&directory)));

	PlayerProfile alice, bob;
	CHECK(LoadVia(store, 1, ALICE, &alice));
	CHECK(LoadVia(store, 2, BOB, &bob));
	CHECK(alice.friends.size() == 1 && alice.friends[0].nickname == L"Bob" && alice.friends[0].favorite);
	CHECK(alice.friends[0].peer.lastLogoutAt == 4444 && alice.friends[0].peer.statusMessage == L"hi");
	CHECK(alice.friends[0].peer.leaderClass == ClassType::LAUNCHER);
	CHECK(bob.friends.size() == 1 && bob.friends[0].nickname == L"Alice" && !bob.friends[0].favorite);
	CHECK(alice.blocks.size() == 1 && alice.blocks[0].nickname == L"Dave");
	CHECK(alice.requestsIn.size() == 1 && alice.requestsIn[0].nickname == L"Carol");
	CHECK(alice.FindFriendByNickname(L"BOB", 3) && !alice.FindFriendByNickname(L"Bo", 2));
	CHECK(alice.FindBlockByNickname(L"dave", 4) && alice.FindRequestInByNickname(L"carol", 5));

	directory.entries.erase(directory.entries.begin() + 3);
	CHECK(LoadVia(store, 3, ALICE, &alice));
	CHECK(alice.blocks.empty() && alice.friends.size() == 1);

	directory.failing = true;
	store.QueueLoadProfile(4, ALICE);
	EA::Thread::ThreadSleep(50);
	store.Shutdown();
	GameStore::LoadedList list;
	store.TransferLoaded(&list);
	CHECK(list.empty());
	CHECK(store.FailedJobCount() == 1);
	RemoveDatabase(path);
}

static void TestStoreSeqOrdersLoadsAndTasks()
{
	FakeDirectory directory;
	FillDirectory(&directory);
	SqliteGameStore backend;
	GameStore store;
	CHECK(store.Start(&backend, ":memory:", SocialOptions(&directory)));

	PlayerProfile before;
	CHECK(LoadVia(store, 1, ALICE, &before));
	u64 taskSeq = 0;
	bool finished = false;
	store.QueueTask("Seq", [](GameStoreBackend&, AccountDirectory&) { return true; }, [&](bool ok, u64 seq) {
		finished = ok;
		taskSeq = seq;
	});
	PlayerProfile after;
	CHECK(LoadVia(store, 2, ALICE, &after));
	for(i32 i = 0; i < 1000 && !finished; i++) {
		store.RunFinishedTasks();
		if(!finished) EA::Thread::ThreadSleep(1);
	}
	CHECK(finished);
	CHECK(before.storeSeq > 0 && before.storeSeq < taskSeq && taskSeq < after.storeSeq);
	store.Shutdown();
}

static void TestNicknameRules()
{
	CHECK(SameNickname(L"Alice", 5, L"aLICE", 5));
	CHECK(!SameNickname(L"Alice", 5, L"Alic", 4));
	CHECK(!SameNickname(L"Alice", 5, L"Alicf", 5));
	CHECK(IsNicknameWellFormed(L"Al", 2));
	CHECK(!IsNicknameWellFormed(L"A", 1));
	CHECK(!IsNicknameWellFormed(L"Al ice", 6));
	CHECK(!IsNicknameWellFormed(L"Al@ce", 5));
	CHECK(!IsNicknameWellFormed(L"ABCDEFGHIJKLMNOPQ", 17));
}

static ProfileMail PlayerDraft(AccountUID from, const wchar* fromNickname, const wchar* subject, const wchar* content)
{
	ProfileMail draft;
	draft.kind = MailKind::PLAYER;
	draft.fromUID = from;
	draft.fromNickname = fromNickname;
	draft.subject = subject;
	draft.content = content;
	return draft;
}

static ProfileMail SystemDraft(i64 money, u32 itemIndex, i32 count)
{
	ProfileMail draft;
	draft.kind = MailKind::SYSTEM;
	draft.gm = true;
	draft.fromNickname = L"System";
	draft.subject = L"Reward";
	draft.content = L"Take it";
	draft.money = money;
	if(itemIndex != 0) {
		MailItem item;
		item.docIndex = (ItemDocIndex)itemIndex;
		item.count = count;
		draft.items.push_back(item);
	}
	return draft;
}

static ErrorType SendMailIn(SqliteGameStore& backend, AccountDirectory& directory, AccountUID sender, const wchar* recipient, const ProfileMail& draft, i32 capacity, i64 expireSec, i64 now, MailSendResult* out)
{
	if(!InJob(backend, [&]() { return StoreMailSend(backend, directory, sender, WideString(recipient), draft, capacity, expireSec, now, out); })) return ErrorType::MAIL_WRITE_INVALID_NICKNAME;
	return out->result;
}

static i64 MailboxOf(SqliteGameStore& backend, u64 mailId)
{
	Statement select(backend.db, "SELECT mailbox FROM mails WHERE mail_id=?1");
	select.BindInt(1, (i64)mailId);
	if(select.Step() != StepResult::ROW) return -1;
	return select.ColumnInt(0);
}

static void TestMailWriteReadAcrossRestart()
{
	const char* path = "test_game_store_mail.db";
	RemoveDatabase(path);
	FakeDirectory directory;
	FillDirectory(&directory);

	WideString longContent;
	for(i32 i = 0; i < MAIL_CONTENT_MAX_LEN; i++) longContent.push_back((wchar)(L'a' + i % 26));
	u64 mailId = 0;

	{
		SqliteGameStore backend;
		OpenSocial(&backend);
		backend.Close();
		CHECK(backend.Open(path));
		PlayerProfile ignored;
		CHECK(LoadIn(backend, ALICE, RetailSeed(), &ignored));
		CHECK(LoadIn(backend, BOB, RetailSeed(), &ignored));

		MailSendResult sent;
		ProfileMail draft = PlayerDraft(ALICE, L"Alice", L"Hello Bob", longContent.data());
		CHECK(SendMailIn(backend, directory, ALICE, L"bob", draft, 50, 30 * 86400, 5000, &sent) == ErrorType::SUCCESS);
		CHECK(sent.targetUID == BOB && sent.targetNickname == L"Bob");
		CHECK(sent.mail.mailId == 1 && sent.mail.sentAt == 5000 && sent.mail.expireAt == 5000 + 30 * 86400);
		mailId = sent.mail.mailId;

		MailSendResult missing;
		CHECK(SendMailIn(backend, directory, ALICE, L"Nobody", draft, 50, 0, 5000, &missing) == ErrorType::MAIL_WRITE_INVALID_NICKNAME);

		MailSendResult self;
		CHECK(SendMailIn(backend, directory, ALICE, L"Alice", draft, 50, 0, 5001, &self) == ErrorType::SUCCESS);
		CHECK(self.mail.mailId == 2 && self.mail.expireAt == 0);
		backend.Close();
	}

	{
		SqliteGameStore backend;
		CHECK(backend.Open(path));
		PlayerProfile bob;
		CHECK(LoadIn(backend, BOB, RetailSeed(), &bob));
		CHECK(bob.mails.size() == 1);
		const ProfileMail* mail = bob.FindMail(mailId);
		CHECK(mail != nullptr);
		if(mail) {
			CHECK(mail->mailbox == MailBox::MAILBOX_INBOX && !mail->read && mail->kind == MailKind::PLAYER && !mail->gm);
			CHECK(mail->fromUID == ALICE && mail->fromNickname == L"Alice" && mail->subject == L"Hello Bob");
			CHECK(mail->content.size() == (size_t)MAIL_CONTENT_MAX_LEN && mail->content == longContent);
			CHECK(mail->sentAt == 5000 && mail->expireAt == 5000 + 30 * 86400 && !mail->HasAttachment());
		}
		MailCounts counts = bob.CountMail();
		CHECK(counts.inbox == 1 && counts.unreadInbox == 1 && counts.archive == 0);

		CHECK(InJob(backend, [&]() { return backend.MarkMailRead(BOB, mailId); }));
		CHECK(!InJob(backend, [&]() { return backend.MarkMailRead(ALICE, mailId); }));
		backend.Close();
	}

	{
		SqliteGameStore backend;
		CHECK(backend.Open(path));
		PlayerProfile bob, alice;
		CHECK(LoadIn(backend, BOB, RetailSeed(), &bob));
		CHECK(LoadIn(backend, ALICE, RetailSeed(), &alice));
		CHECK(bob.mails.size() == 1 && bob.mails[0].read);
		CHECK(bob.CountMail().unreadInbox == 0 && bob.CountMail().inbox == 1);
		CHECK(alice.mails.size() == 1 && alice.mails[0].fromUID == ALICE);
		backend.Close();
	}

	RemoveDatabase(path);
}

static void TestMailBlockedSender()
{
	SqliteGameStore backend;
	OpenSocial(&backend);
	FakeDirectory directory;
	FillDirectory(&directory);

	CHECK(Block(backend, BOB, ALICE) == ErrorType::SUCCESS);
	MailSendResult r;
	CHECK(SendMailIn(backend, directory, ALICE, L"Bob", PlayerDraft(ALICE, L"Alice", L"hi", L"hi"), 50, 0, 5000, &r) == ErrorType::MAIL_WRITE_BLOCKED);
	CHECK(SendMailIn(backend, directory, BOB, L"Alice", PlayerDraft(BOB, L"Bob", L"hi", L"hi"), 50, 0, 5000, &r) == ErrorType::SUCCESS);
	CHECK(SendMailIn(backend, directory, AccountUID::INVALID, L"Bob", SystemDraft(10, 0, 0), 0, 0, 5000, &r) == ErrorType::SUCCESS);

	PlayerProfile bob;
	CHECK(LoadIn(backend, BOB, RetailSeed(), &bob));
	CHECK(bob.mails.size() == 1 && bob.mails[0].kind == MailKind::SYSTEM && bob.mails[0].fromUID == AccountUID::INVALID);

	directory.failing = true;
	CHECK(!InJob(backend, [&]() { return StoreMailSend(backend, directory, CAROL, WideString(L"Bob"), PlayerDraft(CAROL, L"Carol", L"a", L"b"), 50, 0, 5000, &r); }));
	directory.failing = false;

	CHECK(Unblock(backend, BOB, ALICE) == ErrorType::SUCCESS);
	CHECK(SendMailIn(backend, directory, ALICE, L"Bob", PlayerDraft(ALICE, L"Alice", L"hi", L"hi"), 50, 0, 5000, &r) == ErrorType::SUCCESS);
	backend.Close();
}

static void TestMailCapacity()
{
	SqliteGameStore backend;
	OpenSocial(&backend);
	FakeDirectory directory;
	FillDirectory(&directory);

	MailSendResult r;
	CHECK(SendMailIn(backend, directory, ALICE, L"Carol", PlayerDraft(ALICE, L"Alice", L"1", L"1"), 3, 100, 5000, &r) == ErrorType::SUCCESS);
	const u64 expiring = r.mail.mailId;
	CHECK(SendMailIn(backend, directory, ALICE, L"Carol", PlayerDraft(ALICE, L"Alice", L"2", L"2"), 3, 0, 5000, &r) == ErrorType::SUCCESS);
	CHECK(SendMailIn(backend, directory, BOB, L"Carol", PlayerDraft(BOB, L"Bob", L"3", L"3"), 3, 0, 5000, &r) == ErrorType::SUCCESS);
	CHECK(SendMailIn(backend, directory, BOB, L"Carol", PlayerDraft(BOB, L"Bob", L"4", L"4"), 3, 0, 5000, &r) == ErrorType::MAIL_SEND_ARCHIVE_FAIL_ARCHIVE_FULL);
	CHECK(SendMailIn(backend, directory, AccountUID::INVALID, L"Carol", SystemDraft(5, 0, 0), 0, 0, 5000, &r) == ErrorType::SUCCESS);
	CHECK(SendMailIn(backend, directory, BOB, L"Carol", PlayerDraft(BOB, L"Bob", L"5", L"5"), 3, 0, 5200, &r) == ErrorType::MAIL_SEND_ARCHIVE_FAIL_ARCHIVE_FULL);

	CHECK(InJob(backend, [&]() { return backend.MoveMail(CAROL, 2, MailBox::MAILBOX_ARCHIVE, 5300); }));
	CHECK(SendMailIn(backend, directory, BOB, L"Carol", PlayerDraft(BOB, L"Bob", L"6", L"6"), 3, 0, 5300, &r) == ErrorType::SUCCESS);
	CHECK(MailboxOf(backend, expiring) == 0);

	PlayerProfile carol;
	CHECK(InJob(backend, [&]() { return backend.LoadProfile(CAROL, 5300, RetailSeed(), &carol); }));
	CHECK(MailboxOf(backend, expiring) == 2);
	CHECK(carol.MailboxCount(MailBox::MAILBOX_INBOX) == 3 && carol.MailboxCount(MailBox::MAILBOX_ARCHIVE) == 1);
	CHECK(SendMailIn(backend, directory, BOB, L"Carol", PlayerDraft(BOB, L"Bob", L"7", L"7"), 3, 0, 5300, &r) == ErrorType::MAIL_SEND_ARCHIVE_FAIL_ARCHIVE_FULL);
	backend.Close();
}

static void TestMailTextRules()
{
	CHECK(CheckMailText(3, 1, 1) == ErrorType::SUCCESS);
	CHECK(CheckMailText(0, 1, 1) == ErrorType::MAIL_EMPTY_NICKNAME);
	CHECK(CheckMailText(3, 0, 1) == ErrorType::MAIL_EMPTY_SUBJECT);
	CHECK(CheckMailText(3, 1, 0) == ErrorType::MAIL_EMPTY_CONTENTS);
	CHECK(CheckMailText(17, 1, 1) == ErrorType::MAIL_EXCESS_NICKNAME);
	CHECK(CheckMailText(16, 26, 1) == ErrorType::MAIL_EXCESS_SUBJECT);
	CHECK(CheckMailText(16, 25, 801) == ErrorType::MAIL_EXCESS_CONTENTS);
	CHECK(CheckMailText(16, 25, 800) == ErrorType::SUCCESS);

	eastl::vector<MailItem> items;
	CHECK(CheckSystemMailItems(g_Catalogue, items));
	MailItem gear;
	gear.docIndex = (ItemDocIndex)NORMAL_ATT_GEAR;
	gear.count = 1;
	items.push_back(gear);
	CHECK(CheckSystemMailItems(g_Catalogue, items));
	items[0].docIndex = (ItemDocIndex)999999999;
	CHECK(!CheckSystemMailItems(g_Catalogue, items));
	items[0].docIndex = (ItemDocIndex)NORMAL_ATT_GEAR;
	items[0].count = 0;
	CHECK(!CheckSystemMailItems(g_Catalogue, items));
}

static void TestMailMoveAndCounters()
{
	SqliteGameStore backend;
	OpenSocial(&backend);
	FakeDirectory directory;
	FillDirectory(&directory);

	MailSendResult r;
	u64 ids[4];
	for(i32 i = 0; i < 3; i++) {
		CHECK(SendMailIn(backend, directory, ALICE, L"Dave", PlayerDraft(ALICE, L"Alice", L"m", L"m"), 50, 1000, 5000 + i, &r) == ErrorType::SUCCESS);
		ids[i] = r.mail.mailId;
	}
	CHECK(SendMailIn(backend, directory, AccountUID::INVALID, L"Dave", SystemDraft(100, NORMAL_ATT_GEAR, 1), 0, 1000, 5010, &r) == ErrorType::SUCCESS);
	ids[3] = r.mail.mailId;

	PlayerProfile dave;
	CHECK(LoadIn(backend, DAVE, RetailSeed(), &dave));
	MailCounts counts = dave.CountMail();
	CHECK(counts.inbox == 4 && counts.unreadInbox == 4 && counts.archive == 0 && counts.unreadArchive == 0 && counts.shop == 0);

	eastl::vector<u64> moved;
	CHECK(PlanMailMove(dave, MailMoveType::KEEP, &ids[0], 2, 1, &moved) == ErrorType::MAIL_MOVE_ARCHIVE_FAIL_ARCHIVE_FULL);
	CHECK(moved.empty());

	const u64 keep[3] = { ids[0], ids[0], 999 };
	CHECK(PlanMailMove(dave, MailMoveType::KEEP, keep, 3, 50, &moved) == ErrorType::SUCCESS);
	CHECK(moved.size() == 1 && moved[0] == ids[0]);
	ApplyMailMove(&dave, MailMoveType::KEEP, moved);
	CHECK(InJob(backend, [&]() { return WriteMailMove(backend, DAVE, MailMoveType::KEEP, moved, 5100); }));
	CHECK(dave.FindMail(ids[0])->mailbox == MailBox::MAILBOX_ARCHIVE && dave.FindMail(ids[0])->expireAt == 0);
	counts = dave.CountMail();
	CHECK(counts.inbox == 3 && counts.unreadInbox == 3 && counts.archive == 1 && counts.unreadArchive == 1);

	CHECK(PlanMailMove(dave, MailMoveType::KEEP, &ids[0], 1, 50, &moved) == ErrorType::MAIL_MOVE_ARCHIVE_FAIL_ALREADY_ARCHIVED);
	CHECK(PlanMailMove(dave, MailMoveType::DISCARD, &ids[3], 1, 50, &moved) == ErrorType::MAIL_MOVE_DELETE_FAIL_HAS_ITEM);

	const u64 del[2] = { ids[1], ids[0] };
	CHECK(PlanMailMove(dave, MailMoveType::DISCARD, del, 2, 50, &moved) == ErrorType::SUCCESS);
	CHECK(moved.size() == 2);
	ApplyMailMove(&dave, MailMoveType::DISCARD, moved);
	CHECK(InJob(backend, [&]() { return WriteMailMove(backend, DAVE, MailMoveType::DISCARD, moved, 5200); }));
	CHECK(!InJob(backend, [&]() { return WriteMailMove(backend, DAVE, MailMoveType::DISCARD, moved, 5200); }));

	dave.FindMail(ids[2])->read = true;
	CHECK(InJob(backend, [&]() { return backend.MarkMailRead(DAVE, ids[2]); }));
	counts = dave.CountMail();
	CHECK(counts.inbox == 2 && counts.unreadInbox == 1 && counts.archive == 0);

	PlayerProfile reloaded;
	CHECK(LoadIn(backend, DAVE, RetailSeed(), &reloaded));
	CHECK(reloaded.mails.size() == 2 && reloaded.FindMail(ids[2]) && reloaded.FindMail(ids[3]));
	CHECK(reloaded.FindMail(ids[2]) && reloaded.FindMail(ids[2])->read);
	counts = reloaded.CountMail();
	CHECK(counts.inbox == 2 && counts.unreadInbox == 1);
	CHECK(MailboxOf(backend, ids[0]) == 2 && MailboxOf(backend, ids[1]) == 2);
	backend.Close();
}

static void TestMailExpiry()
{
	SqliteGameStore backend;
	OpenSocial(&backend);
	FakeDirectory directory;
	FillDirectory(&directory);

	MailSendResult r;
	CHECK(SendMailIn(backend, directory, AccountUID::INVALID, L"Alice", SystemDraft(500, NORMAL_ATT_GEAR, 1), 0, 100, 5000, &r) == ErrorType::SUCCESS);
	const u64 expiring = r.mail.mailId;
	CHECK(SendMailIn(backend, directory, BOB, L"Alice", PlayerDraft(BOB, L"Bob", L"keep", L"keep"), 50, 100, 5000, &r) == ErrorType::SUCCESS);
	const u64 kept = r.mail.mailId;
	CHECK(InJob(backend, [&]() { return backend.MoveMail(ALICE, kept, MailBox::MAILBOX_ARCHIVE, 5050); }));
	CHECK(SendMailIn(backend, directory, BOB, L"Alice", PlayerDraft(BOB, L"Bob", L"later", L"later"), 50, 1000, 5000, &r) == ErrorType::SUCCESS);
	const u64 later = r.mail.mailId;

	PlayerProfile alice;
	CHECK(InJob(backend, [&]() { return backend.LoadProfile(ALICE, 5099, RetailSeed(), &alice); }));
	CHECK(alice.mails.size() == 3);
	eastl::vector<u64> expired;
	CollectExpiredMail(alice, 5099, &expired);
	CHECK(expired.empty());
	CollectExpiredMail(alice, 5100, &expired);
	CHECK(expired.size() == 1 && expired[0] == expiring);

	CHECK(InJob(backend, [&]() { return backend.LoadProfile(ALICE, 5100, RetailSeed(), &alice); }));
	CHECK(alice.mails.size() == 2 && !alice.FindMail(expiring) && alice.FindMail(kept) && alice.FindMail(later));
	CHECK(MailboxOf(backend, expiring) == 2 && MailboxOf(backend, kept) == 1 && MailboxOf(backend, later) == 0);
	CHECK(alice.FindMail(kept)->expireAt == 0);

	CHECK(InJob(backend, [&]() { return backend.LoadProfile(ALICE, 99999, RetailSeed(), &alice); }));
	CHECK(alice.mails.size() == 1 && alice.FindMail(kept));
	backend.Close();
}

static void TestMailTakeAttachments()
{
	const char* path = "test_game_store_mail_take.db";
	RemoveDatabase(path);
	FakeDirectory directory;
	FillDirectory(&directory);
	ProfileItem takenGear;

	{
		SqliteGameStore backend;
		GameStore store;
		CHECK(store.Start(&backend, path, SocialOptions(&directory)));

		PlayerProfile bob;
		CHECK(LoadVia(store, 1, BOB, &bob));
		CHECK(bob.gold == 1000 && bob.items.size() == 2);

		ProfileMail draft = SystemDraft(500, NORMAL_ATT_GEAR, 1);
		MailItem coins;
		coins.docIndex = (ItemDocIndex)JUKEBOX_COIN;
		coins.count = 150;
		draft.items.push_back(coins);
		draft.ccoin = 7;
		MailSendResult sent;
		CHECK(RunTask(store, "SystemMail", [&](GameStoreBackend& b, AccountDirectory& d) { return StoreMailSend(b, d, AccountUID::INVALID, WideString(L"Bob"), draft, 0, 0, 6000, &sent); }));
		CHECK(sent.result == ErrorType::SUCCESS);
		bob.AddMail(sent.mail);

		i64 ledgerBefore = -1;
		store.QueueWrite("Count", [&](GameStoreBackend&) { ledgerBefore = CountLedger(backend, BOB); return true; });

		MailTakePlan plan;
		CHECK(PlanMailTake(g_Catalogue, bob, sent.mail.mailId, MailTakeGuild(), store.ItemUIDs(), &plan) == ErrorType::SUCCESS);
		CHECK(plan.money == 500 && plan.ccoin == 7 && plan.items.size() == 3 && plan.taken.size() == 2 && plan.remain.empty());
		CHECK(plan.slots.size() == 2);
		if(plan.items.size() == 3) {
			takenGear = plan.items[0];
			CHECK(takenGear.slot == InventorySlot(0, 2) && takenGear.propertyGroup == 721003101 && takenGear.properties.size() == 1);
			CHECK(plan.items[1].docIndex == (ItemDocIndex)JUKEBOX_COIN && plan.items[1].count == 99 && plan.items[1].slot == InventorySlot(1, 0));
			CHECK(plan.items[2].count == 51 && plan.items[2].slot == InventorySlot(1, 1));
		}
		ApplyMailTake(&bob, plan);
		CHECK(bob.gold == 1500 && bob.ccoin == 37 && bob.items.size() == 5 && !bob.FindMail(sent.mail.mailId)->HasAttachment());
		store.QueueWrite("MailTake", [plan](GameStoreBackend& b) { return WriteMailTake(b, BOB, plan, 6100); });

		LedgerRow last = {};
		i64 ledgerAfter = -1;
		store.QueueWrite("Count", [&](GameStoreBackend&) { ledgerAfter = CountLedger(backend, BOB); return LastLedger(backend, BOB, &last); });

		MailTakePlan again;
		CHECK(PlanMailTake(g_Catalogue, bob, sent.mail.mailId, MailTakeGuild(), store.ItemUIDs(), &again) == ErrorType::MAIL_GET_ATTACHMENT_NO_ATTACHMENT);
		CHECK(PlanMailTake(g_Catalogue, bob, 4242, MailTakeGuild(), store.ItemUIDs(), &again) == ErrorType::MAIL_GET_ATTACHMENT_NO_ATTACHMENT);

		store.Shutdown();
		CHECK(store.FailedJobCount() == 0);
		CHECK(ledgerAfter == ledgerBefore + 5);
		CHECK(last.asset == (i64)LedgerAsset::ITEM && last.reason == (i64)AssetChangeReason::MAIL_ATTACHMENT && last.docIndex == JUKEBOX_COIN && last.delta == 51);
	}

	{
		SqliteGameStore backend;
		CHECK(backend.Open(path));
		PlayerProfile bob;
		CHECK(LoadIn(backend, BOB, RetailSeed(), &bob));
		CHECK(bob.gold == 1500 && bob.ccoin == 37 && bob.items.size() == 5);
		const ProfileItem* gear = bob.FindItem(takenGear.uid);
		CHECK(gear && gear->docIndex == (ItemDocIndex)NORMAL_ATT_GEAR && gear->properties.size() == 1);
		CHECK(bob.mails.size() == 1);
		if(bob.mails.size() == 1) {
			const ProfileMail& mail = bob.mails[0];
			CHECK(mail.money == 0 && mail.ccoin == 0 && mail.items.size() == 2 && mail.items[0].taken && mail.items[1].taken && !mail.HasAttachment());
		}
		backend.Close();
	}

	RemoveDatabase(path);
}

static void TestMailTakePartialAndRefused()
{
	SqliteGameStore backend;
	OpenSocial(&backend);
	FakeDirectory directory;
	FillDirectory(&directory);

	PlayerProfile carol;
	CHECK(LoadIn(backend, CAROL, RetailSeed(), &carol));
	ItemUIDAllocator& uids = backend.itemUIDs;
	for(i32 i = 2; i < 24; i++) {
		const ProfileItem filler = MakeItem(uids.Next(), InvenType::INVENTORY, InventorySlot(0, i), UNIQUE_ATT_GEAR, 1);
		CHECK(InJob(backend, [&]() { return backend.AddItem(CAROL, filler, Note(AssetChangeReason::UNKNOWN)); }));
	}

	ProfileMail draft = SystemDraft(0, NORMAL_ATT_GEAR, 1);
	MailItem coins;
	coins.docIndex = (ItemDocIndex)JUKEBOX_COIN;
	coins.count = 3;
	draft.items.push_back(coins);
	MailSendResult mixed;
	CHECK(SendMailIn(backend, directory, AccountUID::INVALID, L"Carol", draft, 0, 0, 7000, &mixed) == ErrorType::SUCCESS);
	MailSendResult gearOnly;
	CHECK(SendMailIn(backend, directory, AccountUID::INVALID, L"Carol", SystemDraft(0, NORMAL_ATT_GEAR, 1), 0, 0, 7000, &gearOnly) == ErrorType::SUCCESS);

	CHECK(LoadIn(backend, CAROL, RetailSeed(), &carol));
	CHECK(carol.FreeSlotCount(0) == 0 && carol.mails.size() == 2);

	const u32 seqBefore = uids.LastSeq();
	MailTakePlan refused;
	CHECK(PlanMailTake(g_Catalogue, carol, gearOnly.mail.mailId, MailTakeGuild(), uids, &refused) == ErrorType::MAIL_GET_ATTACHMENT_NOT_ENOUGH_INVENTORY);
	CHECK(refused.taken.empty() && refused.remain.size() == 1 && uids.LastSeq() == seqBefore);

	MailTakePlan partial;
	CHECK(PlanMailTake(g_Catalogue, carol, mixed.mail.mailId, MailTakeGuild(), uids, &partial) == ErrorType::SUCCESS);
	CHECK(partial.taken.size() == 1 && partial.taken[0].docIndex == (ItemDocIndex)JUKEBOX_COIN && partial.taken[0].count == 3);
	CHECK(partial.remain.size() == 1 && partial.remain[0].docIndex == (ItemDocIndex)NORMAL_ATT_GEAR);
	CHECK(partial.slots.size() == 1 && partial.slots[0] == 1);
	ApplyMailTake(&carol, partial);
	CHECK(InJob(backend, [&]() { return WriteMailTake(backend, CAROL, partial, 7100); }));
	CHECK(carol.FindMail(mixed.mail.mailId)->HasAttachment());

	eastl::vector<u64> moved;
	CHECK(PlanMailMove(carol, MailMoveType::DISCARD, &mixed.mail.mailId, 1, 50, &moved) == ErrorType::MAIL_MOVE_DELETE_FAIL_HAS_ITEM);

	PlayerProfile reloaded;
	CHECK(LoadIn(backend, CAROL, RetailSeed(), &reloaded));
	const ProfileMail* mail = reloaded.FindMail(mixed.mail.mailId);
	CHECK(mail && mail->items.size() == 2 && !mail->items[0].taken && mail->items[1].taken);
	CHECK(reloaded.items.size() == 25);
	backend.Close();
}

static void TestMailTakeTopsUpStacks()
{
	SqliteGameStore backend;
	OpenSocial(&backend);
	FakeDirectory directory;
	FillDirectory(&directory);

	const ItemInfo* info = g_Catalogue.FindItem((ItemDocIndex)JUKEBOX_COIN);
	CHECK(info && info->maxStack == 99 && info->inventoryTab >= 0);
	if(!info || info->inventoryTab < 0) return;
	const i32 tab = info->inventoryTab;

	PlayerProfile carol;
	CHECK(LoadIn(backend, CAROL, RetailSeed(), &carol));
	ItemUIDAllocator& uids = backend.itemUIDs;
	const ProfileItem low = MakeItem(uids.Next(), InvenType::INVENTORY, InventorySlot(tab, 0), JUKEBOX_COIN, 90);
	CHECK(InJob(backend, [&]() { return backend.AddItem(CAROL, low, Note(AssetChangeReason::UNKNOWN)); }));

	ProfileMail draft = SystemDraft(0, JUKEBOX_COIN, 5);
	MailItem more;
	more.docIndex = (ItemDocIndex)JUKEBOX_COIN;
	more.count = 10;
	draft.items.push_back(more);
	MailSendResult sent;
	CHECK(SendMailIn(backend, directory, AccountUID::INVALID, L"Carol", draft, 0, 0, 7000, &sent) == ErrorType::SUCCESS);

	CHECK(LoadIn(backend, CAROL, RetailSeed(), &carol));
	CHECK(carol.FindItem(low.uid) && carol.FindItem(low.uid)->count == 90);

	MailTakePlan plan;
	CHECK(PlanMailTake(g_Catalogue, carol, sent.mail.mailId, MailTakeGuild(), uids, &plan) == ErrorType::SUCCESS);
	CHECK(plan.taken.size() == 2 && plan.remain.empty() && plan.slots.size() == 2);
	CHECK(plan.grown.size() == 1 && plan.grown[0].uid == low.uid && plan.grown[0].count == 9);
	CHECK(plan.items.size() == 1 && plan.items[0].count == 6 && plan.items[0].slot == InventorySlot(tab, 1));
	CHECK(carol.FindItem(low.uid)->count == 90);

	ApplyMailTake(&carol, plan);
	CHECK(carol.FindItem(low.uid)->count == 99 && !carol.FindMail(sent.mail.mailId)->HasAttachment());
	CHECK(InJob(backend, [&]() { return WriteMailTake(backend, CAROL, plan, 7100); }));

	PlayerProfile reloaded;
	CHECK(LoadIn(backend, CAROL, RetailSeed(), &reloaded));
	CHECK(reloaded.FindItem(low.uid) && reloaded.FindItem(low.uid)->count == 99);
	CHECK(plan.items.size() == 1 && reloaded.FindItem(plan.items[0].uid) && reloaded.FindItem(plan.items[0].uid)->count == 6);
	const ProfileMail* mail = reloaded.FindMail(sent.mail.mailId);
	CHECK(mail && !mail->HasAttachment());
	backend.Close();
}

static void TestMailTakeRollsBack()
{
	SqliteGameStore backend;
	GameStore store;
	FakeDirectory directory;
	FillDirectory(&directory);
	CHECK(store.Start(&backend, ":memory:", SocialOptions(&directory)));

	PlayerProfile dave;
	CHECK(LoadVia(store, 1, DAVE, &dave));

	MailSendResult sent;
	CHECK(RunTask(store, "SystemMail", [&](GameStoreBackend& b, AccountDirectory& d) { return StoreMailSend(b, d, AccountUID::INVALID, WideString(L"Dave"), SystemDraft(300, NORMAL_ATT_GEAR, 1), 0, 0, 8000, &sent); }));
	dave.AddMail(sent.mail);

	MailTakePlan plan;
	CHECK(PlanMailTake(g_Catalogue, dave, sent.mail.mailId, MailTakeGuild(), store.ItemUIDs(), &plan) == ErrorType::SUCCESS);
	CHECK(plan.items.size() == 1);
	if(plan.items.size() != 1) {
		store.Shutdown();
		return;
	}

	const ProfileItem squatter = MakeItem(store.AllocateItemUID(), InvenType::INVENTORY, plan.items[0].slot, UNIQUE_ATT_GEAR, 1);
	store.QueueWrite("Squat", [squatter](GameStoreBackend& b) { return b.AddItem(DAVE, squatter, Note(AssetChangeReason::UNKNOWN)); });
	i64 ledgerBefore = -1, ledgerAfter = -1;
	store.QueueWrite("Count", [&](GameStoreBackend&) { ledgerBefore = CountLedger(backend, DAVE); return true; });
	store.QueueWrite("MailTake", [plan](GameStoreBackend& b) { return WriteMailTake(b, DAVE, plan, 8100); });
	store.QueueWrite("Count", [&](GameStoreBackend&) { ledgerAfter = CountLedger(backend, DAVE); return true; });

	PlayerProfile reloaded;
	CHECK(LoadVia(store, 2, DAVE, &reloaded));
	CHECK(store.FailedJobCount() == 1);
	CHECK(ledgerBefore >= 0 && ledgerAfter == ledgerBefore);
	CHECK(reloaded.gold == 1000 && reloaded.items.size() == 3 && !reloaded.FindItem(plan.items[0].uid));
	const ProfileMail* mail = reloaded.FindMail(sent.mail.mailId);
	CHECK(mail && mail->money == 300 && mail->items.size() == 1 && !mail->items[0].taken);
	store.Shutdown();
}

static i64 SchemaVersionOf(Database& db)
{
	Statement select(db, "PRAGMA user_version");
	if(select.Step() != StepResult::ROW) return -1;
	return select.ColumnInt(0);
}

static const char* const GUILD_TABLES[] = {
	"guilds", "guild_classes", "guild_members", "guild_invitations", "guild_join_requests", "guild_history",
	"guild_skills", "guild_emblems", "guild_daily", "guild_fund_ledger", "guild_rank_seasons", "guild_rank_entries"
};

static bool DropGuildTables(Database& db)
{
	for(i32 i = 0; i < ARRAY_COUNT(GUILD_TABLES); i++) {
		if(!db.Exec(FMT("DROP TABLE %s", GUILD_TABLES[i]))) return false;
	}
	return true;
}

static bool DropLobbySchema(Database& db)
{
	return db.Exec("DROP TABLE player_titles") && db.Exec("DROP TABLE player_badges") &&
		db.Exec("ALTER TABLE players DROP COLUMN display_title") && db.Exec("ALTER TABLE players DROP COLUMN stat_title") && db.Exec("ALTER TABLE players DROP COLUMN badge_type") &&
		db.Exec("ALTER TABLE players DROP COLUMN comrade_day") && db.Exec("ALTER TABLE players DROP COLUMN comrade_used") &&
		db.Exec("ALTER TABLE players DROP COLUMN rename_pending") && db.Exec("ALTER TABLE players DROP COLUMN rename_from");
}

static void TestAccountLevelMigration()
{
	const char* path = "test_game_store_level.db";
	RemoveDatabase(path);
	const AccountUID uid = AccountUID(70);

	{
		SqliteGameStore backend;
		CHECK(backend.Open(path));
		CHECK(SchemaVersionOf(backend.db) == 12);
		PlayerProfile profile;
		CHECK(LoadIn(backend, uid, RetailSeed(), &profile));
		CHECK(profile.accountLevel == 1 && profile.accountExp == 0);
		CHECK(backend.db.Exec("ALTER TABLE players DROP COLUMN account_exp"));
		CHECK(backend.db.Exec("ALTER TABLE players DROP COLUMN account_level"));
		CHECK(DropGuildTables(backend.db));
		CHECK(DropLobbySchema(backend.db));
		CHECK(backend.db.Exec("PRAGMA user_version=7"));
		backend.Close();
	}

	{
		SqliteGameStore backend;
		CHECK(backend.Open(path));
		CHECK(SchemaVersionOf(backend.db) == 12);
		PlayerProfile profile;
		CHECK(LoadIn(backend, uid, RetailSeed(), &profile));
		CHECK(profile.accountLevel == 1 && profile.accountExp == 0);

		ProfileSeed seeded = RetailSeed();
		seeded.accountLevel = 3;
		CHECK(LoadIn(backend, AccountUID(71), seeded, &profile));
		CHECK(profile.accountLevel == 3 && profile.accountExp == 0);
		CHECK(LoadIn(backend, uid, seeded, &profile));
		CHECK(profile.accountLevel == 1);

		CHECK(InJob(backend, [&]() { return backend.SetAccountLevel(uid, 12, 345); }));
		CHECK(!InJob(backend, [&]() { return backend.SetAccountLevel(uid, 0, 0); }));
		CHECK(!InJob(backend, [&]() { return backend.SetAccountLevel(uid, 5, -1); }));
		CHECK(!InJob(backend, [&]() { return backend.SetAccountLevel(AccountUID(72), 5, 0); }));
		{
			Statement update(backend.db, "UPDATE players SET account_level=0 WHERE account_uid=70");
			CHECK(update.Step() != StepResult::DONE);
		}
		{
			Statement update(backend.db, "UPDATE players SET account_exp=-5 WHERE account_uid=70");
			CHECK(update.Step() != StepResult::DONE);
		}
		backend.Close();
	}

	{
		SqliteGameStore backend;
		CHECK(backend.Open(path));
		PlayerProfile profile;
		CHECK(LoadIn(backend, uid, RetailSeed(), &profile));
		CHECK(profile.accountLevel == 12 && profile.accountExp == 345);
		backend.Close();
	}

	RemoveDatabase(path);
}

static void TestAccountLevelInFriendLists()
{
	SqliteGameStore backend;
	OpenSocial(&backend);
	CHECK(Request(backend, ALICE, BOB) == ErrorType::SUCCESS);
	CHECK(Request(backend, CAROL, ALICE) == ErrorType::SUCCESS);
	CHECK(Respond(backend, BOB, ALICE, true) == ErrorType::SUCCESS);
	CHECK(InJob(backend, [&]() { return backend.SetAccountLevel(BOB, 27, 10) && backend.SetAccountLevel(CAROL, 4, 0); }));

	PlayerProfile alice;
	CHECK(LoadIn(backend, ALICE, RetailSeed(), &alice));
	CHECK(alice.friends.size() == 1 && alice.friends[0].peer.accountLevel == 27);
	CHECK(alice.requestsIn.size() == 1 && alice.requestsIn[0].peer.accountLevel == 4);

	SocialPeer peer;
	CHECK(InJob(backend, [&]() { return backend.ReadPeer(BOB, &peer); }));
	CHECK(peer.accountLevel == 27);
	CHECK(InJob(backend, [&]() { return backend.ReadPeer(AccountUID(999), &peer); }));
	CHECK(peer.accountLevel == ACCOUNT_LEVEL_MIN);
	backend.Close();
}

static const u32 LEVEL_UP_COIN = 130000000;
static ExpTable g_ExpTable;

static void TestExpTable()
{
	CHECK(g_ExpTable.Validate(g_Catalogue));
	CHECK(g_ExpTable.levels.size() == 999);
	CHECK(g_ExpTable.MinLevel() == 1 && g_ExpTable.MaxLevel() == 999);
	CHECK(!g_ExpTable.Find(0) && !g_ExpTable.Find(1000));

	const LevelInfo* one = g_ExpTable.Find(1);
	CHECK(one && one->requiredExp == 1000 && one->rewards.empty() && !one->broadcast);
	const LevelInfo* three = g_ExpTable.Find(3);
	CHECK(three && three->requiredExp == 1000 && three->rewards.size() == 3);
	if(three && three->rewards.size() == 3) {
		CHECK(three->rewards[0].type == LevelRewardType::ITEM && three->rewards[0].docIndex == (ItemDocIndex)LEVEL_UP_COIN && three->rewards[0].amount == 1);
		CHECK(three->rewards[1].type == LevelRewardType::GOLD && three->rewards[1].amount == 1000);
		CHECK(three->rewards[2].docIndex == (ItemDocIndex)136020013 && three->rewards[2].amount == 3);
	}
	const LevelInfo* five = g_ExpTable.Find(5);
	CHECK(five && five->requiredExp == 1500 && five->broadcast);
	const LevelInfo* thirtyFive = g_ExpTable.Find(35);
	CHECK(thirtyFive && thirtyFive->rewards.size() == 2);
	const LevelInfo* top = g_ExpTable.Find(999);
	CHECK(top && top->requiredExp == 40000);

	CHECK(g_ExpTable.IsValidState(1, 0) && g_ExpTable.IsValidState(1, 999) && !g_ExpTable.IsValidState(1, 1000));
	CHECK(g_ExpTable.IsValidState(999, 0) && !g_ExpTable.IsValidState(999, 1) && !g_ExpTable.IsValidState(0, 0) && !g_ExpTable.IsValidState(3, -1));
}

static void TestExpGrantAcrossLevels()
{
	SqliteGameStore backend;
	CHECK(backend.Open(":memory:"));
	const AccountUID uid = AccountUID(73);
	PlayerProfile profile;
	CHECK(LoadIn(backend, uid, RetailSeed(), &profile));
	CHECK(profile.accountLevel == 1 && profile.gold == 1000);

	ExpGrantPlan plan;
	CHECK(!PlanExpGrant(g_ExpTable, g_Catalogue, profile, 0, backend.itemUIDs, &plan));
	CHECK(!PlanExpGrant(g_ExpTable, g_Catalogue, profile, (i64)EXP_GRANT_MAX + 1, backend.itemUIDs, &plan));

	CHECK(PlanExpGrant(g_ExpTable, g_Catalogue, profile, 999, backend.itemUIDs, &plan));
	CHECK(plan.levelAfter == 1 && plan.expAfter == 999 && plan.granted == 999 && !plan.LeveledUp());
	CHECK(plan.gold == 0 && plan.rewardItems.empty() && plan.added.empty() && plan.grown.empty());

	CHECK(PlanExpGrant(g_ExpTable, g_Catalogue, profile, 2500, backend.itemUIDs, &plan));
	CHECK(plan.levelBefore == 1 && plan.levelAfter == 3 && plan.expAfter == 500 && plan.granted == 2500 && plan.LeveledUp());
	CHECK(plan.gold == 2000 && plan.mailGold == 0 && plan.mailItems.empty());
	CHECK(plan.rewardItems.size() == 2);
	if(plan.rewardItems.size() == 2) {
		CHECK(plan.rewardItems[0].docIndex == (ItemDocIndex)LEVEL_UP_COIN && plan.rewardItems[0].count == 2);
		CHECK(plan.rewardItems[1].docIndex == (ItemDocIndex)136020013 && plan.rewardItems[1].count == 3);
	}
	CHECK(plan.added.size() == 2 && plan.grown.empty());

	const i64 ledgerBefore = CountLedger(backend, uid);
	ApplyExpGrant(&profile, plan);
	CHECK(profile.accountLevel == 3 && profile.accountExp == 500 && profile.gold == 3000);
	CHECK(InJob(backend, [&]() { return WriteExpGrant(backend, uid, plan, 5000); }));
	CHECK(CountLedger(backend, uid) == ledgerBefore + 3);
	LedgerRow last = {};
	CHECK(LastLedger(backend, uid, &last));
	CHECK(last.asset == (i64)LedgerAsset::ITEM && last.reason == (i64)AssetChangeReason::LEVEL_UP_REWARD && last.docIndex == 136020013 && last.quantity == 3);

	PlayerProfile reloaded;
	CHECK(LoadIn(backend, uid, RetailSeed(), &reloaded));
	CHECK(reloaded.accountLevel == 3 && reloaded.accountExp == 500 && reloaded.gold == 3000);
	CHECK(plan.added.size() == 2 && reloaded.FindItem(plan.added[0].uid) && reloaded.FindItem(plan.added[0].uid)->count == 2);
	CHECK(plan.added.size() == 2 && reloaded.FindItem(plan.added[1].uid) && reloaded.FindItem(plan.added[1].uid)->docIndex == (ItemDocIndex)136020013);

	CHECK(PlanExpGrant(g_ExpTable, g_Catalogue, reloaded, 500, backend.itemUIDs, &plan));
	CHECK(plan.levelAfter == 4 && plan.expAfter == 0 && plan.gold == 1000);
	CHECK(plan.grown.size() == 1 && plan.grown[0].docIndex == (ItemDocIndex)LEVEL_UP_COIN && plan.grown[0].count == 1);
	CHECK(plan.added.size() == 1 && plan.added[0].docIndex == (ItemDocIndex)136020002 && plan.added[0].count == 5);
	ApplyExpGrant(&reloaded, plan);
	CHECK(InJob(backend, [&]() { return WriteExpGrant(backend, uid, plan, 5100); }));
	CHECK(LoadIn(backend, uid, RetailSeed(), &profile));
	CHECK(profile.accountLevel == 4 && profile.accountExp == 0 && profile.gold == 4000);
	CHECK(profile.FindItem(reloaded.items[2].uid) && profile.items.size() == reloaded.items.size());

	PlayerProfile wrong = profile;
	wrong.accountExp = 1000000;
	CHECK(!PlanExpGrant(g_ExpTable, g_Catalogue, wrong, 10, backend.itemUIDs, &plan));
	backend.Close();
}

static void TestExpGrantCapAndSetLevel()
{
	ItemUIDAllocator uids;
	uids.Reset(900);
	PlayerProfile profile = ShopProfile(0);
	profile.accountLevel = 998;

	ExpGrantPlan plan;
	CHECK(PlanExpGrant(g_ExpTable, g_Catalogue, profile, 100000, uids, &plan));
	CHECK(plan.levelAfter == 999 && plan.expAfter == 0 && plan.granted == 40000);
	CHECK(plan.gold == 4000 && plan.rewardItems.size() == 1 && plan.rewardItems[0].count == 1);
	ApplyExpGrant(&profile, plan);
	CHECK(profile.accountLevel == 999 && profile.accountExp == 0 && profile.gold == 4000);

	CHECK(PlanExpGrant(g_ExpTable, g_Catalogue, profile, 5, uids, &plan));
	CHECK(plan.granted == 0 && plan.levelAfter == 999 && plan.expAfter == 0 && plan.gold == 0 && plan.added.empty());

	PlayerProfile fresh = ShopProfile(0);
	CHECK(PlanExpGrant(g_ExpTable, g_Catalogue, fresh, EXP_GRANT_MAX, uids, &plan));
	CHECK(plan.levelAfter > 900 && plan.levelAfter <= 999 && plan.granted <= EXP_GRANT_MAX);
	CHECK(g_ExpTable.IsValidState(plan.levelAfter, plan.expAfter));
	CHECK(plan.mailItems.empty() && plan.rewardItems.size() > 2);
	eastl::vector<ProfileMail> mails;
	LevelRewardMails(plan, &mails);
	CHECK(mails.empty());

	CHECK(!PlanSetLevel(g_ExpTable, profile, 0, 0, &plan));
	CHECK(!PlanSetLevel(g_ExpTable, profile, 1000, 0, &plan));
	CHECK(!PlanSetLevel(g_ExpTable, profile, 999, 1, &plan));
	CHECK(!PlanSetLevel(g_ExpTable, profile, 5, 1500, &plan));
	CHECK(PlanSetLevel(g_ExpTable, profile, 5, 1499, &plan));
	CHECK(plan.levelBefore == 999 && plan.levelAfter == 5 && plan.expAfter == 1499 && plan.granted == 0 && plan.gold == 0 && plan.rewardItems.empty());
	ApplyExpGrant(&profile, plan);
	CHECK(profile.accountLevel == 5 && profile.accountExp == 1499 && profile.gold == 4000);
}

static void TestExpGrantRewardsByMailWhenFull()
{
	ItemUIDAllocator uids;
	uids.Reset(1000);
	const ItemInfo* coin = g_Catalogue.FindItem((ItemDocIndex)LEVEL_UP_COIN);
	CHECK(coin && coin->inventoryTab == 1);
	if(!coin) return;

	PlayerProfile profile = ShopProfile(CURRENCY_MAX - 10);
	for(i32 i = 0; i < profile.lines[1] * ContainerSlotsPerLine(1); i++) {
		profile.AddItem(MakeItem(uids.Next(), InvenType::INVENTORY, InventorySlot(1, i), JUKEBOX_COIN, 99));
	}

	ExpGrantPlan plan;
	CHECK(PlanExpGrant(g_ExpTable, g_Catalogue, profile, 2000, uids, &plan));
	CHECK(plan.levelAfter == 3 && plan.expAfter == 0);
	CHECK(plan.gold == 0 && plan.mailGold == 2000);
	CHECK(plan.added.empty() && plan.grown.empty());
	CHECK(plan.mailItems.size() == 2 && plan.mailItems.size() == plan.rewardItems.size());

	eastl::vector<ProfileMail> mails;
	LevelRewardMails(plan, &mails);
	CHECK(mails.size() == 1);
	if(mails.size() == 1) {
		CHECK(mails[0].money == 2000 && mails[0].items.size() == 2 && mails[0].exp == 0);
		CHECK(mails[0].items[0].docIndex == (ItemDocIndex)LEVEL_UP_COIN && mails[0].items[0].count == 2);
		CHECK(CheckSystemMailItems(g_Catalogue, mails[0].items));
		CHECK((i32)mails[0].subject.size() <= MAIL_SUBJECT_MAX_LEN && (i32)mails[0].content.size() <= MAIL_CONTENT_MAX_LEN);
	}

	const i64 goldBefore = profile.gold;
	const size_t itemsBefore = profile.items.size();
	ApplyExpGrant(&profile, plan);
	CHECK(profile.gold == goldBefore && profile.items.size() == itemsBefore && profile.accountLevel == 3);

	ExpGrantPlan many;
	many.levelAfter = 50;
	for(i32 i = 0; i < MAIL_MAX_ITEMS + 3; i++) {
		LevelRewardItem item;
		item.docIndex = (ItemDocIndex)LEVEL_UP_COIN;
		item.count = 1;
		many.mailItems.push_back(item);
	}
	LevelRewardMails(many, &mails);
	CHECK(mails.size() == 2 && mails[0].items.size() == MAIL_MAX_ITEMS && mails[1].items.size() == 3 && mails[0].money == 0);
}

static void TestAccountLevelPersistsThroughStore()
{
	const char* path = "test_game_store_level_store.db";
	RemoveDatabase(path);
	const AccountUID uid = AccountUID(74);

	{
		SqliteGameStore backend;
		GameStore store;
		GameStoreOptions options = TestOptions();
		options.seed = RetailSeed();
		CHECK(store.Start(&backend, path, options));

		PlayerProfile profile;
		CHECK(LoadVia(store, 1, uid, &profile));
		ExpGrantPlan plan;
		CHECK(PlanExpGrant(g_ExpTable, g_Catalogue, profile, 4321, store.ItemUIDs(), &plan));
		CHECK(plan.levelAfter == 5 && plan.expAfter == 321);
		ApplyExpGrant(&profile, plan);
		store.QueueWrite("AccountLevel", [uid, plan](GameStoreBackend& b) { return WriteExpGrant(b, uid, plan, 6000); });

		PlayerProfile reloaded;
		CHECK(LoadVia(store, 2, uid, &reloaded));
		CHECK(reloaded.accountLevel == 5 && reloaded.accountExp == 321 && reloaded.gold == profile.gold && reloaded.items.size() == profile.items.size());

		ExpGrantPlan set;
		CHECK(PlanSetLevel(g_ExpTable, reloaded, 40, 77, &set));
		store.QueueWrite("AccountLevel", [uid, set](GameStoreBackend& b) { return WriteExpGrant(b, uid, set, 6100); });
		store.Shutdown();
		CHECK(store.FailedJobCount() == 0);
	}

	{
		SqliteGameStore backend;
		GameStore store;
		GameStoreOptions options = TestOptions();
		options.seed = RetailSeed();
		CHECK(store.Start(&backend, path, options));
		PlayerProfile profile;
		CHECK(LoadVia(store, 3, uid, &profile));
		CHECK(profile.accountLevel == 40 && profile.accountExp == 77);
		store.Shutdown();
	}

	RemoveDatabase(path);
}


static i64 CountRows(Database& db, const char* sql)
{
	Statement select(db, sql);
	if(select.Step() != StepResult::ROW) return -1;
	return select.ColumnInt(0);
}

static GuildRules g_GuildRules;

static GuildCreation Creation(const wchar* name, const wchar* tag, i64 at = 7000)
{
	GuildCreation c;
	c.name = name;
	c.nameKey = GuildNameKey(c.name.data(), (i32)c.name.size());
	c.tag = tag;
	c.emblemIndex = g_GuildRules.DefaultEmblem();
	c.regularClass = g_GuildRules.RegularClass();
	c.cost = g_GuildRules.creationGold;
	c.at = at;
	return c;
}

static ErrorType CreateGuildIn(SqliteGameStore& backend, AccountUID master, const GuildCreation& creation, u32* outGuildId = nullptr)
{
	ErrorType r = ErrorType::SUCCESS;
	u32 guildId = 0;
	if(!InJob(backend, [&]() { return backend.CreateGuild(master, creation, &guildId, &r); })) return ErrorType::GUILD_DB_ERROR;
	if(outGuildId) *outGuildId = guildId;
	return r;
}

static ErrorType LeaveGuildIn(SqliteGameStore& backend, u32 guildId, AccountUID uid)
{
	ErrorType r = ErrorType::SUCCESS;
	if(!InJob(backend, [&]() { return backend.LeaveGuild(guildId, uid, 7500, &r); })) return ErrorType::GUILD_DB_ERROR;
	return r;
}

static bool LoadGuildsIn(SqliteGameStore& backend, eastl::vector<GuildRow>* out)
{
	return InJob(backend, [&]() { return backend.LoadGuilds(out); });
}

static bool AddMemberRow(SqliteGameStore& backend, u32 guildId, AccountUID uid)
{
	return backend.db.Exec(FMT("INSERT INTO guild_members(account_uid, guild_id, class_id, joined_at) VALUES(%u, %u, 1, 7100)", (u32)uid, guildId));
}

static void GiveGold(SqliteGameStore& backend, AccountUID uid, i64 amount)
{
	CHECK(InJob(backend, [&]() { return backend.GrantCurrency(uid, Currency::GOLD, amount, Note(AssetChangeReason::BUILDER_COMMAND)); }));
}

static void TestGuildMigration()
{
	const char* path = "test_game_store_guild.db";
	RemoveDatabase(path);

	{
		SqliteGameStore backend;
		CHECK(backend.Open(path));
		CHECK(SchemaVersionOf(backend.db) == 12);
		CHECK(CountRows(backend.db, "SELECT COUNT(*) FROM sqlite_master WHERE type='table' AND name LIKE 'guild%'") == ARRAY_COUNT(GUILD_TABLES));
		PlayerProfile profile;
		CHECK(LoadIn(backend, AccountUID(80), RetailSeed(), &profile));
		CHECK(DropGuildTables(backend.db));
		CHECK(DropLobbySchema(backend.db));
		CHECK(backend.db.Exec("PRAGMA user_version=8"));
		backend.Close();
	}

	{
		SqliteGameStore backend;
		CHECK(backend.Open(path));
		CHECK(SchemaVersionOf(backend.db) == 12);
		CHECK(CountRows(backend.db, "SELECT COUNT(*) FROM sqlite_master WHERE type='table' AND name LIKE 'guild%'") == ARRAY_COUNT(GUILD_TABLES));
		PlayerProfile profile;
		CHECK(LoadIn(backend, AccountUID(80), RetailSeed(), &profile));
		CHECK(profile.gold == 1000);
		eastl::vector<GuildRow> guilds;
		CHECK(LoadGuildsIn(backend, &guilds) && guilds.empty());

		CHECK(!backend.db.Exec("INSERT INTO guilds(guild_id, name, name_key, tag, emblem_index, owner_uid, created_at) VALUES(1, 'Ab', NULL, 'AB', 100000, 80, 1)"));
		CHECK(!backend.db.Exec("INSERT INTO guilds(guild_id, name, name_key, tag, emblem_index, owner_uid, join_type, created_at) VALUES(1, 'Ab', 'ab', 'AB', 100000, 80, 4, 1)"));
		CHECK(!backend.db.Exec("INSERT INTO guild_classes(guild_id, class_id, class_type, icon_index, name, rights) VALUES(1, 0, 2, 0, 'x', 0)"));
		CHECK(!backend.db.Exec("INSERT INTO guild_classes(guild_id, class_id, class_type, icon_index, name, rights) VALUES(1, 1, 1, 0, 'x', 0)"));
		CHECK(backend.db.Exec("INSERT INTO guilds(guild_id, name, name_key, tag, emblem_index, owner_uid, created_at) VALUES(1, 'Ab', 'ab', 'AB', 100000, 80, 1)"));
		CHECK(!backend.db.Exec("INSERT INTO guilds(guild_id, name, name_key, tag, emblem_index, owner_uid, created_at) VALUES(2, 'AB', 'ab', 'AB', 100000, 81, 1)"));
		CHECK(CountRows(backend.db, "SELECT season_point FROM guilds WHERE guild_id=1") == 0);
		CHECK(!backend.db.Exec("UPDATE guilds SET season_point=-1 WHERE guild_id=1"));
		CHECK(!backend.db.Exec("INSERT INTO guild_rank_seasons(ranking_type, season_no, begin_at, end_at, closed) VALUES(1, 1, 1, 2, 2)"));
		CHECK(backend.db.Exec("INSERT INTO guild_rank_seasons(ranking_type, season_no, begin_at, end_at) VALUES(1, 1, 1, 2)"));
		CHECK(CountRows(backend.db, "SELECT closed FROM guild_rank_seasons") == 0);
		CHECK(backend.db.Exec("INSERT INTO guild_rank_entries(ranking_type, season_no, guild_id, rank_no, prev_rank_no, value) VALUES(1, 1, 1, 1, 0, 5)"));
		CHECK(!backend.db.Exec("INSERT INTO guild_rank_entries(ranking_type, season_no, guild_id, rank_no, prev_rank_no, value) VALUES(1, 1, 2, 1, 0, 5)"));
		CHECK(CountRows(backend.db, "SELECT COUNT(*) FROM guild_rank_entries WHERE guild_tag='' AND guild_name='' AND owner_nickname=''") == 1);
		backend.Close();
	}

	RemoveDatabase(path);
}

static void TestGuildRulesFromGamedata()
{
	CHECK(g_GuildRules.requiredAccountLevel == 10);
	CHECK(g_GuildRules.creationGold == 18000);
	CHECK(g_GuildRules.validEmblems.size() == 21);
	CHECK(g_GuildRules.DefaultEmblem() == 100000);
	CHECK(g_GuildRules.IsValidEmblem(300101) && !g_GuildRules.IsValidEmblem(100106) && !g_GuildRules.IsValidEmblem(0));
	CHECK(g_GuildRules.filter.WordCount() > 20000);

	const GuildClass regular = g_GuildRules.RegularClass();
	CHECK(regular.classId == GUILD_REGULAR_CLASS_ID && regular.type == GuildRankType::Default && regular.rights == 0);

	GuildNameFilter tiny;
	const char text[] = "97 2 1 NONE\n99 0 0 WORD\n98 0 0 WORD\n";
	CHECK(tiny.LoadFromText(text, (i32)strlen(text)));
	CHECK(tiny.rootCount == 2 && tiny.WordCount() == 2);
	CHECK(tiny.Contains(L"ab", 2) && tiny.Contains(L"AB", 2) && tiny.Contains(L"x ab", 4) && tiny.Contains(L"ab y", 4));
	CHECK(!tiny.Contains(L"xab", 3) && !tiny.Contains(L"abx", 3) && !tiny.Contains(L"a", 1));
	CHECK(tiny.Contains(L"c", 1) && !tiny.Contains(L"cc", 2));
	const char broken[] = "97 9 1 NONE\n";
	CHECK(!tiny.LoadFromText(broken, (i32)strlen(broken)));
	const char badKind[] = "97 0 0 MAYBE\n";
	CHECK(!tiny.LoadFromText(badKind, (i32)strlen(badKind)));
	const char kinds[] = "120 0 0 ANY\n121 4 1 NONE\n122 5 1 NONE\n119 6 1 NONE\n110 0 0 ADJACENT\n115 0 0 START\n101 0 0 WORD\n";
	CHECK(tiny.LoadFromText(kinds, (i32)strlen(kinds)));
	CHECK(tiny.rootCount == 4 && tiny.WordCount() == 4);
	CHECK(tiny.Contains(L"axb", 3) && tiny.Contains(L"q x", 3));
	CHECK(tiny.Contains(L"ayn", 3) && !tiny.Contains(L"y n", 3));
	CHECK(tiny.Contains(L"zsa", 3) && tiny.Contains(L"a zs", 4) && !tiny.Contains(L"azs", 3) && !tiny.Contains(L"z s", 3));
	CHECK(tiny.Contains(L"we", 2) && tiny.Contains(L"a we b", 6) && !tiny.Contains(L"awe", 3) && !tiny.Contains(L"wea", 3) && !tiny.Contains(L"w e", 3));

	CHECK(CheckGuildName(g_GuildRules, L"Alpha Testers", 13) == ErrorType::SUCCESS);
	CHECK(CheckGuildName(g_GuildRules, L"A", 1) == ErrorType::GUILD_PARAMETER_ERROR);
	CHECK(CheckGuildName(g_GuildRules, L"Sixteen letters!", 16) == ErrorType::GUILD_PARAMETER_ERROR);
	CHECK(CheckGuildName(g_GuildRules, L"Fifteen letters", 15) == ErrorType::SUCCESS);
	CHECK(CheckGuildName(g_GuildRules, L" Lead", 5) == ErrorType::GUILD_ILLEGAL_LETTER_IN_NAME);
	CHECK(CheckGuildName(g_GuildRules, L"Trail ", 6) == ErrorType::GUILD_ILLEGAL_LETTER_IN_NAME);
	CHECK(CheckGuildName(g_GuildRules, L"Tab\tName", 8) == ErrorType::GUILD_ILLEGAL_LETTER_IN_NAME);
	CHECK(CheckGuildName(g_GuildRules, L"Guild Master", 12) == ErrorType::GUILD_ILLEGAL_LETTER_IN_NAME);
	CHECK(CheckGuildName(g_GuildRules, L"ADMIN", 5) == ErrorType::GUILD_ILLEGAL_LETTER_IN_NAME);
	CHECK(CheckGuildName(g_GuildRules, L"Masterful", 9) == ErrorType::SUCCESS);
	CHECK(CheckGuildTag(g_GuildRules, L"ABC", 3) == ErrorType::SUCCESS);
	CHECK(CheckGuildTag(g_GuildRules, L"A", 1) == ErrorType::GUILD_PARAMETER_ERROR);
	CHECK(CheckGuildTag(g_GuildRules, L"ABCDE", 5) == ErrorType::GUILD_PARAMETER_ERROR);
	CHECK(CheckGuildTag(g_GuildRules, L"A B", 3) == ErrorType::GUILD_ILLEGAL_LETTER_IN_TAG);
	CHECK(CheckGuildTag(g_GuildRules, L"GM", 2) == ErrorType::GUILD_ILLEGAL_LETTER_IN_TAG);
	CHECK(CheckGuildTag(g_GuildRules, L"gm", 2) == ErrorType::GUILD_ILLEGAL_LETTER_IN_TAG);
	CHECK(GuildNameKey(L"AbC d", 5) == WideString(L"abc d"));
}

static GuildRow MakeGuild(u32 guildId, const wchar* name, AccountUID owner)
{
	GuildRow g;
	g.guildId = guildId;
	g.name = name;
	g.tag = L"TG";
	g.emblemIndex = g_GuildRules.DefaultEmblem();
	g.ownerUID = owner;
	g.classes.push_back(g_GuildRules.RegularClass());
	GuildMember m;
	m.accountUID = owner;
	m.nickname = L"Owner";
	m.classId = GUILD_MASTER_CLASS_ID;
	g.members.push_back(m);
	return g;
}

static void TestGuildCreateRefusals()
{
	GuildRegistry registry;
	eastl::vector<GuildRow> rows;
	rows.push_back(MakeGuild(1, L"Alpha", AccountUID(101)));
	registry.Load(&rows);
	CHECK(registry.guilds.size() == 1 && rows.empty());

	const GuildRules& r = g_GuildRules;
	const AccountUID bob = AccountUID(102);
	CHECK(registry.CheckCreate(r, AccountUID(101), 50, 99999, L"Other", 5, L"OT", 2) == ErrorType::GUILD_ALREADY_JOINED);
	CHECK(registry.CheckCreate(r, bob, 9, 99999, L"Other", 5, L"OT", 2) == ErrorType::GUILD_NOT_ALLOWED_LEVEL_TO_CREATE);
	CHECK(registry.CheckCreate(r, bob, 10, 17999, L"Other", 5, L"OT", 2) == ErrorType::GUILD_NOT_ENOUGH_GOLD_TO_CREATE);
	CHECK(registry.CheckCreate(r, bob, 10, 18000, L"O", 1, L"OT", 2) == ErrorType::GUILD_PARAMETER_ERROR);
	CHECK(registry.CheckCreate(r, bob, 10, 18000, L"Other", 5, L"OTHER", 5) == ErrorType::GUILD_PARAMETER_ERROR);
	CHECK(registry.CheckCreate(r, bob, 10, 18000, L"admin", 5, L"OT", 2) == ErrorType::GUILD_ILLEGAL_LETTER_IN_NAME);
	CHECK(registry.CheckCreate(r, bob, 10, 18000, L"Other", 5, L"GM", 2) == ErrorType::GUILD_ILLEGAL_LETTER_IN_TAG);
	CHECK(registry.CheckCreate(r, bob, 10, 18000, L"ALPHA", 5, L"OT", 2) == ErrorType::GUILD_CREATE_DUPLICATED_NAME);
	CHECK(registry.CheckCreate(r, bob, 10, 18000, L"Other", 5, L"OT", 2) == ErrorType::SUCCESS);
	CHECK(registry.CheckCreate(r, bob, 10, 18000, L"Other", 5, L"TG", 2) == ErrorType::SUCCESS);

	registry.BeginCreate(bob, GuildNameKey(L"Other", 5));
	CHECK(registry.CheckCreate(r, bob, 10, 99999, L"Third", 5, L"TH", 2) == ErrorType::GUILD_ALREADY_JOINED);
	CHECK(registry.CheckCreate(r, AccountUID(103), 10, 99999, L"OTHER", 5, L"TH", 2) == ErrorType::GUILD_CREATE_DUPLICATED_NAME);
	registry.EndCreate(bob, GuildNameKey(L"Other", 5));
	CHECK(registry.CheckCreate(r, AccountUID(103), 10, 99999, L"OTHER", 5, L"TH", 2) == ErrorType::SUCCESS);
	CHECK(registry.pendingCreators.empty() && registry.pendingNameKeys.empty());

	registry.Add(MakeGuild(2, L"Other", bob));
	CHECK(registry.GuildOf(bob) && registry.GuildOf(bob)->guildId == 2);
	CHECK(registry.FindByName(L"oTHER", 5) == registry.Find(2));
	CHECK(!registry.FindByName(L"Nobody", 6));
}

static void TestGuildCreateInStore()
{
	const char* path = "test_game_store_guild_create.db";
	RemoveDatabase(path);
	FakeDirectory directory;
	FillDirectory(&directory);
	u32 alphaId = 0;

	{
		SqliteGameStore backend;
		CHECK(backend.Open(path));
		PlayerProfile ignored;
		for(u32 uid = 101; uid <= 104; uid++) {
			CHECK(LoadIn(backend, (AccountUID)uid, RetailSeed(), &ignored));
		}
		CHECK(CreateGuildIn(backend, ALICE, Creation(L"Alpha", L"ALP")) == ErrorType::GUILD_NOT_ENOUGH_GOLD_TO_CREATE);
		CHECK(CountRows(backend.db, "SELECT COUNT(*) FROM guilds") == 0);
		GiveGold(backend, ALICE, 20000);
		GiveGold(backend, BOB, 18000);
		GiveGold(backend, CAROL, 16999);

		CHECK(CreateGuildIn(backend, ALICE, Creation(L"Alpha", L"ALP"), &alphaId) == ErrorType::SUCCESS);
		CHECK(alphaId == 1);
		CHECK(CreateGuildIn(backend, ALICE, Creation(L"Second", L"SEC")) == ErrorType::GUILD_ALREADY_JOINED);
		CHECK(CreateGuildIn(backend, BOB, Creation(L"aLpHa", L"BOB")) == ErrorType::GUILD_CREATE_DUPLICATED_NAME);
		CHECK(CreateGuildIn(backend, CAROL, Creation(L"Carols", L"CAR")) == ErrorType::GUILD_NOT_ENOUGH_GOLD_TO_CREATE);
		u32 bobId = 0;
		CHECK(CreateGuildIn(backend, BOB, Creation(L"Bobs", L"ALP"), &bobId) == ErrorType::SUCCESS);
		CHECK(bobId == 2);

		PlayerProfile alice, bob, carol;
		CHECK(LoadIn(backend, ALICE, RetailSeed(), &alice));
		CHECK(LoadIn(backend, BOB, RetailSeed(), &bob));
		CHECK(LoadIn(backend, CAROL, RetailSeed(), &carol));
		CHECK(alice.gold == 1000 + 20000 - 18000);
		CHECK(bob.gold == 1000);
		CHECK(carol.gold == 1000 + 16999);
		CHECK(CountRows(backend.db, "SELECT COUNT(*) FROM asset_ledger WHERE account_uid=101 AND reason=36 AND delta=-18000 AND balance=3000") == 1);
		CHECK(CountRows(backend.db, "SELECT COUNT(*) FROM asset_ledger WHERE reason=36") == 2);
		CHECK(CountRows(backend.db, "SELECT COUNT(*) FROM guild_classes") == 2);
		CHECK(CountRows(backend.db, "SELECT COUNT(*) FROM guild_members WHERE class_id=0") == 2);

		GuildCreation bad = Creation(L"Bad", L"BAD");
		bad.nameKey = L"x";
		ErrorType r = ErrorType::SUCCESS;
		u32 id = 0;
		CHECK(!InJob(backend, [&]() { return backend.CreateGuild(CAROL, bad, &id, &r); }));
		bad = Creation(L"Bad", L"TOOLONG");
		CHECK(!InJob(backend, [&]() { return backend.CreateGuild(CAROL, bad, &id, &r); }));
		CHECK(CountRows(backend.db, "SELECT COUNT(*) FROM guilds") == 2);

		CHECK(InJob(backend, [&]() { return backend.SetGuildEmblem(alphaId, 300101); }));
		CHECK(!InJob(backend, [&]() { return backend.SetGuildEmblem(99, 300101); }));
		backend.Close();
	}

	{
		SqliteGameStore backend;
		GameStore store;
		GameStoreOptions options = SocialOptions(&directory);
		CHECK(store.Start(&backend, path, options));
		eastl::vector<GuildRow> guilds;
		store.TakeLoadedGuilds(&guilds);
		CHECK(guilds.size() == 2);
		if(guilds.size() == 2) {
			const GuildRow& g = guilds[0];
			CHECK(g.guildId == alphaId && g.name == WideString(L"Alpha") && g.tag == WideString(L"ALP"));
			CHECK(g.emblemIndex == 300101 && g.ownerUID == ALICE && g.createdAt == 7000 && g.dissolveAt == 0);
			CHECK(g.joinType == GuildJoinType::APPROVAL && g.level == 1 && g.fund == 0 && g.interest == 0);
			CHECK(g.classes.size() == 1 && g.classes[0].name == WideString(L"G_MEMBER") && g.classes[0].iconIndex == GUILD_REGULAR_CLASS_ICON);
			CHECK(g.members.size() == 1 && g.members[0].accountUID == ALICE && g.members[0].nickname == WideString(L"Alice"));
			CHECK(g.members[0].classId == GUILD_MASTER_CLASS_ID && g.members[0].masterCount == 2 && g.members[0].peer.leaderClass == ClassType::LAUNCHER);
			CHECK(guilds[1].name == WideString(L"Bobs") && guilds[1].tag == WideString(L"ALP") && guilds[1].members[0].nickname == WideString(L"Bob"));
		}
		store.Shutdown();
	}

	{
		FakeDirectory partial;
		partial.Add(101, L"Alice");
		SqliteGameStore backend;
		GameStore store;
		CHECK(!store.Start(&backend, path, SocialOptions(&partial)));
	}

	RemoveDatabase(path);
}

static void TestGuildLeaveAndHistory()
{
	SqliteGameStore backend;
	OpenSocial(&backend);
	GiveGold(backend, ALICE, 18000);
	u32 guildId = 0;
	CHECK(CreateGuildIn(backend, ALICE, Creation(L"Alpha", L"ALP"), &guildId) == ErrorType::SUCCESS);
	CHECK(AddMemberRow(backend, guildId, BOB));
	CHECK(AddMemberRow(backend, guildId, CAROL));

	eastl::vector<GuildRow> guilds;
	CHECK(LoadGuildsIn(backend, &guilds) && guilds.size() == 1 && guilds[0].members.size() == 3);
	CHECK(guilds[0].members[1].classId == GUILD_REGULAR_CLASS_ID);

	CHECK(LeaveGuildIn(backend, guildId, BOB) == ErrorType::SUCCESS);
	CHECK(LeaveGuildIn(backend, guildId, BOB) == ErrorType::GUILD_NOT_JOINED_GUILDUSER);
	CHECK(LeaveGuildIn(backend, guildId, DAVE) == ErrorType::GUILD_NOT_JOINED_GUILDUSER);
	CHECK(LeaveGuildIn(backend, guildId, ALICE) == ErrorType::GUILD_INCORRECT_GUILDMASTER_DELEGATION);
	CHECK(LeaveGuildIn(backend, 77, CAROL) == ErrorType::GUILD_NOT_FOUND_GUILD);
	CHECK(LoadGuildsIn(backend, &guilds) && guilds.size() == 1 && guilds[0].members.size() == 2);

	CHECK(backend.db.Exec("UPDATE guild_members SET class_id=5 WHERE account_uid=103"));
	CHECK(!LoadGuildsIn(backend, &guilds));
	CHECK(backend.db.Exec("UPDATE guild_members SET class_id=0 WHERE account_uid=103"));
	CHECK(!LoadGuildsIn(backend, &guilds));
	CHECK(backend.db.Exec("UPDATE guild_members SET class_id=1 WHERE account_uid=103"));
	CHECK(LoadGuildsIn(backend, &guilds));

	for(i32 i = 0; i < 5; i++) {
		GuildHistoryEntry e;
		e.eventType = i % 2 ? GuildHistoryEvent::QUIT : GuildHistoryEvent::JOIN;
		e.at = 8000 + i;
		e.strParam1 = i % 2 ? L"Bob" : L"Carol";
		CHECK(InJob(backend, [&]() { return backend.AddGuildHistory(guildId, e, 100); }));
	}
	GuildHistoryEntry other;
	other.at = 9000;
	CHECK(InJob(backend, [&]() { return backend.AddGuildHistory(guildId + 1, other, 100); }));

	eastl::vector<GuildHistoryEntry> history;
	CHECK(InJob(backend, [&]() { return backend.LoadGuildHistory(guildId, 3, &history); }));
	CHECK(history.size() == 3);
	if(history.size() == 3) {
		CHECK(history[0].at == 8004 && history[0].eventType == GuildHistoryEvent::JOIN && history[0].strParam1 == WideString(L"Carol"));
		CHECK(history[1].at == 8003 && history[1].eventType == GuildHistoryEvent::QUIT && history[1].historyType == GuildHistoryType::MANAGEMENT);
		CHECK(history[2].at == 8002);
	}
	CHECK(InJob(backend, [&]() { return backend.LoadGuildHistory(guildId, 100, &history); }));
	CHECK(history.size() == 5);
	backend.Close();
}

static void TestGuildDissolution()
{
	SqliteGameStore backend;
	OpenSocial(&backend);
	GiveGold(backend, ALICE, 36000);
	GiveGold(backend, BOB, 18000);
	u32 guildId = 0;
	CHECK(CreateGuildIn(backend, ALICE, Creation(L"Alpha", L"ALP"), &guildId) == ErrorType::SUCCESS);

	CHECK(InJob(backend, [&]() { return backend.SetGuildDissolution(guildId, 9999); }));
	eastl::vector<GuildRow> guilds;
	CHECK(LoadGuildsIn(backend, &guilds) && guilds.size() == 1 && guilds[0].dissolveAt == 9999);
	CHECK(InJob(backend, [&]() { return backend.SetGuildDissolution(guildId, 0); }));
	CHECK(LoadGuildsIn(backend, &guilds) && guilds.size() == 1 && guilds[0].dissolveAt == 0);
	CHECK(!InJob(backend, [&]() { return backend.SetGuildDissolution(guildId, -1); }));
	CHECK(!InJob(backend, [&]() { return backend.SetGuildDissolution(guildId + 5, 10); }));

	CHECK(InJob(backend, [&]() { return backend.SetGuildDissolution(guildId, 9999); }));
	CHECK(InJob(backend, [&]() { return backend.DissolveGuild(guildId, 10000); }));
	CHECK(!InJob(backend, [&]() { return backend.DissolveGuild(guildId, 10001); }));
	CHECK(!InJob(backend, [&]() { return backend.SetGuildDissolution(guildId, 20000); }));
	CHECK(!InJob(backend, [&]() { return backend.SetGuildEmblem(guildId, 300101); }));
	CHECK(LoadGuildsIn(backend, &guilds) && guilds.empty());
	CHECK(CountRows(backend.db, "SELECT COUNT(*) FROM guilds WHERE dissolved_at=10000 AND name_key IS NULL AND dissolve_at IS NULL AND name='Alpha'") == 1);
	CHECK(CountRows(backend.db, "SELECT COUNT(*) FROM guild_members") == 0);
	CHECK(CountRows(backend.db, "SELECT COUNT(*) FROM guild_classes") == 1);
	CHECK(LeaveGuildIn(backend, guildId, ALICE) == ErrorType::GUILD_NOT_FOUND_GUILD);

	u32 again = 0;
	CHECK(CreateGuildIn(backend, BOB, Creation(L"ALPHA", L"NEW"), &again) == ErrorType::SUCCESS);
	CHECK(again == guildId + 1);
	CHECK(CreateGuildIn(backend, ALICE, Creation(L"Alice Two", L"AL2")) == ErrorType::SUCCESS);
	CHECK(LoadGuildsIn(backend, &guilds) && guilds.size() == 2);
	backend.Close();
}

static void TestGuildRegistryRules()
{
	GuildRegistry registry;
	eastl::vector<GuildRow> rows;
	GuildRow alpha = MakeGuild(1, L"Alpha", ALICE);
	GuildMember bob;
	bob.accountUID = BOB;
	bob.nickname = L"Bob";
	bob.classId = GUILD_REGULAR_CLASS_ID;
	alpha.members.push_back(bob);
	rows.push_back(alpha);
	rows.push_back(MakeGuild(2, L"Solo", CAROL));
	registry.Load(&rows);

	CHECK(registry.CheckLeave(DAVE) == ErrorType::GUILD_NOT_JOINED_GUILDUSER);
	CHECK(registry.CheckLeave(BOB) == ErrorType::SUCCESS);
	CHECK(registry.CheckLeave(ALICE) == ErrorType::GUILD_INCORRECT_GUILDMASTER_DELEGATION);
	CHECK(registry.CheckLeave(CAROL) == ErrorType::SUCCESS);

	CHECK(registry.CheckDissolve(DAVE) == ErrorType::GUILD_NOT_JOINED_GUILDUSER);
	CHECK(registry.CheckDissolve(BOB) == ErrorType::GUILD_NO_PERMISSION_DISSOLVE);
	CHECK(registry.CheckDissolve(ALICE) == ErrorType::GUILD_KICKOUT_OTHERS_BEFORE_DISSOLVE);
	CHECK(registry.CheckDissolve(CAROL) == ErrorType::SUCCESS);
	CHECK(registry.CheckCancelDissolve(CAROL) == ErrorType::GUILD_NOT_DISSOLVING);
	CHECK(registry.CheckCancelDissolve(BOB) == ErrorType::GUILD_NO_PERMISSION_DISSOLVE);

	registry.Find(2)->dissolveAt = 500;
	CHECK(registry.CheckDissolve(CAROL) == ErrorType::GUILD_WRONG_DISSOLUTION);
	CHECK(registry.CheckCancelDissolve(CAROL) == ErrorType::SUCCESS);
	eastl::vector<u32> due;
	registry.DueDissolutions(499, &due);
	CHECK(due.empty());
	registry.DueDissolutions(500, &due);
	CHECK(due.size() == 1 && due[0] == 2);

	CHECK(registry.CheckSetEmblem(g_GuildRules, ALICE, 100000) == ErrorType::SUCCESS);
	CHECK(registry.CheckSetEmblem(g_GuildRules, ALICE, 100504) == ErrorType::GUILD_LOCKED_GUILDEMBLEM_LEVEL);
	CHECK(registry.CheckSetEmblem(g_GuildRules, ALICE, 12345) == ErrorType::GUILD_PARAMETER_ERROR);
	CHECK(registry.CheckSetEmblem(g_GuildRules, BOB, 300101) == ErrorType::GUILD_NO_PERMISSION_CHGEMBLEM);
	CHECK(registry.CheckSetEmblem(g_GuildRules, DAVE, 300101) == ErrorType::GUILD_NOT_JOINED_GUILDUSER);

	eastl::vector<GuildStatusRow> status;
	GuildStatusRows(*registry.Find(1), [](AccountUID uid) { return uid == BOB ? (u8)FRIEND_STATE_AFK : (u8)FRIEND_STATE_OFFLINE; }, &status);
	CHECK(status.size() == 2);
	if(status.size() == 2) {
		CHECK(status[0].nickname == WideString(L"Owner") && status[0].onlineStatus == FRIEND_STATE_OFFLINE);
		CHECK(status[1].nickname == WideString(L"Bob") && status[1].onlineStatus == FRIEND_STATE_AFK);
	}

	CHECK(registry.Find(1)->RemoveMember(BOB));
	CHECK(!registry.Find(1)->RemoveMember(BOB));
	CHECK(!registry.GuildOf(BOB));
	CHECK(registry.CheckDissolve(ALICE) == ErrorType::SUCCESS);
	registry.Remove(2);
	CHECK(!registry.Find(2) && !registry.GuildOf(CAROL) && registry.guilds.size() == 1);
	CHECK(registry.Find(1)->FindMemberByNickname(L"OWNER", 5));
}

static void TestGuildThroughStore()
{
	const char* path = "test_game_store_guild_store.db";
	RemoveDatabase(path);
	FakeDirectory directory;
	FillDirectory(&directory);

	{
		SqliteGameStore backend;
		GameStore store;
		CHECK(store.Start(&backend, path, SocialOptions(&directory)));
		eastl::vector<GuildRow> loaded;
		store.TakeLoadedGuilds(&loaded);
		CHECK(loaded.empty());

		PlayerProfile profile;
		CHECK(LoadVia(store, 1, ALICE, &profile));
		CHECK(LoadVia(store, 2, BOB, &profile));
		store.QueueWrite("Gold", [](GameStoreBackend& b) { return b.GrantCurrency(ALICE, Currency::GOLD, 18000, Note(AssetChangeReason::BUILDER_COMMAND)); });

		const GuildCreation creation = Creation(L"Stored", L"STO", 7300);
		ErrorType result = ErrorType::GUILD_DB_ERROR;
		u32 guildId = 0;
		bool done = false;
		store.QueueTask("CreateGuild", [&](GameStoreBackend& b, AccountDirectory&) {
			return b.CreateGuild(ALICE, creation, &guildId, &result);
		}, [&](bool ok, u64) { done = ok; });
		for(i32 i = 0; i < 5000 && !done; i++) {
			store.RunFinishedTasks();
			EA::Thread::ThreadSleep(1);
		}
		CHECK(done && result == ErrorType::SUCCESS && guildId == 1);
		store.QueueWrite("Member", [guildId](GameStoreBackend& b) { return ((SqliteGameStore&)b).db.Exec(FMT("INSERT INTO guild_members(account_uid, guild_id, class_id, joined_at) VALUES(102, %u, 1, 7400)", guildId)); });
		store.QueueWrite("Dissolving", [guildId](GameStoreBackend& b) { return b.SetGuildDissolution(guildId, 123456); });
		store.Shutdown();
		CHECK(store.FailedJobCount() == 0);
	}

	{
		SqliteGameStore backend;
		GameStore store;
		CHECK(store.Start(&backend, path, SocialOptions(&directory)));
		eastl::vector<GuildRow> loaded;
		store.TakeLoadedGuilds(&loaded);
		CHECK(loaded.size() == 1);
		GuildRegistry registry;
		registry.Load(&loaded);
		const GuildRow* g = registry.GuildOf(BOB);
		CHECK(g && g->name == WideString(L"Stored") && g->dissolveAt == 123456 && g->members.size() == 2);
		CHECK(g && g->FindMember(BOB) && g->FindMember(BOB)->nickname == WideString(L"Bob"));
		PlayerProfile alice;
		CHECK(LoadVia(store, 3, ALICE, &alice));
		CHECK(alice.gold == 1000);
		store.Shutdown();
	}

	RemoveDatabase(path);
}

static GuildMember Member(AccountUID uid, const wchar* nickname, i32 classId)
{
	GuildMember m;
	m.accountUID = uid;
	m.nickname = nickname;
	m.classId = classId;
	return m;
}

static GuildClass CustomClass(i32 classId, const wchar* name, u16 rights)
{
	GuildClass c;
	c.classId = classId;
	c.type = GuildRankType::Custom;
	c.iconIndex = 2;
	c.name = name;
	c.rights = rights;
	return c;
}

static GuildInvitation Invitation(AccountUID invitee, AccountUID inviter, i64 at)
{
	GuildInvitation i;
	i.inviteeUID = invitee;
	i.inviterUID = inviter;
	i.inviteeNickname = L"Someone";
	i.inviterNickname = L"Inviter";
	i.at = at;
	return i;
}

static GuildJoinRequest JoinRequest(AccountUID candidate, const wchar* nickname, i64 at)
{
	GuildJoinRequest r;
	r.candidateUID = candidate;
	r.nickname = nickname;
	r.at = at;
	return r;
}

static void TestGuildMembershipRulesFromGamedata()
{
	CHECK(g_GuildRules.classMax == 20);
	GuildLimits limits;
	CHECK(GuildLimitsValid(limits));
	limits.invitationsPerPlayerMax = 101;
	CHECK(!GuildLimitsValid(limits));
	limits = GuildLimits();
	limits.joinRequestsPerGuildMax = 0;
	CHECK(!GuildLimitsValid(limits));
	limits = GuildLimits();
	limits.applicationExpirySec = 0;
	CHECK(!GuildLimitsValid(limits));
	limits = GuildLimits();
	limits.baseMemberMax = 101;
	CHECK(!GuildLimitsValid(limits));

	GuildRules rules = g_GuildRules;
	limits = GuildLimits();
	limits.baseMemberMax = 3;
	limits.invitationsPerGuildMax = 2;
	rules.ApplyLimits(limits);
	GuildRow g = MakeGuild(1, L"Alpha", ALICE);
	CHECK(rules.MemberMax(g) == 3);
	g.memberMaxBonus = 5;
	CHECK(rules.MemberMax(g) == 8 && rules.invitationsPerGuildMax == 2);

	const u8 none[GUILD_RIGHTS_WIRE_SIZE] = {};
	const u8 kickAndEmblem[GUILD_RIGHTS_WIRE_SIZE] = { 0, 1, 0, 0, 0, 0, 0, 0, 0, 1 };
	const u8 all[GUILD_RIGHTS_WIRE_SIZE] = { 1, 1, 1, 1, 1, 1, 1, 1, 1, 1 };
	const u8 bad[GUILD_RIGHTS_WIRE_SIZE] = { 0, 2, 0, 0, 0, 0, 0, 0, 0, 0 };
	u16 rights = 77;
	CHECK(GuildRightsFromBytes(none, &rights) && rights == 0);
	CHECK(GuildRightsFromBytes(kickAndEmblem, &rights) && rights == (GUILD_RIGHT_KICK | GUILD_RIGHT_EMBLEM));
	CHECK(GuildRightsFromBytes(all, &rights) && rights == GUILD_RIGHTS_ALL);
	rights = 77;
	CHECK(!GuildRightsFromBytes(bad, &rights) && rights == 77);

	CHECK(CheckGuildClassName(g_GuildRules, L"Officer", 7) == ErrorType::SUCCESS);
	CHECK(CheckGuildClassName(g_GuildRules, L"X", 1) == ErrorType::SUCCESS);
	CHECK(CheckGuildClassName(g_GuildRules, L"", 0) == ErrorType::GUILD_PARAMETER_ERROR);
	CHECK(CheckGuildClassName(g_GuildRules, L"Seventeen letters", 17) == ErrorType::GUILD_PARAMETER_ERROR);
	CHECK(CheckGuildClassName(g_GuildRules, L" Officer", 8) == ErrorType::GUILD_ILLEGAL_LETTER_IN_GUILDCLASSNAME);
	CHECK(CheckGuildClassName(g_GuildRules, L"Off\ticer", 8) == ErrorType::GUILD_ILLEGAL_LETTER_IN_GUILDCLASSNAME);
	CHECK(CheckGuildClassName(g_GuildRules, L"admin", 5) == ErrorType::GUILD_ILLEGAL_LETTER_IN_GUILDCLASSNAME);

	GuildRow ids = MakeGuild(1, L"Alpha", ALICE);
	CHECK(GuildFreeClassId(ids) == 2);
	ids.classes.push_back(CustomClass(2, L"A", 0));
	ids.classes.push_back(CustomClass(4, L"B", 0));
	CHECK(GuildFreeClassId(ids) == 3);
	CHECK(GuildRightsOf(ids, ALICE) == GUILD_RIGHTS_ALL);
	ids.members.push_back(Member(BOB, L"Bob", 4));
	ids.FindClass(4)->rights = GUILD_RIGHT_INVITE;
	CHECK(GuildRightsOf(ids, BOB) == GUILD_RIGHT_INVITE);
	CHECK(ids.FindClassByName(L"b", 1) && ids.FindClassByName(L"b", 1)->classId == 4 && !ids.FindClassByName(L"C", 1));
}

static GuildRegistry MembershipRegistry(GuildRules* rules)
{
	*rules = g_GuildRules;
	GuildLimits limits;
	limits.baseMemberMax = 4;
	limits.invitationsPerGuildMax = 2;
	limits.invitationsPerPlayerMax = 2;
	limits.joinRequestsPerGuildMax = 2;
	limits.joinRequestsPerPlayerMax = 2;
	rules->ApplyLimits(limits);

	GuildRow alpha = MakeGuild(1, L"Alpha", ALICE);
	alpha.classes.push_back(CustomClass(2, L"Officer", GUILD_RIGHT_INVITE | GUILD_RIGHT_KICK | GUILD_RIGHT_EDIT_CLASS | GUILD_RIGHT_ASSIGN_CLASS));
	alpha.classes.push_back(CustomClass(3, L"Treasurer", GUILD_RIGHT_FUND));
	alpha.members.push_back(Member(BOB, L"Bob", 2));
	alpha.members.push_back(Member(CAROL, L"Carol", GUILD_REGULAR_CLASS_ID));
	alpha.joinType = GuildJoinType::APPROVAL;

	GuildRow open = MakeGuild(2, L"Open", AccountUID(201));
	open.joinType = GuildJoinType::PUBLIC;
	GuildRow closed = MakeGuild(3, L"Closed", AccountUID(202));
	closed.joinType = GuildJoinType::PRIVATE;
	GuildRow leaving = MakeGuild(4, L"Leaving", AccountUID(203));
	leaving.joinType = GuildJoinType::PUBLIC;
	leaving.dissolveAt = 9999;

	GuildRegistry registry;
	eastl::vector<GuildRow> rows;
	rows.push_back(alpha);
	rows.push_back(open);
	rows.push_back(closed);
	rows.push_back(leaving);
	registry.Load(&rows);
	return registry;
}

static void TestGuildInviteRules()
{
	GuildRules rules;
	GuildRegistry registry = MembershipRegistry(&rules);
	const AccountUID erin = AccountUID(105);
	const AccountUID frank = AccountUID(106);
	GuildRow* alpha = registry.Find(1);

	CHECK(registry.CheckInvite(rules, DAVE) == ErrorType::GUILD_NOT_JOINED_GUILDUSER);
	CHECK(registry.CheckInvite(rules, CAROL) == ErrorType::GUILD_NO_PERMISSION_INVITE);
	CHECK(registry.CheckInvite(rules, BOB) == ErrorType::SUCCESS);
	CHECK(registry.CheckInvite(rules, ALICE) == ErrorType::SUCCESS);
	CHECK(registry.CheckInvite(rules, AccountUID(203)) == ErrorType::GUILD_WILL_BE_DISSOLVED);

	CHECK(registry.CheckInviteTarget(rules, BOB, CAROL) == ErrorType::GUILD_ALREADY_JOINED);
	CHECK(registry.CheckInviteTarget(rules, BOB, AccountUID(201)) == ErrorType::GUILD_ALREADY_JOINED);
	CHECK(registry.CheckInviteTarget(rules, BOB, BOB) == ErrorType::GUILD_ALREADY_JOINED);
	CHECK(registry.CheckInviteTarget(rules, CAROL, DAVE) == ErrorType::GUILD_NO_PERMISSION_INVITE);
	CHECK(registry.CheckInviteTarget(rules, BOB, DAVE) == ErrorType::SUCCESS);
	registry.BeginCreate(DAVE, GuildNameKey(L"Daves", 5));
	CHECK(registry.CheckInviteTarget(rules, BOB, DAVE) == ErrorType::GUILD_ALREADY_JOINED);
	registry.EndCreate(DAVE, GuildNameKey(L"Daves", 5));

	alpha->invitations.push_back(Invitation(DAVE, BOB, 1000));
	CHECK(registry.CheckInviteTarget(rules, ALICE, DAVE) == ErrorType::GUILD_DUPLICATED_INVITATION);
	registry.Find(2)->invitations.push_back(Invitation(erin, AccountUID(201), 1000));
	registry.Find(3)->invitations.push_back(Invitation(erin, AccountUID(202), 1000));
	CHECK(registry.InvitationCountOf(erin) == 2 && registry.InvitationCountOf(DAVE) == 1);
	CHECK(registry.CheckInviteTarget(rules, ALICE, erin) == ErrorType::GUILD_TOO_MANY_JOINREQUEST);
	alpha->invitations.push_back(Invitation(frank, ALICE, 1001));
	CHECK(registry.CheckInvite(rules, ALICE) == ErrorType::GUILD_TOO_MANY_JOINREQUEST);
	alpha->invitations.pop_back();
	alpha->members.push_back(Member(AccountUID(300), L"Filler", GUILD_REGULAR_CLASS_ID));
	CHECK(registry.CheckInvite(rules, ALICE) == ErrorType::GUILD_NO_ROOM_TO_JOIN);
	CHECK(registry.CheckRespondInvitation(rules, DAVE, L"ALPHA", 5, true) == ErrorType::GUILD_NO_ROOM_TO_JOIN);
	CHECK(registry.CheckRespondInvitation(rules, DAVE, L"ALPHA", 5, false) == ErrorType::SUCCESS);
	alpha->memberMaxBonus = 1;
	CHECK(registry.CheckInvite(rules, ALICE) == ErrorType::SUCCESS);
	CHECK(registry.CheckRespondInvitation(rules, DAVE, L"ALPHA", 5, true) == ErrorType::SUCCESS);

	CHECK(registry.CheckRespondInvitation(rules, DAVE, L"Nope", 4, true) == ErrorType::GUILD_NOT_FOUND_INVITATION);
	CHECK(registry.CheckRespondInvitation(rules, DAVE, L"Open", 4, true) == ErrorType::GUILD_NOT_FOUND_INVITATION);
	CHECK(registry.CheckRespondInvitation(rules, erin, L"open", 4, true) == ErrorType::SUCCESS);
	registry.Find(4)->invitations.push_back(Invitation(frank, AccountUID(203), 1000));
	CHECK(registry.CheckRespondInvitation(rules, frank, L"Leaving", 7, true) == ErrorType::GUILD_WILL_BE_DISSOLVED);
	CHECK(registry.CheckRespondInvitation(rules, frank, L"Leaving", 7, false) == ErrorType::SUCCESS);
	alpha->invitations.push_back(Invitation(CAROL, ALICE, 1000));
	CHECK(registry.CheckRespondInvitation(rules, CAROL, L"Alpha", 5, true) == ErrorType::GUILD_ALREADY_JOINED);

	registry.RemoveApplicationsOf(erin);
	CHECK(registry.InvitationCountOf(erin) == 0 && registry.InvitationCountOf(DAVE) == 1);
}

static void TestGuildJoinRules()
{
	GuildRules rules;
	GuildRegistry registry = MembershipRegistry(&rules);
	const AccountUID erin = AccountUID(105);
	GuildRow* alpha = registry.Find(1);

	CHECK(registry.CheckJoin(rules, BOB, L"Open", 4) == ErrorType::GUILD_ALREADY_JOINED);
	CHECK(registry.CheckJoin(rules, DAVE, L"Nope", 4) == ErrorType::GUILD_NOT_FOUND_GUILD);
	CHECK(registry.CheckJoin(rules, DAVE, L"closed", 6) == ErrorType::GUILD_INCORRECT_GUILDJOINTYPE);
	CHECK(registry.CheckJoin(rules, DAVE, L"Leaving", 7) == ErrorType::GUILD_WILL_BE_DISSOLVED);
	CHECK(registry.CheckJoin(rules, DAVE, L"OPEN", 4) == ErrorType::SUCCESS);
	CHECK(registry.CheckJoin(rules, DAVE, L"Alpha", 5) == ErrorType::SUCCESS);
	registry.BeginCreate(DAVE, GuildNameKey(L"Daves", 5));
	CHECK(registry.CheckJoin(rules, DAVE, L"Alpha", 5) == ErrorType::GUILD_ALREADY_JOINED);
	registry.EndCreate(DAVE, GuildNameKey(L"Daves", 5));

	alpha->joinRequests.push_back(JoinRequest(DAVE, L"Dave", 1000));
	CHECK(registry.CheckJoin(rules, DAVE, L"Alpha", 5) == ErrorType::GUILD_DUPLICATED_JOINREQUEST);
	alpha->joinRequests.push_back(JoinRequest(erin, L"Erin", 1001));
	CHECK(registry.CheckJoin(rules, AccountUID(106), L"Alpha", 5) == ErrorType::GUILD_TOO_MANY_JOINREQUEST);
	registry.Find(2)->joinType = GuildJoinType::APPROVAL;
	registry.Find(2)->joinRequests.push_back(JoinRequest(DAVE, L"Dave", 1002));
	CHECK(registry.JoinRequestCountOf(DAVE) == 2);
	registry.Find(3)->joinType = GuildJoinType::APPROVAL;
	CHECK(registry.CheckJoin(rules, DAVE, L"Closed", 6) == ErrorType::GUILD_TOO_MANY_JOINREQUEST);

	CHECK(registry.CheckListJoinRequests(DAVE) == ErrorType::GUILD_NOT_JOINED_GUILDUSER);
	CHECK(registry.CheckListJoinRequests(CAROL) == ErrorType::GUILD_NO_PERMISSION_APPROVEJOINREQUEST);
	CHECK(registry.CheckListJoinRequests(BOB) == ErrorType::SUCCESS);
	CHECK(registry.CheckRespondJoinRequest(rules, CAROL, L"Dave", 4, true) == ErrorType::GUILD_NO_PERMISSION_APPROVEJOINREQUEST);
	CHECK(registry.CheckRespondJoinRequest(rules, BOB, L"Nobody", 6, true) == ErrorType::GUILD_NOT_FOUND_JOINREQUEST);
	CHECK(registry.CheckRespondJoinRequest(rules, BOB, L"DAVE", 4, true) == ErrorType::SUCCESS);
	CHECK(registry.CheckRespondJoinRequest(rules, ALICE, L"erin", 4, false) == ErrorType::SUCCESS);

	alpha->members.push_back(Member(AccountUID(300), L"Filler", GUILD_REGULAR_CLASS_ID));
	CHECK(registry.CheckRespondJoinRequest(rules, BOB, L"Dave", 4, true) == ErrorType::GUILD_NO_ROOM_TO_JOIN);
	CHECK(registry.CheckRespondJoinRequest(rules, BOB, L"Dave", 4, false) == ErrorType::SUCCESS);
	CHECK(registry.CheckJoin(rules, AccountUID(106), L"Alpha", 5) == ErrorType::GUILD_NO_ROOM_TO_JOIN);
	alpha->RemoveMember(AccountUID(300));
	registry.Find(2)->members.push_back(Member(DAVE, L"Dave", GUILD_REGULAR_CLASS_ID));
	CHECK(registry.CheckRespondJoinRequest(rules, BOB, L"Dave", 4, true) == ErrorType::GUILD_NOT_FOUND_JOINREQUEST);
	registry.Find(2)->RemoveMember(DAVE);
	alpha->dissolveAt = 5;
	CHECK(registry.CheckRespondJoinRequest(rules, BOB, L"Dave", 4, true) == ErrorType::GUILD_WILL_BE_DISSOLVED);
	alpha->dissolveAt = 0;

	CHECK(registry.CheckSetJoinType(DAVE, 1) == ErrorType::GUILD_NOT_JOINED_GUILDUSER);
	CHECK(registry.CheckSetJoinType(BOB, 1) == ErrorType::GUILD_NO_PERMISSION_CHGJOINTYPE);
	CHECK(registry.CheckSetJoinType(ALICE, 0) == ErrorType::GUILD_PARAMETER_ERROR);
	CHECK(registry.CheckSetJoinType(ALICE, 4) == ErrorType::GUILD_PARAMETER_ERROR);
	CHECK(registry.CheckSetJoinType(ALICE, 3) == ErrorType::SUCCESS);
	alpha->FindClass(GUILD_REGULAR_CLASS_ID)->rights = GUILD_RIGHT_JOIN_TYPE;
	CHECK(registry.CheckSetJoinType(CAROL, 1) == ErrorType::SUCCESS);

	alpha->invitations.push_back(Invitation(DAVE, ALICE, 500));
	alpha->invitations.push_back(Invitation(AccountUID(106), ALICE, 2000));
	CHECK(registry.ExpireApplications(1001) == 3);
	CHECK(alpha->invitations.size() == 1 && alpha->joinRequests.empty() && registry.Find(2)->joinRequests.size() == 1);
	CHECK(registry.ExpireApplications(1001) == 0);
}

static void TestGuildKickAndClassRules()
{
	GuildRules rules;
	GuildRegistry registry = MembershipRegistry(&rules);
	GuildRow* alpha = registry.Find(1);
	const u16 officer = GUILD_RIGHT_INVITE | GUILD_RIGHT_KICK | GUILD_RIGHT_EDIT_CLASS | GUILD_RIGHT_ASSIGN_CLASS;

	CHECK(registry.CheckKick(DAVE, L"Bob", 3) == ErrorType::GUILD_NOT_JOINED_GUILDUSER);
	CHECK(registry.CheckKick(CAROL, L"Bob", 3) == ErrorType::GUILD_NO_PERMISSION_KICKOUT);
	CHECK(registry.CheckKick(BOB, L"Nobody", 6) == ErrorType::GUILD_NOT_JOINED_GUILDUSER);
	CHECK(registry.CheckKick(BOB, L"Owner", 5) == ErrorType::GUILD_NO_PERMISSION_KICKOUT);
	CHECK(registry.CheckKick(BOB, L"bob", 3) == ErrorType::GUILD_PARAMETER_ERROR);
	CHECK(registry.CheckKick(BOB, L"CAROL", 5) == ErrorType::SUCCESS);
	CHECK(registry.CheckKick(ALICE, L"Bob", 3) == ErrorType::SUCCESS);

	CHECK(registry.CheckCreateClass(rules, DAVE, L"Scout", 5, 0) == ErrorType::GUILD_NOT_JOINED_GUILDUSER);
	CHECK(registry.CheckCreateClass(rules, CAROL, L"Scout", 5, 0) == ErrorType::GUILD_NO_PERMISSION_EDITMEMBERSHIP);
	CHECK(registry.CheckCreateClass(rules, ALICE, L"", 0, 0) == ErrorType::GUILD_PARAMETER_ERROR);
	CHECK(registry.CheckCreateClass(rules, ALICE, L"admin", 5, 0) == ErrorType::GUILD_ILLEGAL_LETTER_IN_GUILDCLASSNAME);
	CHECK(registry.CheckCreateClass(rules, ALICE, L"OFFICER", 7, 0) == ErrorType::GUILD_DUPLICATED_GUILDMEMBERSHIPNAME);
	CHECK(registry.CheckCreateClass(rules, ALICE, L"g_member", 8, 0) == ErrorType::GUILD_DUPLICATED_GUILDMEMBERSHIPNAME);
	CHECK(registry.CheckCreateClass(rules, ALICE, L"G_MASTER", 8, 0) == ErrorType::GUILD_DUPLICATED_GUILDMEMBERSHIPNAME);
	CHECK(registry.CheckCreateClass(rules, ALICE, L"Scout", 5, GUILD_RIGHTS_ALL + 1) == ErrorType::GUILD_PARAMETER_ERROR);
	CHECK(registry.CheckCreateClass(rules, ALICE, L"Scout", 5, GUILD_RIGHTS_ALL) == ErrorType::SUCCESS);
	CHECK(registry.CheckCreateClass(rules, BOB, L"Scout", 5, GUILD_RIGHT_INVITE) == ErrorType::SUCCESS);
	CHECK(registry.CheckCreateClass(rules, BOB, L"Scout", 5, GUILD_RIGHT_INVITE | GUILD_RIGHT_EMBLEM) == ErrorType::GUILD_NO_PERMISSION_EDITMEMBERSHIP);
	for(i32 id = 4; (i32)alpha->classes.size() < rules.classMax; id++) {
		alpha->classes.push_back(CustomClass(id, LFMT(L"C%d", id), 0));
	}
	CHECK(registry.CheckCreateClass(rules, ALICE, L"Scout", 5, 0) == ErrorType::GUILD_TOO_MANY_GUILDMEMBERSHIP);
	while(alpha->classes.size() > 3) alpha->classes.pop_back();

	CHECK(registry.CheckEditClass(rules, CAROL, 2, L"Officer", 7, 0) == ErrorType::GUILD_NO_PERMISSION_EDITMEMBERSHIP);
	CHECK(registry.CheckEditClass(rules, ALICE, 9, L"Officer", 7, 0) == ErrorType::GUILD_NOT_FOUND_GUILDMEMBERSHIP);
	CHECK(registry.CheckEditClass(rules, ALICE, 0, L"Officer", 7, 0) == ErrorType::GUILD_NOT_FOUND_GUILDMEMBERSHIP);
	CHECK(registry.CheckEditClass(rules, ALICE, 2, L"officer", 7, officer) == ErrorType::SUCCESS);
	CHECK(registry.CheckEditClass(rules, ALICE, 2, L"Treasurer", 9, officer) == ErrorType::GUILD_DUPLICATED_GUILDMEMBERSHIPNAME);
	CHECK(registry.CheckEditClass(rules, ALICE, 1, L"Recruit", 7, GUILD_RIGHT_INVITE) == ErrorType::SUCCESS);
	CHECK(registry.CheckEditClass(rules, BOB, 3, L"Treasurer", 9, GUILD_RIGHT_INVITE) == ErrorType::GUILD_NO_PERMISSION_EDITMEMBERSHIP);
	CHECK(registry.CheckEditClass(rules, BOB, 1, L"Recruit", 7, GUILD_RIGHT_INVITE) == ErrorType::SUCCESS);
	CHECK(registry.CheckEditClass(rules, BOB, 2, L"Officer", 7, officer | GUILD_RIGHT_EMBLEM) == ErrorType::GUILD_NO_PERMISSION_EDITMEMBERSHIP);
	CHECK(registry.CheckEditClass(rules, ALICE, 2, L"Off\x01", 4, 0) == ErrorType::GUILD_ILLEGAL_LETTER_IN_GUILDCLASSNAME);

	CHECK(registry.CheckDeleteClass(CAROL, 3) == ErrorType::GUILD_NO_PERMISSION_EDITMEMBERSHIP);
	CHECK(registry.CheckDeleteClass(ALICE, 9) == ErrorType::GUILD_NOT_FOUND_GUILDMEMBERSHIP);
	CHECK(registry.CheckDeleteClass(ALICE, GUILD_REGULAR_CLASS_ID) == ErrorType::GUILD_NOT_DELETABLE_GUILDMEMBERSHIP);
	CHECK(registry.CheckDeleteClass(BOB, 3) == ErrorType::GUILD_NO_PERMISSION_EDITMEMBERSHIP);
	CHECK(registry.CheckDeleteClass(ALICE, 3) == ErrorType::SUCCESS);
	CHECK(registry.CheckDeleteClass(BOB, 2) == ErrorType::SUCCESS);

	CHECK(registry.CheckAssignClass(DAVE, L"Carol", 5, 1, 2) == ErrorType::GUILD_NOT_JOINED_GUILDUSER);
	CHECK(registry.CheckAssignClass(CAROL, L"Carol", 5, 1, 2) == ErrorType::GUILD_NO_PERMISSION_ASSIGNCLASS);
	CHECK(registry.CheckAssignClass(BOB, L"Nobody", 6, 1, 2) == ErrorType::GUILD_NOT_JOINED_GUILDUSER);
	CHECK(registry.CheckAssignClass(BOB, L"Owner", 5, 0, 2) == ErrorType::GUILD_NO_PERMISSION_ASSIGNCLASS);
	CHECK(registry.CheckAssignClass(BOB, L"Carol", 5, 1, 9) == ErrorType::GUILD_NOT_FOUND_GUILDMEMBERSHIP);
	CHECK(registry.CheckAssignClass(BOB, L"Carol", 5, 1, 0) == ErrorType::GUILD_NOT_FOUND_GUILDMEMBERSHIP);
	CHECK(registry.CheckAssignClass(BOB, L"Carol", 5, 3, 2) == ErrorType::GUILD_DIRTY_GUILDMEMBERSHIP);
	CHECK(registry.CheckAssignClass(BOB, L"Carol", 5, 1, 1) == ErrorType::GUILD_PARAMETER_ERROR);
	CHECK(registry.CheckAssignClass(BOB, L"Carol", 5, 1, 3) == ErrorType::GUILD_NO_PERMISSION_ASSIGNCLASS);
	CHECK(registry.CheckAssignClass(BOB, L"carol", 5, 1, 2) == ErrorType::SUCCESS);
	CHECK(registry.CheckAssignClass(ALICE, L"Carol", 5, 1, 3) == ErrorType::SUCCESS);
	CHECK(registry.CheckAssignClass(ALICE, L"Bob", 3, 2, 1) == ErrorType::SUCCESS);

	CHECK(registry.CheckDelegate(DAVE, L"Bob", 3) == ErrorType::GUILD_NOT_JOINED_GUILDUSER);
	CHECK(registry.CheckDelegate(BOB, L"Carol", 5) == ErrorType::GUILD_NO_PERMISSION_DELEGATEMASTER);
	CHECK(registry.CheckDelegate(ALICE, L"Nobody", 6) == ErrorType::GUILD_NOT_JOINED_GUILDUSER);
	CHECK(registry.CheckDelegate(ALICE, L"Owner", 5) == ErrorType::GUILD_INCORRECT_GUILDMASTER_DELEGATION);
	CHECK(registry.CheckDelegate(ALICE, L"BOB", 3) == ErrorType::SUCCESS);

	alpha->FindMember(BOB)->classId = GUILD_MASTER_CLASS_ID;
	alpha->FindMember(ALICE)->classId = 2;
	alpha->ownerUID = BOB;
	CHECK(GuildRightsOf(*alpha, BOB) == GUILD_RIGHTS_ALL && GuildRightsOf(*alpha, ALICE) == officer);
	CHECK(registry.CheckDelegate(ALICE, L"Bob", 3) == ErrorType::GUILD_NO_PERMISSION_DELEGATEMASTER);
	CHECK(registry.CheckKick(ALICE, L"Bob", 3) == ErrorType::GUILD_NO_PERMISSION_KICKOUT);
	CHECK(registry.CheckDissolve(ALICE) == ErrorType::GUILD_NO_PERMISSION_DISSOLVE);
	CHECK(registry.CheckLeave(ALICE) == ErrorType::SUCCESS);
	CHECK(registry.CheckLeave(BOB) == ErrorType::GUILD_INCORRECT_GUILDMASTER_DELEGATION);
	CHECK(registry.CheckSetEmblem(g_GuildRules, BOB, 100000) == ErrorType::SUCCESS);
	CHECK(registry.CheckSetEmblem(g_GuildRules, ALICE, 300101) == ErrorType::GUILD_NO_PERMISSION_CHGEMBLEM);
}

static ErrorType InviteIn(SqliteGameStore& backend, u32 guildId, AccountUID invitee, AccountUID inviter, i64 at)
{
	ErrorType r = ErrorType::SUCCESS;
	if(!InJob(backend, [&]() { return backend.AddGuildInvitation(guildId, invitee, inviter, at, &r); })) return ErrorType::GUILD_DB_ERROR;
	return r;
}

static ErrorType RequestIn(SqliteGameStore& backend, u32 guildId, AccountUID candidate, i64 at)
{
	ErrorType r = ErrorType::SUCCESS;
	if(!InJob(backend, [&]() { return backend.AddGuildJoinRequest(guildId, candidate, at, &r); })) return ErrorType::GUILD_DB_ERROR;
	return r;
}

static ErrorType JoinIn(SqliteGameStore& backend, u32 guildId, AccountUID uid, i64 at)
{
	ErrorType r = ErrorType::SUCCESS;
	if(!InJob(backend, [&]() { return backend.JoinGuild(guildId, uid, at, &r); })) return ErrorType::GUILD_DB_ERROR;
	return r;
}

static void TestGuildMembershipInStore()
{
	SqliteGameStore backend;
	OpenSocial(&backend);
	const AccountUID erin = AccountUID(105);
	PlayerProfile ignored;
	CHECK(LoadIn(backend, erin, RetailSeed(), &ignored));
	GiveGold(backend, ALICE, 18000);
	GiveGold(backend, DAVE, 18000);
	u32 alpha = 0;
	u32 delta = 0;
	CHECK(CreateGuildIn(backend, ALICE, Creation(L"Alpha", L"ALP"), &alpha) == ErrorType::SUCCESS);

	CHECK(InviteIn(backend, alpha, BOB, ALICE, 1000) == ErrorType::SUCCESS);
	CHECK(InviteIn(backend, alpha, BOB, ALICE, 1001) == ErrorType::GUILD_DUPLICATED_INVITATION);
	CHECK(InviteIn(backend, alpha, ALICE, ALICE, 1001) == ErrorType::GUILD_ALREADY_JOINED);
	CHECK(InviteIn(backend, alpha, CAROL, BOB, 1001) == ErrorType::GUILD_NOT_JOINED_GUILDUSER);
	CHECK(InviteIn(backend, alpha + 7, CAROL, ALICE, 1001) == ErrorType::GUILD_NOT_FOUND_GUILD);
	CHECK(InviteIn(backend, alpha, DAVE, ALICE, 1002) == ErrorType::SUCCESS);
	CHECK(InviteIn(backend, alpha, erin, ALICE, 1003) == ErrorType::SUCCESS);
	CHECK(RequestIn(backend, alpha, CAROL, 1004) == ErrorType::SUCCESS);
	CHECK(RequestIn(backend, alpha, CAROL, 1005) == ErrorType::GUILD_DUPLICATED_JOINREQUEST);
	CHECK(RequestIn(backend, alpha, ALICE, 1005) == ErrorType::GUILD_ALREADY_JOINED);
	CHECK(RequestIn(backend, alpha + 7, CAROL, 1005) == ErrorType::GUILD_NOT_FOUND_GUILD);
	CHECK(RequestIn(backend, alpha, DAVE, 1006) == ErrorType::SUCCESS);

	eastl::vector<GuildRow> guilds;
	CHECK(LoadGuildsIn(backend, &guilds) && guilds.size() == 1);
	if(guilds.size() == 1) {
		const GuildRow& g = guilds[0];
		CHECK(g.invitations.size() == 3 && g.joinRequests.size() == 2);
		CHECK(g.FindInvitation(BOB) && g.FindInvitation(BOB)->inviterUID == ALICE && g.FindInvitation(BOB)->at == 1000);
		const GuildJoinRequest* carol = g.FindJoinRequest(CAROL);
		CHECK(carol && carol->at == 1004 && carol->masterCount == 2 && carol->peer.leaderClass != ClassType::NONE && carol->peer.accountLevel == ACCOUNT_LEVEL_MIN);
	}

	CHECK(CreateGuildIn(backend, DAVE, Creation(L"Delta", L"DEL"), &delta) == ErrorType::SUCCESS);
	CHECK(CountRows(backend.db, "SELECT COUNT(*) FROM guild_invitations WHERE invitee_uid=104") == 0);
	CHECK(CountRows(backend.db, "SELECT COUNT(*) FROM guild_join_requests WHERE candidate_uid=104") == 0);
	CHECK(InviteIn(backend, delta, BOB, DAVE, 1007) == ErrorType::SUCCESS);
	CHECK(RequestIn(backend, delta, BOB, 1008) == ErrorType::SUCCESS);

	CHECK(JoinIn(backend, alpha, BOB, 1100) == ErrorType::SUCCESS);
	CHECK(JoinIn(backend, alpha, BOB, 1101) == ErrorType::GUILD_ALREADY_JOINED);
	CHECK(JoinIn(backend, alpha + 7, CAROL, 1101) == ErrorType::GUILD_NOT_FOUND_GUILD);
	CHECK(CountRows(backend.db, "SELECT COUNT(*) FROM guild_invitations WHERE invitee_uid=102") == 0);
	CHECK(CountRows(backend.db, "SELECT COUNT(*) FROM guild_join_requests WHERE candidate_uid=102") == 0);
	CHECK(CountRows(backend.db, "SELECT COUNT(*) FROM guild_members WHERE account_uid=102 AND guild_id=1 AND class_id=1 AND joined_at=1100") == 1);

	CHECK(InJob(backend, [&]() { return backend.RemoveGuildInvitation(alpha, erin); }));
	CHECK(!InJob(backend, [&]() { return backend.RemoveGuildInvitation(alpha, erin); }));
	CHECK(InJob(backend, [&]() { return backend.RemoveGuildJoinRequest(alpha, CAROL); }));
	CHECK(!InJob(backend, [&]() { return backend.RemoveGuildJoinRequest(alpha, CAROL); }));
	CHECK(InviteIn(backend, alpha, erin, BOB, 2000) == ErrorType::SUCCESS);
	CHECK(RequestIn(backend, alpha, CAROL, 1500) == ErrorType::SUCCESS);
	CHECK(InJob(backend, [&]() { return backend.ExpireGuildApplications(1500); }));
	CHECK(CountRows(backend.db, "SELECT COUNT(*) FROM guild_invitations") == 1);
	CHECK(CountRows(backend.db, "SELECT COUNT(*) FROM guild_join_requests") == 0);

	CHECK(InJob(backend, [&]() { return backend.SetGuildJoinType(alpha, GuildJoinType::PUBLIC); }));
	CHECK(!InJob(backend, [&]() { return backend.SetGuildJoinType(alpha, GuildJoinType::INVALID); }));
	CHECK(!InJob(backend, [&]() { return backend.SetGuildJoinType(alpha + 7, GuildJoinType::PRIVATE); }));

	const GuildClass officer = CustomClass(2, L"Officer", GUILD_RIGHT_KICK | GUILD_RIGHT_INVITE);
	CHECK(InJob(backend, [&]() { return backend.AddGuildClass(alpha, officer); }));
	CHECK(!InJob(backend, [&]() { return backend.AddGuildClass(alpha, officer); }));
	CHECK(!InJob(backend, [&]() { return backend.AddGuildClass(alpha, g_GuildRules.RegularClass()); }));
	CHECK(!InJob(backend, [&]() { return backend.AddGuildClass(alpha, CustomClass(3, L"Bad", GUILD_RIGHTS_ALL + 1)); }));
	CHECK(!InJob(backend, [&]() { return backend.AddGuildClass(alpha, CustomClass(100, L"Far", 0)); }));
	CHECK(InJob(backend, [&]() { return backend.AddGuildClass(alpha, CustomClass(3, L"Treasurer", GUILD_RIGHT_FUND)); }));
	GuildClass renamed = officer;
	renamed.name = L"Captain";
	renamed.iconIndex = 7;
	renamed.rights = GUILD_RIGHT_KICK;
	CHECK(InJob(backend, [&]() { return backend.EditGuildClass(alpha, renamed); }));
	GuildClass regular = g_GuildRules.RegularClass();
	regular.rights = GUILD_RIGHT_INVITE;
	CHECK(InJob(backend, [&]() { return backend.EditGuildClass(alpha, regular); }));
	CHECK(!InJob(backend, [&]() { return backend.EditGuildClass(alpha, CustomClass(9, L"Ghost", 0)); }));

	CHECK(InJob(backend, [&]() { return backend.SetGuildMemberClass(alpha, BOB, 2); }));
	CHECK(!InJob(backend, [&]() { return backend.SetGuildMemberClass(alpha, BOB, 9); }));
	CHECK(!InJob(backend, [&]() { return backend.SetGuildMemberClass(alpha, ALICE, 2); }));
	CHECK(!InJob(backend, [&]() { return backend.SetGuildMemberClass(alpha, CAROL, 2); }));

	CHECK(!InJob(backend, [&]() { return backend.DelegateGuildMaster(alpha, BOB, ALICE, 1); }));
	CHECK(!InJob(backend, [&]() { return backend.DelegateGuildMaster(alpha, ALICE, CAROL, 1); }));
	CHECK(!InJob(backend, [&]() { return backend.DelegateGuildMaster(alpha, ALICE, BOB, 9); }));
	CHECK(InJob(backend, [&]() { return backend.DelegateGuildMaster(alpha, ALICE, BOB, 2); }));
	CHECK(CountRows(backend.db, "SELECT owner_uid FROM guilds WHERE guild_id=1") == 102);
	CHECK(CountRows(backend.db, "SELECT class_id FROM guild_members WHERE account_uid=102") == 0);
	CHECK(CountRows(backend.db, "SELECT class_id FROM guild_members WHERE account_uid=101") == 2);

	CHECK(!InJob(backend, [&]() { return backend.DeleteGuildClass(alpha, GUILD_REGULAR_CLASS_ID); }));
	CHECK(!InJob(backend, [&]() { return backend.DeleteGuildClass(alpha, 9); }));
	CHECK(InJob(backend, [&]() { return backend.DeleteGuildClass(alpha, 2); }));
	CHECK(CountRows(backend.db, "SELECT class_id FROM guild_members WHERE account_uid=101") == GUILD_REGULAR_CLASS_ID);

	CHECK(LoadGuildsIn(backend, &guilds) && guilds.size() == 2);
	if(guilds.size() == 2) {
		const GuildRow& g = guilds[0];
		CHECK(g.ownerUID == BOB && g.joinType == GuildJoinType::PUBLIC && g.members.size() == 2);
		CHECK(g.FindMember(BOB)->classId == GUILD_MASTER_CLASS_ID && g.FindMember(ALICE)->classId == GUILD_REGULAR_CLASS_ID);
		CHECK(g.classes.size() == 2 && g.FindClass(3) && g.FindClass(3)->name == WideString(L"Treasurer") && !g.FindClass(2));
		CHECK(g.FindClass(1)->rights == GUILD_RIGHT_INVITE && g.FindClass(1)->type == GuildRankType::Default);
		CHECK(g.invitations.size() == 1 && g.invitations[0].inviteeUID == erin && g.invitations[0].inviterUID == BOB);
		CHECK(guilds[1].invitations.empty() && guilds[1].joinRequests.empty());
	}

	CHECK(InJob(backend, [&]() { return backend.DissolveGuild(delta, 3000); }));
	CHECK(InviteIn(backend, delta, CAROL, DAVE, 3001) == ErrorType::GUILD_NOT_FOUND_GUILD);
	CHECK(!InJob(backend, [&]() { return backend.SetGuildJoinType(delta, GuildJoinType::PUBLIC); }));
	CHECK(!InJob(backend, [&]() { return backend.AddGuildClass(delta, CustomClass(2, L"Late", 0)); }));
	backend.Close();
}

static void TestGuildMembershipAcrossRestart()
{
	const char* path = "test_game_store_guild_members.db";
	RemoveDatabase(path);
	FakeDirectory directory;
	FillDirectory(&directory);
	const AccountUID erin = AccountUID(105);
	directory.Add(105, L"Erin");
	directory.Add(106, L"Frank");
	u32 guildId = 0;

	{
		SqliteGameStore backend;
		CHECK(backend.Open(path));
		PlayerProfile ignored;
		for(u32 uid = 101; uid <= 106; uid++) {
			CHECK(LoadIn(backend, (AccountUID)uid, RetailSeed(), &ignored));
		}
		GiveGold(backend, ALICE, 18000);
		CHECK(CreateGuildIn(backend, ALICE, Creation(L"Alpha", L"ALP"), &guildId) == ErrorType::SUCCESS);
		backend.Close();
	}

	{
		SqliteGameStore backend;
		GameStore store;
		CHECK(store.Start(&backend, path, SocialOptions(&directory)));
		eastl::vector<GuildRow> loaded;
		store.TakeLoadedGuilds(&loaded);
		GuildRegistry registry;
		registry.Load(&loaded);
		CHECK(registry.guilds.size() == 1);

		store.QueueWrite("Invite", [guildId, erin](GameStoreBackend& b) { ErrorType r; return b.AddGuildInvitation(guildId, erin, ALICE, 4000, &r) && r == ErrorType::SUCCESS; });
		store.QueueWrite("Invite", [guildId](GameStoreBackend& b) { ErrorType r; return b.AddGuildInvitation(guildId, AccountUID(106), ALICE, 4001, &r) && r == ErrorType::SUCCESS; });
		store.QueueWrite("Request", [guildId](GameStoreBackend& b) { ErrorType r; return b.AddGuildJoinRequest(guildId, CAROL, 4002, &r) && r == ErrorType::SUCCESS; });
		store.QueueWrite("Request", [guildId](GameStoreBackend& b) { ErrorType r; return b.AddGuildJoinRequest(guildId, DAVE, 4003, &r) && r == ErrorType::SUCCESS; });
		store.QueueWrite("Join", [guildId](GameStoreBackend& b) { ErrorType r; return b.JoinGuild(guildId, BOB, 4004, &r) && r == ErrorType::SUCCESS; });
		store.QueueWrite("Join", [guildId](GameStoreBackend& b) { ErrorType r; return b.JoinGuild(guildId, DAVE, 4005, &r) && r == ErrorType::SUCCESS; });
		store.QueueWrite("Class", [guildId](GameStoreBackend& b) { return b.AddGuildClass(guildId, CustomClass(2, L"Officer", GUILD_RIGHT_KICK)); });
		store.QueueWrite("Assign", [guildId](GameStoreBackend& b) { return b.SetGuildMemberClass(guildId, BOB, 2); });
		store.QueueWrite("JoinType", [guildId](GameStoreBackend& b) { return b.SetGuildJoinType(guildId, GuildJoinType::PRIVATE); });
		store.QueueWrite("Kick", [guildId](GameStoreBackend& b) { ErrorType r; return b.LeaveGuild(guildId, DAVE, 4006, &r) && r == ErrorType::SUCCESS; });
		store.QueueWrite("Delegate", [guildId](GameStoreBackend& b) { return b.DelegateGuildMaster(guildId, ALICE, BOB, 2); });
		store.QueueWrite("History", [guildId](GameStoreBackend& b) {
			GuildHistoryEntry e;
			e.eventType = GuildHistoryEvent::DELEGATION;
			e.at = 4007;
			e.strParam1 = L"Alice";
			e.strParam2 = L"Bob";
			return b.AddGuildHistory(guildId, e, 100);
		});
		store.Shutdown();
		CHECK(store.FailedJobCount() == 0);
	}

	{
		FakeDirectory partial;
		FillDirectory(&partial);
		SqliteGameStore backend;
		GameStore store;
		CHECK(store.Start(&backend, path, SocialOptions(&partial)));
		eastl::vector<GuildRow> loaded;
		store.TakeLoadedGuilds(&loaded);
		GuildRegistry registry;
		registry.Load(&loaded);
		const GuildRow* g = registry.Find(guildId);
		CHECK(g != nullptr);
		if(g) {
			CHECK(g->ownerUID == BOB && g->joinType == GuildJoinType::PRIVATE && g->members.size() == 2);
			CHECK(g->FindMember(BOB)->classId == GUILD_MASTER_CLASS_ID && g->FindMember(ALICE)->classId == 2);
			CHECK(g->FindClass(2) && g->FindClass(2)->name == WideString(L"Officer"));
			CHECK(g->invitations.empty());
			CHECK(g->joinRequests.size() == 1 && g->joinRequests[0].candidateUID == CAROL && g->joinRequests[0].nickname == WideString(L"Carol"));
			CHECK(GuildRightsOf(*g, BOB) == GUILD_RIGHTS_ALL && GuildRightsOf(*g, ALICE) == GUILD_RIGHT_KICK);
		}
		eastl::vector<GuildHistoryEntry> history;
		bool done = false;
		store.QueueTask("History", [&](GameStoreBackend& b, AccountDirectory&) { return b.LoadGuildHistory(guildId, 10, &history); }, [&](bool ok, u64) { done = ok; });
		for(i32 i = 0; i < 5000 && !done; i++) {
			store.RunFinishedTasks();
			EA::Thread::ThreadSleep(1);
		}
		CHECK(done && history.size() == 1 && history[0].eventType == GuildHistoryEvent::DELEGATION && history[0].strParam2 == WideString(L"Bob"));
		store.Shutdown();
	}

	{
		SqliteGameStore backend;
		GameStore store;
		CHECK(store.Start(&backend, path, SocialOptions(&directory)));
		eastl::vector<GuildRow> loaded;
		store.TakeLoadedGuilds(&loaded);
		CHECK(loaded.size() == 1 && loaded[0].invitations.size() == 2);
		if(loaded.size() == 1 && loaded[0].invitations.size() == 2) {
			CHECK(loaded[0].invitations[0].inviteeNickname == WideString(L"Erin") && loaded[0].invitations[0].inviterNickname == WideString(L"Alice"));
		}
		store.Shutdown();
	}

	RemoveDatabase(path);
}

static ErrorType AddEmblemIn(SqliteGameStore& backend, u32 guildId, i32 emblemIndex, GuildAssetChangeReason reason = GuildAssetChangeReason::EVENT)
{
	ErrorType r = ErrorType::SUCCESS;
	if(!InJob(backend, [&]() { return backend.AddGuildEmblem(guildId, emblemIndex, reason, 5000, &r); })) return ErrorType::GUILD_DB_ERROR;
	return r;
}

static void TestGuildTalkInStore()
{
	SqliteGameStore backend;
	OpenSocial(&backend);
	GiveGold(backend, ALICE, 18000);
	GiveGold(backend, BOB, 18000);
	u32 alpha = 0;
	u32 beta = 0;
	CHECK(CreateGuildIn(backend, ALICE, Creation(L"Alpha", L"ALP"), &alpha) == ErrorType::SUCCESS);
	CHECK(CreateGuildIn(backend, BOB, Creation(L"Beta", L"BET"), &beta) == ErrorType::SUCCESS);

	const WideString notice(L"Raid at nine.\nBring potions.");
	WideString longest;
	for(i32 i = 0; i < GUILD_NOTICE_MAX_LEN; i++) longest.push_back(L'a' + (i % 26));
	WideString tooLong = longest;
	tooLong.push_back(L'z');
	CHECK(InJob(backend, [&]() { return backend.SetGuildNotice(alpha, notice); }));
	CHECK(InJob(backend, [&]() { return backend.SetGuildIntro(alpha, longest); }));
	CHECK(InJob(backend, [&]() { return backend.SetGuildInterest(alpha, 0x55); }));
	CHECK(!InJob(backend, [&]() { return backend.SetGuildNotice(alpha, tooLong); }));
	CHECK(!InJob(backend, [&]() { return backend.SetGuildIntro(alpha, tooLong); }));
	CHECK(!InJob(backend, [&]() { return backend.SetGuildInterest(alpha, 0x80); }));
	CHECK(!InJob(backend, [&]() { return backend.SetGuildNotice(alpha + 9, notice); }));
	CHECK(InJob(backend, [&]() { return backend.SetGuildNotice(beta, WideString(L"Beta notice")); }));
	CHECK(InJob(backend, [&]() { return backend.SetGuildNotice(beta, WideString()); }));

	CHECK(AddEmblemIn(backend, alpha, 300101) == ErrorType::SUCCESS);
	CHECK(AddEmblemIn(backend, alpha, 200101, GuildAssetChangeReason::REWARD) == ErrorType::SUCCESS);
	CHECK(AddEmblemIn(backend, alpha, 300101) == ErrorType::GUILD_DUPLICATED_GUILDEMBLEM);
	CHECK(AddEmblemIn(backend, beta, 300101) == ErrorType::SUCCESS);
	CHECK(AddEmblemIn(backend, alpha + 9, 300101) == ErrorType::GUILD_NOT_FOUND_GUILD);
	CHECK(AddEmblemIn(backend, alpha, 300101, GuildAssetChangeReason::INVALID) == ErrorType::GUILD_DB_ERROR);
	CHECK(AddEmblemIn(backend, alpha, 0) == ErrorType::GUILD_DB_ERROR);

	eastl::vector<GuildRow> guilds;
	CHECK(LoadGuildsIn(backend, &guilds) && guilds.size() == 2);
	if(guilds.size() == 2) {
		const GuildRow& a = guilds[0];
		CHECK(a.notice == notice && a.intro == longest && a.interest == 0x55);
		CHECK(a.acquiredEmblems.size() == 2 && a.HasAcquiredEmblem(300101) && a.HasAcquiredEmblem(200101) && !a.HasAcquiredEmblem(100000));
		CHECK(a.noticeEditedMs == -1 && a.introEditedMs == -1);
		CHECK(guilds[1].notice.empty() && guilds[1].acquiredEmblems.size() == 1);
	}

	CHECK(backend.db.Exec(FMT("UPDATE guilds SET notice='%s' WHERE guild_id=%u", "0123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890123456789X", alpha)));
	CHECK(!LoadGuildsIn(backend, &guilds));
	CHECK(InJob(backend, [&]() { return backend.SetGuildNotice(alpha, notice); }));
	CHECK(LoadGuildsIn(backend, &guilds));

	CHECK(InJob(backend, [&]() { return backend.DissolveGuild(beta, 6000); }));
	CHECK(!InJob(backend, [&]() { return backend.SetGuildNotice(beta, notice); }));
	CHECK(!InJob(backend, [&]() { return backend.SetGuildIntro(beta, notice); }));
	CHECK(!InJob(backend, [&]() { return backend.SetGuildInterest(beta, 1); }));
	CHECK(AddEmblemIn(backend, beta, 200101) == ErrorType::GUILD_NOT_FOUND_GUILD);
	backend.Close();
}

static void TestGuildHistoryKindsAndCap()
{
	static const GuildHistoryEvent events[] = {
		GuildHistoryEvent::JOIN, GuildHistoryEvent::QUIT, GuildHistoryEvent::KICK, GuildHistoryEvent::ASSIGN, GuildHistoryEvent::DELEGATION,
		GuildHistoryEvent::TAGCHANGE, GuildHistoryEvent::NICKCHANGE, GuildHistoryEvent::MISSIONCOMPLETE, GuildHistoryEvent::DONATION,
		GuildHistoryEvent::EMBLEMACQUISITION, GuildHistoryEvent::LEVELUP, GuildHistoryEvent::SKILLACQUISITION, GuildHistoryEvent::SKILLUPGRADE,
		GuildHistoryEvent::SKILLEXTENSION, GuildHistoryEvent::GUILDPVPPLAY
	};
	static const GuildHistoryType types[] = {
		GuildHistoryType::MANAGEMENT, GuildHistoryType::MANAGEMENT, GuildHistoryType::MANAGEMENT, GuildHistoryType::MANAGEMENT, GuildHistoryType::MANAGEMENT,
		GuildHistoryType::MANAGEMENT, GuildHistoryType::MANAGEMENT, GuildHistoryType::MISSION, GuildHistoryType::ASSET,
		GuildHistoryType::ASSET, GuildHistoryType::LEVEL, GuildHistoryType::LEVEL, GuildHistoryType::LEVEL,
		GuildHistoryType::LEVEL, GuildHistoryType::GUILDPVP
	};
	STATIC_ASSERT(ARRAY_COUNT(events) == ARRAY_COUNT(types));
	for(i32 i = 0; i < (i32)ARRAY_COUNT(events); i++) {
		GuildHistoryType t = GuildHistoryType::GUILDZONE;
		CHECK(GuildHistoryTypeOf(events[i], &t) && t == types[i]);
	}
	GuildHistoryType unknown = GuildHistoryType::GUILDZONE;
	CHECK(!GuildHistoryTypeOf((GuildHistoryEvent)18, &unknown) && unknown == GuildHistoryType::GUILDZONE);
	CHECK(!GuildHistoryTypeOf((GuildHistoryEvent)0, &unknown));

	const GuildHistoryEntry pvp = MakeGuildHistory(GuildHistoryEvent::GUILDPVPPLAY, 77, WideString(), WideString(L"Rival"), 1, 0);
	CHECK(pvp.historyType == GuildHistoryType::GUILDPVP && pvp.eventType == GuildHistoryEvent::GUILDPVPPLAY && pvp.at == 77 && pvp.strParam2 == WideString(L"Rival") && pvp.lParam1 == 1);

	SqliteGameStore backend;
	OpenSocial(&backend);
	GiveGold(backend, ALICE, 18000);
	u32 guildId = 0;
	CHECK(CreateGuildIn(backend, ALICE, Creation(L"Alpha", L"ALP"), &guildId) == ErrorType::SUCCESS);

	for(i32 i = 0; i < (i32)ARRAY_COUNT(events); i++) {
		const GuildHistoryEntry e = MakeGuildHistory(events[i], 1000 + i, WideString(L"Alice"), WideString(L"Bob"), 10 + i, 20 + i);
		CHECK(InJob(backend, [&]() { return backend.AddGuildHistory(guildId, e, GUILD_HISTORY_KEEP_MAX); }));
	}
	eastl::vector<GuildHistoryEntry> history;
	CHECK(InJob(backend, [&]() { return backend.LoadGuildHistory(guildId, GUILD_HISTORY_KEEP_MAX, &history); }));
	CHECK(history.size() == ARRAY_COUNT(events));
	if(history.size() == ARRAY_COUNT(events)) {
		for(i32 i = 0; i < (i32)ARRAY_COUNT(events); i++) {
			const GuildHistoryEntry& e = history[ARRAY_COUNT(events) - 1 - i];
			CHECK(e.eventType == events[i] && e.historyType == types[i] && e.lParam1 == 10 + i && e.lParam2 == 20 + i && e.strParam2 == WideString(L"Bob"));
		}
	}

	GuildHistoryEntry wrongType = MakeGuildHistory(GuildHistoryEvent::LEVELUP, 3000, WideString(), WideString(), 1, 2);
	wrongType.historyType = GuildHistoryType::MANAGEMENT;
	CHECK(!InJob(backend, [&]() { return backend.AddGuildHistory(guildId, wrongType, 10); }));
	GuildHistoryEntry unknownEvent = MakeGuildHistory(GuildHistoryEvent::JOIN, 3000, WideString(L"X"), WideString(), 0, 0);
	unknownEvent.eventType = (GuildHistoryEvent)19;
	CHECK(!InJob(backend, [&]() { return backend.AddGuildHistory(guildId, unknownEvent, 10); }));
	const GuildHistoryEntry fine = MakeGuildHistory(GuildHistoryEvent::JOIN, 3000, WideString(L"Carol"), WideString(), 0, 0);
	CHECK(!InJob(backend, [&]() { return backend.AddGuildHistory(guildId, fine, 0); }));
	CHECK(!InJob(backend, [&]() { return backend.AddGuildHistory(guildId, fine, GUILD_HISTORY_KEEP_MAX + 1); }));

	CHECK(InJob(backend, [&]() { return backend.AddGuildHistory(guildId, fine, 5); }));
	CHECK(InJob(backend, [&]() { return backend.LoadGuildHistory(guildId, GUILD_HISTORY_KEEP_MAX, &history); }));
	CHECK(history.size() == 5);
	if(history.size() == 5) {
		CHECK(history[0].at == 3000 && history[0].strParam1 == WideString(L"Carol"));
		CHECK(history[1].eventType == GuildHistoryEvent::GUILDPVPPLAY && history[4].eventType == GuildHistoryEvent::SKILLACQUISITION);
	}

	u32 other = 0;
	GiveGold(backend, BOB, 18000);
	CHECK(CreateGuildIn(backend, BOB, Creation(L"Beta", L"BET"), &other) == ErrorType::SUCCESS);
	const GuildHistoryEntry beta = MakeGuildHistory(GuildHistoryEvent::JOIN, 4000, WideString(L"Bob"), WideString(), 0, 0);
	CHECK(InJob(backend, [&]() { return backend.AddGuildHistory(other, beta, 1); }));
	CHECK(InJob(backend, [&]() { return backend.LoadGuildHistory(guildId, GUILD_HISTORY_KEEP_MAX, &history); }));
	CHECK(history.size() == 5);
	CHECK(InJob(backend, [&]() { return backend.LoadGuildHistory(other, GUILD_HISTORY_KEEP_MAX, &history); }));
	CHECK(history.size() == 1 && history[0].at == 4000);

	CHECK(backend.db.Exec(FMT("UPDATE guild_history SET history_type=10 WHERE guild_id=%u AND event_type=51", guildId)));
	CHECK(!InJob(backend, [&]() { return backend.LoadGuildHistory(guildId, GUILD_HISTORY_KEEP_MAX, &history); }));
	backend.Close();
}

static GuildRegistry TalkRegistry()
{
	GuildRow alpha = MakeGuild(1, L"Alpha", ALICE);
	alpha.classes.push_back(CustomClass(2, L"Herald", GUILD_RIGHT_NOTICE | GUILD_RIGHT_INTEREST));
	alpha.classes.push_back(CustomClass(3, L"Scribe", GUILD_RIGHT_INTRO | GUILD_RIGHT_EMBLEM));
	alpha.members.push_back(Member(BOB, L"Bob", 2));
	alpha.members.push_back(Member(CAROL, L"Carol", 3));
	alpha.members.push_back(Member(AccountUID(105), L"Erin", GUILD_REGULAR_CLASS_ID));
	GuildRegistry registry;
	eastl::vector<GuildRow> rows;
	rows.push_back(alpha);
	rows.push_back(MakeGuild(2, L"Beta", AccountUID(201)));
	registry.Load(&rows);
	return registry;
}

static void TestGuildTalkRules()
{
	CHECK(g_GuildRules.chatFilter.WordCount() == 1994);
	GuildLimits limits;
	CHECK(limits.historyMax == 100 && GuildLimitsValid(limits));
	limits.historyMax = 0;
	CHECK(!GuildLimitsValid(limits));
	limits.historyMax = GUILD_HISTORY_KEEP_MAX + 1;
	CHECK(!GuildLimitsValid(limits));
	limits.historyMax = 7;
	GuildRules rules = g_GuildRules;
	rules.ApplyLimits(limits);
	CHECK(rules.historyMax == 7);

	const AccountUID erin = AccountUID(105);
	GuildRegistry registry = TalkRegistry();
	GuildRow* alpha = registry.Find(1);
	const i64 t = 50000;

	CHECK(registry.CheckEditNotice(g_GuildRules, DAVE, L"Hi", 2, t) == ErrorType::GUILD_NOT_JOINED_GUILDUSER);
	CHECK(registry.CheckEditNotice(g_GuildRules, erin, L"Hi", 2, t) == ErrorType::GUILD_NO_PERMISSION_EDITNOTICE);
	CHECK(registry.CheckEditNotice(g_GuildRules, CAROL, L"Hi", 2, t) == ErrorType::GUILD_NO_PERMISSION_EDITNOTICE);
	CHECK(registry.CheckEditNotice(g_GuildRules, BOB, L"Hi", 2, t) == ErrorType::SUCCESS);
	CHECK(registry.CheckEditNotice(g_GuildRules, ALICE, L"Hi", 2, t) == ErrorType::SUCCESS);
	CHECK(registry.CheckEditNotice(g_GuildRules, ALICE, L"", 0, t) == ErrorType::SUCCESS);
	CHECK(registry.CheckEditNotice(g_GuildRules, ALICE, L"Line one\r\nLine two", 18, t) == ErrorType::SUCCESS);
	CHECK(registry.CheckEditNotice(g_GuildRules, ALICE, L"Tab\there", 8, t) == ErrorType::GUILD_ILLEGAL_LETTER_IN_NOTICE);
	CHECK(registry.CheckEditNotice(g_GuildRules, ALICE, L"what the fuck", 13, t) == ErrorType::GUILD_ILLEGAL_LETTER_IN_NOTICE);
	CHECK(registry.CheckEditNotice(g_GuildRules, ALICE, L"WHAT THE FUCK", 13, t) == ErrorType::GUILD_ILLEGAL_LETTER_IN_NOTICE);
	CHECK(registry.CheckEditNotice(g_GuildRules, ALICE, L"Masters and admins welcome", 26, t) == ErrorType::SUCCESS);
	WideString text;
	for(i32 i = 0; i < GUILD_NOTICE_MAX_LEN; i++) text.push_back(L'n');
	CHECK(registry.CheckEditNotice(g_GuildRules, ALICE, text.data(), (i32)text.size(), t) == ErrorType::SUCCESS);
	text.push_back(L'n');
	CHECK(registry.CheckEditNotice(g_GuildRules, ALICE, text.data(), (i32)text.size(), t) == ErrorType::GUILD_PARAMETER_ERROR);

	CHECK(registry.CheckEditIntro(g_GuildRules, BOB, L"Hi", 2, t) == ErrorType::GUILD_NO_PERMISSION_EDITINTRO);
	CHECK(registry.CheckEditIntro(g_GuildRules, CAROL, L"Hi", 2, t) == ErrorType::SUCCESS);
	CHECK(registry.CheckEditIntro(g_GuildRules, CAROL, L"c8 c8", 5, t) == ErrorType::GUILD_ILLEGAL_LETTER_IN_INTRO);
	CHECK(registry.CheckEditIntro(g_GuildRules, CAROL, text.data(), (i32)text.size(), t) == ErrorType::GUILD_PARAMETER_ERROR);
	CHECK(registry.CheckEditIntro(g_GuildRules, DAVE, L"Hi", 2, t) == ErrorType::GUILD_NOT_JOINED_GUILDUSER);

	CHECK(!GuildTextEditCoolingDown(-1, 0));
	alpha->noticeEditedMs = t;
	CHECK(registry.CheckEditNotice(g_GuildRules, BOB, L"Hi", 2, t) == ErrorType::GUILD_PARAMETER_ERROR);
	CHECK(registry.CheckEditNotice(g_GuildRules, ALICE, L"Hi", 2, t + 5000) == ErrorType::GUILD_PARAMETER_ERROR);
	CHECK(registry.CheckEditNotice(g_GuildRules, ALICE, L"Hi", 2, t + GUILD_TEXT_EDIT_COOLDOWN_MS - GUILD_TEXT_EDIT_SLACK_MS - 1) == ErrorType::GUILD_PARAMETER_ERROR);
	CHECK(registry.CheckEditNotice(g_GuildRules, ALICE, L"Hi", 2, t + GUILD_TEXT_EDIT_COOLDOWN_MS - GUILD_TEXT_EDIT_SLACK_MS) == ErrorType::SUCCESS);
	CHECK(registry.CheckEditNotice(g_GuildRules, erin, L"Hi", 2, t) == ErrorType::GUILD_NO_PERMISSION_EDITNOTICE);
	CHECK(registry.CheckEditIntro(g_GuildRules, CAROL, L"Hi", 2, t + 1) == ErrorType::SUCCESS);
	alpha->introEditedMs = t;
	CHECK(registry.CheckEditIntro(g_GuildRules, CAROL, L"Hi", 2, t + 1) == ErrorType::GUILD_PARAMETER_ERROR);
	CHECK(registry.CheckEditIntro(g_GuildRules, CAROL, L"Hi", 2, t + GUILD_TEXT_EDIT_COOLDOWN_MS) == ErrorType::SUCCESS);
	CHECK(registry.CheckEditNotice(g_GuildRules, AccountUID(201), L"Hi", 2, t) == ErrorType::SUCCESS);

	const u8 interest[GUILD_INTEREST_BITS] = { 1, 0, 1, 0, 1, 0, 1 };
	const u8 badInterest[GUILD_INTEREST_BITS] = { 1, 0, 2, 0, 1, 0, 1 };
	const u8 allInterest[GUILD_INTEREST_BITS] = { 1, 1, 1, 1, 1, 1, 1 };
	u8 mask = 9;
	CHECK(GuildInterestFromBytes(interest, &mask) && mask == 0x55);
	CHECK(GuildInterestFromBytes(allInterest, &mask) && mask == GUILD_INTEREST_ALL);
	mask = 9;
	CHECK(!GuildInterestFromBytes(badInterest, &mask) && mask == 9);
	CHECK(registry.CheckSetInterest(BOB, interest) == ErrorType::SUCCESS);
	CHECK(registry.CheckSetInterest(ALICE, interest) == ErrorType::SUCCESS);
	CHECK(registry.CheckSetInterest(CAROL, interest) == ErrorType::GUILD_NO_PERMISSION_SETINTEREST);
	CHECK(registry.CheckSetInterest(DAVE, interest) == ErrorType::GUILD_NOT_JOINED_GUILDUSER);
	CHECK(registry.CheckSetInterest(BOB, badInterest) == ErrorType::GUILD_PARAMETER_ERROR);
}

static void TestGuildEmblemOwnership()
{
	CHECK(GuildEmblemCategory(100000) == 10 && GuildEmblemLevel(100000) == 0);
	CHECK(GuildEmblemCategory(100305) == 10 && GuildEmblemLevel(100305) == 3);
	CHECK(GuildEmblemCategory(200101) == 20 && GuildEmblemLevel(200101) == 1);
	CHECK(GuildEmblemCategory(300101) == 30);

	GuildRegistry registry = TalkRegistry();
	GuildRow* alpha = registry.Find(1);
	CHECK(g_GuildRules.EmblemLevelMax(*alpha) == 0);
	eastl::vector<i32> owned;
	g_GuildRules.OwnedEmblems(*alpha, &owned);
	CHECK(owned.size() == 1 && owned.front() == 100000);
	CHECK(registry.CheckSetEmblem(g_GuildRules, ALICE, 100101) == ErrorType::GUILD_LOCKED_GUILDEMBLEM_LEVEL);
	GuildSkill emblemSkill;
	emblemSkill.type = GuildSkillType::GUILD_EMBLEM;
	emblemSkill.level = 2;
	alpha->skills.push_back(emblemSkill);
	CHECK(g_GuildRules.EmblemLevelMax(*alpha) == 2);
	g_GuildRules.OwnedEmblems(*alpha, &owned);
	CHECK(owned.size() == 1 + 5 && owned.back() == 100203);
	CHECK(registry.CheckSetEmblem(g_GuildRules, ALICE, 100301) == ErrorType::GUILD_LOCKED_GUILDEMBLEM_LEVEL);
	alpha->skills.back().level = 5;
	CHECK(g_GuildRules.EmblemLevelMax(*alpha) == 5);
	g_GuildRules.OwnedEmblems(*alpha, &owned);
	CHECK(owned.size() == 19);
	bool onlyBase = true;
	foreach_const(it, owned) {
		if(GuildEmblemCategory(*it) != GUILD_EMBLEM_CATEGORY_BASE) onlyBase = false;
	}
	CHECK(onlyBase && owned.front() == 100000 && owned.back() == 100504);

	CHECK(registry.CheckSetEmblem(g_GuildRules, ALICE, 100305) == ErrorType::SUCCESS);
	CHECK(registry.CheckSetEmblem(g_GuildRules, CAROL, 100000) == ErrorType::SUCCESS);
	CHECK(registry.CheckSetEmblem(g_GuildRules, ALICE, 300101) == ErrorType::GUILD_PARAMETER_ERROR);
	CHECK(registry.CheckSetEmblem(g_GuildRules, ALICE, 100599) == ErrorType::GUILD_PARAMETER_ERROR);
	CHECK(registry.CheckSetEmblem(g_GuildRules, BOB, 100000) == ErrorType::GUILD_NO_PERMISSION_CHGEMBLEM);

	CHECK(registry.CheckGrantEmblem(g_GuildRules, ALICE, 300101) == ErrorType::SUCCESS);
	CHECK(registry.CheckGrantEmblem(g_GuildRules, ALICE, 200101) == ErrorType::SUCCESS);
	CHECK(registry.CheckGrantEmblem(g_GuildRules, ALICE, 100101) == ErrorType::GUILD_PARAMETER_ERROR);
	CHECK(registry.CheckGrantEmblem(g_GuildRules, ALICE, 400101) == ErrorType::GUILD_PARAMETER_ERROR);
	CHECK(registry.CheckGrantEmblem(g_GuildRules, DAVE, 300101) == ErrorType::GUILD_NOT_JOINED_GUILDUSER);

	alpha->acquiredEmblems.push_back(300101);
	CHECK(registry.CheckGrantEmblem(g_GuildRules, ALICE, 300101) == ErrorType::GUILD_DUPLICATED_GUILDEMBLEM);
	CHECK(registry.CheckSetEmblem(g_GuildRules, ALICE, 300101) == ErrorType::SUCCESS);
	CHECK(registry.CheckSetEmblem(g_GuildRules, AccountUID(201), 300101) == ErrorType::GUILD_PARAMETER_ERROR);
	g_GuildRules.OwnedEmblems(*alpha, &owned);
	CHECK(owned.size() == 20 && owned.back() == 300101);
}

static void TestGuildTalkAcrossRestart()
{
	const char* path = "test_game_store_guild_talk.db";
	RemoveDatabase(path);
	FakeDirectory directory;
	FillDirectory(&directory);
	u32 guildId = 0;

	{
		SqliteGameStore backend;
		CHECK(backend.Open(path));
		PlayerProfile ignored;
		for(u32 uid = 101; uid <= 104; uid++) {
			CHECK(LoadIn(backend, (AccountUID)uid, RetailSeed(), &ignored));
		}
		GiveGold(backend, ALICE, 18000);
		CHECK(CreateGuildIn(backend, ALICE, Creation(L"Alpha", L"ALP"), &guildId) == ErrorType::SUCCESS);
		backend.Close();
	}

	{
		SqliteGameStore backend;
		GameStore store;
		CHECK(store.Start(&backend, path, SocialOptions(&directory)));
		eastl::vector<GuildRow> loaded;
		store.TakeLoadedGuilds(&loaded);
		CHECK(loaded.size() == 1 && loaded[0].notice.empty() && loaded[0].intro.empty() && loaded[0].interest == 0 && loaded[0].acquiredEmblems.empty());
		store.QueueWrite("SetGuildNotice", [guildId](GameStoreBackend& b) { return b.SetGuildNotice(guildId, WideString(L"Welcome!")); });
		store.QueueWrite("SetGuildIntro", [guildId](GameStoreBackend& b) { return b.SetGuildIntro(guildId, WideString(L"Casual PvE guild")); });
		store.QueueWrite("SetGuildInterest", [guildId](GameStoreBackend& b) { return b.SetGuildInterest(guildId, 0x41); });
		store.QueueWrite("AddGuildEmblem", [guildId](GameStoreBackend& b) { ErrorType r; return b.AddGuildEmblem(guildId, 200101, GuildAssetChangeReason::EVENT, 4000, &r) && r == ErrorType::SUCCESS; });
		store.QueueWrite("History", [guildId](GameStoreBackend& b) {
			for(i32 i = 0; i < 6; i++) {
				if(!b.AddGuildHistory(guildId, MakeGuildHistory(GuildHistoryEvent::LEVELUP, 4100 + i, WideString(), WideString(), i + 1, i + 2), 4)) return false;
			}
			return true;
		});
		store.Shutdown();
		CHECK(store.FailedJobCount() == 0);
	}

	{
		SqliteGameStore backend;
		GameStore store;
		CHECK(store.Start(&backend, path, SocialOptions(&directory)));
		eastl::vector<GuildRow> loaded;
		store.TakeLoadedGuilds(&loaded);
		CHECK(loaded.size() == 1);
		if(loaded.size() == 1) {
			const GuildRow& g = loaded[0];
			CHECK(g.notice == WideString(L"Welcome!") && g.intro == WideString(L"Casual PvE guild") && g.interest == 0x41);
			CHECK(g.acquiredEmblems.size() == 1 && g.acquiredEmblems[0] == 200101);
			CHECK(g_GuildRules.OwnsEmblem(g, 200101) && !g_GuildRules.OwnsEmblem(g, 300101));
		}
		eastl::vector<GuildHistoryEntry> history;
		bool done = false;
		store.QueueTask("History", [&](GameStoreBackend& b, AccountDirectory&) { return b.LoadGuildHistory(guildId, 100, &history); }, [&](bool ok, u64) { done = ok; });
		for(i32 i = 0; i < 5000 && !done; i++) {
			store.RunFinishedTasks();
			EA::Thread::ThreadSleep(1);
		}
		CHECK(done && history.size() == 4 && history[0].lParam1 == 6 && history[3].lParam1 == 3);
		store.Shutdown();
	}

	RemoveDatabase(path);
}

static void TestGuildGrowthRulesFromGamedata()
{
	CHECK(g_GuildRules.levels.size() == 10);
	CHECK(g_GuildRules.skills.size() == 10);
	CHECK(g_GuildRules.rollCallPoint == 50 && g_GuildRules.donationUnit == 100 && g_GuildRules.donationGoldPerFund == 100);
	CHECK(g_GuildRules.tagChangeCost == 30000 && g_GuildRules.medalItem == (ItemDocIndex)138000392);
	CHECK(g_GuildRules.stageCapWeekday == 100 && g_GuildRules.stageCapWeekend == 250 && g_GuildRules.arenaCapWeekday == 100 && g_GuildRules.arenaCapWeekend == 250);
	CHECK(GuildRulesValidate(g_GuildRules, g_Catalogue));
	GuildRules noMedal = g_GuildRules;
	noMedal.medalItem = (ItemDocIndex)1;
	CHECK(!GuildRulesValidate(noMedal, g_Catalogue));

	CHECK(g_GuildRules.LevelForPoints(0) == 1);
	CHECK(g_GuildRules.LevelForPoints(1799) == 1);
	CHECK(g_GuildRules.LevelForPoints(1800) == 2);
	CHECK(g_GuildRules.LevelForPoints(5399) == 2);
	CHECK(g_GuildRules.LevelForPoints(852599) == 9);
	CHECK(g_GuildRules.LevelForPoints(852600) == 10);
	CHECK(g_GuildRules.LevelForPoints(GUILD_POINT_MAX) == 10);
	CHECK(g_GuildRules.MedalGifts(1, 1) == 0);
	CHECK(g_GuildRules.MedalGifts(1, 2) == 3);
	CHECK(g_GuildRules.MedalGifts(1, 3) == 8);
	CHECK(g_GuildRules.MedalGifts(9, 10) == 245);
	CHECK(g_GuildRules.MedalGifts(1, 10) == 3 + 5 + 9 + 12 + 15 + 21 + 35 + 59 + 245);

	const GuildSkillLevelRule* memberMax = g_GuildRules.FindSkillLevel(GuildSkillType::GUILD_MEMBER_MAX_UP, 1);
	CHECK(memberMax && memberMax->cost == 300 && memberMax->value == 5 && memberMax->unlockGuildLevel == 1);
	CHECK(!g_GuildRules.FindSkillLevel(GuildSkillType::GUILD_MEMBER_MAX_UP, 11));
	CHECK(!g_GuildRules.FindSkillLevel(GuildSkillType::GUILD_MEMBER_MAX_UP, 0));
	CHECK(!g_GuildRules.FindSkillLevel(GuildSkillType::PASSIVE_END, 1));
	const GuildSkillLevelRule* emblem = g_GuildRules.FindSkillLevel(GuildSkillType::GUILD_EMBLEM, 1);
	CHECK(emblem && emblem->unlockGuildLevel == 5 && emblem->cost == 6000 && emblem->value == 2);
	const GuildSkillRule* slot = g_GuildRules.FindSkill(GuildSkillType::LIMITED_REWARD_SLOT_ADD);
	CHECK(slot && slot->limitedHours == 24 && slot->levels.size() == 1);
	const GuildSkillRule* gold = g_GuildRules.FindSkill(GuildSkillType::LIMITED_GAIN_GOLD_UP);
	CHECK(gold && gold->limitedHours == 24 && gold->levels.size() == 3 && gold->levels[2].cost == 9600);
	CHECK(g_GuildRules.FindSkill(GuildSkillType::GAIN_XP_UP)->limitedHours == 0);
	CHECK(GuildSkillIsPassive(GuildSkillType::GUILD_EMBLEM) && !GuildSkillIsPassive(GuildSkillType::PASSIVE_END) && !GuildSkillIsPassive(GuildSkillType::NONE));
	CHECK(GuildSkillIsLimited(GuildSkillType::LIMITED_GAIN_XP_UP) && !GuildSkillIsLimited(GuildSkillType::LIMITED_START) && !GuildSkillIsLimited(GuildSkillType::LIMITED_END));

	CHECK(GuildServerDay(0, 0) == 0);
	CHECK(GuildServerDay(86399, 0) == 0);
	CHECK(GuildServerDay(86400, 0) == 1);
	CHECK(GuildServerDay(6 * 3600 - 1, 6) == -1);
	CHECK(GuildServerDay(6 * 3600, 6) == 0);
	CHECK(GuildServerDay(86400 + 6 * 3600 - 1, 6) == 0);
	CHECK(!GuildDayIsWeekend(0) && !GuildDayIsWeekend(1) && GuildDayIsWeekend(2) && GuildDayIsWeekend(3) && !GuildDayIsWeekend(4));
	CHECK(GuildDayIsWeekend(20785) && GuildDayIsWeekend(20786) && !GuildDayIsWeekend(20787) && !GuildDayIsWeekend(20788));

	GuildLimits limits;
	CHECK(limits.dayResetHour == 0 && limits.skillExtensionMax == 30 && GuildLimitsValid(limits));
	limits.dayResetHour = 24;
	CHECK(!GuildLimitsValid(limits));
	limits.dayResetHour = 23;
	limits.skillExtensionMax = -1;
	CHECK(!GuildLimitsValid(limits));
	limits.skillExtensionMax = 2;
	CHECK(GuildLimitsValid(limits));
	GuildRules rules = g_GuildRules;
	rules.ApplyLimits(limits);
	CHECK(rules.dayResetHour == 23 && rules.skillExtensionMax == 2);
	CHECK(rules.ServerDay(86400 + 23 * 3600) == 1 && rules.ServerDay(86400 + 23 * 3600 - 1) == 0);

	GuildRow g = MakeGuild(1, L"Alpha", ALICE);
	CHECK(g_GuildRules.DailyStageMax(g, 1) == 100 && g_GuildRules.DailyStageMax(g, 2) == 250 && g_GuildRules.DailyArenaMax(g, 3) == 250);
	GuildSkill stage;
	stage.type = GuildSkillType::STAGE_POINT_LIMIT_UP;
	stage.level = 3;
	g.skills.push_back(stage);
	GuildSkill members;
	members.type = GuildSkillType::GUILD_MEMBER_MAX_UP;
	members.level = 2;
	g.skills.push_back(members);
	GuildSkill mission;
	mission.type = GuildSkillType::GUILD_MISSION;
	mission.level = 1;
	g.skills.push_back(mission);
	CHECK(g_GuildRules.DailyStageMax(g, 1) == 250 && g_GuildRules.DailyArenaMax(g, 1) == 100);
	CHECK(g_GuildRules.MemberMax(g) == g_GuildRules.baseMemberMax);
	g_GuildRules.RefreshSkillEffects(&g);
	CHECK(g.memberMaxBonus == 10 && g_GuildRules.MemberMax(g) == g_GuildRules.baseMemberMax + 10);
	const GuildConstraint c = g_GuildRules.Constraint(g, 2);
	CHECK(c.maxMember == g_GuildRules.baseMemberMax + 10 && c.maxEmblemLevel == 0 && c.maxGuildMissionLevel == 1 && c.maxDailyStagePoint == 400 && c.maxDailyArenaPoint == 250);
	g.memberMaxBonus = 500;
	CHECK(g_GuildRules.MemberMax(g) == GUILD_MEMBERS_MAX);

	GuildRow day = MakeGuild(2, L"Day", BOB);
	day.dailyDay = 5;
	day.dailyStagePoint = 7;
	day.dailyRollCallCount = 3;
	GuildRollDay(&day, 5);
	CHECK(day.dailyStagePoint == 7 && day.dailyRollCallCount == 3);
	GuildRollDay(&day, 6);
	CHECK(day.dailyDay == 6 && day.dailyStagePoint == 0 && day.dailyArenaPoint == 0 && day.dailyRollCallCount == 0);
}

static GuildRegistry GrowthRegistry()
{
	GuildRow alpha = MakeGuild(1, L"Alpha", ALICE);
	alpha.tag = L"ALP";
	alpha.classes.push_back(CustomClass(2, L"Treasurer", GUILD_RIGHT_FUND));
	alpha.members.push_back(Member(BOB, L"Bob", 2));
	alpha.members.push_back(Member(CAROL, L"Carol", GUILD_REGULAR_CLASS_ID));
	alpha.fund = 1000;
	GuildRegistry registry;
	eastl::vector<GuildRow> rows;
	rows.push_back(alpha);
	registry.Load(&rows);
	return registry;
}

static void TestGuildGrowthRules()
{
	GuildRegistry registry = GrowthRegistry();
	GuildRow* alpha = registry.Find(1);
	const u8 memberMax = (u8)GuildSkillType::GUILD_MEMBER_MAX_UP;
	const u8 emblem = (u8)GuildSkillType::GUILD_EMBLEM;
	const u8 goldUp = (u8)GuildSkillType::LIMITED_GAIN_GOLD_UP;
	const u8 xpUp = (u8)GuildSkillType::LIMITED_GAIN_XP_UP;

	CHECK(registry.CheckDonate(g_GuildRules, DAVE, 1000, 5000) == ErrorType::GUILD_NOT_JOINED_GUILDUSER);
	CHECK(registry.CheckDonate(g_GuildRules, CAROL, 0, 5000) == ErrorType::GUILD_PARAMETER_ERROR);
	CHECK(registry.CheckDonate(g_GuildRules, CAROL, 150, 5000) == ErrorType::GUILD_PARAMETER_ERROR);
	CHECK(registry.CheckDonate(g_GuildRules, CAROL, -100, 5000) == ErrorType::GUILD_PARAMETER_ERROR);
	CHECK(registry.CheckDonate(g_GuildRules, CAROL, 5100, 5000) == ErrorType::ITEM_BUY_NOT_ENOUGH_MONEY);
	CHECK(registry.CheckDonate(g_GuildRules, CAROL, 5000, 5000) == ErrorType::SUCCESS);
	CHECK(registry.CheckDonate(g_GuildRules, ALICE, 100, 100) == ErrorType::SUCCESS);
	CHECK(g_GuildRules.DonationFund(5000) == 50);
	alpha->fund = GUILD_FUND_MAX;
	CHECK(registry.CheckDonate(g_GuildRules, CAROL, 100, 5000) == ErrorType::GUILD_PARAMETER_ERROR);
	alpha->fund = 1000;

	CHECK(registry.CheckBuySkill(g_GuildRules, DAVE, memberMax, 0, 1) == ErrorType::GUILD_NOT_JOINED_GUILDUSER);
	CHECK(registry.CheckBuySkill(g_GuildRules, CAROL, memberMax, 0, 1) == ErrorType::GUILD_NO_PERMISSION_BUYGUILDSKILL);
	CHECK(registry.CheckBuySkill(g_GuildRules, BOB, 9, 0, 1) == ErrorType::GUILD_NOT_FOUND_SKILL);
	CHECK(registry.CheckBuySkill(g_GuildRules, BOB, memberMax, 0, 11) == ErrorType::GUILD_NOT_FOUND_SKILL);
	CHECK(registry.CheckBuySkill(g_GuildRules, BOB, memberMax, 0, 0) == ErrorType::GUILD_NOT_FOUND_SKILL);
	CHECK(registry.CheckBuySkill(g_GuildRules, BOB, memberMax, 0, 2) == ErrorType::GUILD_NOT_SATISFIED_REQUIREMENTS_FOR_SKILL);
	CHECK(registry.CheckBuySkill(g_GuildRules, BOB, emblem, 0, 1) == ErrorType::GUILD_NOT_SATISFIED_REQUIREMENTS_FOR_SKILL);
	CHECK(registry.CheckBuySkill(g_GuildRules, BOB, memberMax, 1, 1) == ErrorType::GUILD_PARAMETER_ERROR);
	CHECK(registry.CheckBuySkill(g_GuildRules, BOB, memberMax, 0, 1) == ErrorType::SUCCESS);
	CHECK(registry.CheckBuySkill(g_GuildRules, ALICE, memberMax, 0, 1) == ErrorType::SUCCESS);
	alpha->fund = 299;
	CHECK(registry.CheckBuySkill(g_GuildRules, BOB, memberMax, 0, 1) == ErrorType::GUILD_NOT_ENOUGH_FUND);
	alpha->fund = 100000;
	GuildSkill bought;
	bought.type = GuildSkillType::GUILD_MEMBER_MAX_UP;
	bought.level = 1;
	alpha->skills.push_back(bought);
	CHECK(registry.CheckBuySkill(g_GuildRules, BOB, memberMax, 0, 1) == ErrorType::GUILD_DUPLICATED_SKILL);
	CHECK(registry.CheckBuySkill(g_GuildRules, BOB, memberMax, 1, 2) == ErrorType::GUILD_NOT_SATISFIED_REQUIREMENTS_FOR_SKILL);
	alpha->level = 2;
	CHECK(registry.CheckBuySkill(g_GuildRules, BOB, memberMax, 1, 2) == ErrorType::SUCCESS);
	CHECK(registry.CheckBuySkill(g_GuildRules, BOB, memberMax, 1, 3) == ErrorType::GUILD_NOT_SATISFIED_REQUIREMENTS_FOR_SKILL);
	alpha->level = 5;
	CHECK(registry.CheckBuySkill(g_GuildRules, BOB, emblem, 0, 1) == ErrorType::SUCCESS);

	CHECK(registry.CheckBuySkill(g_GuildRules, BOB, goldUp, 0, 3) == ErrorType::SUCCESS);
	GuildSkill limited;
	limited.type = GuildSkillType::LIMITED_GAIN_GOLD_UP;
	limited.level = 2;
	limited.expireAt = 90000;
	alpha->skills.push_back(limited);
	CHECK(registry.CheckBuySkill(g_GuildRules, BOB, goldUp, 2, 2) == ErrorType::GUILD_DUPLICATED_SKILL);
	CHECK(registry.CheckBuySkill(g_GuildRules, BOB, goldUp, 2, 1) == ErrorType::GUILD_DUPLICATED_SKILL);
	CHECK(registry.CheckBuySkill(g_GuildRules, BOB, goldUp, 2, 3) == ErrorType::SUCCESS);
	CHECK(registry.CheckBuySkill(g_GuildRules, BOB, xpUp, 0, 1) == ErrorType::SUCCESS);

	CHECK(registry.CheckExtendSkill(g_GuildRules, DAVE, goldUp, 0, 2) == ErrorType::GUILD_NOT_JOINED_GUILDUSER);
	CHECK(registry.CheckExtendSkill(g_GuildRules, CAROL, goldUp, 0, 2) == ErrorType::GUILD_NO_PERMISSION_EXTENDGUILDSKILL);
	CHECK(registry.CheckExtendSkill(g_GuildRules, BOB, xpUp, 0, 1) == ErrorType::GUILD_NOT_FOUND_SKILL);
	CHECK(registry.CheckExtendSkill(g_GuildRules, BOB, memberMax, 0, 1) == ErrorType::GUILD_NOT_FOUND_SKILL);
	CHECK(registry.CheckExtendSkill(g_GuildRules, BOB, goldUp, 0, 1) == ErrorType::GUILD_PARAMETER_ERROR);
	CHECK(registry.CheckExtendSkill(g_GuildRules, BOB, goldUp, 1, 2) == ErrorType::GUILD_DUPLICATED_SKILLEXTENSION_WARN);
	CHECK(registry.CheckExtendSkill(g_GuildRules, BOB, goldUp, 0, 2) == ErrorType::SUCCESS);
	alpha->FindSkill(GuildSkillType::LIMITED_GAIN_GOLD_UP)->extensionCount = g_GuildRules.skillExtensionMax;
	CHECK(registry.CheckExtendSkill(g_GuildRules, BOB, goldUp, (u16)g_GuildRules.skillExtensionMax, 2) == ErrorType::GUILD_NOT_SATISFIED_REQUIREMENTS_FOR_SKILL);
	alpha->FindSkill(GuildSkillType::LIMITED_GAIN_GOLD_UP)->extensionCount = 1;
	alpha->fund = 5399;
	CHECK(registry.CheckExtendSkill(g_GuildRules, BOB, goldUp, 1, 2) == ErrorType::GUILD_NOT_ENOUGH_FUND);
	alpha->fund = 5400;
	CHECK(registry.CheckExtendSkill(g_GuildRules, BOB, goldUp, 1, 2) == ErrorType::SUCCESS);

	eastl::vector<u32> expired;
	registry.ExpiredSkillGuilds(89999, &expired);
	CHECK(expired.empty());
	registry.ExpiredSkillGuilds(90000, &expired);
	CHECK(expired.size() == 1 && expired[0] == 1);

	alpha->fund = 30000;
	CHECK(registry.CheckChangeTag(g_GuildRules, DAVE, L"NEW", 3) == ErrorType::GUILD_NOT_JOINED_GUILDUSER);
	CHECK(registry.CheckChangeTag(g_GuildRules, BOB, L"NEW", 3) == ErrorType::GUILD_NO_PERMISSION_EDITTAG);
	CHECK(registry.CheckChangeTag(g_GuildRules, ALICE, L"N", 1) == ErrorType::GUILD_PARAMETER_ERROR);
	CHECK(registry.CheckChangeTag(g_GuildRules, ALICE, L"NEWER", 5) == ErrorType::GUILD_PARAMETER_ERROR);
	CHECK(registry.CheckChangeTag(g_GuildRules, ALICE, L"G M", 3) == ErrorType::GUILD_ILLEGAL_LETTER_IN_TAG);
	CHECK(registry.CheckChangeTag(g_GuildRules, ALICE, L"GM", 2) == ErrorType::GUILD_ILLEGAL_LETTER_IN_TAG);
	CHECK(registry.CheckChangeTag(g_GuildRules, ALICE, L"ALP", 3) == ErrorType::GUILD_PARAMETER_ERROR);
	CHECK(registry.CheckChangeTag(g_GuildRules, ALICE, L"alp", 3) == ErrorType::SUCCESS);
	CHECK(registry.CheckChangeTag(g_GuildRules, ALICE, L"NEW", 3) == ErrorType::SUCCESS);
	alpha->fund = 29999;
	CHECK(registry.CheckChangeTag(g_GuildRules, ALICE, L"NEW", 3) == ErrorType::GUILD_NOT_ENOUGH_FUND);
}

static i64 GuildIntOf(SqliteGameStore& backend, const char* sql)
{
	return CountRows(backend.db, sql);
}

struct FundLedgerRow
{
	i64 delta = 0, balance = 0, reason = 0, account = 0;
};

static bool LastFundLedger(SqliteGameStore& backend, u32 guildId, FundLedgerRow* out)
{
	Statement select(backend.db, "SELECT delta, balance, reason, COALESCE(account_uid, -1) FROM guild_fund_ledger WHERE guild_id=?1 ORDER BY rowid DESC LIMIT 1");
	select.BindInt(1, guildId);
	if(select.Step() != StepResult::ROW) return false;
	out->delta = select.ColumnInt(0);
	out->balance = select.ColumnInt(1);
	out->reason = select.ColumnInt(2);
	out->account = select.ColumnInt(3);
	return true;
}

static ErrorType DonateIn(SqliteGameStore& backend, u32 guildId, AccountUID donor, i64 gold, i64 fund)
{
	ErrorType r = ErrorType::SUCCESS;
	if(!InJob(backend, [&]() { return backend.DonateToGuild(guildId, donor, gold, fund, 8000, &r); })) return ErrorType::GUILD_DB_ERROR;
	return r;
}

static GuildSkill SkillOf(GuildSkillType type, i32 level, i64 expireAt = 0, i32 extensionCount = 0)
{
	GuildSkill skill;
	skill.type = type;
	skill.level = level;
	skill.expireAt = expireAt;
	skill.extensionCount = extensionCount;
	return skill;
}

static void TestGuildGrowthInStore()
{
	SqliteGameStore backend;
	OpenSocial(&backend);
	GiveGold(backend, ALICE, 18000 + 5000);
	GiveGold(backend, BOB, 18000);
	u32 alpha = 0;
	u32 beta = 0;
	CHECK(CreateGuildIn(backend, ALICE, Creation(L"Alpha", L"ALP"), &alpha) == ErrorType::SUCCESS);
	CHECK(CreateGuildIn(backend, BOB, Creation(L"Beta", L"BET"), &beta) == ErrorType::SUCCESS);
	CHECK(JoinIn(backend, alpha, CAROL, 7200) == ErrorType::SUCCESS);

	const i64 aliceGold = GuildIntOf(backend, "SELECT gold FROM wallets WHERE account_uid=101");
	CHECK(aliceGold >= 1000);
	CHECK(DonateIn(backend, alpha, ALICE, 1000, 10) == ErrorType::SUCCESS);
	CHECK(GuildIntOf(backend, FMT("SELECT fund FROM guilds WHERE guild_id=%u", alpha)) == 10);
	CHECK(GuildIntOf(backend, "SELECT gold FROM wallets WHERE account_uid=101") == aliceGold - 1000);
	CHECK(GuildIntOf(backend, "SELECT contributed_fund FROM guild_members WHERE account_uid=101") == 10);
	LedgerRow gold;
	CHECK(LastLedger(backend, ALICE, &gold) && gold.delta == -1000 && gold.balance == aliceGold - 1000 && gold.reason == (i64)AssetChangeReason::GUILD_DONATION);
	FundLedgerRow fund;
	CHECK(LastFundLedger(backend, alpha, &fund) && fund.delta == 10 && fund.balance == 10 && fund.reason == 37 && fund.account == 101);
	CHECK(DonateIn(backend, alpha, ALICE, aliceGold - 900, 1) == ErrorType::ITEM_BUY_NOT_ENOUGH_MONEY);
	CHECK(DonateIn(backend, alpha, BOB, 100, 1) == ErrorType::GUILD_NOT_JOINED_GUILDUSER);
	CHECK(DonateIn(backend, alpha + 9, ALICE, 100, 1) == ErrorType::GUILD_NOT_FOUND_GUILD);
	CHECK(DonateIn(backend, alpha, ALICE, 0, 0) == ErrorType::GUILD_DB_ERROR);
	CHECK(DonateIn(backend, alpha, ALICE, 100, 101) == ErrorType::GUILD_DB_ERROR);
	CHECK(GuildIntOf(backend, FMT("SELECT COUNT(*) FROM guild_fund_ledger WHERE guild_id=%u", alpha)) == 1);

	CHECK(InJob(backend, [&]() { return backend.AddGuildPoints(alpha, ALICE, 50, GuildPointSource::ROLLCALL, 100, 1); }));
	CHECK(!InJob(backend, [&]() { return backend.AddGuildPoints(alpha, ALICE, 50, GuildPointSource::ROLLCALL, 100, 1); }));
	CHECK(InJob(backend, [&]() { return backend.AddGuildPoints(alpha, CAROL, 0, GuildPointSource::ROLLCALL, 100, 1); }));
	CHECK(!InJob(backend, [&]() { return backend.AddGuildPoints(alpha, AccountUID::INVALID, 50, GuildPointSource::ROLLCALL, 100, 1); }));
	CHECK(!InJob(backend, [&]() { return backend.AddGuildPoints(alpha, BOB, 50, GuildPointSource::STAGE, 100, 1); }));
	CHECK(InJob(backend, [&]() { return backend.AddGuildPoints(alpha, CAROL, 30, GuildPointSource::STAGE, 100, 1); }));
	CHECK(InJob(backend, [&]() { return backend.AddGuildPoints(alpha, AccountUID::INVALID, 20, GuildPointSource::ARENA, 100, 1); }));
	CHECK(!InJob(backend, [&]() { return backend.AddGuildPoints(alpha, AccountUID::INVALID, 0, GuildPointSource::GM, 100, 1); }));
	CHECK(InJob(backend, [&]() { return backend.AddGuildPoints(alpha, AccountUID::INVALID, 1800, GuildPointSource::GM, 100, 2); }));
	CHECK(!InJob(backend, [&]() { return backend.AddGuildPoints(alpha, AccountUID::INVALID, 1, GuildPointSource::GM, 100, 1); }));
	CHECK(!InJob(backend, [&]() { return backend.AddGuildPoints(alpha, AccountUID::INVALID, GUILD_POINT_MAX, GuildPointSource::GM, 100, 2); }));
	CHECK(InJob(backend, [&]() { return backend.AddGuildPoints(alpha, BOB, 40, GuildPointSource::ROLLCALL, 101, 2); }) == false);
	CHECK(GuildIntOf(backend, FMT("SELECT guild_point FROM guilds WHERE guild_id=%u", alpha)) == 1900);
	CHECK(GuildIntOf(backend, FMT("SELECT level FROM guilds WHERE guild_id=%u", alpha)) == 2);
	CHECK(GuildIntOf(backend, "SELECT contributed_point FROM guild_members WHERE account_uid=101") == 50);
	CHECK(GuildIntOf(backend, "SELECT contributed_point FROM guild_members WHERE account_uid=103") == 30);
	CHECK(GuildIntOf(backend, "SELECT last_rollcall_day FROM guild_members WHERE account_uid=101") == 100);
	CHECK(GuildIntOf(backend, FMT("SELECT rollcall_count*10000+stage_point*100+arena_point FROM guild_daily WHERE guild_id=%u AND day=100", alpha)) == 2 * 10000 + 30 * 100 + 20);

	CHECK(InJob(backend, [&]() { return backend.ResetGuildRollCall(alpha, ALICE, 100); }));
	CHECK(!InJob(backend, [&]() { return backend.ResetGuildRollCall(alpha, ALICE, 100); }));
	CHECK(GuildIntOf(backend, "SELECT last_rollcall_day FROM guild_members WHERE account_uid=101") == 0);
	CHECK(GuildIntOf(backend, FMT("SELECT rollcall_count FROM guild_daily WHERE guild_id=%u AND day=100", alpha)) == 1);
	CHECK(InJob(backend, [&]() { return backend.AddGuildPoints(alpha, ALICE, 50, GuildPointSource::ROLLCALL, 101, 2); }));
	CHECK(InJob(backend, [&]() { return backend.AddGuildPoints(alpha, AccountUID::INVALID, 1, GuildPointSource::STAGE, 101, 2); }));

	CHECK(InJob(backend, [&]() { return backend.ChangeGuildFund(alpha, 20000, AssetChangeReason::BUILDER_COMMAND, ALICE, 8100); }));
	CHECK(!InJob(backend, [&]() { return backend.ChangeGuildFund(alpha, -20011, AssetChangeReason::BUILDER_COMMAND, ALICE, 8100); }));
	CHECK(!InJob(backend, [&]() { return backend.ChangeGuildFund(alpha, 0, AssetChangeReason::BUILDER_COMMAND, ALICE, 8100); }));
	CHECK(!InJob(backend, [&]() { return backend.ChangeGuildFund(alpha, GUILD_FUND_MAX, AssetChangeReason::BUILDER_COMMAND, ALICE, 8100); }));
	CHECK(InJob(backend, [&]() { return backend.ChangeGuildFund(alpha, 30000, AssetChangeReason::BUILDER_COMMAND, AccountUID::INVALID, 8100); }));
	CHECK(LastFundLedger(backend, alpha, &fund) && fund.delta == 30000 && fund.balance == 50010 && fund.reason == 2 && fund.account == -1);

	CHECK(InJob(backend, [&]() { return backend.BuyGuildSkill(alpha, ALICE, SkillOf(GuildSkillType::GUILD_MEMBER_MAX_UP, 1), 300, 8200); }));
	CHECK(LastFundLedger(backend, alpha, &fund) && fund.delta == -300 && fund.balance == 49710 && fund.reason == 38 && fund.account == 101);
	CHECK(!InJob(backend, [&]() { return backend.BuyGuildSkill(alpha, ALICE, SkillOf(GuildSkillType::GUILD_MEMBER_MAX_UP, 1), 300, 8200); }));
	CHECK(InJob(backend, [&]() { return backend.BuyGuildSkill(alpha, ALICE, SkillOf(GuildSkillType::GUILD_MEMBER_MAX_UP, 2), 900, 8200); }));
	CHECK(!InJob(backend, [&]() { return backend.BuyGuildSkill(alpha, ALICE, SkillOf(GuildSkillType::GUILD_MEMBER_MAX_UP, 3, 9000), 1800, 8200); }));
	CHECK(!InJob(backend, [&]() { return backend.BuyGuildSkill(alpha, ALICE, SkillOf(GuildSkillType::LIMITED_GAIN_GOLD_UP, 1), 3000, 8200); }));
	CHECK(!InJob(backend, [&]() { return backend.BuyGuildSkill(alpha, ALICE, SkillOf(GuildSkillType::PASSIVE_END, 1), 3000, 8200); }));
	CHECK(!InJob(backend, [&]() { return backend.BuyGuildSkill(alpha, ALICE, SkillOf(GuildSkillType::GAIN_GOLD_UP, 1), 60000, 8200); }));
	CHECK(InJob(backend, [&]() { return backend.BuyGuildSkill(alpha, ALICE, SkillOf(GuildSkillType::LIMITED_GAIN_GOLD_UP, 1, 90000), 3000, 8200); }));
	CHECK(InJob(backend, [&]() { return backend.BuyGuildSkill(alpha, ALICE, SkillOf(GuildSkillType::LIMITED_GAIN_XP_UP, 2, 95000), 5400, 8300); }));
	CHECK(GuildIntOf(backend, FMT("SELECT COUNT(*) FROM guild_skills WHERE guild_id=%u", alpha)) == 2);
	CHECK(GuildIntOf(backend, FMT("SELECT COUNT(*) FROM guild_skills WHERE guild_id=%u AND skill_type=22", alpha)) == 0);
	CHECK(!InJob(backend, [&]() { return backend.ExtendGuildSkill(alpha, ALICE, SkillOf(GuildSkillType::LIMITED_GAIN_XP_UP, 2, 181400, 2), 5400, 8400); }));
	CHECK(!InJob(backend, [&]() { return backend.ExtendGuildSkill(alpha, ALICE, SkillOf(GuildSkillType::LIMITED_GAIN_XP_UP, 1, 181400, 1), 5400, 8400); }));
	CHECK(!InJob(backend, [&]() { return backend.ExtendGuildSkill(alpha, ALICE, SkillOf(GuildSkillType::LIMITED_GAIN_XP_UP, 2, 95000, 1), 5400, 8400); }));
	CHECK(InJob(backend, [&]() { return backend.ExtendGuildSkill(alpha, ALICE, SkillOf(GuildSkillType::LIMITED_GAIN_XP_UP, 2, 181400, 1), 5400, 8400); }));
	CHECK(LastFundLedger(backend, alpha, &fund) && fund.delta == -5400 && fund.reason == 39);
	CHECK(!InJob(backend, [&]() { return backend.ExtendGuildSkill(alpha, ALICE, SkillOf(GuildSkillType::GUILD_MEMBER_MAX_UP, 2, 181400, 1), 900, 8400); }));

	CHECK(InJob(backend, [&]() { return backend.ChangeGuildTag(alpha, WideString(L"NEW"), 30000, ALICE, 8500); }));
	CHECK(LastFundLedger(backend, alpha, &fund) && fund.delta == -30000 && fund.reason == 0 && fund.account == 101);
	CHECK(!InJob(backend, [&]() { return backend.ChangeGuildTag(alpha, WideString(L"OLD"), 30000, CAROL, 8500); }));
	CHECK(!InJob(backend, [&]() { return backend.ChangeGuildTag(alpha, WideString(L"TOOLONG"), 0, ALICE, 8500); }));
	CHECK(!InJob(backend, [&]() { return backend.ChangeGuildTag(alpha, WideString(L"OLD"), 30000, ALICE, 8500); }));
	CHECK(GuildIntOf(backend, FMT("SELECT fund FROM guilds WHERE guild_id=%u", alpha)) == 50010 - 300 - 900 - 3000 - 5400 - 5400 - 30000);

	eastl::vector<GuildRow> guilds;
	CHECK(LoadGuildsIn(backend, &guilds) && guilds.size() == 2);
	if(guilds.size() == 2) {
		const GuildRow& a = guilds[0];
		CHECK(a.tag == WideString(L"NEW") && a.fund == 5010 && a.guildPoint == 1951 && a.level == 2);
		CHECK(a.skills.size() == 2);
		const GuildSkill* members = a.FindSkill(GuildSkillType::GUILD_MEMBER_MAX_UP);
		const GuildSkill* xp = a.FindSkill(GuildSkillType::LIMITED_GAIN_XP_UP);
		CHECK(members && members->level == 2 && members->expireAt == 0 && members->extensionCount == 0);
		CHECK(xp && xp->level == 2 && xp->expireAt == 181400 && xp->extensionCount == 1);
		CHECK(a.dailyDay == 101 && a.dailyRollCallCount == 1 && a.dailyStagePoint == 1 && a.dailyArenaPoint == 0);
		const GuildMember* alice = a.FindMember(ALICE);
		const GuildMember* carol = a.FindMember(CAROL);
		CHECK(alice && alice->lastRollCallDay == 101 && alice->contributedPoint == 100 && alice->contributedFund == 10);
		CHECK(carol && carol->lastRollCallDay == 100 && carol->contributedPoint == 30);
		CHECK(guilds[1].skills.empty() && guilds[1].dailyDay == 0 && guilds[1].fund == 0);
	}

	CHECK(InJob(backend, [&]() { return backend.ExpireGuildSkills(181399); }));
	CHECK(GuildIntOf(backend, FMT("SELECT COUNT(*) FROM guild_skills WHERE guild_id=%u", alpha)) == 2);
	CHECK(InJob(backend, [&]() { return backend.ExpireGuildSkills(181400); }));
	CHECK(GuildIntOf(backend, FMT("SELECT COUNT(*) FROM guild_skills WHERE guild_id=%u", alpha)) == 1);
	CHECK(InJob(backend, [&]() { return backend.BuyGuildSkill(alpha, ALICE, SkillOf(GuildSkillType::LIMITED_REWARD_SLOT_ADD, 1, 99000), 6000, 8600); }) == false);
	CHECK(InJob(backend, [&]() { return backend.ChangeGuildFund(alpha, 10000, AssetChangeReason::BUILDER_COMMAND, ALICE, 8600); }));
	CHECK(InJob(backend, [&]() { return backend.BuyGuildSkill(alpha, ALICE, SkillOf(GuildSkillType::LIMITED_REWARD_SLOT_ADD, 1, 99000), 5400, 8600); }));
	CHECK(InJob(backend, [&]() { return backend.RemoveGuildLimitedSkills(alpha); }));
	CHECK(GuildIntOf(backend, FMT("SELECT COUNT(*) FROM guild_skills WHERE guild_id=%u", alpha)) == 1);

	CHECK(backend.db.Exec(FMT("INSERT INTO guild_skills(guild_id, skill_type, level, expire_at) VALUES(%u, 22, 1, NULL)", alpha)));
	CHECK(!LoadGuildsIn(backend, &guilds));
	CHECK(backend.db.Exec(FMT("UPDATE guild_skills SET expire_at=5 WHERE guild_id=%u AND skill_type=22", alpha)));
	CHECK(LoadGuildsIn(backend, &guilds));
	CHECK(backend.db.Exec(FMT("UPDATE guild_skills SET expire_at=5 WHERE guild_id=%u AND skill_type=1", alpha)));
	CHECK(!LoadGuildsIn(backend, &guilds));
	CHECK(backend.db.Exec(FMT("UPDATE guild_skills SET expire_at=NULL WHERE guild_id=%u AND skill_type=1", alpha)));
	CHECK(backend.db.Exec(FMT("INSERT INTO guild_skills(guild_id, skill_type, level) VALUES(%u, 9, 1)", alpha)));
	CHECK(!LoadGuildsIn(backend, &guilds));
	CHECK(backend.db.Exec(FMT("DELETE FROM guild_skills WHERE guild_id=%u AND skill_type=9", alpha)));
	CHECK(backend.db.Exec(FMT("UPDATE guilds SET level=100 WHERE guild_id=%u", alpha)));
	CHECK(!LoadGuildsIn(backend, &guilds));
	CHECK(backend.db.Exec(FMT("UPDATE guilds SET level=2 WHERE guild_id=%u", alpha)));
	CHECK(LoadGuildsIn(backend, &guilds));

	CHECK(InJob(backend, [&]() { return backend.DissolveGuild(beta, 9000); }));
	CHECK(DonateIn(backend, beta, BOB, 100, 1) == ErrorType::GUILD_NOT_FOUND_GUILD);
	CHECK(!InJob(backend, [&]() { return backend.AddGuildPoints(beta, AccountUID::INVALID, 10, GuildPointSource::GM, 101, 1); }));
	CHECK(!InJob(backend, [&]() { return backend.ChangeGuildFund(beta, 10, AssetChangeReason::BUILDER_COMMAND, BOB, 9000); }));
	backend.Close();
}

static void TestGuildGrowthAcrossRestart()
{
	const char* path = "test_game_store_guild_growth.db";
	RemoveDatabase(path);
	FakeDirectory directory;
	FillDirectory(&directory);
	u32 guildId = 0;

	{
		SqliteGameStore backend;
		CHECK(backend.Open(path));
		PlayerProfile ignored;
		for(u32 uid = 101; uid <= 104; uid++) {
			CHECK(LoadIn(backend, (AccountUID)uid, RetailSeed(), &ignored));
		}
		GiveGold(backend, ALICE, 18000 + 2000);
		CHECK(CreateGuildIn(backend, ALICE, Creation(L"Alpha", L"ALP"), &guildId) == ErrorType::SUCCESS);
		CHECK(JoinIn(backend, guildId, BOB, 7200) == ErrorType::SUCCESS);
		backend.Close();
	}

	{
		SqliteGameStore backend;
		GameStore store;
		CHECK(store.Start(&backend, path, SocialOptions(&directory)));
		eastl::vector<GuildRow> loaded;
		store.TakeLoadedGuilds(&loaded);
		CHECK(loaded.size() == 1 && loaded[0].fund == 0 && loaded[0].skills.empty() && loaded[0].dailyDay == 0);
		store.QueueWrite("Donate", [guildId](GameStoreBackend& b) { ErrorType r; return b.DonateToGuild(guildId, ALICE, 2000, 20, 9000, &r) && r == ErrorType::SUCCESS; });
		store.QueueWrite("RollCall", [guildId](GameStoreBackend& b) { return b.AddGuildPoints(guildId, BOB, 50, GuildPointSource::ROLLCALL, 200, 1); });
		store.QueueWrite("GmPoints", [guildId](GameStoreBackend& b) { return b.AddGuildPoints(guildId, AccountUID::INVALID, 5400, GuildPointSource::GM, 200, 3); });
		store.QueueWrite("GmFund", [guildId](GameStoreBackend& b) { return b.ChangeGuildFund(guildId, 1000, AssetChangeReason::BUILDER_COMMAND, ALICE, 9100); });
		store.QueueWrite("Buy", [guildId](GameStoreBackend& b) { return b.BuyGuildSkill(guildId, ALICE, SkillOf(GuildSkillType::GUILD_MEMBER_MAX_UP, 1), 300, 9200); });
		store.QueueWrite("BuyLimited", [guildId](GameStoreBackend& b) { return b.BuyGuildSkill(guildId, ALICE, SkillOf(GuildSkillType::LIMITED_GAIN_XP_UP, 1, 99999), 700 - 1, 9200); });
		store.Shutdown();
		CHECK(store.FailedJobCount() == 0);
	}

	{
		SqliteGameStore backend;
		GameStore store;
		CHECK(store.Start(&backend, path, SocialOptions(&directory)));
		eastl::vector<GuildRow> loaded;
		store.TakeLoadedGuilds(&loaded);
		CHECK(loaded.size() == 1);
		if(loaded.size() == 1) {
			GuildRow& g = loaded[0];
			CHECK(g.fund == 20 + 1000 - 300 - 699 && g.guildPoint == 5450 && g.level == 3);
			CHECK(g.skills.size() == 2 && g.dailyDay == 200 && g.dailyRollCallCount == 1);
			const GuildMember* bob = g.FindMember(BOB);
			CHECK(bob && bob->lastRollCallDay == 200 && bob->contributedPoint == 50 && bob->nickname == WideString(L"Bob"));
			g_GuildRules.RefreshSkillEffects(&g);
			CHECK(g_GuildRules.MemberMax(g) == g_GuildRules.baseMemberMax + 5);
			GuildRegistry registry;
			registry.Load(&loaded);
			eastl::vector<u32> expired;
			registry.ExpiredSkillGuilds(99999, &expired);
			CHECK(expired.size() == 1);
		}
		store.Shutdown();
	}

	RemoveDatabase(path);
}

static void TestGuildRankRulesFromGamedata()
{
	CHECK(g_GuildRules.rankingRefreshSec == 7);
	CHECK(g_GuildRules.pointSeasonSec == 604800);
	CHECK(g_GuildRules.SeasonSec(GuildRankingType::GUILDPOINT) == 604800);
	CHECK(g_GuildRules.pointRankRewards.size() == 11);
	CHECK(g_GuildRules.rpRankRewards.size() == 5);
	const GuildRankRewardBand* first = g_GuildRules.RankRewardFor(GuildRankingType::GUILDPOINT, 1);
	CHECK(first && first->firstRank == 1 && first->lastRank == 1 && first->items.size() == 3);
	if(first && first->items.size() == 3) {
		CHECK(first->items[0].type == GuildRewardType::GUILDFUND && first->items[0].amount == 5000);
		CHECK(first->items[1].type == GuildRewardType::GOLD && first->items[1].amount == 50000);
		CHECK(first->items[2].type == GuildRewardType::EXP && first->items[2].amount == 5000);
	}
	const GuildRankRewardBand* seventh = g_GuildRules.RankRewardFor(GuildRankingType::GUILDPOINT, 7);
	CHECK(seventh && seventh->firstRank == 6 && seventh->lastRank == 10 && seventh->items[0].amount == 500);
	CHECK(g_GuildRules.RankRewardFor(GuildRankingType::GUILDPOINT, 99999) != nullptr);
	CHECK(g_GuildRules.RankRewardFor(GuildRankingType::GUILDPOINT, 100000) == nullptr);
	CHECK(g_GuildRules.RankRewardFor(GuildRankingType::GUILDPOINT, 0) == nullptr);
	const GuildRankRewardBand* rp = g_GuildRules.RankRewardFor(GuildRankingType::GUILDRP, 11);
	CHECK(rp && rp->items.size() == 1 && rp->items[0].type == GuildRewardType::CCOIN && rp->items[0].amount == 132);
	CHECK(g_GuildRules.RankRewardFor(GuildRankingType::GUILDRP, 501) == nullptr);
	CHECK(GuildRankingTypeValid(1) && GuildRankingTypeValid(2) && !GuildRankingTypeValid(0) && !GuildRankingTypeValid(3));

	GuildLimits limits;
	CHECK(GuildLimitsValid(limits));
	limits.pointSeasonSec = 59;
	CHECK(!GuildLimitsValid(limits));
	limits.pointSeasonSec = (i64)GUILD_SEASON_MAX_SEC + 1;
	CHECK(!GuildLimitsValid(limits));
}

static GuildRegistry RankRegistry()
{
	GuildRegistry registry;
	GuildRow alpha = MakeGuild(1, L"Alpha Guild", ALICE);
	alpha.tag = L"ALP";
	alpha.members[0].nickname = L"Alice";
	alpha.members.push_back(Member(CAROL, L"Carol", GUILD_REGULAR_CLASS_ID));
	alpha.level = 3;
	alpha.joinType = GuildJoinType::APPROVAL;
	alpha.interest = 0x03;
	alpha.seasonPoint = 500;
	alpha.guildPoint = 6000;
	GuildRow beta = MakeGuild(2, L"Beta Squad", BOB);
	beta.tag = L"BET";
	beta.members[0].nickname = L"Bob";
	beta.level = 1;
	beta.joinType = GuildJoinType::PUBLIC;
	beta.interest = 0x04;
	beta.seasonPoint = 900;
	beta.guildPoint = 900;
	GuildRow gamma = MakeGuild(3, L"Gamma alphas", DAVE);
	gamma.tag = L"GAM";
	gamma.members[0].nickname = L"Dave";
	gamma.level = 2;
	gamma.joinType = GuildJoinType::PRIVATE;
	gamma.interest = 0x01;
	gamma.seasonPoint = 500;
	gamma.guildPoint = 2000;
	gamma.rp = 7;
	GuildRow delta = MakeGuild(4, L"Delta", AccountUID(105));
	delta.tag = L"DEL";
	delta.members[0].nickname = L"Eve";
	delta.dissolveAt = 9999;
	eastl::vector<GuildRow> rows;
	rows.push_back(alpha);
	rows.push_back(beta);
	rows.push_back(gamma);
	rows.push_back(delta);
	registry.Load(&rows);
	return registry;
}

static void TestGuildRankingRules()
{
	GuildRegistry registry = RankRegistry();

	eastl::vector<GuildRankEntry> ranking;
	GuildBuildRanking(registry, GuildRankingType::GUILDPOINT, nullptr, &ranking);
	CHECK(ranking.size() == 3);
	if(ranking.size() == 3) {
		CHECK(ranking[0].guildId == 2 && ranking[0].rankNo == 1 && ranking[0].value == 900 && ranking[0].prevRankNo == 0);
		CHECK(ranking[1].guildId == 1 && ranking[1].rankNo == 2 && ranking[1].value == 500);
		CHECK(ranking[2].guildId == 3 && ranking[2].rankNo == 3);
		CHECK(ranking[0].tag == WideString(L"BET") && ranking[0].name == WideString(L"Beta Squad") && ranking[0].ownerNickname == WideString(L"Bob"));
	}
	GuildRankSeason previous;
	previous.type = GuildRankingType::GUILDPOINT;
	previous.seasonNo = 1;
	previous.closed = true;
	GuildRankEntry old;
	old.guildId = 1;
	old.rankNo = 1;
	previous.entries.push_back(old);
	old.guildId = 3;
	old.rankNo = 2;
	previous.entries.push_back(old);
	GuildBuildRanking(registry, GuildRankingType::GUILDPOINT, &previous, &ranking);
	CHECK(ranking.size() == 3 && ranking[0].prevRankNo == 0 && ranking[1].prevRankNo == 1 && ranking[2].prevRankNo == 2);
	CHECK(GuildRankEntryOf(ranking, 3) && GuildRankEntryOf(ranking, 3)->rankNo == 3 && !GuildRankEntryOf(ranking, 9));
	GuildBuildRanking(registry, GuildRankingType::GUILDRP, nullptr, &ranking);
	CHECK(ranking.size() == 1 && ranking[0].guildId == 3 && ranking[0].value == 7);

	GuildPage page = GuildPageOf(0, 1, 6);
	CHECK(page.pageNo == 1 && page.maxPage == 1 && page.first == 0 && page.count == 0);
	page = GuildPageOf(13, 3, 6);
	CHECK(page.pageNo == 3 && page.maxPage == 3 && page.first == 12 && page.count == 1);
	page = GuildPageOf(13, 9, 6);
	CHECK(page.pageNo == 3 && page.count == 1);
	page = GuildPageOf(12, 2, 6);
	CHECK(page.pageNo == 2 && page.maxPage == 2 && page.first == 6 && page.count == 6);
	page = GuildPageOf(5, 0, 8);
	CHECK(page.pageNo == 1 && page.count == 5);

	const u8 none[7] = { 0, 0, 0, 0, 0, 0, 0 };
	const u8 pve[7] = { 1, 0, 0, 0, 0, 0, 0 };
	const u8 pvp[7] = { 0, 0, 1, 0, 0, 0, 0 };
	const u8 bad[7] = { 2, 0, 0, 0, 0, 0, 0 };
	GuildSearchQuery query;
	CHECK(GuildSearchQueryFrom(L"a", 1, 0, 0, 1, 10, none, &query) == ErrorType::GUILD_PARAMETER_ERROR);
	CHECK(GuildSearchQueryFrom(L" a ", 3, 0, 0, 1, 10, none, &query) == ErrorType::GUILD_PARAMETER_ERROR);
	CHECK(GuildSearchQueryFrom(L"al", 2, 0, 0, 1, 10, bad, &query) == ErrorType::GUILD_PARAMETER_ERROR);
	CHECK(GuildSearchQueryFrom(L"al", 2, 1, 0, 5, 2, none, &query) == ErrorType::GUILD_PARAMETER_ERROR);
	CHECK(GuildSearchQueryFrom(L"al", 2, 2, 0, 1, 2, none, &query) == ErrorType::GUILD_PARAMETER_ERROR);
	CHECK(GuildSearchQueryFrom(L"a\x01", 2, 0, 0, 1, 2, none, &query) == ErrorType::GUILD_PARAMETER_ERROR);
	CHECK(GuildSearchQueryFrom(L" AL ", 4, 0, 1, 0, 0, none, &query) == ErrorType::SUCCESS && query.word == WideString(L"al") && !query.useInterest && !query.useLevel);

	eastl::vector<const GuildRow*> found;
	GuildSearch(registry, query, &found);
	CHECK(found.size() == 2 && found[0]->guildId == 1 && found[1]->guildId == 3);
	CHECK(GuildSearchQueryFrom(L"bet", 3, 0, 0, 0, 0, none, &query) == ErrorType::SUCCESS);
	GuildSearch(registry, query, &found);
	CHECK(found.size() == 1 && found[0]->guildId == 2);
	CHECK(GuildSearchQueryFrom(L"de", 2, 0, 0, 0, 0, none, &query) == ErrorType::SUCCESS);
	GuildSearch(registry, query, &found);
	CHECK(found.empty());
	CHECK(GuildSearchQueryFrom(L"al", 2, 1, 0, 2, 2, none, &query) == ErrorType::SUCCESS);
	GuildSearch(registry, query, &found);
	CHECK(found.size() == 1 && found[0]->guildId == 3);
	CHECK(GuildSearchQueryFrom(L"al", 2, 0, 1, 0, 0, pvp, &query) == ErrorType::SUCCESS && query.useInterest && query.interest == 0x04);
	GuildSearch(registry, query, &found);
	CHECK(found.empty());
	CHECK(GuildSearchQueryFrom(L"al", 2, 0, 1, 0, 0, pve, &query) == ErrorType::SUCCESS);
	GuildSearch(registry, query, &found);
	CHECK(found.size() == 2);

	GuildRecommend(g_GuildRules, registry, CAROL, 8, &found);
	CHECK(found.size() == 1 && found[0]->guildId == 2);
	GuildRecommend(g_GuildRules, registry, AccountUID(110), 8, &found);
	CHECK(found.size() == 2 && found[0]->guildId == 2 && found[1]->guildId == 1);
	GuildRecommend(g_GuildRules, registry, AccountUID(110), 1, &found);
	CHECK(found.size() == 1 && found[0]->guildId == 2);
	GuildRecommend(g_GuildRules, registry, AccountUID(110), 0, &found);
	CHECK(found.empty());
	GuildRow* beta = registry.Find(2);
	for(u32 uid = 200; (i32)beta->members.size() < g_GuildRules.MemberMax(*beta); uid++) {
		beta->members.push_back(Member(AccountUID(uid), L"Filler", GUILD_REGULAR_CLASS_ID));
	}
	GuildRecommend(g_GuildRules, registry, AccountUID(110), 8, &found);
	CHECK(found.size() == 1 && found[0]->guildId == 1);
}

static void TestGuildRankBookAndRewards()
{
	GuildRegistry registry = RankRegistry();
	GuildRankBook book;
	CHECK(!book.Current(GuildRankingType::GUILDPOINT) && !book.LastClosed(GuildRankingType::GUILDPOINT));
	book.seasons.push_back(GuildFirstSeason(GuildRankingType::GUILDPOINT, 1000, 600));
	const GuildRankSeason* current = book.Current(GuildRankingType::GUILDPOINT);
	CHECK(current && current->seasonNo == 1 && current->beginAt == 1000 && current->endAt == 1600 && !current->closed);
	CHECK(!book.Current(GuildRankingType::GUILDRP));

	eastl::vector<GuildRankEntry> ranking;
	GuildBuildRanking(registry, GuildRankingType::GUILDPOINT, book.LastClosed(GuildRankingType::GUILDPOINT), &ranking);
	GuildRankSeason closed, next;
	book.Close(GuildRankingType::GUILDPOINT, 1300, 600, ranking, &closed, &next);
	CHECK(closed.closed && closed.seasonNo == 1 && closed.endAt == 1300 && closed.entries.size() == 3);
	CHECK(next.seasonNo == 2 && next.beginAt == 1300 && next.endAt == 1900 && !next.closed);
	CHECK(book.Current(GuildRankingType::GUILDPOINT)->seasonNo == 2);
	CHECK(book.LastClosed(GuildRankingType::GUILDPOINT)->seasonNo == 1);
	CHECK(book.Find(GuildRankingType::GUILDPOINT, 1) && book.Find(GuildRankingType::GUILDPOINT, 1)->entries.size() == 3);
	CHECK(!book.Find(GuildRankingType::GUILDPOINT, 3) && !book.Find(GuildRankingType::GUILDRP, 1));
	eastl::vector<const GuildRankSeason*> recent;
	book.Recent(GuildRankingType::GUILDPOINT, 20, &recent);
	CHECK(recent.size() == 2 && recent[0]->seasonNo == 2 && recent[1]->seasonNo == 1);
	book.Recent(GuildRankingType::GUILDPOINT, 1, &recent);
	CHECK(recent.size() == 1 && recent[0]->seasonNo == 2);

	eastl::vector<GuildRankRewardMail> mails;
	GuildRankRewardMails(g_GuildRules, closed, registry, &mails);
	CHECK(mails.size() == 4);
	if(mails.size() == 4) {
		CHECK(mails[0].nickname == WideString(L"Bob") && mails[0].mail.guildFund == 5000 && mails[0].mail.money == 50000 && mails[0].mail.exp == 5000 && mails[0].mail.ccoin == 0);
		CHECK(mails[1].nickname == WideString(L"Alice") && mails[1].mail.guildFund == 3000 && mails[1].mail.money == 30000 && mails[1].mail.exp == 4000);
		CHECK(mails[2].nickname == WideString(L"Carol") && mails[2].mail.guildFund == 0 && mails[2].mail.money == 30000 && mails[2].mail.exp == 4000);
		CHECK(mails[3].nickname == WideString(L"Dave") && mails[3].mail.guildFund == 2000 && mails[3].mail.money == 10000 && mails[3].mail.exp == 3000);
		CHECK(mails[0].mail.gm && mails[0].mail.subject == WideString(L"Guild ranking reward has arrived!"));
		CHECK(mails[0].mail.content.find(L"rank 1") != WideString::npos && mails[0].mail.content.find(L"Guild Master") != WideString::npos);
		CHECK(mails[2].mail.content.find(L"Guild Master") == WideString::npos);
	}
	registry.Remove(3);
	GuildRankRewardMails(g_GuildRules, closed, registry, &mails);
	CHECK(mails.size() == 3);

	GuildRankSeason rpSeason;
	rpSeason.type = GuildRankingType::GUILDRP;
	rpSeason.seasonNo = 1;
	rpSeason.closed = true;
	GuildRankEntry e;
	e.guildId = 1;
	e.rankNo = 4;
	e.value = 5;
	rpSeason.entries.push_back(e);
	e.guildId = 2;
	e.rankNo = 501;
	rpSeason.entries.push_back(e);
	GuildRankRewardMails(g_GuildRules, rpSeason, registry, &mails);
	CHECK(mails.size() == 2 && mails[0].mail.ccoin == 660 && mails[1].mail.ccoin == 660 && mails[0].mail.guildFund == 0 && mails[0].mail.money == 0);
}

static GuildRankSeason SeasonOf(GuildRankingType type, i32 seasonNo, i64 beginAt, i64 endAt)
{
	GuildRankSeason s;
	s.type = type;
	s.seasonNo = seasonNo;
	s.beginAt = beginAt;
	s.endAt = endAt;
	return s;
}

static void TestGuildRankSeasonsInStore()
{
	SqliteGameStore backend;
	OpenSocial(&backend);
	GiveGold(backend, ALICE, 18000);
	GiveGold(backend, BOB, 18000);
	u32 alpha = 0;
	u32 beta = 0;
	CHECK(CreateGuildIn(backend, ALICE, Creation(L"Alpha", L"ALP"), &alpha) == ErrorType::SUCCESS);
	CHECK(CreateGuildIn(backend, BOB, Creation(L"Beta", L"BET"), &beta) == ErrorType::SUCCESS);

	eastl::vector<GuildRankSeason> seasons;
	CHECK(InJob(backend, [&]() { return backend.LoadGuildRankSeasons(&seasons); }) && seasons.empty());
	CHECK(!InJob(backend, [&]() { return backend.OpenGuildRankSeason(SeasonOf(GuildRankingType::GUILDPOINT, 2, 1000, 2000)); }));
	CHECK(!InJob(backend, [&]() { return backend.OpenGuildRankSeason(SeasonOf(GuildRankingType::INVALID, 1, 1000, 2000)); }));
	CHECK(!InJob(backend, [&]() { return backend.OpenGuildRankSeason(SeasonOf(GuildRankingType::GUILDPOINT, 1, 1000, 999)); }));
	CHECK(InJob(backend, [&]() { return backend.OpenGuildRankSeason(SeasonOf(GuildRankingType::GUILDPOINT, 1, 1000, 2000)); }));
	CHECK(!InJob(backend, [&]() { return backend.OpenGuildRankSeason(SeasonOf(GuildRankingType::GUILDPOINT, 2, 2000, 3000)); }));
	CHECK(InJob(backend, [&]() { return backend.OpenGuildRankSeason(SeasonOf(GuildRankingType::GUILDRP, 1, 1000, 2000)); }));

	CHECK(InJob(backend, [&]() { return backend.AddGuildPoints(alpha, ALICE, 50, GuildPointSource::ROLLCALL, 100, 1); }));
	CHECK(InJob(backend, [&]() { return backend.AddGuildPoints(alpha, AccountUID::INVALID, 300, GuildPointSource::GM, 100, 1); }));
	CHECK(InJob(backend, [&]() { return backend.AddGuildPoints(beta, AccountUID::INVALID, 900, GuildPointSource::GM, 100, 1); }));
	CHECK(GuildIntOf(backend, FMT("SELECT season_point FROM guilds WHERE guild_id=%u", alpha)) == 350);
	CHECK(backend.db.Exec(FMT("UPDATE guilds SET rp=4 WHERE guild_id=%u", beta)));
	eastl::vector<GuildRow> guilds;
	CHECK(LoadGuildsIn(backend, &guilds) && guilds.size() == 2 && guilds[0].seasonPoint == 350 && guilds[1].seasonPoint == 900);

	guilds[0].members[0].nickname = L"Alice";
	guilds[1].members[0].nickname = L"Bob";
	GuildRegistry registry;
	registry.Load(&guilds);
	GuildRankBook book;
	CHECK(InJob(backend, [&]() { return backend.LoadGuildRankSeasons(&seasons); }) && seasons.size() == 2);
	book.Load(&seasons);
	eastl::vector<GuildRankEntry> ranking;
	GuildBuildRanking(registry, GuildRankingType::GUILDPOINT, nullptr, &ranking);
	CHECK(ranking.size() == 2 && ranking[0].guildId == beta && ranking[1].guildId == alpha);
	GuildRankSeason closed, next;
	book.Close(GuildRankingType::GUILDPOINT, 1500, 1000, ranking, &closed, &next);

	GuildRankSeason wrong = closed;
	wrong.entries[0].rankNo = 2;
	CHECK(!InJob(backend, [&]() { return backend.CloseGuildRankSeason(wrong, next); }));
	wrong = closed;
	wrong.closed = false;
	CHECK(!InJob(backend, [&]() { return backend.CloseGuildRankSeason(wrong, next); }));
	GuildRankSeason badNext = next;
	badNext.seasonNo = 3;
	CHECK(!InJob(backend, [&]() { return backend.CloseGuildRankSeason(closed, badNext); }));
	CHECK(GuildIntOf(backend, FMT("SELECT season_point FROM guilds WHERE guild_id=%u", alpha)) == 350);
	CHECK(InJob(backend, [&]() { return backend.CloseGuildRankSeason(closed, next); }));
	CHECK(!InJob(backend, [&]() { return backend.CloseGuildRankSeason(closed, next); }));
	CHECK(GuildIntOf(backend, "SELECT COUNT(*) FROM guilds WHERE season_point<>0") == 0);
	CHECK(GuildIntOf(backend, FMT("SELECT guild_point FROM guilds WHERE guild_id=%u", alpha)) == 350);
	CHECK(GuildIntOf(backend, FMT("SELECT rp FROM guilds WHERE guild_id=%u", beta)) == 4);
	CHECK(GuildIntOf(backend, "SELECT COUNT(*) FROM guild_rank_entries WHERE ranking_type=1 AND season_no=1") == 2);
	CHECK(!backend.db.Exec(FMT("INSERT INTO guild_rank_entries(ranking_type, season_no, guild_id, rank_no, prev_rank_no, value) VALUES(1, 1, 99, 2, 0, 5)")));

	CHECK(InJob(backend, [&]() { return backend.LoadGuildRankSeasons(&seasons); }));
	CHECK(seasons.size() == 3);
	if(seasons.size() == 3) {
		CHECK(seasons[0].type == GuildRankingType::GUILDPOINT && seasons[0].seasonNo == 1 && seasons[0].closed && seasons[0].endAt == 1500 && seasons[0].entries.size() == 2);
		CHECK(seasons[0].entries[0].guildId == beta && seasons[0].entries[0].value == 900 && seasons[0].entries[0].tag == WideString(L"BET") && seasons[0].entries[0].ownerNickname == WideString(L"Bob"));
		CHECK(seasons[1].type == GuildRankingType::GUILDPOINT && seasons[1].seasonNo == 2 && !seasons[1].closed && seasons[1].beginAt == 1500 && seasons[1].endAt == 2500);
		CHECK(seasons[2].type == GuildRankingType::GUILDRP && seasons[2].seasonNo == 1 && !seasons[2].closed);
	}

	CHECK(InJob(backend, [&]() { return backend.AddGuildPoints(alpha, AccountUID::INVALID, 10, GuildPointSource::GM, 100, 1); }));
	CHECK(LoadGuildsIn(backend, &guilds) && guilds[0].seasonPoint == 10 && guilds[0].guildPoint == 360);
	CHECK(backend.db.Exec(FMT("UPDATE guilds SET season_point=999 WHERE guild_id=%u", alpha)));
	CHECK(!LoadGuildsIn(backend, &guilds));
	CHECK(backend.db.Exec(FMT("UPDATE guilds SET season_point=10 WHERE guild_id=%u", alpha)));
	CHECK(backend.db.Exec("UPDATE guild_rank_seasons SET closed=0 WHERE ranking_type=1 AND season_no=1"));
	CHECK(!InJob(backend, [&]() { return backend.LoadGuildRankSeasons(&seasons); }));
}

static void TestMailGuildFundAndExp()
{
	SqliteGameStore backend;
	OpenSocial(&backend);
	FakeDirectory directory;
	FillDirectory(&directory);
	GiveGold(backend, ALICE, 18000);
	u32 alpha = 0;
	CHECK(CreateGuildIn(backend, ALICE, Creation(L"Alpha", L"ALP"), &alpha) == ErrorType::SUCCESS);

	ProfileMail player = PlayerDraft(BOB, L"Bob", L"Hi", L"Fund");
	player.guildFund = 10;
	MailSendResult sent;
	CHECK(SendMailIn(backend, directory, BOB, L"Alice", player, 0, 0, 6000, &sent) == ErrorType::MAIL_WRITE_INVALID_NICKNAME);
	player.guildFund = 0;
	player.exp = 5;
	CHECK(SendMailIn(backend, directory, BOB, L"Alice", player, 0, 0, 6000, &sent) == ErrorType::MAIL_WRITE_INVALID_NICKNAME);

	ProfileMail reward = SystemDraft(2000, 0, 0);
	reward.guildFund = 300;
	reward.exp = 400;
	CHECK(SendMailIn(backend, directory, AccountUID::INVALID, L"Alice", reward, 0, 0, 6000, &sent) == ErrorType::SUCCESS);
	const u64 aliceMail = sent.mail.mailId;
	CHECK(SendMailIn(backend, directory, AccountUID::INVALID, L"Bob", reward, 0, 0, 6000, &sent) == ErrorType::SUCCESS);
	const u64 bobMail = sent.mail.mailId;
	reward.guildFund = GUILD_FUND_MAX + 1;
	CHECK(SendMailIn(backend, directory, AccountUID::INVALID, L"Alice", reward, 0, 0, 6000, &sent) == ErrorType::MAIL_WRITE_INVALID_NICKNAME);
	ProfileMail expOnly = SystemDraft(0, 0, 0);
	expOnly.exp = 50;
	CHECK(SendMailIn(backend, directory, AccountUID::INVALID, L"Alice", expOnly, 0, 0, 6000, &sent) == ErrorType::SUCCESS);
	const u64 expMail = sent.mail.mailId;

	PlayerProfile alice, bob;
	CHECK(LoadIn(backend, ALICE, RetailSeed(), &alice));
	CHECK(LoadIn(backend, BOB, RetailSeed(), &bob));
	const ProfileMail* stored = alice.FindMail(aliceMail);
	CHECK(stored && stored->guildFund == 300 && stored->exp == 400 && stored->money == 2000 && stored->HasAttachment());
	CHECK(alice.FindMail(expMail) && alice.FindMail(expMail)->HasAttachment());

	ItemUIDAllocator& uids = backend.itemUIDs;
	MailTakePlan plan;
	CHECK(PlanMailTake(g_Catalogue, bob, bobMail, MailTakeGuild(), uids, &plan) == ErrorType::GUILD_REWARDMAIL_GUILDID_CHECK_ERROR);
	MailTakeGuild full;
	full.guildId = alpha;
	full.fund = GUILD_FUND_MAX - 299;
	CHECK(PlanMailTake(g_Catalogue, alice, aliceMail, full, uids, &plan) == ErrorType::GUILD_PARAMETER_ERROR);
	MailTakeGuild guild;
	guild.guildId = alpha;
	guild.fund = 0;
	CHECK(PlanMailTake(g_Catalogue, alice, aliceMail, guild, uids, &plan) == ErrorType::SUCCESS);
	CHECK(plan.guildFund == 300 && plan.guildId == alpha && plan.exp == 400 && plan.money == 2000);
	const i64 goldBefore = alice.gold;
	ApplyMailTake(&alice, plan);
	CHECK(alice.gold == goldBefore + 2000 && !alice.FindMail(aliceMail)->HasAttachment());
	CHECK(InJob(backend, [&]() { return WriteMailTake(backend, ALICE, plan, 6100); }));
	CHECK(GuildIntOf(backend, FMT("SELECT fund FROM guilds WHERE guild_id=%u", alpha)) == 300);
	FundLedgerRow fund;
	CHECK(LastFundLedger(backend, alpha, &fund) && fund.delta == 300 && fund.balance == 300 && fund.reason == (i64)AssetChangeReason::MAIL_ATTACHMENT && fund.account == 101);
	CHECK(GuildIntOf(backend, FMT("SELECT money+exp+ccoin+guild_fund FROM mails WHERE mail_id=%llu", (unsigned long long)aliceMail)) == 0);
	CHECK(!InJob(backend, [&]() { return WriteMailTake(backend, ALICE, plan, 6100); }));
	CHECK(GuildIntOf(backend, FMT("SELECT fund FROM guilds WHERE guild_id=%u", alpha)) == 300);

	MailTakePlan expPlan;
	CHECK(PlanMailTake(g_Catalogue, alice, expMail, MailTakeGuild(), uids, &expPlan) == ErrorType::SUCCESS);
	CHECK(expPlan.exp == 50 && expPlan.guildFund == 0 && expPlan.money == 0);
	ApplyMailTake(&alice, expPlan);
	CHECK(InJob(backend, [&]() { return WriteMailTake(backend, ALICE, expPlan, 6200); }));
	PlayerProfile reloaded;
	CHECK(LoadIn(backend, ALICE, RetailSeed(), &reloaded));
	CHECK(reloaded.FindMail(aliceMail) && !reloaded.FindMail(aliceMail)->HasAttachment());
	CHECK(reloaded.FindMail(expMail) && !reloaded.FindMail(expMail)->HasAttachment());

	CHECK(backend.db.Exec(FMT("UPDATE guilds SET dissolved_at=7000, name_key=NULL WHERE guild_id=%u", alpha)));
	CHECK(PlanMailTake(g_Catalogue, bob, bobMail, guild, uids, &plan) == ErrorType::SUCCESS);
	CHECK(!InJob(backend, [&]() { return WriteMailTake(backend, BOB, plan, 6300); }));
}

static void TestGuildRankAcrossRestart()
{
	const char* path = "test_game_store_guild_rank.db";
	RemoveDatabase(path);
	FakeDirectory directory;
	FillDirectory(&directory);
	u32 guildId = 0;

	{
		SqliteGameStore backend;
		CHECK(backend.Open(path));
		PlayerProfile ignored;
		for(u32 uid = 101; uid <= 104; uid++) {
			CHECK(LoadIn(backend, (AccountUID)uid, RetailSeed(), &ignored));
		}
		GiveGold(backend, ALICE, 18000);
		CHECK(CreateGuildIn(backend, ALICE, Creation(L"Alpha", L"ALP"), &guildId) == ErrorType::SUCCESS);
		backend.Close();
	}

	GuildRankSeason closed, next;
	{
		SqliteGameStore backend;
		GameStore store;
		CHECK(store.Start(&backend, path, SocialOptions(&directory)));
		eastl::vector<GuildRow> loaded;
		store.TakeLoadedGuilds(&loaded);
		eastl::vector<GuildRankSeason> seasons;
		store.TakeLoadedGuildRankSeasons(&seasons);
		CHECK(seasons.empty());
		const GuildRankSeason first = GuildFirstSeason(GuildRankingType::GUILDPOINT, 10000, 600);
		store.QueueWrite("Open", [first](GameStoreBackend& b) { return b.OpenGuildRankSeason(first); });
		store.QueueWrite("Points", [guildId](GameStoreBackend& b) { return b.AddGuildPoints(guildId, AccountUID::INVALID, 1234, GuildPointSource::GM, 300, 1); });
		loaded[0].seasonPoint = 1234;
		GuildRegistry registry;
		registry.Load(&loaded);
		GuildRankBook book;
		book.seasons.push_back(first);
		eastl::vector<GuildRankEntry> ranking;
		GuildBuildRanking(registry, GuildRankingType::GUILDPOINT, nullptr, &ranking);
		book.Close(GuildRankingType::GUILDPOINT, 10300, 600, ranking, &closed, &next);
		store.QueueWrite("Close", [closed, next](GameStoreBackend& b) { return b.CloseGuildRankSeason(closed, next); });
		store.Shutdown();
		CHECK(store.FailedJobCount() == 0);
	}

	{
		SqliteGameStore backend;
		GameStore store;
		CHECK(store.Start(&backend, path, SocialOptions(&directory)));
		eastl::vector<GuildRow> loaded;
		store.TakeLoadedGuilds(&loaded);
		CHECK(loaded.size() == 1 && loaded[0].seasonPoint == 0 && loaded[0].guildPoint == 1234);
		eastl::vector<GuildRankSeason> seasons;
		store.TakeLoadedGuildRankSeasons(&seasons);
		CHECK(seasons.size() == 2);
		if(seasons.size() == 2) {
			CHECK(seasons[0].closed && seasons[0].entries.size() == 1 && seasons[0].entries[0].value == 1234 && seasons[0].entries[0].rankNo == 1 && seasons[0].entries[0].name == WideString(L"Alpha"));
			CHECK(!seasons[1].closed && seasons[1].seasonNo == 2 && seasons[1].beginAt == 10300 && seasons[1].endAt == 10900);
		}
		store.Shutdown();
	}

	RemoveDatabase(path);
}

static void TestGuildPvpRulesFromGamedata()
{
	CHECK(g_GuildRules.PvpRpGain(GuildPvpResultType::WIN) == 5);
	CHECK(g_GuildRules.PvpRpGain(GuildPvpResultType::DRAW) == 1);
	CHECK(g_GuildRules.PvpRpGain(GuildPvpResultType::LOSE) == 0);
	CHECK(g_GuildRules.PvpRpGain(GuildPvpResultType::NOGAME) == 0);
	CHECK(g_GuildRules.rpSeasonSec == 604800 && g_GuildRules.SeasonSec(GuildRankingType::GUILDRP) == 604800);

	GuildLimits limits;
	limits.rpSeasonSec = 3600;
	limits.pointSeasonSec = 7200;
	CHECK(GuildLimitsValid(limits));
	GuildRules rules = g_GuildRules;
	rules.ApplyLimits(limits);
	CHECK(rules.SeasonSec(GuildRankingType::GUILDRP) == 3600 && rules.SeasonSec(GuildRankingType::GUILDPOINT) == 7200);
	limits.rpSeasonSec = 10;
	CHECK(!GuildLimitsValid(limits));

	const GuildRankRewardBand* first = g_GuildRules.RankRewardFor(GuildRankingType::GUILDRP, 1);
	CHECK(first && first->items.size() == 1 && first->items[0].type == GuildRewardType::CCOIN && first->items[0].amount == 6596);
	CHECK(g_GuildRules.RankRewardFor(GuildRankingType::GUILDRP, 2)->items[0].amount == 3958);
	CHECK(g_GuildRules.RankRewardFor(GuildRankingType::GUILDRP, 3)->items[0].amount == 2639);
	CHECK(g_GuildRules.RankRewardFor(GuildRankingType::GUILDRP, 10)->items[0].amount == 660);
	CHECK(g_GuildRules.RankRewardFor(GuildRankingType::GUILDRP, 500)->items[0].amount == 132);
}

static GuildPvpOutcome PvpOutcome(GuildPvpResultType result, i32 rpDelta, const eastl::vector<AccountUID>& members)
{
	GuildPvpOutcome o;
	o.result = result;
	o.rpDelta = rpDelta;
	o.members = members;
	o.history = MakeGuildHistory(GuildHistoryEvent::GUILDPVPPLAY, 9500, WideString(), WideString(L"Rivals"), (i32)result, rpDelta);
	return o;
}

static bool RecordPvpIn(SqliteGameStore& backend, u32 guildId, const GuildPvpOutcome& outcome)
{
	return InJob(backend, [&]() { return backend.RecordGuildPvpResult(guildId, outcome, 100); });
}

static void TestGuildPvpResultInStore()
{
	SqliteGameStore backend;
	OpenSocial(&backend);
	GiveGold(backend, ALICE, 18000);
	GiveGold(backend, BOB, 18000);
	u32 alpha = 0;
	u32 beta = 0;
	CHECK(CreateGuildIn(backend, ALICE, Creation(L"Alpha", L"ALP"), &alpha) == ErrorType::SUCCESS);
	CHECK(CreateGuildIn(backend, BOB, Creation(L"Beta", L"BET"), &beta) == ErrorType::SUCCESS);
	CHECK(JoinIn(backend, alpha, CAROL, 7200) == ErrorType::SUCCESS);

	eastl::vector<AccountUID> both;
	both.push_back(ALICE);
	both.push_back(CAROL);
	eastl::vector<AccountUID> none;
	eastl::vector<AccountUID> stranger;
	stranger.push_back(BOB);

	CHECK(RecordPvpIn(backend, alpha, PvpOutcome(GuildPvpResultType::WIN, 5, both)));
	CHECK(GuildIntOf(backend, FMT("SELECT rp*1000+pvp_win*100+pvp_draw*10+pvp_lose FROM guilds WHERE guild_id=%u", alpha)) == 5100);
	CHECK(GuildIntOf(backend, "SELECT pvp_play*10+pvp_win FROM guild_members WHERE account_uid=101") == 11);
	CHECK(GuildIntOf(backend, "SELECT pvp_play*10+pvp_win FROM guild_members WHERE account_uid=103") == 11);
	CHECK(RecordPvpIn(backend, alpha, PvpOutcome(GuildPvpResultType::DRAW, 1, eastl::vector<AccountUID>(1, CAROL))));
	CHECK(RecordPvpIn(backend, alpha, PvpOutcome(GuildPvpResultType::LOSE, 0, both)));
	CHECK(RecordPvpIn(backend, alpha, PvpOutcome(GuildPvpResultType::NOGAME, 0, none)));
	CHECK(GuildIntOf(backend, FMT("SELECT rp*1000+pvp_win*100+pvp_draw*10+pvp_lose FROM guilds WHERE guild_id=%u", alpha)) == 6111);
	CHECK(GuildIntOf(backend, "SELECT pvp_play*10+pvp_win FROM guild_members WHERE account_uid=101") == 21);
	CHECK(GuildIntOf(backend, "SELECT pvp_play*10+pvp_win FROM guild_members WHERE account_uid=103") == 31);

	CHECK(!RecordPvpIn(backend, alpha, PvpOutcome(GuildPvpResultType::NOGAME, 0, both)));
	CHECK(!RecordPvpIn(backend, alpha, PvpOutcome(GuildPvpResultType::NOGAME, 1, none)));
	CHECK(!RecordPvpIn(backend, alpha, PvpOutcome(GuildPvpResultType::LOSE, -7, both)));
	CHECK(!RecordPvpIn(backend, alpha, PvpOutcome(GuildPvpResultType::WIN, 5, stranger)));
	CHECK(!RecordPvpIn(backend, alpha, PvpOutcome(GuildPvpResultType::INVALID, 0, none)));
	GuildPvpOutcome mismatched = PvpOutcome(GuildPvpResultType::WIN, 5, both);
	mismatched.history.lParam1 = 3;
	CHECK(!RecordPvpIn(backend, alpha, mismatched));
	mismatched = PvpOutcome(GuildPvpResultType::WIN, 5, both);
	mismatched.history = MakeGuildHistory(GuildHistoryEvent::LEVELUP, 9500, WideString(), WideString(), 1, 2);
	CHECK(!RecordPvpIn(backend, alpha, mismatched));
	CHECK(!RecordPvpIn(backend, alpha + 9, PvpOutcome(GuildPvpResultType::WIN, 5, none)));
	CHECK(GuildIntOf(backend, FMT("SELECT rp*1000+pvp_win*100+pvp_draw*10+pvp_lose FROM guilds WHERE guild_id=%u", alpha)) == 6111);

	CHECK(GuildIntOf(backend, FMT("SELECT COUNT(*) FROM guild_history WHERE guild_id=%u AND history_type=50 AND event_type=51", alpha)) == 4);
	CHECK(GuildIntOf(backend, FMT("SELECT l_param1*10+l_param2 FROM guild_history WHERE guild_id=%u AND event_type=51 ORDER BY history_id LIMIT 1", alpha)) == 15);
	eastl::vector<GuildHistoryEntry> history;
	CHECK(InJob(backend, [&]() { return backend.LoadGuildHistory(alpha, 10, &history); }));
	CHECK(!history.empty() && history[0].eventType == GuildHistoryEvent::GUILDPVPPLAY && history[0].lParam1 == 4 && history[0].strParam2 == WideString(L"Rivals"));

	eastl::vector<GuildRow> guilds;
	CHECK(LoadGuildsIn(backend, &guilds) && guilds.size() == 2);
	CHECK(guilds[0].rp == 6 && guilds[0].pvpWin == 1 && guilds[0].pvpDraw == 1 && guilds[0].pvpLose == 1);
	const GuildMember* carol = guilds[0].FindMember(CAROL);
	CHECK(carol && carol->pvpPlay == 3 && carol->pvpWin == 1);

	CHECK(InJob(backend, [&]() { return backend.OpenGuildRankSeason(SeasonOf(GuildRankingType::GUILDRP, 1, 1000, 2000)); }));
	guilds[0].members[0].nickname = L"Alice";
	guilds[0].members[1].nickname = L"Carol";
	guilds[1].members[0].nickname = L"Bob";
	GuildRegistry registry;
	registry.Load(&guilds);
	eastl::vector<GuildRankEntry> ranking;
	GuildBuildRanking(registry, GuildRankingType::GUILDRP, nullptr, &ranking);
	CHECK(ranking.size() == 1 && ranking[0].guildId == alpha && ranking[0].value == 6 && ranking[0].rankNo == 1);
	GuildRankBook book;
	book.seasons.push_back(SeasonOf(GuildRankingType::GUILDRP, 1, 1000, 2000));
	GuildRankSeason closed, next;
	book.Close(GuildRankingType::GUILDRP, 1800, 600, ranking, &closed, &next);
	CHECK(InJob(backend, [&]() { return backend.CloseGuildRankSeason(closed, next); }));
	CHECK(GuildIntOf(backend, FMT("SELECT rp*1000+pvp_win*100+pvp_draw*10+pvp_lose FROM guilds WHERE guild_id=%u", alpha)) == 111);
	CHECK(GuildIntOf(backend, "SELECT COUNT(*) FROM guild_rank_entries WHERE ranking_type=2 AND season_no=1 AND value=6") == 1);
	eastl::vector<GuildRankRewardMail> mails;
	GuildRankRewardMails(g_GuildRules, closed, registry, &mails);
	CHECK(mails.size() == 2 && mails[0].mail.ccoin == 6596 && mails[1].mail.ccoin == 6596 && mails[0].mail.guildFund == 0 && mails[0].mail.money == 0 && mails[0].mail.exp == 0);
	CHECK(mails.size() == 2 && mails[0].mail.content.find(L"guild battle") != WideString::npos);
	eastl::vector<GuildRankSeason> seasons;
	CHECK(InJob(backend, [&]() { return backend.LoadGuildRankSeasons(&seasons); }) && seasons.size() == 2 && seasons[0].closed && !seasons[1].closed && seasons[1].endAt == 2400);
}

static eastl::vector<MasterDoc> TestMasterDocs()
{
	eastl::vector<MasterDoc> docs;
	for(i32 c = 1; c <= 40; c++) {
		static const char* const NAMES[] = { "STRIKER", "ARTILLERY", "ASSASSIN", "ELECTRO", "DEFENDER", "SNIPER", "DEATHKNIGHT", "DESTROYER", "MECHANIC", "SOULMASTER",
			"DOUBLEGUN", "JINSEOYEON", "KROMEDE", "RODMASTER", "PHOTOG", "ICEQUEEN", "MAGICGIRL", "POHWARAN", "BOOMERANG", "SLIME", "MONDOZAX", "LILU", "EFREET",
			"SHADOWHUNTER", "RYTLOCK", "CATTHECAT", "RNB", "BATTER", "ANDROA", "ANDROB", "ATTACKER", "BOXER", "SHUGOTRADER", "NAGA", "LAUNCHER", "STATESMAN",
			"YURI", "ESPER", "PRIEST", "GHOSTWIDOW" };
		MasterDoc doc;
		doc.docIndex = (u32)(100000000 + c);
		doc.classType = (ClassType)c;
		doc.className = "CLASS_TYPE_";
		doc.className += NAMES[c - 1];
		docs.push_back(doc);
	}
	return docs;
}

static MasterUnlockRules g_MasterUnlockRules;

static void TestMasterUnlockRulesFromGamedata(const wchar* clientDataDir)
{
	CHECK(g_MasterUnlockRules.levelUpCoin == (ItemDocIndex)LEVEL_UP_COIN);
	CHECK(g_MasterUnlockRules.prices.size() == 40);
	const MasterPrice* striker = g_MasterUnlockRules.Find(100000001);
	CHECK(striker && striker->classType == ClassType::STRIKER && striker->levelUpCoinCost == 6 && striker->ccoinCost == 1890);
	const MasterPrice* assassin = g_MasterUnlockRules.Find(100000003);
	CHECK(assassin && assassin->levelUpCoinCost == 0 && assassin->ccoinCost == 0);
	const MasterPrice* widow = g_MasterUnlockRules.Find(100000040);
	CHECK(widow && widow->classType == ClassType::GHOSTWIDOW && widow->levelUpCoinCost == 18 && widow->ccoinCost == 5980);
	CHECK(!g_MasterUnlockRules.Find(100000041) && !g_MasterUnlockRules.Find(0));

	eastl::vector<MasterDoc> fewer = TestMasterDocs();
	fewer.pop_back();
	MasterUnlockRules partial;
	CHECK(!partial.Load(L"gamedata", clientDataDir, "USA", fewer));
	CHECK(!partial.Load(L"gamedata", clientDataDir, "NONE", TestMasterDocs()));
}

static void GrantLevelUpCoins(SqliteGameStore& backend, AccountUID uid, PlayerProfile* profile, i32 count)
{
	eastl::vector<ProfileItem> added;
	eastl::vector<ItemStackGrow> grown;
	CHECK(PlanItemGrant(g_Catalogue, *profile, (ItemDocIndex)LEVEL_UP_COIN, count, backend.itemUIDs, &added, &grown) == ErrorType::SUCCESS);
	ApplyItemGrant(profile, added, grown);
	CHECK(InJob(backend, [&]() { return WriteItemGrant(backend, uid, added, grown, AssetChangeReason::BUILDER_COMMAND, 3000); }));
}

static void TestMasterUnlockInStore()
{
	SqliteGameStore backend;
	CHECK(backend.Open(":memory:"));
	const AccountUID uid = AccountUID(151);
	PlayerProfile profile;
	CHECK(LoadIn(backend, uid, RetailSeed(), &profile));
	CHECK(profile.masters.size() == 2 && profile.tutorialState == TUTORIAL_STATE_TOWN);

	MasterUnlockPlan plan;
	CHECK(PlanMasterUnlock(g_MasterUnlockRules, profile, 123, 0, &plan) == ErrorType::CHARACTER_UNLOCK_FAILURE);
	CHECK(PlanMasterUnlock(g_MasterUnlockRules, profile, 100000035, 0, &plan) == ErrorType::CHARACTER_UNLOCK_FAILURE);
	CHECK(PlanMasterUnlock(g_MasterUnlockRules, profile, 100000001, 1, &plan) == ErrorType::CHARACTER_UNLOCK_NOT_ENOUGH_CCOIN);
	CHECK(PlanMasterUnlock(g_MasterUnlockRules, profile, 100000001, 2, &plan) == ErrorType::CHARACTER_UNLOCK_FAILURE);
	CHECK(PlanMasterUnlock(g_MasterUnlockRules, profile, 100000001, 0, &plan) == ErrorType::CHARACTER_UNLOCK_NOT_ENOUGH_LEVELUPCOIN);
	CHECK(plan.classType == ClassType::NONE && plan.spent.empty());

	GrantLevelUpCoins(backend, uid, &profile, 5);
	CHECK(PlanMasterUnlock(g_MasterUnlockRules, profile, 100000001, 0, &plan) == ErrorType::CHARACTER_UNLOCK_NOT_ENOUGH_LEVELUPCOIN);
	GrantLevelUpCoins(backend, uid, &profile, 2);
	CHECK(CountInventoryItems(profile, (ItemDocIndex)LEVEL_UP_COIN) == 7);

	PlayerProfile tutorial = profile;
	tutorial.tutorialState = TUTORIAL_STATE_PVE_PENDING;
	CHECK(PlanMasterUnlock(g_MasterUnlockRules, tutorial, 100000001, 0, &plan) == ErrorType::CHARACTER_UNLOCK_TUTORIAL_NOT_COMPLETED);

	CHECK(PlanMasterUnlock(g_MasterUnlockRules, profile, 100000001, 0, &plan) == ErrorType::SUCCESS);
	CHECK(plan.classType == ClassType::STRIKER && plan.cost == 6 && plan.spent.size() == 1 && plan.taken.size() == 1);
	CHECK(plan.spent.size() == 1 && plan.spent[0].count == 1 && plan.taken[0] == 6);

	const i64 ledgerBefore = CountLedger(backend, uid);
	ApplyMasterUnlock(&profile, plan);
	CHECK(profile.masters.size() == 3 && profile.masters[0].classType == ClassType::STRIKER && profile.masters[0].skinIndex == SkinIndex::DEFAULT);
	CHECK(profile.OwnsSkin(ClassType::STRIKER, SkinIndex::DEFAULT));
	CHECK(CountInventoryItems(profile, (ItemDocIndex)LEVEL_UP_COIN) == 1);
	CHECK(InJob(backend, [&]() { return WriteMasterUnlock(backend, uid, plan, 4000); }));
	CHECK(CountLedger(backend, uid) == ledgerBefore + 1);
	LedgerRow last = {};
	CHECK(LastLedger(backend, uid, &last));
	CHECK(last.asset == (i64)LedgerAsset::ITEM && last.reason == (i64)AssetChangeReason::CHARACTER_UNLOCK && last.docIndex == LEVEL_UP_COIN && last.quantity == 6 && last.delta == -6);

	PlayerProfile reloaded;
	CHECK(LoadIn(backend, uid, RetailSeed(), &reloaded));
	CHECK(reloaded.masters.size() == 3 && reloaded.FindMaster(ClassType::STRIKER) && reloaded.FindMaster(ClassType::STRIKER)->skinIndex == SkinIndex::DEFAULT);
	CHECK(reloaded.OwnsSkin(ClassType::STRIKER, SkinIndex::DEFAULT) && reloaded.skins.size() == 3);
	CHECK(CountInventoryItems(reloaded, (ItemDocIndex)LEVEL_UP_COIN) == 1);
	CHECK(SetLeaderIn(backend, uid, ClassType::STRIKER, SkinIndex::DEFAULT));

	CHECK(PlanMasterUnlock(g_MasterUnlockRules, reloaded, 100000001, 0, &plan) == ErrorType::CHARACTER_UNLOCK_FAILURE);
	CHECK(PlanMasterUnlock(g_MasterUnlockRules, reloaded, 100000002, 0, &plan) == ErrorType::CHARACTER_UNLOCK_NOT_ENOUGH_LEVELUPCOIN);

	GrantLevelUpCoins(backend, uid, &reloaded, 1);
	CHECK(PlanMasterUnlock(g_MasterUnlockRules, reloaded, 100000002, 0, &plan) == ErrorType::SUCCESS);
	MasterUnlockPlan clash = plan;
	clash.classType = ClassType::STRIKER;
	CHECK(!InJob(backend, [&]() { return WriteMasterUnlock(backend, uid, clash, 4100); }));
	CHECK(LoadIn(backend, uid, RetailSeed(), &profile));
	CHECK(CountInventoryItems(profile, (ItemDocIndex)LEVEL_UP_COIN) == 2 && profile.masters.size() == 3);

	CHECK(InJob(backend, [&]() { return WriteMasterUnlock(backend, uid, plan, 4200); }));
	CHECK(LoadIn(backend, uid, RetailSeed(), &profile));
	CHECK(CountInventoryItems(profile, (ItemDocIndex)LEVEL_UP_COIN) == 0 && profile.masters.size() == 4 && profile.FindMaster(ClassType::ARTILLERY));

	CHECK(InJob(backend, [&]() { return backend.GrantCurrency(uid, Currency::CCOIN, 5979 - profile.ccoin, Note(AssetChangeReason::BUILDER_COMMAND)); }));
	CHECK(LoadIn(backend, uid, RetailSeed(), &profile));
	CHECK(profile.ccoin == 5979 && PlanMasterUnlock(g_MasterUnlockRules, profile, 100000040, 1, &plan) == ErrorType::CHARACTER_UNLOCK_NOT_ENOUGH_CCOIN);
	CHECK(plan.classType == ClassType::NONE && plan.cost == 0);
	CHECK(InJob(backend, [&]() { return backend.GrantCurrency(uid, Currency::CCOIN, 11, Note(AssetChangeReason::BUILDER_COMMAND)); }));
	CHECK(LoadIn(backend, uid, RetailSeed(), &profile));
	tutorial = profile;
	tutorial.tutorialState = TUTORIAL_STATE_PVE_PENDING;
	CHECK(PlanMasterUnlock(g_MasterUnlockRules, tutorial, 100000040, 1, &plan) == ErrorType::CHARACTER_UNLOCK_TUTORIAL_NOT_COMPLETED);
	CHECK(PlanMasterUnlock(g_MasterUnlockRules, profile, 100000001, 1, &plan) == ErrorType::CHARACTER_UNLOCK_FAILURE);
	CHECK(PlanMasterUnlock(g_MasterUnlockRules, profile, 100000040, 1, &plan) == ErrorType::SUCCESS);
	CHECK(plan.classType == ClassType::GHOSTWIDOW && plan.pay == MasterUnlockPay::CCOIN && plan.cost == 5980 && plan.spent.empty());
	clash = plan;
	clash.classType = ClassType::STRIKER;
	CHECK(!InJob(backend, [&]() { return WriteMasterUnlock(backend, uid, clash, 4300); }));
	PlayerProfile rolledBack;
	CHECK(LoadIn(backend, uid, RetailSeed(), &rolledBack) && rolledBack.ccoin == 5990 && rolledBack.masters.size() == 4);
	ApplyMasterUnlock(&profile, plan);
	CHECK(profile.ccoin == 10 && profile.FindMaster(ClassType::GHOSTWIDOW));
	CHECK(InJob(backend, [&]() { return WriteMasterUnlock(backend, uid, plan, 4400); }));
	CHECK(LastLedger(backend, uid, &last));
	CHECK(last.asset == (i64)LedgerAsset::CCOIN && last.reason == (i64)AssetChangeReason::CHARACTER_UNLOCK && last.docIndex == 100000040 && last.quantity == 1 && last.delta == -5980 && last.balance == 10);
	CHECK(LoadIn(backend, uid, RetailSeed(), &reloaded));
	CHECK(reloaded.ccoin == 10 && reloaded.masters.size() == 5 && reloaded.OwnsSkin(ClassType::GHOSTWIDOW, SkinIndex::DEFAULT));
	CHECK(!InJob(backend, [&]() { return backend.AddMaster(AccountUID(999), ClassType::STRIKER, 1); }));
	CHECK(!InJob(backend, [&]() { return backend.AddMaster(uid, ClassType::NONE, 1); }));
	backend.Close();
}

static void TestPlayerCardInStore()
{
	SqliteGameStore backend;
	CHECK(backend.Open(":memory:"));
	PlayerCard card;
	card.stored = true;
	CHECK(backend.ReadPlayerCard(AccountUID(161), &card));
	CHECK(!card.stored && card.leaderClass == ClassType::NONE && card.accountLevel == ACCOUNT_LEVEL_MIN && card.statusMessage.empty());

	const AccountUID uid = AccountUID(161);
	PlayerProfile profile;
	CHECK(LoadIn(backend, uid, RetailSeed(), &profile));
	CHECK(backend.ReadPlayerCard(uid, &card));
	CHECK(card.stored && card.leaderClass == ClassType::LAUNCHER && card.leaderSkin == SkinIndex::DEFAULT && card.accountLevel == 1 && card.statusMessage.empty());

	CHECK(InJob(backend, [&]() { return backend.AddMaster(uid, ClassType::STRIKER, 10); }));
	CHECK(SetLeaderIn(backend, uid, ClassType::STRIKER, SkinIndex::DEFAULT));
	CHECK(InJob(backend, [&]() { return backend.SetAccountLevel(uid, 27, 5); }));
	const WideString msg = L"Hello there";
	CHECK(InJob(backend, [&]() { return backend.SetStatusMessage(uid, msg.data(), (i32)msg.size(), 20); }));
	CHECK(backend.ReadPlayerCard(uid, &card));
	CHECK(card.stored && card.leaderClass == ClassType::STRIKER && card.accountLevel == 27 && card.statusMessage == msg);
	backend.Close();
}

static TitleTable g_TitleTable;

static void TestTitleTableFromGamedata()
{
	CHECK(g_TitleTable.titles.size() == 210);
	i32 stats = 0;
	foreach_const(it, g_TitleTable.titles) stats += (i32)it->stats.size();
	CHECK(stats == 127);
	const TitleInfo* lifesteal = g_TitleTable.Find(320010005);
	CHECK(lifesteal && lifesteal->stats.size() == 1 && lifesteal->stats[0].statType == StatTypeFromName("STAT_TYPE_LIFESTEAL") && !lifesteal->stats[0].multiply && lifesteal->stats[0].value == 0.5f);
	const TitleInfo* mixed = g_TitleTable.Find(320020007);
	CHECK(mixed && mixed->stats.size() == 3 && mixed->stats[1].statType == StatTypeFromName("STAT_TYPE_ATTACK") && mixed->stats[1].multiply && mixed->stats[1].value == -1.5f);
	const TitleInfo* goods = g_TitleTable.Find(329000001);
	CHECK(goods && goods->isGoods && goods->stats.empty());
	CHECK(!g_TitleTable.Find(0) && !g_TitleTable.Find(-1) && !g_TitleTable.Find(320010004));
	CHECK(g_TitleTable.achievementTierPoints.size() == 7);
	CHECK(g_TitleTable.AchievementTierMinPoint(0) == 0 && g_TitleTable.AchievementTierMinPoint(1) == 100 && g_TitleTable.AchievementTierMinPoint(3) == 2800 && g_TitleTable.AchievementTierMinPoint(7) == 7600 && g_TitleTable.AchievementTierMinPoint(255) == 7600);
}

static void TestTitlesInStore()
{
	SqliteGameStore backend;
	CHECK(backend.Open(":memory:"));
	const AccountUID uid = AccountUID(171);
	PlayerProfile profile;
	CHECK(LoadIn(backend, uid, RetailSeed(), &profile));
	CHECK(profile.titles.empty() && profile.badges.empty() && profile.displayTitle == TITLE_NONE && profile.statTitle == TITLE_NONE && profile.badgeType == BADGE_TYPE_NONE);

	CHECK(CheckTitleSelect(profile, TITLE_NONE, TITLE_NONE) == ErrorType::SUCCESS);
	CHECK(CheckTitleSelect(profile, 0, 0) == ErrorType::SUCCESS);
	CHECK(CheckTitleSelect(profile, 320010005, TITLE_NONE) == ErrorType::TITLE_SELECT_FAIL);
	CHECK(CheckBadgeSelect(profile, BADGE_TYPE_NONE) && !CheckBadgeSelect(profile, BADGE_TYPE_ACHIEVEMENT) && !CheckBadgeSelect(profile, BADGE_TYPE_MAX) && !CheckBadgeSelect(profile, 7));

	CHECK(InJob(backend, [&]() { return backend.AddTitle(uid, 320010005, 10); }));
	CHECK(InJob(backend, [&]() { return backend.AddTitle(uid, 320020007, 11); }));
	CHECK(!InJob(backend, [&]() { return backend.AddTitle(uid, 320010005, 12); }));
	CHECK(!InJob(backend, [&]() { return backend.AddTitle(uid, 0, 12); }));
	CHECK(!InJob(backend, [&]() { return backend.AddTitle(AccountUID(999), 320010005, 12); }));
	CHECK(InJob(backend, [&]() { return backend.SetTitles(uid, 320010005, 320020007); }));
	CHECK(!InJob(backend, [&]() { return backend.SetTitles(uid, 320020011, TITLE_NONE); }));
	CHECK(!InJob(backend, [&]() { return backend.SetTitles(AccountUID(999), TITLE_NONE, TITLE_NONE); }));

	CHECK(InJob(backend, [&]() { return backend.AddBadge(uid, BADGE_TYPE_ACHIEVEMENT, 2, 20); }));
	CHECK(InJob(backend, [&]() { return backend.AddBadge(uid, BADGE_TYPE_ACHIEVEMENT, 3, 21); }));
	CHECK(InJob(backend, [&]() { return backend.AddBadge(uid, BADGE_TYPE_VIP, 1, 22); }));
	CHECK(!InJob(backend, [&]() { return backend.AddBadge(uid, BADGE_TYPE_MAX, 1, 22); }));
	CHECK(!InJob(backend, [&]() { return backend.AddBadge(uid, BADGE_TYPE_NONE, 1, 22); }));
	CHECK(!InJob(backend, [&]() { return backend.AddBadge(AccountUID(999), BADGE_TYPE_VIP, 1, 22); }));
	CHECK(InJob(backend, [&]() { return backend.SetBadge(uid, BADGE_TYPE_ACHIEVEMENT); }));
	CHECK(!InJob(backend, [&]() { return backend.SetBadge(uid, BADGE_TYPE_GM); }));

	PlayerProfile reloaded;
	CHECK(LoadIn(backend, uid, RetailSeed(), &reloaded));
	CHECK(reloaded.titles.size() == 2 && reloaded.OwnsTitle(320010005) && reloaded.OwnsTitle(320020007));
	CHECK(reloaded.displayTitle == 320010005 && reloaded.statTitle == 320020007 && reloaded.badgeType == BADGE_TYPE_ACHIEVEMENT);
	CHECK(reloaded.badges.size() == 2 && reloaded.FindBadge(BADGE_TYPE_ACHIEVEMENT) && reloaded.FindBadge(BADGE_TYPE_ACHIEVEMENT)->tierLevel == 3);
	CHECK(CheckTitleSelect(reloaded, 320020007, 320010005) == ErrorType::SUCCESS);
	CHECK(CheckTitleSelect(reloaded, 320020007, 320020011) == ErrorType::TITLE_SELECT_FAIL);
	CHECK(CheckBadgeSelect(reloaded, BADGE_TYPE_VIP) && !CheckBadgeSelect(reloaded, BADGE_TYPE_GM));

	CHECK(InJob(backend, [&]() { return backend.SetTitles(uid, 0, TITLE_NONE) && backend.SetBadge(uid, BADGE_TYPE_NONE); }));
	CHECK(LoadIn(backend, uid, RetailSeed(), &reloaded));
	CHECK(reloaded.displayTitle == 0 && reloaded.statTitle == TITLE_NONE && reloaded.badgeType == BADGE_TYPE_NONE);

	CHECK(!backend.db.Exec("UPDATE players SET badge_type=4 WHERE account_uid=171"));
	CHECK(!backend.db.Exec("INSERT INTO player_badges(account_uid, badge_type, tier_level, acquired_at) VALUES(171, 3, 256, 1)"));
	CHECK(backend.db.Exec("UPDATE players SET display_title=320020011 WHERE account_uid=171"));
	CHECK(!LoadIn(backend, uid, RetailSeed(), &reloaded));
	CHECK(backend.db.Exec("UPDATE players SET display_title=-1, badge_type=5 WHERE account_uid=171"));
	CHECK(!LoadIn(backend, uid, RetailSeed(), &reloaded));
	backend.Close();
}

static SkinRules g_SkinRules;
static const u32 SKIN_CHIP_RARE = 138000904;

static void TestSkinRulesFromGamedata()
{
	CHECK(g_SkinRules.skins.size() > 100);
	const SkinInfo* base = g_SkinRules.Find(ClassType::STRIKER, SkinIndex::DEFAULT);
	CHECK(base && base->key == "SKIN_STRIKER_01" && base->purchase && base->chipItem == ItemDocIndex::INVALID && base->ncoinPrice == 0);
	const SkinInfo* cash = g_SkinRules.Find(ClassType::STRIKER, (SkinIndex)2);
	CHECK(cash && cash->key == "SKIN_STRIKER_02" && cash->ncoinPrice == 3980 && cash->chipItem == ItemDocIndex::INVALID);
	const SkinInfo* chip = g_SkinRules.Find(ClassType::ARTILLERY, (SkinIndex)2);
	CHECK(chip && chip->key == "SKIN_ARTILLERY_02" && chip->chipItem == (ItemDocIndex)SKIN_CHIP_RARE && chip->chipPrice == 4);
	const SkinInfo* assassin = g_SkinRules.Find(ClassType::ASSASSIN, (SkinIndex)1);
	CHECK(assassin && assassin->key == "SKIN_ASSASSIN_03" && assassin->chipItem == (ItemDocIndex)138000903 && assassin->chipPrice == 6);
	i32 chips = 0;
	foreach_const(it, g_SkinRules.skins) {
		if(it->chipItem != ItemDocIndex::INVALID) {
			chips++;
			CHECK(g_Catalogue.FindItem(it->chipItem) != nullptr);
		}
	}
	CHECK(chips == 19);
	CHECK(!g_SkinRules.Find(ClassType::STRIKER, (SkinIndex)99));
}

static void TestSkinsInStore()
{
	SqliteGameStore backend;
	CHECK(backend.Open(":memory:"));
	const AccountUID uid = AccountUID(181);
	PlayerProfile profile;
	CHECK(LoadIn(backend, uid, RetailSeed(), &profile));

	CHECK(CheckSkinSelect(g_SkinRules, profile, ClassType::ASSASSIN, SkinIndex::DEFAULT) == ErrorType::SUCCESS);
	CHECK(CheckSkinSelect(g_SkinRules, profile, ClassType::ASSASSIN, (SkinIndex)99) == ErrorType::CHARACTER_SKIN_SELECT_INVALID_DATA);
	CHECK(CheckSkinSelect(g_SkinRules, profile, ClassType::ARTILLERY, SkinIndex::DEFAULT) == ErrorType::CHARACTER_SKIN_SELECT_LOCKED_CHARACTER);
	CHECK(CheckSkinSelect(g_SkinRules, profile, ClassType::ASSASSIN, (SkinIndex)1) == ErrorType::CHARACTER_SKIN_SELECT_LOCKED_SKIN);

	SkinUnlockPlan plan;
	CHECK(PlanSkinUnlock(g_SkinRules, profile, ClassType::ASSASSIN, (SkinIndex)99, &plan) == ErrorType::CHARACTER_SKIN_UNLOCK_INVALID_DATA);
	CHECK(PlanSkinUnlock(g_SkinRules, profile, ClassType::ARTILLERY, (SkinIndex)2, &plan) == ErrorType::CHARACTER_SKIN_UNLOCK_LOCKED_CHARACTER);
	CHECK(PlanSkinUnlock(g_SkinRules, profile, ClassType::ASSASSIN, SkinIndex::DEFAULT, &plan) == ErrorType::CHARACTER_SKIN_UNLOCK_ALREADY_UNLOCKED);
	CHECK(PlanSkinUnlock(g_SkinRules, profile, ClassType::ASSASSIN, (SkinIndex)1, &plan) == ErrorType::CHARACTER_SKIN_UNLOCK_NOT_ENOUGH_SKINSTONE);
	const SkinInfo* cashOnly = nullptr;
	foreach_const(it, g_SkinRules.skins) {
		if(it->classType == ClassType::ASSASSIN && it->chipItem == ItemDocIndex::INVALID && it->purchase && it->skinIndex != SkinIndex::DEFAULT) cashOnly = &*it;
	}
	CHECK(cashOnly && PlanSkinUnlock(g_SkinRules, profile, ClassType::ASSASSIN, cashOnly->skinIndex, &plan) == ErrorType::CHARACTER_SKIN_UNLOCK_NOT_ENOUGH_BM);
	const i32 cashPrice = cashOnly->ncoinPrice;
	CHECK(cashPrice > 0);
	const i64 ccoinToGrant = cashPrice + 7 - profile.ccoin;
	LedgerNote ccoinNote;
	ccoinNote.reason = AssetChangeReason::BUILDER_COMMAND;
	ccoinNote.at = 2000;
	profile.Grant(Currency::CCOIN, ccoinToGrant);
	CHECK(InJob(backend, [&]() { return backend.GrantCurrency(uid, Currency::CCOIN, ccoinToGrant, ccoinNote); }));
	CHECK(PlanSkinUnlock(g_SkinRules, profile, ClassType::ASSASSIN, cashOnly->skinIndex, &plan) == ErrorType::SUCCESS);
	CHECK(plan.payCCoin && plan.cost == cashPrice && plan.spent.empty());
	ApplySkinUnlock(&profile, plan);
	CHECK(profile.ccoin == 7 && profile.OwnsSkin(ClassType::ASSASSIN, cashOnly->skinIndex));
	CHECK(InJob(backend, [&]() { return WriteSkinUnlock(backend, uid, plan, 2001); }));
	CHECK(!InJob(backend, [&]() { return WriteSkinUnlock(backend, uid, plan, 2002); }));
	PlayerProfile paid;
	CHECK(LoadIn(backend, uid, RetailSeed(), &paid));
	CHECK(paid.ccoin == 7 && paid.OwnsSkin(ClassType::ASSASSIN, cashOnly->skinIndex));
	const SkinIndex paidSkin = cashOnly->skinIndex;

	eastl::vector<ProfileItem> added;
	eastl::vector<ItemStackGrow> grown;
	CHECK(PlanItemGrant(g_Catalogue, profile, (ItemDocIndex)138000903, 11, backend.itemUIDs, &added, &grown) == ErrorType::SUCCESS);
	ApplyItemGrant(&profile, added, grown);
	CHECK(InJob(backend, [&]() { return WriteItemGrant(backend, uid, added, grown, AssetChangeReason::BUILDER_COMMAND, 3000); }));

	CHECK(PlanSkinUnlock(g_SkinRules, profile, ClassType::ASSASSIN, (SkinIndex)1, &plan) == ErrorType::SUCCESS);
	CHECK(plan.cost == 6 && plan.spent.size() == 1 && plan.spent[0].count == 5 && plan.taken[0] == 6);
	ApplySkinUnlock(&profile, plan);
	CHECK(profile.OwnsSkin(ClassType::ASSASSIN, (SkinIndex)1) && CountInventoryItems(profile, (ItemDocIndex)138000903) == 5);
	CHECK(InJob(backend, [&]() { return WriteSkinUnlock(backend, uid, plan, 4000); }));
	LedgerRow last = {};
	CHECK(LastLedger(backend, uid, &last));
	CHECK(last.reason == (i64)AssetChangeReason::SKIN_UNLOCK && last.docIndex == 138000903 && last.quantity == 6);

	SkinUnlockPlan freePlan;
	const i64 ledgerBeforeFree = CountLedger(backend, uid);
	CHECK(PlanSkinUnlock(g_SkinRules, profile, ClassType::LAUNCHER, (SkinIndex)3, &freePlan) == ErrorType::SUCCESS);
	CHECK(freePlan.cost == 0 && !freePlan.payCCoin && freePlan.spent.empty());
	ApplySkinUnlock(&profile, freePlan);
	CHECK(profile.OwnsSkin(ClassType::LAUNCHER, (SkinIndex)3));
	CHECK(InJob(backend, [&]() { return WriteSkinUnlock(backend, uid, freePlan, 4000); }));
	CHECK(CountLedger(backend, uid) == ledgerBeforeFree);
	CHECK(!InJob(backend, [&]() { return WriteSkinUnlock(backend, uid, plan, 4001); }));

	CHECK(CheckSkinSelect(g_SkinRules, profile, ClassType::ASSASSIN, (SkinIndex)1) == ErrorType::SUCCESS);
	ApplySkinSelect(&profile, ClassType::ASSASSIN, (SkinIndex)1);
	CHECK(profile.FindMaster(ClassType::ASSASSIN)->skinIndex == (SkinIndex)1 && profile.leaderSkin == SkinIndex::DEFAULT);
	CHECK(InJob(backend, [&]() { return backend.SetMasterSkin(uid, ClassType::ASSASSIN, (SkinIndex)1); }));
	CHECK(!InJob(backend, [&]() { return backend.SetMasterSkin(uid, ClassType::ASSASSIN, (SkinIndex)99); }));
	CHECK(profile.OwnsSkin(ClassType::ASSASSIN, paidSkin));
	CHECK(!InJob(backend, [&]() { return backend.SetMasterSkin(uid, ClassType::ARTILLERY, SkinIndex::DEFAULT); }));
	CHECK(!InJob(backend, [&]() { return backend.AddSkin(uid, ClassType::ARTILLERY, (SkinIndex)2, 1); }));

	PlayerProfile reloaded;
	CHECK(LoadIn(backend, uid, RetailSeed(), &reloaded));
	CHECK(reloaded.OwnsSkin(ClassType::ASSASSIN, (SkinIndex)1) && reloaded.FindMaster(ClassType::ASSASSIN)->skinIndex == (SkinIndex)1);
	CHECK(reloaded.leaderClass == ClassType::LAUNCHER && reloaded.leaderSkin == SkinIndex::DEFAULT);
	CHECK(CountInventoryItems(reloaded, (ItemDocIndex)138000903) == 5);

	CHECK(SetLeaderIn(backend, uid, ClassType::ASSASSIN, (SkinIndex)1));
	CHECK(InJob(backend, [&]() { return backend.SetMasterSkin(uid, ClassType::ASSASSIN, SkinIndex::DEFAULT); }));
	CHECK(LoadIn(backend, uid, RetailSeed(), &reloaded));
	CHECK(reloaded.leaderClass == ClassType::ASSASSIN && reloaded.leaderSkin == SkinIndex::DEFAULT && reloaded.FindMaster(ClassType::ASSASSIN)->skinIndex == SkinIndex::DEFAULT);
	ApplySkinSelect(&reloaded, ClassType::ASSASSIN, (SkinIndex)1);
	CHECK(reloaded.leaderSkin == (SkinIndex)1);
	backend.Close();
}

static void TestComradesAndRenameInStore()
{
	SqliteGameStore backend;
	CHECK(backend.Open(":memory:"));
	const AccountUID uid = AccountUID(191);
	PlayerProfile profile;
	CHECK(LoadIn(backend, uid, RetailSeed(), &profile));
	CHECK(profile.comradeDay == 0 && profile.comradeUsed == 0 && !profile.renamePending && profile.renameFrom.empty());

	CHECK(InJob(backend, [&]() { return backend.SetComradeUse(uid, 20500, 2); }));
	CHECK(!InJob(backend, [&]() { return backend.SetComradeUse(uid, 20500, -1); }));
	CHECK(!InJob(backend, [&]() { return backend.SetComradeUse(uid, 20500, 256); }));
	CHECK(!InJob(backend, [&]() { return backend.SetComradeUse(AccountUID(999), 20500, 1); }));

	const WideString from = L"Oldname";
	bool set = true;
	CHECK(!InJob(backend, [&]() { return backend.SetRenamePending(uid, WideString(), &set); }) && !set);
	CHECK(!InJob(backend, [&]() { return backend.ClearRenamePending(uid); }));
	CHECK(InJob(backend, [&]() { return backend.SetRenamePending(uid, from, &set); }) && set);
	CHECK(InJob(backend, [&]() { return backend.SetRenamePending(uid, from, &set); }) && !set);

	PlayerProfile reloaded;
	CHECK(LoadIn(backend, uid, RetailSeed(), &reloaded));
	CHECK(reloaded.comradeDay == 20500 && reloaded.comradeUsed == 2 && reloaded.renamePending && reloaded.renameFrom == from);

	CHECK(InJob(backend, [&]() { return backend.ClearRenamePending(uid); }));
	CHECK(LoadIn(backend, uid, RetailSeed(), &reloaded));
	CHECK(!reloaded.renamePending && reloaded.renameFrom.empty());

	CHECK(!backend.db.Exec("UPDATE players SET rename_pending=2 WHERE account_uid=191"));
	CHECK(backend.db.Exec("UPDATE players SET rename_pending=1, rename_from='' WHERE account_uid=191"));
	CHECK(!LoadIn(backend, uid, RetailSeed(), &reloaded));
	backend.Close();
}

int main(int argc, char** argv)
{
	PlatformInit();
	LogInit("test_game_store.log");

	TestJobsRunInOrder();
	TestLoadSeesEarlierWrites();
	TestFailedJobRollsBack();
	TestShutdownDrains();
	TestRestartAfterShutdown();
	TestRetailSeed();
	TestDevSeed();
	TestExistingPlayerWithoutMastersIsSeeded();
	TestSetLeaderAndRefuseUnowned();
	TestLeaderSurvivesRestart();
	TestSeedInMemory();
	TestSettingsDefaultWhenAbsent();
	TestSettingsSurviveRestart();
	TestSettingsRefused();
	TestStatusMessageRule();
	TestLastLogout();
	TestTutorialState();
	TestStaffType();
	TestWalletSeed();
	TestGrantAndSpend();
	TestLedgerInSameTransaction();
	TestItemAddRemoveMove();
	TestItemSwapAndMerge();
	TestItemArrange();
	TestItemSplitInOneJob();
	TestInventoryExpandJob();
	TestItemUIDsUniqueAcrossRestart();
	TestFriendRequestAcceptRoundTrip();
	TestFriendRefuse();
	TestFriendRemove();
	TestFriendFavoriteAndComrade();
	TestBlockPreventsRequest();
	TestSocialLimits();
	TestSocialReloadAcrossRestart();
	TestStoreSeqOrdersLoadsAndTasks();
	TestNicknameRules();
	TestAccountLevelMigration();
	TestAccountLevelInFriendLists();

	if(!LoadCatalogue()) {
		LOG("FAILED: item catalogue did not load from gamedata (run from build/)");
		return 1;
	}
	TestShopCatalogue();
	TestShopBuyRefusals();
	TestShopSellRefusals();
	TestItemGrantTopsUpStacks();
	TestShopBuyAndSellPersist();
	TestShopBuyRollsBackWhenItemInsertFails();
	TestShopSellRollsBackWhenGrantFails();
	TestMailWriteReadAcrossRestart();
	TestMailBlockedSender();
	TestMailCapacity();
	TestMailTextRules();
	TestMailMoveAndCounters();
	TestMailExpiry();
	TestMailTakeAttachments();
	TestMailTakePartialAndRefused();
	TestMailTakeTopsUpStacks();
	TestMailTakeRollsBack();

	if(!g_ExpTable.Load(L"gamedata")) {
		LOG("FAILED: exp table did not load from gamedata (run from build/)");
		return 1;
	}
	TestExpTable();
	TestExpGrantAcrossLevels();
	TestExpGrantCapAndSetLevel();
	TestExpGrantRewardsByMailWhenFull();
	TestAccountLevelPersistsThroughStore();

	const char* clientData = argc > 1 ? argv[1] : getenv("MXM_CLIENT_DATA");
	if(!clientData || !clientData[0]) {
		LOG("FAILED: pass the retail client's data folder (the one that holds Design/STRING/mbaFilterName.txt) as the first argument or in MXM_CLIENT_DATA");
		return 1;
	}
	Path clientDataDir;
	clientDataDir.append_convert(clientData);
	if(!g_GuildRules.Load(L"gamedata", clientDataDir.data())) {
		LOG("FAILED: guild rules did not load from gamedata and '%s' (run from build/)", clientData);
		return 1;
	}
	TestGuildMigration();
	TestGuildRulesFromGamedata();
	TestGuildCreateRefusals();
	TestGuildCreateInStore();
	TestGuildLeaveAndHistory();
	TestGuildDissolution();
	TestGuildRegistryRules();
	TestGuildThroughStore();
	TestGuildMembershipRulesFromGamedata();
	TestGuildInviteRules();
	TestGuildJoinRules();
	TestGuildKickAndClassRules();
	TestGuildMembershipInStore();
	TestGuildMembershipAcrossRestart();
	TestGuildTalkInStore();
	TestGuildHistoryKindsAndCap();
	TestGuildTalkRules();
	TestGuildEmblemOwnership();
	TestGuildTalkAcrossRestart();
	TestGuildGrowthRulesFromGamedata();
	TestGuildGrowthRules();
	TestGuildGrowthInStore();
	TestGuildGrowthAcrossRestart();
	TestGuildRankRulesFromGamedata();
	TestGuildRankingRules();
	TestGuildRankBookAndRewards();
	TestGuildRankSeasonsInStore();
	TestMailGuildFundAndExp();
	TestGuildRankAcrossRestart();
	TestGuildPvpRulesFromGamedata();
	TestGuildPvpResultInStore();

	if(!g_MasterUnlockRules.Load(L"gamedata", clientDataDir.data(), "USA", TestMasterDocs())) {
		LOG("FAILED: master unlock prices did not load from gamedata and '%s' (run from build/)", clientData);
		return 1;
	}
	TestMasterUnlockRulesFromGamedata(clientDataDir.data());
	TestMasterUnlockInStore();
	TestPlayerCardInStore();
	TestComradesAndRenameInStore();

	if(!g_TitleTable.Load(clientDataDir.data())) {
		LOG("FAILED: title table did not load from '%s'", clientData);
		return 1;
	}
	TestTitleTableFromGamedata();
	TestTitlesInStore();

	if(!g_SkinRules.Load(clientDataDir.data(), "USA", TestMasterDocs())) {
		LOG("FAILED: skin rules did not load from '%s'", clientData);
		return 1;
	}
	TestSkinRulesFromGamedata();
	TestSkinsInStore();

	if(failures > 0) {
		LOG("test_game_store: %d check(s) failed", failures);
		return 1;
	}
	LOG("test_game_store: all checks passed");
	return 0;
}
