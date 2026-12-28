#include "game.h"
#include "coordinator.h" // account data
#include "title.h"
#include "instance.h"
#include <mxm/game_content.h>
#include "config.h"
#include "shop.h"
#include <EAStdC/EAString.h>
#include <common/utils.h>
#include <common/gm_command.h>
#include <time.h>
#include <EASTL/sort.h>

static const ClassType DEFAULT_LEADER_CLASS = ClassType::LAUNCHER;


void HubGame::Init(Server* server_, const ClientLocalMapping* plidMap_)
{
	plidMap = plidMap_;
	replication.Init(server_);
	replication.plidMap = plidMap_;
	world.Init(&replication);

	matchmaker = &Matchmaker();

	playerActorUID.fill(ActorUID::INVALID);

	playerMap.fill(playerList.end());

	socialLimits.maxFriends = Config().ServiceRuleMaxFriendCount;
	socialLimits.maxBlocks = Config().ServiceRuleMaxBlockCount;
	socialLimits.maxPendingRequests = Config().FriendRequestMaxPending;
	friendStateIntervalSec = Config().ServiceRuleCommunityChangeStateIntervalMS / 1000;
	mailCapacity = Config().DefaultMailCapacity;
	mailExpireSec = (i64)Config().MailExpireDays * 24 * 3600;
	mailSweepIntervalSec = Config().MailExpirySweepSec;
	guildSweepIntervalSec = Config().GuildDissolutionSweepSec;
	ASSERT(guildSweepIntervalSec > 0);
	eastl::vector<GuildRow> loadedGuilds;
	GetGameStore().TakeLoadedGuilds(&loadedGuilds);
	guilds.Load(&loadedGuilds);
	foreach(g, guilds.guilds) {
		foreach_const(it, g->skills) {
			ASSERT_MSG(GetGuildRules().FindSkillLevel(it->type, it->level), "a stored guild skill is not in Guild.xml");
		}
		GetGuildRules().RefreshSkillEffects(&*g);
	}
	LOG("HubGame :: guild registry holds %d guild(s)", (i32)guilds.guilds.size());
	InitGuildRankSeasons((i64)time(nullptr));

	LoadMap();
}

void HubGame::Update(Time localTime_)
{
	ProfileFunction();

	localTime = localTime_;
	GetGameStore().RunFinishedTasks();
	const i64 now = (i64)time(nullptr);
	PruneSocialEvents(now);
	RunPendingKicks(now);
	if(now >= nextMailSweepAt) {
		SweepExpiredMail(now);
		nextMailSweepAt = now + mailSweepIntervalSec;
	}
	if(now >= nextGuildSweepAt) {
		SweepGuildDissolutions(now);
		SweepGuildApplications(now);
		SweepGuildSkills(now);
		SweepGuildRankSeasons(now);
		nextGuildSweepAt = now + guildSweepIntervalSec;
	}
	world.Update(localTime);
	replication.FrameEnd();
}

ErrorType HubGame::JukeboxQueueSong(i32 userID, SongID songID)
{
	ASSERT(playerAccountData[userID]);
	const ClientHandle clientHd = playerMap[userID]->clientHd;

	WorldHub::ActorJukebox& jukebox = world.jukebox;
	ASSERT(jukebox.UID != ActorUID::INVALID);

	const GameXmlContent::Song* xmlSong = GetGameXmlContent().FindJukeboxSongByID(songID);
	if(!xmlSong) {
		WARN("[client%x] HubGame :: jukebox song %d is unknown", (u32)clientHd, (i32)songID);
		return ErrorType::JUKEBOX_NOT_IN_TOWN;
	}

	if(jukebox.queue.full()) return ErrorType::JUKEBOX_QUEUE_FULL;

	const WideString& nick = playerAccountData[userID]->nickname;
	bool found = jukebox.currentSong.requesterNick.compare(nick) == 0;
	if(!found) {
		foreach(it, jukebox.queue) {
			if(it->requesterNick.compare(nick) == 0) {
				found = true;
				break;
			}
		}
	}
	if(found) return ErrorType::JUKEBOX_ALREADY_ENQUEUED;

	WorldHub::ActorJukebox::Song song;
	song.requesterNick = nick;
	song.songID = songID;
	song.lengthInSec = xmlSong->length;
	jukebox.queue.push_back(song);
	return ErrorType::SUCCESS;
}

void HubGame::DevJukeboxQueueSong(i32 userID, SongID songID)
{
	const ClientHandle clientHd = playerMap[userID]->clientHd;
	const ErrorType result = JukeboxQueueSong(userID, songID);
	switch(result) {
		case ErrorType::SUCCESS: break;
		case ErrorType::JUKEBOX_QUEUE_FULL: SendDbgMsg(clientHd, L"Jukebox queue is full"); break;
		case ErrorType::JUKEBOX_ALREADY_ENQUEUED: SendDbgMsg(clientHd, L"Song reservation is limited to 1 per player"); break;
		default: SendDbgMsg(clientHd, LFMT(L"ERROR: Jukebox song not found (%d)", songID)); break;
	}
}

bool HubGame::LoadMap()
{
	const GameXmlContent& content = GetGameXmlContent();

	foreach(it, content.mapLobby.creatures) {
		// don't spawn "spawn points"
		if(it->IsSpawnPoint()) {
			mapSpawnPoints.push_back(SpawnPoint{ it->pos, it->rot });
			continue;
		}

		if(it->docID == CreatureIndex::Jukebox || it->docID == CreatureIndex::HalloweenJukebox) {
			WorldHub::ActorJukebox& actor = world.SpawnJukeboxActor(it->docID, it->localID, it->pos, it->rot);
			actor.spawnAnim = it->spawnAnim;
			actor.wanderDist = it->wanderDist;
			actor.tagID = it->tagID;
			actor.ownerID = it->ownerID;
			actor.dirToNearPC = it->dirToNearPC;
			actor.actionState = it->actionState;
			actor.faction = (i32)it->faction;
			actor.type = it->entityType;
			actor.seed = (i32)RandUint();
		}
		else {
			WorldHub::ActorNpc& actor = world.SpawnNpcActor(it->docID, it->localID);
			actor.pos = it->pos;
			actor.dir = it->rot;
			actor.spawnAnim = it->spawnAnim;
			actor.wanderDist = it->wanderDist;
			actor.tagID = it->tagID;
			actor.ownerID = it->ownerID;
			actor.dirToNearPC = it->dirToNearPC;
			actor.actionState = it->actionState;
			actor.faction = (i32)it->faction;
			actor.type = it->entityType;
			actor.seed = (i32)RandUint();
		}

	}

	return true;
}

void HubGame::OnPlayerConnect(ClientHandle clientHd, Account* accountData)
{
	const i32 userID = plidMap->Get(clientHd);
	playerAccountData[userID] = accountData;
	auto previous = accountClientHandleMap.find(accountData->UID);
	if(previous != accountClientHandleMap.end()) {
		WARN("[client%x] HubGame :: account %u was still mapped to client %x, remapped", (u32)clientHd, (u32)accountData->UID, (u32)previous->second);
		previous->second = clientHd;
	}
	else {
		accountClientHandleMap.emplace(accountData->UID, clientHd);
	}

	playerList.push_back(Player(clientHd));
	playerMap[userID] = --playerList.end();

	ReplaySocialEvents(*accountData);
	CompleteNicknameChange(clientHd, *accountData);
	RollComradeDay(&accountData->profile, HubServerDay((i64)time(nullptr)));
	SocialWire social;
	BuildSocialWire(accountData->profile, &social);
	const GuildLoginWire guild = GuildOnConnect(*accountData);
	replication.SendAccountDataLobby(clientHd, *accountData, social, guild);

	replication.OnPlayerConnect(clientHd);
	FriendsOnConnect(clientHd, *accountData);
	SendRecommendedFriends(clientHd);
	GuildAfterConnect(*accountData);

	LOG("[client%x] HubGame :: account %llu connected (%ls)", clientHd, (u64)accountData->UID, accountData->nickname.data());
	if(TakeAccountReturningFromGame(accountData->nickname)) {
		LOG("[client%x] HubGame :: back from a game, loading the lobby", clientHd);
		replication.SendLoadLobby(clientHd, (MapIndex)Config().LobbyMap, AchievementScoreOf(accountData->profile));
	}
}

void HubGame::OnPlayerDisconnect(ClientHandle clientHd)
{
	const i32 userID = plidMap->Get(clientHd);
	LOG("[client%x] GameHub :: OnClientDisconnect :: actorUID=%u", clientHd, (u32)playerActorUID[userID]);

	// we can disconnect before spawning, so test if we have an actor associated
	if(playerActorUID[userID] != ActorUID::INVALID) {
		world.DestroyPlayerActor(playerActorUID[userID]);
	}
	playerActorUID[userID] = ActorUID::INVALID;

	if(playerMap[userID] != playerList.end()) {
		playerList.erase(playerMap[userID]);
	}
	playerMap[userID] = playerList.end();

	Account* account = playerAccountData[userID];
	auto mapped = accountClientHandleMap.find(account->UID);
	if(mapped != accountClientHandleMap.end() && mapped->second == clientHd) {
		accountClientHandleMap.erase(mapped);
		FriendsOnDisconnect(*account);
		GuildOnDisconnect(*account);
	}
	playerAccountData[userID] = nullptr;

	replication.OnClientDisconnect(clientHd);
}

void HubGame::OnPlayerGetCharacterInfo(ClientHandle clientHd, ActorUID actorUID)
{
	const i32 userID = plidMap->Get(clientHd);

	const WorldHub::ActorPlayer* actor = world.FindPlayerActor(actorUID);
	ASSERT(actor->clientHd == clientHd);
	replication.SendCharacterInfo(clientHd, actor->UID, actor->docID, actor->classType, 100, 100);

}

void HubGame::OnPlayerUpdatePosition(ClientHandle clientHd, ActorUID characterActorUID, const vec3& pos, const vec3& dir, const vec3& eye, f32 rotate, f32 speed, ActionStateID state, i32 actionID)
{
	const i32 userID = plidMap->Get(clientHd);

	// NOTE: the client is not aware that we spawned a new actor for them yet, we ignore this packet
	// LordSk (30/08/2020)
	if(playerActorUID[userID] != characterActorUID) {
		WARN("Client sent an invalid characterID (userID=0x%08x characterID=0x%08x)", userID, (u32)characterActorUID);
		return;
	}

	WorldHub::ActorPlayer* actor = world.FindPlayerActor(playerActorUID[userID]);
	ASSERT(actor);

	// TODO: check for movement hacking
	actor->pos = pos;
	actor->dir = dir;
	actor->eye = eye;
	actor->rotate = rotate;
	actor->speed = speed;
}

void HubGame::OnPlayerChatMessage(ClientHandle clientHd, i32 chatType, const wchar* msg, i32 msgLen)
{
	// command
	if(ParseChatCommand(clientHd, msg, msgLen)) {
		return; // we're done here
	}

	// TODO: chat types
	// TODO: Actual chat system

	if(chatType == (i32)EChatType::GUILD) {
		OnPlayerGuildChat(clientHd, msg, msgLen);
		return;
	}

	const i32 userID = plidMap->Get(clientHd);
	ASSERT(playerAccountData[userID]);
	const Account& sender = *playerAccountData[userID];
	replication.SendChatMessageToAll(sender.nickname.data(), (u8)sender.profile.staffType, chatType, msg, msgLen);
}


void HubGame::OnPlayerChatWhisper(ClientHandle clientHd, const wchar* destNick, const wchar* msg)
{
	const i32 userID = plidMap->Get(clientHd);

	ASSERT(playerAccountData[userID]);

	i32 destClientID = -1;
	for(int i = 0; i < playerAccountData.size(); i++) {
		if(playerAccountData[i]) {
			if(playerAccountData[i]->nickname.compare(destNick) == 0) {
				destClientID = i;
				break;
			}
		}
	}

	if(destClientID == -1) {
		replication.SendChatWhisperConfirmToClient(clientHd, destNick, msg, ErrorType::WHISPER_SEND_NOT_FOUND);
		return;
	}

	if(playerAccountData[destClientID]->profile.IsBlocking(playerAccountData[userID]->UID)) {
		replication.SendChatWhisperConfirmToClient(clientHd, destNick, msg, ErrorType::WHISPER_SEND_BLOCKED);
		return;
	}

	replication.SendChatWhisperConfirmToClient(clientHd, destNick, msg, ErrorType::SUCCESS);
	replication.SendChatWhisperToClient(playerMap[destClientID]->clientHd, playerAccountData[userID]->nickname.data(), (u8)playerAccountData[userID]->profile.staffType, msg);
}

void HubGame::OnPlayerGmCommand(ClientHandle clientHd, const wchar* text, i32 len)
{
	const i32 userID = plidMap->Get(clientHd);
	ASSERT(playerAccountData[userID]);
	const Account& account = *playerAccountData[userID];

	GmCommand cmd;
	const bool parsed = ParseGmCommand(text, len, &cmd);
	if(parsed && cmd.name == L"recpacket") return; // sent by ordinary clients in record mode, not a GM action

	if(account.profile.staffType == STAFF_TYPE_NONE) {
		LOG("[client%x] GM :: %ls is not staff, refused '%ls'", (u32)clientHd, account.nickname.data(), text);
		SendDbgMsg(clientHd, L"GM commands need a GM or NC account.");
		return;
	}
	LOG("[client%x] GM :: %ls (staff %d) runs '%ls'", (u32)clientHd, account.nickname.data(), account.profile.staffType, text);

	const WideString forceRename = L"#forcerename";
	if(len > (i32)forceRename.size() && EA::StdC::Strncmp(text, forceRename.data(), forceRename.size()) == 0 && text[forceRename.size()] == L' ') {
		const wchar* target = text + forceRename.size() + 1;
		ForceNicknameChange(clientHd, target, (i32)EA::StdC::Strlen(target));
		return;
	}

	if(!parsed) {
		SendDbgMsg(clientHd, L"Usage: #<command> <number>... Type #help for the list.");
		return;
	}
	if(cmd.name == L"help") {
		SendDbgMsg(clientHd, GmCommandHelpText());
		SendDbgMsg(clientHd, GmCommandHubHelpText());
	}
	else if(cmd.name == L"status" || cmd.name == L"removestatus" || cmd.name == L"ai.exclude" || cmd.name == L"setstageskill") {
		SendDbgMsg(clientHd, LFMT(L"#%ls only works in a match.", cmd.name.data()));
	}
	else if(cmd.name == L"missiongo" || cmd.name == L"missionend") {
		SendDbgMsg(clientHd, LFMT(L"#%ls: PvE missions are not served yet.", cmd.name.data()));
	}
	else if(cmd.name == L"exp" || cmd.name == L"setlevel") {
		RunLevelGmCommand(clientHd, cmd);
	}
	else if(cmd.name == L"guild") {
		RunGuildGmCommand(clientHd, cmd);
	}
	else if(cmd.name == L"title" || cmd.name == L"badge") {
		RunTitleGmCommand(clientHd, cmd);
	}
	else if(cmd.name == L"comrade") {
		RunSocialGmCommand(clientHd, cmd);
	}
	else if(cmd.name == L"uselua") {
		SendDbgMsg(clientHd, L"#uselua: this server has no Lua scripting.");
	}
	else {
		SendDbgMsg(clientHd, LFMT(L"Unknown GM command #%ls. Type #help for the list.", cmd.name.data()));
	}
}

void HubGame::OnPlayerEnterCity(ClientHandle clientHd)
{
	const i32 userID = plidMap->Get(clientHd);
	if(playerActorUID[userID] != ActorUID::INVALID || !playerAccountData[userID]) return;

	const GameXmlContent& content = GetGameXmlContent();
	const PlayerProfile& profile = playerAccountData[userID]->profile;
	ClassType classType = profile.leaderClass;
	SkinIndex skin = profile.leaderSkin;
	if(content.masterClassTypeMap.find(classType) == content.masterClassTypeMap.end() || !profile.FindMaster(classType) || !profile.OwnsSkin(classType, skin)) {
		WARN("[client%x] HubGame :: stored leader (class=%d skin=%d) is not a known owned master, spawning class %d", (u32)clientHd, (i32)classType, (i32)skin, (i32)DEFAULT_LEADER_CLASS);
		classType = DEFAULT_LEADER_CLASS;
		skin = SkinIndex::DEFAULT;
	}

	LOG("[client%x] HubGame :: entered the city without a leader character, spawning the stored one (class=%d skin=%d)", (u32)clientHd, (i32)classType, (i32)skin);
	SpawnLeader(clientHd, classType, skin);

	const WideString& statusMessage = profile.statusMessage;
	if(!statusMessage.empty()) {
		replication.SendCommunityStatusMessage(clientHd, playerAccountData[userID]->nickname.data(), statusMessage.data(), (i32)statusMessage.size());
	}
}

void HubGame::OnPlayerSetLeaderCharacter(ClientHandle clientHd, LocalActorID characterID, SkinIndex skinIndex)
{
	const i32 userID = plidMap->Get(clientHd);
	Account* account = playerAccountData[userID];
	ASSERT(account);
	PlayerProfile& profile = account->profile;

	if(playerActorUID[userID] == ActorUID::INVALID) {
		OnPlayerEnterCity(clientHd);
		return;
	}

	const ClassType classType = (ClassType)((i64)(u32)characterID - (i64)LocalActorID::FIRST_SELF_MASTER);
	const GameXmlContent& content = GetGameXmlContent();
	const bool known = content.masterClassTypeMap.find(classType) != content.masterClassTypeMap.end();
	ProfileMaster* master = profile.FindMaster(classType);

	if(!known || !master || !profile.OwnsSkin(classType, skinIndex)) {
		WARN("[client%x] HubGame :: set leader refused (account=%u characterID=%u skinIndex=%d known=%d ownedMaster=%d)", (u32)clientHd, (u32)account->UID, (u32)characterID, (i32)skinIndex, known, master != nullptr);
		replication.SendSetLeaderRefused(clientHd, ErrorType::SET_LEADER_INVALID, profile.leaderClass, profile.leaderSkin);
		return;
	}

	const bool classChanged = profile.leaderClass != classType;
	profile.leaderClass = classType;
	profile.leaderSkin = skinIndex;
	master->skinIndex = skinIndex;

	if(account->profileStored) {
		const AccountUID accountUID = account->UID;
		GetGameStore().QueueWrite("SetLeader", [accountUID, classType, skinIndex](GameStoreBackend& b) {
			return b.SetLeader(accountUID, classType, skinIndex);
		});
	}

	SpawnLeader(clientHd, classType, skinIndex);
	if(classChanged) {
		GuildOnLeaderChange(*account);
		FriendsOnLeaderChange(*account);
	}
}

void HubGame::OnPlayerSaveSettings(ClientHandle clientHd, u8 settingType, const u8* data, i32 size)
{
	const i32 userID = plidMap->Get(clientHd);
	Account* account = playerAccountData[userID];
	ASSERT(account);

	const SettingsSaveCheck check = PlayerProfile::CheckSettingsSave(settingType, size);
	if(check != SettingsSaveCheck::OK) {
		WARN("[client%x] HubGame :: settings save refused (account=%u settingType=%u size=%d check=%d)", (u32)clientHd, (u32)account->UID, settingType, size, (i32)check);
		return;
	}

	account->profile.SetSettings(settingType, data, size);
	LOG("[client%x] HubGame :: settings saved (account=%u settingType=%u size=%d stored=%d)", (u32)clientHd, (u32)account->UID, settingType, size, account->profileStored);

	if(account->profileStored) {
		const AccountUID accountUID = account->UID;
		eastl::vector<u8> blob(data, data + size);
		const i64 now = (i64)time(nullptr);
		GetGameStore().QueueWrite("SaveSettings", [accountUID, settingType, blob, now](GameStoreBackend& b) {
			return b.SaveSettings(accountUID, settingType, blob.data(), (i32)blob.size(), now);
		});
	}
}

void HubGame::OnPlayerCommunityStatusMessage(ClientHandle clientHd, const wchar* msg, i32 len)
{
	const i32 userID = plidMap->Get(clientHd);
	Account* account = playerAccountData[userID];
	ASSERT(account);

	const i64 now = (i64)time(nullptr);
	const ErrorType result = account->profile.CheckStatusMessage(len, now);
	if(result != ErrorType::SUCCESS) {
		WARN("[client%x] HubGame :: status message refused (account=%u len=%d result=%u)", (u32)clientHd, (u32)account->UID, len, (u32)result);
		replication.SendCommunityStatusMessageResult(clientHd, result);
		return;
	}

	account->profile.SetStatusMessage(msg, len, now);

	if(account->profileStored) {
		const AccountUID accountUID = account->UID;
		const WideString text = account->profile.statusMessage;
		GetGameStore().QueueWrite("SetStatusMessage", [accountUID, text, now](GameStoreBackend& b) {
			return b.SetStatusMessage(accountUID, text.data(), (i32)text.size(), now);
		});
	}

	replication.SendCommunityStatusMessageResult(clientHd, ErrorType::SUCCESS);
	replication.SendCommunityStatusMessage(clientHd, account->nickname.data(), account->profile.statusMessage.data(), (i32)account->profile.statusMessage.size());
	BroadcastStatusMessage(*account);
}

static ProfileItem RemovedNotice(const ProfileItem& item)
{
	ProfileItem notice = item;
	notice.count = 0;
	return notice;
}

void HubGame::OnPlayerItemDelete(ClientHandle clientHd, InvenType invenType, ItemUID uid, u32 count)
{
	const i32 userID = plidMap->Get(clientHd);
	Account* account = playerAccountData[userID];
	ASSERT(account);
	PlayerProfile& profile = account->profile;

	const ProfileItem* item = profile.FindItem(uid);
	ItemCheck check = ItemCheck::OK;
	if(!item || item->invenType != invenType) check = ItemCheck::NOT_FOUND;
	else if(count > (u32)INT32_MAX) check = ItemCheck::BAD_COUNT;
	else check = profile.CheckRemoveItem(uid, (i32)count);
	if(check != ItemCheck::OK) {
		WARN("[client%x] HubGame :: item delete refused (account=%u invenType=%d uid=0x%08x count=%u check=%d)", (u32)clientHd, (u32)account->UID, (i32)invenType, (u32)uid, count, (i32)check);
		replication.SendItemDeleteResult(clientHd, invenType, ErrorType::INVENTORY_NOT_FOUND);
		return;
	}

	const ProfileItem before = *profile.FindItem(uid);
	profile.RemoveItem(uid, (i32)count);
	const ProfileItem* left = profile.FindItem(uid);
	const ProfileItem notice = left ? *left : RemovedNotice(before);
	LOG("[client%x] HubGame :: item deleted (account=%u uid=0x%08x doc=%u count=%u left=%d)", (u32)clientHd, (u32)account->UID, (u32)uid, (u32)before.docIndex, count, notice.count);

	if(account->profileStored) {
		const AccountUID accountUID = account->UID;
		LedgerNote note;
		note.reason = AssetChangeReason::UNKNOWN;
		note.docIndex = before.docIndex;
		note.quantity = (i32)count;
		note.at = (i64)time(nullptr);
		GetGameStore().QueueWrite("RemoveItem", [accountUID, uid, count, note](GameStoreBackend& b) {
			return b.RemoveItem(accountUID, uid, (i32)count, note);
		});
	}

	replication.SendItemDeleteResult(clientHd, invenType, ErrorType::SUCCESS);
	replication.SendItemNotices(clientHd, &notice, 1);
}

void HubGame::OnPlayerWarehouseItemChange(ClientHandle clientHd, ItemUID uid, i32 srcInvenType, i32 dstInvenType, u32 dstSlot, i32 count)
{
	const i32 userID = plidMap->Get(clientHd);
	Account* account = playerAccountData[userID];
	ASSERT(account);
	PlayerProfile& profile = account->profile;

	const ProfileItem* item = profile.FindItem(uid);
	const bool knownTypes = (srcInvenType == (i32)InvenType::INVENTORY || srcInvenType == (i32)InvenType::WAREHOUSE) &&
		(dstInvenType == (i32)InvenType::INVENTORY || dstInvenType == (i32)InvenType::WAREHOUSE);

	InvenType invenType = (InvenType)dstInvenType;
	i32 slot = (i32)dstSlot;
	ItemCheck check = ItemCheck::OK;
	if(!item || !knownTypes || (i32)item->invenType != srcInvenType) check = ItemCheck::NOT_FOUND;
	else if(count <= 0 || count > item->count) check = ItemCheck::BAD_COUNT;
	else if(invenType == InvenType::WAREHOUSE && dstSlot == 0xFFFFFFFF) {
		if(!profile.FindFreeSlot(CONTAINER_WAREHOUSE, &invenType, &slot)) check = ItemCheck::NO_FREE_SLOT;
	}
	else if(invenType == InvenType::INVENTORY && dstSlot == 0) {
		const ItemInfo* info = GetGameXmlContent().itemCatalogue.FindItem(item->docIndex);
		if(!info || info->inventoryTab < 0) check = ItemCheck::NOT_FOUND;
		else if(!profile.FindFreeSlot(info->inventoryTab, &invenType, &slot)) check = ItemCheck::NO_FREE_SLOT;
	}
	else if(dstSlot > (u32)INT32_MAX) check = ItemCheck::BAD_SLOT;

	if(check == ItemCheck::OK && item->invenType == InvenType::WAREHOUSE && invenType == InvenType::WAREHOUSE && dstSlot != 0xFFFFFFFF) {
		const ProfileItem* occupant = profile.ItemAt(invenType, slot);
		if(occupant && occupant != item) {
			WarehouseDropOnItem(clientHd, account, uid, occupant->uid, count);
			return;
		}
	}
	if(check == ItemCheck::OK) check = profile.CheckMoveItem(uid, invenType, slot);

	const bool split = check == ItemCheck::OK && count < item->count;
	ProfileItem splitItem;
	if(split) {
		splitItem = *item;
		splitItem.uid = GetGameStore().AllocateItemUID();
		splitItem.invenType = invenType;
		splitItem.slot = slot;
		splitItem.count = count;
		check = profile.CheckAddItem(splitItem);
	}

	if(check != ItemCheck::OK) {
		WARN("[client%x] HubGame :: item move refused (account=%u uid=0x%08x src=%d dst=%d dstSlot=%u count=%d check=%d)", (u32)clientHd, (u32)account->UID, (u32)uid, srcInvenType, dstInvenType, dstSlot, count, (i32)check);
		const ErrorType error = check == ItemCheck::NOT_FOUND ? ErrorType::INVENTORY_NOT_FOUND : ErrorType::INVENFULL;
		replication.SendWarehouseItemChangeResult(clientHd, uid, srcInvenType, dstInvenType, dstSlot, error);
		return;
	}

	const ProfileItem before = *item;
	LedgerNote note;
	note.reason = AssetChangeReason::UNKNOWN;
	note.docIndex = before.docIndex;
	note.quantity = count;
	note.at = (i64)time(nullptr);
	const AccountUID accountUID = account->UID;

	eastl::fixed_vector<ProfileItem,2,false> notices;
	if(split) {
		profile.RemoveItem(uid, count);
		profile.AddItem(splitItem);
		notices.push_back(*profile.FindItem(uid));
		notices.push_back(splitItem);
		LOG("[client%x] HubGame :: item split (account=%u uid=0x%08x doc=%u %d slot %d -> %d slot %d, new uid=0x%08x count=%d left=%d)", (u32)clientHd, (u32)account->UID, (u32)uid, (u32)before.docIndex, srcInvenType, before.slot, (i32)invenType, slot, (u32)splitItem.uid, count, notices[0].count);

		if(account->profileStored) {
			GetGameStore().QueueWrite("SplitItem", [accountUID, uid, count, splitItem, note](GameStoreBackend& b) {
				return b.RemoveItem(accountUID, uid, count, note) && b.AddItem(accountUID, splitItem, note);
			});
		}
	}
	else {
		profile.MoveItem(uid, invenType, slot);
		if(before.invenType != invenType) notices.push_back(RemovedNotice(before));
		notices.push_back(*profile.FindItem(uid));
		LOG("[client%x] HubGame :: item moved (account=%u uid=0x%08x doc=%u %d slot %d -> %d slot %d)", (u32)clientHd, (u32)account->UID, (u32)uid, (u32)before.docIndex, srcInvenType, before.slot, (i32)invenType, slot);

		if(account->profileStored) {
			GetGameStore().QueueWrite("MoveItem", [accountUID, uid, invenType, slot, note](GameStoreBackend& b) {
				return b.MoveItem(accountUID, uid, invenType, slot, note);
			});
		}
	}

	replication.SendWarehouseItemChangeResult(clientHd, uid, srcInvenType, (i32)invenType, (u32)slot, ErrorType::SUCCESS);
	replication.SendItemNotices(clientHd, notices.data(), (i32)notices.size());
}

void HubGame::WarehouseDropOnItem(ClientHandle clientHd, Account* account, ItemUID uid, ItemUID occupantUID, i32 count)
{
	PlayerProfile& profile = account->profile;
	const ProfileItem before = *profile.FindItem(uid);
	const ProfileItem occupant = *profile.FindItem(occupantUID);
	const ItemInfo* info = GetGameXmlContent().itemCatalogue.FindItem(before.docIndex);

	const bool stackable = info && info->maxStack > 1 && occupant.docIndex == before.docIndex &&
		before.properties.empty() && occupant.properties.empty() && before.lifeEndUTC == 0 && occupant.lifeEndUTC == 0;
	const i32 moved = stackable ? eastl::min(count, info->maxStack - occupant.count) : 0;
	if(moved <= 0 && count != before.count) {
		WARN("[client%x] HubGame :: warehouse drop refused (account=%u uid=0x%08x onto uid=0x%08x count=%d of %d)", (u32)clientHd, (u32)account->UID, (u32)uid, (u32)occupantUID, count, before.count);
		replication.SendWarehouseItemChangeResult(clientHd, uid, (i32)InvenType::WAREHOUSE, (i32)InvenType::WAREHOUSE, (u32)occupant.slot, ErrorType::INVENFULL);
		return;
	}

	const AccountUID accountUID = account->UID;
	LedgerNote note;
	note.reason = AssetChangeReason::UNKNOWN;
	note.docIndex = before.docIndex;
	note.at = (i64)time(nullptr);

	ProfileItem notices[2];
	if(moved > 0) {
		profile.RemoveItem(uid, moved);
		profile.GrowItem(occupantUID, moved);
		const ProfileItem* left = profile.FindItem(uid);
		notices[0] = left ? *left : RemovedNotice(before);
		notices[1] = *profile.FindItem(occupantUID);
		note.quantity = moved;
		LOG("[client%x] HubGame :: warehouse items merged (account=%u doc=%u src=0x%08x left=%d dst=0x%08x now=%d)", (u32)clientHd, (u32)account->UID, (u32)before.docIndex, (u32)uid, notices[0].count, (u32)occupantUID, notices[1].count);
		if(account->profileStored) {
			GetGameStore().QueueWrite("MergeItems", [accountUID, uid, occupantUID, moved, note](GameStoreBackend& b) {
				return b.MergeItems(accountUID, uid, occupantUID, moved, note);
			});
		}
	}
	else {
		profile.SwapItems(uid, occupantUID);
		notices[0] = *profile.FindItem(uid);
		notices[1] = *profile.FindItem(occupantUID);
		note.quantity = before.count;
		LOG("[client%x] HubGame :: warehouse items swapped (account=%u uid=0x%08x slot %d <-> uid=0x%08x slot %d)", (u32)clientHd, (u32)account->UID, (u32)uid, before.slot, (u32)occupantUID, occupant.slot);
		if(account->profileStored) {
			GetGameStore().QueueWrite("SwapItems", [accountUID, uid, occupantUID, note](GameStoreBackend& b) {
				return b.SwapItems(accountUID, uid, occupantUID, note);
			});
		}
	}

	replication.SendWarehouseItemChangeResult(clientHd, uid, (i32)InvenType::WAREHOUSE, (i32)InvenType::WAREHOUSE, (u32)occupant.slot, ErrorType::SUCCESS);
	replication.SendItemNotices(clientHd, notices, 2);
}

void HubGame::OnPlayerInventoryExpand(ClientHandle clientHd, u32 invenTab)
{
	const i32 userID = plidMap->Get(clientHd);
	Account* account = playerAccountData[userID];
	ASSERT(account);
	PlayerProfile& profile = account->profile;

	if(invenTab < 1 || invenTab > INVENTORY_TABS) {
		WARN("[client%x] HubGame :: inventory expand refused (account=%u invenTab=%u is not a tab)", (u32)clientHd, (u32)account->UID, invenTab);
		replication.SendInventoryExpandResult(clientHd, ErrorType::INVENTORY_EXPAND_UNKNOWN, invenTab, 0);
		return;
	}

	const i32 container = (i32)invenTab - 1;
	const i32 lines = profile.lines[container];
	if(lines >= ContainerMaxLines(container)) {
		WARN("[client%x] HubGame :: inventory expand refused (account=%u invenTab=%u lines=%d is full)", (u32)clientHd, (u32)account->UID, invenTab, lines);
		replication.SendInventoryExpandResult(clientHd, ErrorType::INVENTORY_EXPAND_ALREADY_FULL, invenTab, lines);
		return;
	}

	const eastl::fixed_vector<i32,16>& goldPrices = Config().servicePriceInvenUnlockGold;
	const eastl::fixed_vector<i32,16>& ccoinPrices = Config().servicePriceInvenUnlockCCoin;
	const i32 step = eastl::max(lines - Config().serviceRuleDefaultLineCount[container] + 1, 1);
	const bool payGold = step <= (i32)goldPrices.size();
	const i32 ccoinStep = step - (i32)goldPrices.size();
	if(!payGold && ccoinStep > (i32)ccoinPrices.size()) {
		WARN("[client%x] HubGame :: inventory expand refused (account=%u invenTab=%u lines=%d step=%d has no price)", (u32)clientHd, (u32)account->UID, invenTab, lines, step);
		replication.SendInventoryExpandResult(clientHd, ErrorType::INVENTORY_EXPAND_UNKNOWN, invenTab, lines);
		return;
	}

	const Currency currency = payGold ? Currency::GOLD : Currency::CCOIN;
	const i64 price = payGold ? goldPrices[step - 1] : ccoinPrices[ccoinStep - 1];
	if(!profile.CanSpend(currency, price)) {
		WARN("[client%x] HubGame :: inventory expand refused (account=%u invenTab=%u step=%d price=%lld gold=%lld ccoin=%lld)", (u32)clientHd, (u32)account->UID, invenTab, step, (long long)price, (long long)profile.gold, (long long)profile.ccoin);
		replication.SendInventoryExpandResult(clientHd, payGold ? ErrorType::INVENTORY_EXPAND_NOT_ENOUGH_RON : ErrorType::INVENTORY_EXPAND_NOT_ENOUGH_C_COIN, invenTab, lines);
		return;
	}

	profile.Spend(currency, price);
	const i32 newLines = lines + 1;
	profile.lines[container] = newLines;
	LOG("[client%x] HubGame :: inventory expanded (account=%u invenTab=%u lines=%d step=%d price=%lld %s gold=%lld ccoin=%lld)", (u32)clientHd, (u32)account->UID, invenTab, newLines, step, (long long)price, payGold ? "gold" : "ccoin", (long long)profile.gold, (long long)profile.ccoin);

	if(account->profileStored) {
		const AccountUID accountUID = account->UID;
		LedgerNote note;
		note.reason = AssetChangeReason::INVENTORY_EXPAND;
		note.docIndex = (ItemDocIndex)0;
		note.quantity = 1;
		note.at = (i64)time(nullptr);
		GetGameStore().QueueWrite("InventoryExpand", [accountUID, currency, price, note, container, newLines](GameStoreBackend& b) {
			return b.SpendCurrency(accountUID, currency, price, note) && b.SetInventoryLines(accountUID, container, newLines);
		});
	}

	replication.SendInventoryExpandResult(clientHd, ErrorType::SUCCESS, invenTab, newLines);
	if(payGold) replication.SendMoney(clientHd, profile.gold, AssetChangeReason::INVENTORY_EXPAND);
	else replication.SendCCoin(clientHd, profile.ccoin, AssetChangeReason::INVENTORY_EXPAND);
}

void HubGame::OnPlayerRequestShopItemList(ClientHandle clientHd, u32 creatureDocIndex)
{
	const ItemCatalogue& catalogue = GetGameXmlContent().itemCatalogue;
	const i32 shopID = catalogue.NpcShop(creatureDocIndex);
	if(shopID == 0) {
		LOG("[client%x] HubGame :: creature %u has no shop, nothing sent", (u32)clientHd, creatureDocIndex);
		return;
	}

	const ShopInfo* shop = catalogue.FindShop(shopID);
	ASSERT(shop);
	LOG("[client%x] HubGame :: shop %d list sent for creature %u (%d items)", (u32)clientHd, shopID, creatureDocIndex, (i32)shop->items.size());
	replication.SendShopItemList(clientHd, *shop, catalogue);
}

i32 HubGame::ShopOfNpcActor(ClientHandle clientHd, LocalActorID npcActorID)
{
	const ActorUID actorUID = replication.GetWorldActorUID(clientHd, npcActorID);
	if(actorUID == ActorUID::INVALID) return 0;
	const WorldHub::ActorNpc* npc = world.FindNpcActor(actorUID);
	if(!npc) return 0;
	return GetGameXmlContent().itemCatalogue.NpcShop((u32)npc->docID);
}

void HubGame::OnPlayerBuyShopItem(ClientHandle clientHd, LocalActorID npcActorID, ItemDocIndex docIndex, u32 count)
{
	const i32 userID = plidMap->Get(clientHd);
	Account* account = playerAccountData[userID];
	ASSERT(account);
	PlayerProfile& profile = account->profile;
	const i32 shopID = ShopOfNpcActor(clientHd, npcActorID);

	ShopBuyPlan plan;
	const ErrorType result = PlanShopBuy(GetGameXmlContent().itemCatalogue, profile, shopID, docIndex, count, GetGameStore().ItemUIDs(), &plan);
	if(result != ErrorType::SUCCESS) {
		WARN("[client%x] HubGame :: shop buy refused (account=%u npc=%u shop=%d doc=%u count=%u gold=%lld result=%u)", (u32)clientHd, (u32)account->UID, (u32)npcActorID, shopID, (u32)docIndex, count, (long long)profile.gold, (u32)result);
		replication.SendBuyShopItemResult(clientHd, result, docIndex);
		return;
	}

	ApplyShopBuy(&profile, plan);
	LOG("[client%x] HubGame :: shop buy (account=%u shop=%d doc=%u count=%d price=%lld gold=%lld rows=%d)", (u32)clientHd, (u32)account->UID, plan.shopID, (u32)docIndex, plan.count, (long long)plan.price, (long long)profile.gold, (i32)plan.items.size());

	if(account->profileStored) {
		const AccountUID accountUID = account->UID;
		const i64 at = (i64)time(nullptr);
		GetGameStore().QueueWrite("ShopBuy", [accountUID, plan, at](GameStoreBackend& b) {
			return WriteShopBuy(b, accountUID, plan, at);
		});
	}

	eastl::vector<ProfileItem> notices;
	ItemGrantNotices(profile, plan.items, plan.grown, &notices);
	replication.SendMoney(clientHd, profile.gold, AssetChangeReason::SHOP_BUY_ITEM);
	replication.SendItemUpdate(clientHd, notices.data(), (i32)notices.size(), 0);
	replication.SendBuyShopItemResult(clientHd, ErrorType::SUCCESS, docIndex);
}

void HubGame::OnPlayerInventoryRearrange(ClientHandle clientHd, u32 invenTab)
{
	const i32 userID = plidMap->Get(clientHd);
	Account* account = playerAccountData[userID];
	ASSERT(account);

	if(invenTab < 1 || invenTab > INVENTORY_TABS) {
		WARN("[client%x] HubGame :: inventory rearrange refused (account=%u invenTab=%u is not a tab)", (u32)clientHd, (u32)account->UID, invenTab);
		return;
	}
	RearrangeContainer(clientHd, account, (i32)invenTab - 1);
}

void HubGame::OnPlayerWarehouseRearrange(ClientHandle clientHd)
{
	const i32 userID = plidMap->Get(clientHd);
	Account* account = playerAccountData[userID];
	ASSERT(account);
	RearrangeContainer(clientHd, account, CONTAINER_WAREHOUSE);
}

void HubGame::RearrangeContainer(ClientHandle clientHd, Account* account, i32 container)
{
	eastl::vector<ItemArrangeStep> steps;
	eastl::vector<ProfileItem> moved;
	ArrangeItems(&account->profile, container, &steps, &moved);
	LOG("[client%x] HubGame :: items rearranged (account=%u container=%d moved=%d stored=%d)", (u32)clientHd, (u32)account->UID, container, (i32)moved.size(), account->profileStored);
	if(steps.empty()) return;

	if(account->profileStored) {
		const AccountUID accountUID = account->UID;
		const i64 at = (i64)time(nullptr);
		GetGameStore().QueueWrite("ArrangeItems", [accountUID, steps, at](GameStoreBackend& b) {
			return WriteItemArrange(b, accountUID, steps, at);
		});
	}
	replication.SendItemNotices(clientHd, moved.data(), (i32)moved.size());
}

void HubGame::OnPlayerItemChange(ClientHandle clientHd, ItemUID uid, u32 dstSlot)
{
	const i32 userID = plidMap->Get(clientHd);
	Account* account = playerAccountData[userID];
	ASSERT(account);
	PlayerProfile& profile = account->profile;

	const ProfileItem* item = profile.FindItem(uid);
	const ItemInfo* info = item ? GetGameXmlContent().itemCatalogue.FindItem(item->docIndex) : nullptr;
	ErrorType result = ErrorType::SUCCESS;
	const ProfileItem* occupant = nullptr;
	if(!item) result = ErrorType::INVENTORY_NOT_FOUND;
	else if(!info || dstSlot > (u32)INT32_MAX || (i32)dstSlot / INVENTORY_TAB_SLOT_BASE - 1 != info->inventoryTab) result = ErrorType::INVALID_DATA;
	else {
		occupant = profile.ItemAt(InvenType::INVENTORY, (i32)dstSlot);
		if(occupant == item) occupant = nullptr;
		if(occupant && item->invenType != InvenType::INVENTORY) result = ErrorType::INVALID_DATA;
		else if(!occupant && profile.CheckMoveItem(uid, InvenType::INVENTORY, (i32)dstSlot) != ItemCheck::OK) result = ErrorType::INVALID_DATA;
	}

	if(result != ErrorType::SUCCESS) {
		WARN("[client%x] HubGame :: item change refused (account=%u uid=0x%08x dstSlot=%u result=%u)", (u32)clientHd, (u32)account->UID, (u32)uid, dstSlot, (u32)result);
		replication.SendItemChangeResult(clientHd, uid, dstSlot, result);
		return;
	}

	const ProfileItem before = *item;
	const AccountUID accountUID = account->UID;
	LedgerNote note;
	note.reason = AssetChangeReason::UNKNOWN;
	note.docIndex = before.docIndex;
	note.quantity = before.count;
	note.at = (i64)time(nullptr);

	eastl::fixed_vector<ProfileItem,3,false> notices;
	if(occupant) {
		const ItemUID other = occupant->uid;
		profile.SwapItems(uid, other);
		notices.push_back(*profile.FindItem(uid));
		notices.push_back(*profile.FindItem(other));
		LOG("[client%x] HubGame :: items swapped (account=%u uid=0x%08x slot %d <-> uid=0x%08x slot %d)", (u32)clientHd, (u32)account->UID, (u32)uid, before.slot, (u32)other, (i32)dstSlot);
		if(account->profileStored) {
			GetGameStore().QueueWrite("SwapItems", [accountUID, uid, other, note](GameStoreBackend& b) {
				return b.SwapItems(accountUID, uid, other, note);
			});
		}
	}
	else {
		profile.MoveItem(uid, InvenType::INVENTORY, (i32)dstSlot);
		if(before.invenType != InvenType::INVENTORY) notices.push_back(RemovedNotice(before));
		notices.push_back(*profile.FindItem(uid));
		LOG("[client%x] HubGame :: item moved (account=%u uid=0x%08x doc=%u %d slot %d -> 0 slot %u)", (u32)clientHd, (u32)account->UID, (u32)uid, (u32)before.docIndex, (i32)before.invenType, before.slot, dstSlot);
		if(account->profileStored) {
			GetGameStore().QueueWrite("MoveItem", [accountUID, uid, dstSlot, note](GameStoreBackend& b) {
				return b.MoveItem(accountUID, uid, InvenType::INVENTORY, (i32)dstSlot, note);
			});
		}
	}

	replication.SendItemNotices(clientHd, notices.data(), (i32)notices.size());
	replication.SendItemChangeResult(clientHd, uid, dstSlot, ErrorType::SUCCESS);
}

void HubGame::OnPlayerItemMerge(ClientHandle clientHd, ItemUID srcUID, ItemUID dstUID, u32 remainder)
{
	const i32 userID = plidMap->Get(clientHd);
	Account* account = playerAccountData[userID];
	ASSERT(account);
	PlayerProfile& profile = account->profile;

	const ProfileItem* src = profile.FindItem(srcUID);
	const ProfileItem* dst = profile.FindItem(dstUID);
	const ItemInfo* info = dst ? GetGameXmlContent().itemCatalogue.FindItem(dst->docIndex) : nullptr;
	i32 moved = 0;
	ErrorType result = ErrorType::SUCCESS;
	if(!src || !dst || src == dst) result = ErrorType::INVENTORY_NOT_FOUND;
	else if(!info || src->docIndex != dst->docIndex || src->invenType != dst->invenType) result = ErrorType::INVALID_DATA;
	else {
		moved = eastl::min(src->count, info->maxStack - dst->count);
		if(moved <= 0) result = ErrorType::INVALID_DATA;
	}

	if(result != ErrorType::SUCCESS) {
		WARN("[client%x] HubGame :: item merge refused (account=%u src=0x%08x dst=0x%08x result=%u)", (u32)clientHd, (u32)account->UID, (u32)srcUID, (u32)dstUID, (u32)result);
		replication.SendItemMergeResult(clientHd, srcUID, 0, dstUID, 0, result);
		return;
	}

	const ProfileItem srcBefore = *src;
	profile.RemoveItem(srcUID, moved);
	profile.GrowItem(dstUID, moved);
	const ProfileItem* srcLeft = profile.FindItem(srcUID);
	const ProfileItem dstAfter = *profile.FindItem(dstUID);
	const i32 left = srcLeft ? srcLeft->count : 0;
	if((u32)left != remainder) {
		WARN("[client%x] HubGame :: item merge remainder differs (client=%u server=%d)", (u32)clientHd, remainder, left);
	}
	LOG("[client%x] HubGame :: items merged (account=%u doc=%u src=0x%08x left=%d dst=0x%08x now=%d)", (u32)clientHd, (u32)account->UID, (u32)dstAfter.docIndex, (u32)srcUID, left, (u32)dstUID, dstAfter.count);

	if(account->profileStored) {
		const AccountUID accountUID = account->UID;
		LedgerNote note;
		note.reason = AssetChangeReason::UNKNOWN;
		note.docIndex = dstAfter.docIndex;
		note.quantity = moved;
		note.at = (i64)time(nullptr);
		GetGameStore().QueueWrite("MergeItems", [accountUID, srcUID, dstUID, moved, note](GameStoreBackend& b) {
			return b.MergeItems(accountUID, srcUID, dstUID, moved, note);
		});
	}

	ProfileItem notices[2] = { srcLeft ? *srcLeft : RemovedNotice(srcBefore), dstAfter };
	replication.SendItemNotices(clientHd, notices, 2);
	replication.SendItemMergeResult(clientHd, srcUID, left, dstUID, dstAfter.count, ErrorType::SUCCESS);
}

void HubGame::OnPlayerWarehouseExpand(ClientHandle clientHd)
{
	const i32 userID = plidMap->Get(clientHd);
	Account* account = playerAccountData[userID];
	ASSERT(account);
	PlayerProfile& profile = account->profile;

	const i32 container = CONTAINER_WAREHOUSE;
	const i32 lines = profile.lines[container];
	if(lines >= ContainerMaxLines(container)) {
		WARN("[client%x] HubGame :: warehouse expand refused (account=%u lines=%d is full)", (u32)clientHd, (u32)account->UID, lines);
		replication.SendWarehouseExpandResult(clientHd, ErrorType::WAREHOUSE_EXPAND_ALREADY_FULL, lines);
		return;
	}

	const eastl::fixed_vector<i32,16>& prices = Config().servicePriceWarehouseUnlockCCoin;
	const i32 step = eastl::max(lines - Config().ServiceRuleWarehouseDefaultLineCount + 1, 1);
	if(step > (i32)prices.size()) {
		WARN("[client%x] HubGame :: warehouse expand refused (account=%u lines=%d step=%d has no price)", (u32)clientHd, (u32)account->UID, lines, step);
		replication.SendWarehouseExpandResult(clientHd, ErrorType::WAREHOUSE_EXPAND_UNKNOWN, lines);
		return;
	}

	const i64 price = prices[step - 1];
	if(!profile.CanSpend(Currency::CCOIN, price)) {
		WARN("[client%x] HubGame :: warehouse expand refused (account=%u step=%d price=%lld ccoin=%lld)", (u32)clientHd, (u32)account->UID, step, (long long)price, (long long)profile.ccoin);
		replication.SendWarehouseExpandResult(clientHd, ErrorType::WAREHOUSE_EXPAND_NOT_ENOUGH_C_COIN, lines);
		return;
	}

	profile.Spend(Currency::CCOIN, price);
	const i32 newLines = lines + 1;
	profile.lines[container] = newLines;
	LOG("[client%x] HubGame :: warehouse expanded (account=%u lines=%d step=%d price=%lld ccoin=%lld)", (u32)clientHd, (u32)account->UID, newLines, step, (long long)price, (long long)profile.ccoin);

	if(account->profileStored) {
		const AccountUID accountUID = account->UID;
		LedgerNote note;
		note.reason = AssetChangeReason::INVENTORY_EXPAND;
		note.docIndex = (ItemDocIndex)0;
		note.quantity = 1;
		note.at = (i64)time(nullptr);
		GetGameStore().QueueWrite("WarehouseExpand", [accountUID, price, note, container, newLines](GameStoreBackend& b) {
			return b.SpendCurrency(accountUID, Currency::CCOIN, price, note) && b.SetInventoryLines(accountUID, container, newLines);
		});
	}

	replication.SendWarehouseExpandResult(clientHd, ErrorType::SUCCESS, newLines);
	replication.SendCCoin(clientHd, profile.ccoin, AssetChangeReason::INVENTORY_EXPAND);
}

void HubGame::OnPlayerItemTrade(ClientHandle clientHd, LocalActorID traderActorID, u32 tradeItemID, u8 count)
{
	const i32 userID = plidMap->Get(clientHd);
	Account* account = playerAccountData[userID];
	ASSERT(account);
	PlayerProfile& profile = account->profile;
	const ItemCatalogue& catalogue = GetGameXmlContent().itemCatalogue;

	ErrorType result = ErrorType::SUCCESS;
	const TradeInfo* trade = catalogue.FindTrade(tradeItemID);
	if(count < 1 || count > SHOP_BUY_MAX_COUNT || !trade) {
		result = ErrorType::TRADE_INVALID_DATA;
	}

	if(result == ErrorType::SUCCESS) {
		const ActorUID traderUID = replication.GetWorldActorUID(clientHd, traderActorID);
		const WorldHub::ActorNpc* npc = traderUID == ActorUID::INVALID ? nullptr : world.FindNpcActor(traderUID);
		const TraderInfo* trader = npc ? catalogue.NpcTrader((u32)npc->docID) : nullptr;
		if(!npc) result = ErrorType::TRADE_TRADER_NOT_SPAWNED;
		else if(!trader || !trader->Offers(tradeItemID)) result = ErrorType::TRADE_INVALID_DATA;
	}

	eastl::vector<ProfileItem> spent;
	eastl::vector<i32> taken;
	if(result == ErrorType::SUCCESS) {
		foreach_const(req, trade->required) {
			eastl::vector<const ProfileItem*> stacks;
			i32 owned = 0;
			foreach_const(it, profile.items) {
				if(it->invenType != InvenType::INVENTORY || it->docIndex != req->docIndex) continue;
				stacks.push_back(&*it);
				owned += it->count;
			}
			i32 remaining = req->amount * (i32)count;
			if(owned < remaining) {
				result = ErrorType::TRADE_NOT_ENOUGH_ITEMS;
				break;
			}
			eastl::sort(stacks.begin(), stacks.end(), [](const ProfileItem* a, const ProfileItem* b) { return a->slot < b->slot; });
			foreach_const(it, stacks) {
				if(remaining == 0) break;
				const i32 take = eastl::min((*it)->count, remaining);
				spent.push_back(**it);
				spent.back().count -= take;
				taken.push_back(take);
				remaining -= take;
			}
		}
	}

	const i64 gold = trade ? trade->goldCost * (i64)count : 0;
	if(result == ErrorType::SUCCESS && !profile.CanSpend(Currency::GOLD, gold)) {
		result = ErrorType::TRADE_NOT_ENOUGH_GOLD;
	}

	eastl::vector<ProfileItem> received;
	eastl::vector<ItemStackGrow> grown;
	if(result == ErrorType::SUCCESS) {
		const ErrorType placed = PlanItemGrant(catalogue, profile, trade->gives, count, GetGameStore().ItemUIDs(), &received, &grown);
		if(placed == ErrorType::ITEM_BUY_INVEN_FULL) result = ErrorType::TRADE_NOT_ENOUGH_INVENTORY;
		else if(placed != ErrorType::SUCCESS) result = ErrorType::TRADE_INVALID_DATA;
	}

	if(result != ErrorType::SUCCESS) {
		WARN("[client%x] HubGame :: trade refused (account=%u trader=%u trade=%u count=%u result=%u)", (u32)clientHd, (u32)account->UID, (u32)traderActorID, tradeItemID, (u32)count, (u32)result);
		replication.SendItemTradeResult(clientHd, result, nullptr, 0);
		return;
	}

	for(i32 i = 0; i < (i32)spent.size(); i++) {
		profile.RemoveItem(spent[i].uid, taken[i]);
	}
	if(gold > 0) profile.Spend(Currency::GOLD, gold);
	ApplyItemGrant(&profile, received, grown);
	LOG("[client%x] HubGame :: trade (account=%u trade=%u count=%u gives=%u stacks spent=%d gold=%lld)", (u32)clientHd, (u32)account->UID, tradeItemID, (u32)count, (u32)trade->gives, (i32)spent.size(), (long long)gold);

	if(account->profileStored) {
		const AccountUID accountUID = account->UID;
		const i64 at = (i64)time(nullptr);
		eastl::vector<eastl::pair<ProfileItem,i32>> removals;
		for(i32 i = 0; i < (i32)spent.size(); i++) {
			removals.push_back(eastl::make_pair(spent[i], taken[i]));
		}
		GetGameStore().QueueWrite("ItemTrade", [accountUID, removals, gold, received, grown, at](GameStoreBackend& b) {
			foreach_const(it, removals) {
				LedgerNote note;
				note.reason = AssetChangeReason::TRADE;
				note.docIndex = it->first.docIndex;
				note.quantity = it->second;
				note.at = at;
				if(!b.RemoveItem(accountUID, it->first.uid, it->second, note)) return false;
			}
			if(gold > 0) {
				LedgerNote note;
				note.reason = AssetChangeReason::TRADE;
				note.at = at;
				if(!b.SpendCurrency(accountUID, Currency::GOLD, gold, note)) return false;
			}
			return WriteItemGrant(b, accountUID, received, grown, AssetChangeReason::TRADE, at);
		});
	}

	eastl::vector<ProfileItem> notices;
	ItemGrantNotices(profile, received, grown, &notices);
	replication.SendItemUpdate(clientHd, spent.data(), (i32)spent.size(), 0);
	replication.SendItemUpdate(clientHd, notices.data(), (i32)notices.size(), 0);
	if(gold > 0) replication.SendMoney(clientHd, profile.gold, AssetChangeReason::TRADE);
	replication.SendItemTradeResult(clientHd, ErrorType::SUCCESS, notices.data(), (i32)notices.size());
}

void HubGame::OnPlayerSellShopItem(ClientHandle clientHd, LocalActorID npcActorID, const Cl::CQ_SellShopItem::Entry* entries, i32 count)
{
	const i32 userID = plidMap->Get(clientHd);
	Account* account = playerAccountData[userID];
	ASSERT(account);
	PlayerProfile& profile = account->profile;
	const i32 shopID = ShopOfNpcActor(clientHd, npcActorID);

	ShopSellPlan plan;
	ErrorType result = ErrorType::ITEM_SELL_CANNOT_SELL;
	if(shopID != 0) {
		eastl::vector<ShopSellRequest> requests;
		for(i32 i = 0; i < count; i++) {
			requests.push_back(ShopSellRequest{ entries[i].itemUID, entries[i].count });
		}
		result = PlanShopSell(GetGameXmlContent().itemCatalogue, profile, requests.data(), (i32)requests.size(), &plan);
	}
	if(result != ErrorType::SUCCESS) {
		WARN("[client%x] HubGame :: shop sell refused (account=%u npc=%u shop=%d entries=%d result=%u)", (u32)clientHd, (u32)account->UID, (u32)npcActorID, shopID, count, (u32)result);
		replication.SendSellShopItemResult(clientHd, result, nullptr, 0, 0);
		return;
	}

	eastl::vector<ProfileItem> notices;
	foreach_const(it, plan.lines) {
		notices.push_back(*profile.FindItem(it->uid));
	}

	ApplyShopSell(&profile, plan);
	LOG("[client%x] HubGame :: shop sell (account=%u shop=%d lines=%d amount=%lld gold=%lld)", (u32)clientHd, (u32)account->UID, shopID, (i32)plan.lines.size(), (long long)plan.amount, (long long)profile.gold);

	if(account->profileStored) {
		const AccountUID accountUID = account->UID;
		const i64 at = (i64)time(nullptr);
		GetGameStore().QueueWrite("ShopSell", [accountUID, plan, at](GameStoreBackend& b) {
			return WriteShopSell(b, accountUID, plan, at);
		});
	}

	eastl::vector<ItemDocIndex> sold;
	for(i32 i = 0; i < (i32)notices.size(); i++) {
		sold.push_back(plan.lines[i].docIndex);
		const ProfileItem* item = profile.FindItem(notices[i].uid);
		notices[i] = item ? *item : RemovedNotice(notices[i]);
	}

	replication.SendMoney(clientHd, profile.gold, AssetChangeReason::SHOP_SELL_ITEM);
	replication.SendItemUpdate(clientHd, notices.data(), (i32)notices.size(), 0);
	replication.SendSellShopItemResult(clientHd, ErrorType::SUCCESS, sold.data(), (i32)sold.size(), plan.amount);
}

void HubGame::SpawnLeader(ClientHandle clientHd, ClassType classType, SkinIndex skinIndex)
{
	const i32 userID = plidMap->Get(clientHd);
	const auto masterIt = GetGameXmlContent().masterClassTypeMap.find(classType);
	ASSERT(masterIt != GetGameXmlContent().masterClassTypeMap.end());

	// select a spawn point at random
	const SpawnPoint& spawnPoint = mapSpawnPoints[RandUint() % mapSpawnPoints.size()];
	vec3 pos = spawnPoint.pos;
	vec3 dir = spawnPoint.dir;
	vec3 eye(0, 0, 0);

	// TODO: check if already leader character
	if((playerActorUID[userID] != ActorUID::INVALID)) {
		WorldHub::ActorCore* actor = world.FindPlayerActor(playerActorUID[userID]);
		ASSERT(actor);

		pos = actor->pos;
		dir = actor->dir;
		eye = actor->eye;

		world.DestroyPlayerActor(playerActorUID[userID]);
	}

	ASSERT(playerAccountData[userID]);
	const Account* account = playerAccountData[userID];
	ASSERT(masterIt->second->classType == classType);

	WorldHub::ActorPlayer& actor = world.SpawnPlayerActor(userID, classType, skinIndex, account->nickname.data(), account->guildTag.data());
	ApplyShownTitle(account->profile, &actor);
	actor.pos = pos;
	actor.dir = dir;
	actor.eye = eye;
	actor.clientHd = clientHd; // TODO: this is not useful right now
	actor.accountLevel = account->profile.accountLevel;
	actor.accountExp = account->profile.accountExp;
	playerActorUID[userID] = actor.UID;

	replication.SendPlayerSetLeaderMaster(clientHd, playerActorUID[userID], classType, skinIndex);
}

void HubGame::OnPlayerSyncActionState(ClientHandle clientHd, ActorUID actorUID, ActionStateID state, i32 param1, i32 param2, f32 rotate, f32 upperRotate)
{
	const i32 userID = plidMap->Get(clientHd);

	WorldHub::ActorPlayer* actor = world.FindPlayerActor(playerActorUID[userID]);
	ASSERT(actor);

	// TODO: check hacking
	actor->rotate = rotate;
	actor->upperRotate = upperRotate;
	actor->actionState = state;
	actor->actionParam1 = param1;
	actor->actionParam2 = param2;
}

void HubGame::OnPlayerJukeboxQueueSong(ClientHandle clientHd, SongID songID)
{
	const i32 userID = plidMap->Get(clientHd);
	Account* account = playerAccountData[userID];
	ASSERT(account);
	PlayerProfile& profile = account->profile;

	const GameXmlContent::Song* xmlSong = GetGameXmlContent().FindJukeboxSongByID(songID);
	if(!xmlSong) {
		WARN("[client%x] HubGame :: jukebox song refused (account=%u song=%d is unknown)", (u32)clientHd, (u32)account->UID, (i32)songID);
		replication.SendJukeboxEnqueueResult(clientHd, ErrorType::JUKEBOX_NOT_IN_TOWN);
		return;
	}

	const ItemDocIndex coinIndex = (ItemDocIndex)Config().FixedDataJukeboxCoinIndex;
	eastl::fixed_vector<const ProfileItem*,32,true> stacks;
	i32 owned = 0;
	foreach_const(it, profile.items) {
		if(it->invenType != InvenType::INVENTORY || it->docIndex != coinIndex) continue;
		stacks.push_back(&*it);
		owned += it->count;
	}
	eastl::sort(stacks.begin(), stacks.end(), [](const ProfileItem* a, const ProfileItem* b) { return a->slot < b->slot; });

	if(owned < xmlSong->coinCost) {
		WARN("[client%x] HubGame :: jukebox song refused (account=%u song=%d cost=%d coins=%d)", (u32)clientHd, (u32)account->UID, (i32)songID, xmlSong->coinCost, owned);
		replication.SendJukeboxEnqueueResult(clientHd, ErrorType::JUKEBOX_NOT_ENOUGH_COIN);
		return;
	}

	const ErrorType result = JukeboxQueueSong(userID, songID);
	if(result != ErrorType::SUCCESS) {
		WARN("[client%x] HubGame :: jukebox song refused (account=%u song=%d result=%u)", (u32)clientHd, (u32)account->UID, (i32)songID, (u32)result);
		replication.SendJukeboxEnqueueResult(clientHd, result);
		return;
	}

	eastl::fixed_vector<ProfileItem,8,true> notices;
	eastl::fixed_vector<i32,8,true> taken;
	i32 remaining = xmlSong->coinCost;
	foreach_const(it, stacks) {
		if(remaining == 0) break;
		const i32 take = eastl::min((*it)->count, remaining);
		notices.push_back(**it);
		notices.back().count -= take;
		taken.push_back(take);
		remaining -= take;
	}
	ASSERT(remaining == 0);

	for(i32 i = 0; i < (i32)notices.size(); i++) {
		profile.RemoveItem(notices[i].uid, taken[i]);
	}
	LOG("[client%x] HubGame :: jukebox song queued (account=%u song=%d coins=%d left=%d)", (u32)clientHd, (u32)account->UID, (i32)songID, xmlSong->coinCost, owned - xmlSong->coinCost);

	if(account->profileStored) {
		const AccountUID accountUID = account->UID;
		const i64 now = (i64)time(nullptr);
		eastl::vector<eastl::pair<ItemUID,i32>> removals;
		for(i32 i = 0; i < (i32)notices.size(); i++) {
			removals.push_back(eastl::make_pair(notices[i].uid, taken[i]));
		}
		GetGameStore().QueueWrite("PlayJukebox", [accountUID, coinIndex, removals, now](GameStoreBackend& b) {
			foreach_const(it, removals) {
				LedgerNote note;
				note.reason = AssetChangeReason::PLAY_JUKEBOX;
				note.docIndex = coinIndex;
				note.quantity = it->second;
				note.at = now;
				if(!b.RemoveItem(accountUID, it->first, it->second, note)) return false;
			}
			return true;
		});
	}

	replication.SendJukeboxEnqueueResult(clientHd, ErrorType::SUCCESS);
	replication.SendItemNotices(clientHd, notices.data(), (i32)notices.size());
}

void HubGame::SkipTutorialToTown(ClientHandle clientHd)
{
	const i32 userID = plidMap->Get(clientHd);
	Account* account = playerAccountData[userID];
	ASSERT(account);

	LOG("[client%x] HubGame :: the tutorial stage is not served, account %u goes to town (tutorial state %d -> %d)", (u32)clientHd, (u32)account->UID, account->profile.tutorialState, (i32)TUTORIAL_STATE_TOWN);
	account->profile.tutorialState = TUTORIAL_STATE_TOWN;

	if(account->profileStored) {
		const AccountUID accountUID = account->UID;
		GetGameStore().QueueWrite("SetTutorialState", [accountUID](GameStoreBackend& b) {
			return b.SetTutorialState(accountUID, TUTORIAL_STATE_TOWN);
		});
	}

	if(playerActorUID[userID] != ActorUID::INVALID) {
		world.DestroyPlayerActor(playerActorUID[userID]);
		playerActorUID[userID] = ActorUID::INVALID;
	}

	replication.SendSoloMasterPickStart(clientHd, UserID(userID + 1));
	MarkAccountSentToGame(account->nickname);
	replication.SendDoConnectChannel(clientHd, account->nickname.data(), Config().PublicIP, (u16)Config().ListenPort);
}

void HubGame::OnPlayerReadyToLoad(ClientHandle clientHd)
{
	const Account* account = playerAccountData[plidMap->Get(clientHd)];
	ASSERT(account);
	replication.SendLoadLobby(clientHd, (MapIndex)Config().LobbyMap, AchievementScoreOf(account->profile));
}

void HubGame::OnCreateParty(ClientHandle clientHd, EntrySystemID entry, StageType stageType)
{
	const i32 userID = plidMap->Get(clientHd);
	if(!GetGameXmlContent().HasEntrySystem((i32)entry)) {
		WARN("[client%x] WARNING: unknown entrySysID (%d)", clientHd, (i32)entry);
		return;
	}
	if(IsGuildPvpEntry(entry)) {
		WARN("[client%x] HubGame :: guild battle party (entry %d) refused with 176: there is no guild battle time on this server", (u32)clientHd, (i32)entry);
		replication.SendPartyCreateRefused(clientHd, ErrorType::PARTY_CREATE_CANNOT_CREATE, stageType);
		return;
	}

	if((i32)entry == Config().FixedDataTutorialEntry && playerAccountData[userID]->profile.tutorialState == TUTORIAL_STATE_PVE_PENDING) {
		SkipTutorialToTown(clientHd);
		return;
	}

	// TODO: validate args
	const Account& acc = *playerAccountData[userID];

	if(Config().DevMode && Config().DevQuickConnect) {
		PacketWriter<Sv::SN_DoConnectGameServer> packet;
		packet.Write<u16>(12900); // port
		eastl::array<u8,4> ip = { 127, 0, 0, 1 };
		packet.Write(ip); // ip
		packet.Write<i32>(1); // gameID
		packet.Write<u32>(0x0); // idcHash
		packet.WriteStringObj(acc.nickname.data(), acc.nickname.size());
		packet.Write<u32>(In::ProduceInstantKey(acc.UID, SortieUID(1)));
		NT_LOG("[client%x] HubGame :: %s", clientHd, PacketSerialize<Sv::SN_DoConnectGameServer>(packet.data, packet.size));
		replication.server->SendPacket(clientHd, packet);
	}
	else {
		AreaIndex areaID = AreaIndex(0);
		StageIndex stageID = StageIndex(0);
		MapIndex mapID = MapIndex(0);
		if(!GetGameXmlContent().FindQueueAreaStage((i32)entry, &areaID, &stageID) || !GetGameXmlContent().FindStageMap(stageID, &mapID)) {
			WARN("[client%x] WARNING: no playable map for entrySysID (%d)", clientHd, (i32)entry);
			return;
		}
		pendingPartyEntry[userID] = entry;
		pendingPartyStage[userID] = stageType;
		matchmaker->QueryPartyCreate(acc.nickname, acc.UID);
	}
}

void HubGame::OnEnqueueGame(ClientHandle clientHd)
{
	const i32 userID = plidMap->Get(clientHd);

	const PartyUID partyUID = playerMap[userID]->partyUID;
	if(partyUID == PartyUID::INVALID) return;
	auto f = partyMap.find(partyUID);
	if(f == partyMap.end()) return;
	Party& party = *f->second;
	if(party.isQueued) {
		WARN("[client%x] WARNING: party is already queued (partyUID=%u)", clientHd, (u32)partyUID);
		return;
	}
	ASSERT(party.areaIndex != AreaIndex(0));
	ASSERT(party.stageIndex != StageIndex(0));
	ASSERT(party.mapIndex != MapIndex(0));
	party.isQueued = true;
	matchmaker->QueryPartyEnqueue(partyUID, party.areaIndex, party.stageIndex, party.mapIndex);
}

void HubGame::OnSortieRoomFound(ClientHandle clientHd, SortieUID sortieID)
{
	// This indicates the client has received the 'match found' packet
	// When waiting time is 0 this is like accepting the match

	const i32 userID = plidMap->Get(clientHd);
	matchmaker->QueryPlayerNotifyRoomFound(playerAccountData[userID]->UID, sortieID);
}

void HubGame::OnSortieRoomConfirm(ClientHandle clientHd, bool confirm)
{
	const i32 userID = plidMap->Get(clientHd);
	matchmaker->QueryPlayerRoomConfirm(playerAccountData[userID]->UID, playerMap[userID]->sortieUID, confirm);
}

void HubGame::MmOnPartyCreated(PartyUID partyUID, AccountUID leader)
{
	// TODO: find and skip if not found
	const ClientHandle clientHd = accountClientHandleMap.at(leader);
	const i32 userID = plidMap->Get(clientHd);
	playerMap[userID]->partyUID = partyUID;

	// create party
	ASSERT(partyMap.find(partyUID) == partyMap.end());
	partyList.emplace_back(partyUID);
	Party& party = *(--partyList.end());
	Party::Member member;
	member.accountUID = leader;
	party.memberList.push_back(member);

	partyMap.emplace(partyUID, --partyList.end());
	party.entry = pendingPartyEntry[userID];
	party.stageType = pendingPartyStage[userID];
	AreaIndex areaID = AreaIndex(0);
	StageIndex stageID = StageIndex(0);
	MapIndex mapID = MapIndex(0);
	ASSERT(GetGameXmlContent().FindQueueAreaStage((i32)party.entry, &areaID, &stageID));
	ASSERT(GetGameXmlContent().FindStageMap(stageID, &mapID));
	party.areaIndex = areaID;
	party.stageIndex = stageID;
	party.mapIndex = mapID;

	replication.SendPartyCreateSucess(clientHd, UserID(userID + 1), StageType::PVP_GAME);
}

void HubGame::MmOnPartyEnqueued(PartyUID partyUID)
{
	auto f = partyMap.find(partyUID);
	if(f == partyMap.end()) return;
	Party& party = *f->second;
	foreach_const(m, party.memberList) {
		// TODO: check if on this hub
		const ClientHandle clientHd = accountClientHandleMap.at(m->accountUID);
		replication.SendPartyEnqueue(clientHd, party.stageIndex);
	}
}

void HubGame::MmOnMatchFound(const In::MN_MatchingPartyFound& matchingParty)
{
	auto f = partyMap.find(matchingParty.partyUID);
	if(f == partyMap.end()) return;
	Party& party = *f->second;
	party.isQueued = false;
	eastl::fixed_vector<UserID,16> rowIDs;
	for(i32 i = 0; i < matchingParty.playerCount; i++) {
		rowIDs.push_back(UserID(i + 1));
	}
	foreach_const(m, party.memberList) {
		auto h = accountClientHandleMap.find(m->accountUID);
		if(h == accountClientHandleMap.end()) continue;
		const ClientHandle clientHd = h->second;
		const i32 userID = plidMap->Get(clientHd);
		if(!playerAccountData[userID]) continue;
		playerMap[userID]->sortieUID = matchingParty.sortieUID;

		u8 myTeam = 0;
		for(i32 i = 0; i < matchingParty.playerCount; i++) {
			if(matchingParty.playerList[i].accountUID == m->accountUID) myTeam = matchingParty.playerList[i].team;
		}
		replication.SendMatchingPartyFound(clientHd, matchingParty, party.stageIndex, rowIDs, myTeam);
	}
}

bool HubGame::ParseChatCommand(ClientHandle clientHd, const wchar* msg, const i32 len)
{
	if(!Config().DevMode) return false; // don't allow command when dev mode is not enabled

	const i32 userID = plidMap->Get(clientHd);

	static ActorUID lastLegoActorUID = ActorUID::INVALID;

	if(msg[0] == L'!') {
		msg++;

		if(len >= 5 && EA::StdC::Strncmp(msg, L"mail", 4) == 0 && (len == 5 || msg[4] == L' ')) {
			return ParseMailCommand(clientHd, msg + 4, len - 5);
		}

		if(ParseLevelDevCommand(clientHd, msg, len - 1)) return true;

		if(EA::StdC::Strncmp(msg, L"lego", 4) == 0) {
			WorldHub::ActorCore* playerActor = world.FindPlayerActor(playerActorUID[userID]);
			ASSERT(playerActor);

			WorldHub::ActorCore& actor = world.SpawnPlayerActor(-1, (ClassType)18, SkinIndex::DEFAULT, L"legomage15", L"MEME");
			actor.pos = playerActor->pos;
			actor.dir = playerActor->dir;
			actor.eye = playerActor->eye;

			// trigger second emote
			actor.actionState = ActionStateID::EMOTION_BEHAVIORSTATE;
			actor.actionParam1 = 2;

			lastLegoActorUID = actor.UID;

			SendDbgMsg(clientHd, LFMT(L"Actor spawned at (%g, %g, %g)", actor.pos.x, actor.pos.y, actor.pos.z));
			return true;
		}

		if (EA::StdC::Strncmp(msg, L"spawn ", 6) == 0) {
			msg += 6; // skip command
			int classTypeVal = EA::StdC::AtoI32(msg); // convert wide string to integer

			WorldHub::ActorCore* playerActor = world.FindPlayerActor(playerActorUID[userID]);
			ASSERT(playerActor);

			WorldHub::ActorCore& actor = world.SpawnPlayerActor(-1, (ClassType)classTypeVal, SkinIndex::DEFAULT, L"spawned", L"TEST");
			actor.pos = playerActor->pos;
			actor.dir = playerActor->dir;
			actor.eye = playerActor->eye;

			lastLegoActorUID = actor.UID;

			SendDbgMsg(clientHd, LFMT(L"Actor spawned with class %d at (%g, %g, %g)",
				classTypeVal, actor.pos.x, actor.pos.y, actor.pos.z));
			return true;
		}

		if(EA::StdC::Strncmp(msg, L"gold ", 5) == 0 || EA::StdC::Strncmp(msg, L"ccoin ", 6) == 0) {
			const bool gold = msg[0] == L'g';
			const Currency currency = gold ? Currency::GOLD : Currency::CCOIN;
			const i64 amount = EA::StdC::AtoI64(msg + (gold ? 5 : 6));
			Account* account = playerAccountData[userID];
			ASSERT(account);
			PlayerProfile& profile = account->profile;
			if(amount <= 0 || !profile.CanGrant(currency, amount)) {
				SendDbgMsg(clientHd, LFMT(L"Cannot grant %lld", (long long)amount));
				return true;
			}

			profile.Grant(currency, amount);
			if(account->profileStored) {
				const AccountUID accountUID = account->UID;
				LedgerNote note;
				note.reason = AssetChangeReason::BUILDER_COMMAND;
				note.at = (i64)time(nullptr);
				GetGameStore().QueueWrite("BuilderGrantCurrency", [accountUID, currency, amount, note](GameStoreBackend& b) {
					return b.GrantCurrency(accountUID, currency, amount, note);
				});
			}
			if(gold) replication.SendMoney(clientHd, profile.gold, AssetChangeReason::BUILDER_COMMAND);
			else replication.SendCCoin(clientHd, profile.ccoin, AssetChangeReason::BUILDER_COMMAND);
			SendDbgMsg(clientHd, LFMT(gold ? L"Granted %lld gold" : L"Granted %lld ccoin", (long long)amount));
			return true;
		}

		if(EA::StdC::Strncmp(msg, L"item ", 5) == 0) {
			wchar* end = nullptr;
			const u32 docIndex = EA::StdC::StrtoU32(msg + 5, &end, 10);
			u32 count = end ? EA::StdC::StrtoU32(end, nullptr, 10) : 0;
			if(count == 0) count = 1;
			Account* account = playerAccountData[userID];
			ASSERT(account);
			PlayerProfile& profile = account->profile;

			eastl::vector<ProfileItem> items;
			eastl::vector<ItemStackGrow> grown;
			const ErrorType result = PlanItemGrant(GetGameXmlContent().itemCatalogue, profile, (ItemDocIndex)docIndex, count, GetGameStore().ItemUIDs(), &items, &grown);
			if(result != ErrorType::SUCCESS) {
				SendDbgMsg(clientHd, LFMT(L"Cannot grant item %u x%u (error %u)", docIndex, count, (u32)result));
				return true;
			}

			ApplyItemGrant(&profile, items, grown);
			if(account->profileStored) {
				const AccountUID accountUID = account->UID;
				const i64 at = (i64)time(nullptr);
				GetGameStore().QueueWrite("BuilderGrantItem", [accountUID, items, grown, at](GameStoreBackend& b) {
					return WriteItemGrant(b, accountUID, items, grown, AssetChangeReason::BUILDER_COMMAND, at);
				});
			}
			eastl::vector<ProfileItem> notices;
			ItemGrantNotices(profile, items, grown, &notices);
			replication.SendItemUpdate(clientHd, notices.data(), (i32)notices.size(), 0);
			SendDbgMsg(clientHd, LFMT(L"Granted item %u x%u: %d stack(s) topped up, %d new slot(s)", docIndex, count, (i32)grown.size(), (i32)items.size()));
			return true;
		}

		if(EA::StdC::Strncmp(msg, L"delete", 6) == 0) {
			world.DestroyPlayerActor(lastLegoActorUID);

			SendDbgMsg(clientHd, LFMT(L"Actor destroyed (%u)", lastLegoActorUID));
			return true;
		}

		if (EA::StdC::Strncmp(msg, L"change ", 7) == 0) {
			msg += 7; // skip command

			// Parse class type and optional skin
			int classTypeVal;
			int skinIndex = (int)SkinIndex::DEFAULT;

			// Check if we have two arguments (class and skin)
			const wchar* space = wcschr(msg, L' ');
			if (space) {
				// Temporarily null terminate first number
				wchar firstNum[32];
				size_t len = space - msg;
				if (len < sizeof(firstNum)) {
					EA::StdC::Strncpy(firstNum, msg, len);
					firstNum[len] = L'\0';
					classTypeVal = EA::StdC::AtoI32(firstNum);
					skinIndex = EA::StdC::AtoI32(space + 1); // Convert second number after space
				}
			}
			else {
				classTypeVal = EA::StdC::AtoI32(msg); // Just class type provided
			}

			WorldHub::ActorPlayer* playerActor = world.FindPlayerActor(playerActorUID[userID]);
			ASSERT(playerActor);

			vec3 oldPos = playerActor->pos;
			vec3 oldDir = playerActor->dir;
			vec3 oldEye = playerActor->eye;

			// Destroy the current player actor
			world.DestroyPlayerActor(playerActorUID[userID]);

			// Create new player actor properly
			ASSERT(playerAccountData[userID]); // account data should exist
			WorldHub::ActorPlayer& actor = world.SpawnPlayerActor(
				userID,
				(ClassType)classTypeVal,
				(SkinIndex)skinIndex,
				playerAccountData[userID]->nickname.data(),
				playerAccountData[userID]->guildTag.data()
			);

			// Set position and orientation
			actor.pos = oldPos;
			actor.dir = oldDir;
			actor.eye = oldEye;
			actor.accountLevel = playerAccountData[userID]->profile.accountLevel;
			actor.accountExp = playerAccountData[userID]->profile.accountExp;

			// Store the new actor UID
			playerActorUID[userID] = actor.UID;

			// Notify clients about the new character
			replication.SendPlayerSetLeaderMaster(clientHd, actor.UID, (ClassType)classTypeVal, (SkinIndex)skinIndex);

			SendDbgMsg(clientHd, LFMT(L"Character changed to class %d with skin %d", classTypeVal, skinIndex));
			return true;
		}

		if(EA::StdC::Strncmp(msg, L"rozark", 6) == 0) {
			WorldHub::ActorCore* playerActor = world.FindPlayerActor(playerActorUID[userID]);
			ASSERT(playerActor);

			WorldHub::ActorCore& actor = world.SpawnPlayerActor(-1, (ClassType)5001200, SkinIndex::DEFAULT, L"rozark", L"MEME");
			actor.pos = playerActor->pos;
			actor.dir = playerActor->dir;
			actor.eye = playerActor->eye;
			lastLegoActorUID = actor.UID;

			SendDbgMsg(clientHd, LFMT(L"Actor spawned at (%g, %g, %g)", actor.pos.x, actor.pos.y, actor.pos.z));
			return true;
		}

		if(EA::StdC::Strncmp(msg, L"tanian", 6) == 0) {
			WorldHub::ActorCore* playerActor = world.FindPlayerActor(playerActorUID[userID]);
			ASSERT(playerActor);

			WorldHub::ActorCore& actor = world.SpawnPlayerActor(-1, (ClassType)5001040, SkinIndex::DEFAULT, L"rozark", L"MEME");
			actor.pos = playerActor->pos;
			actor.dir = playerActor->dir;
			actor.eye = playerActor->eye;
			lastLegoActorUID = actor.UID;

			SendDbgMsg(clientHd, LFMT(L"Actor spawned at (%g, %g, %g)", actor.pos.x, actor.pos.y, actor.pos.z));
			return true;
		}

		if(EA::StdC::Strncmp(msg, L"fish", 4) == 0) {
			WorldHub::ActorCore* playerActor = world.FindPlayerActor(playerActorUID[userID]);
			ASSERT(playerActor);

			WorldHub::ActorCore& actor = world.SpawnPlayerActor(-1, (ClassType)5000800, SkinIndex::DEFAULT, L"rozark", L"MEME");
			actor.pos = playerActor->pos;
			actor.dir = playerActor->dir;
			actor.eye = playerActor->eye;
			lastLegoActorUID = actor.UID;

			SendDbgMsg(clientHd, LFMT(L"Actor spawned at (%g, %g, %g)", actor.pos.x, actor.pos.y, actor.pos.z));
			return true;
		}

		if(EA::StdC::Strncmp(msg, L"smoke", 5) == 0) {
			WorldHub::ActorPlayer* playerActor = world.FindPlayerActor(playerActorUID[userID]);
			ASSERT(playerActor);

			SendDbgMsg(clientHd, LFMT(L"All you have to do was follow the damn train %s :(", playerActor->name.data()));
			return true;
		}

		if(EA::StdC::Strncmp(msg, L"upsidedown", 10) == 0) {
			DevJukeboxQueueSong(userID, SongID::UpsideDown);
			return true;
		}
		
		if(EA::StdC::Strncmp(msg, L"scml", 4) == 0) {
			DevJukeboxQueueSong(userID, SongID::Scml);
			return true;
		}

		if(EA::StdC::Strncmp(msg, L"poharan", 7) == 0) {
			DevJukeboxQueueSong(userID, SongID::Poharan);
			return true;
		}

		if(EA::StdC::Strncmp(msg, L"triangle", 8) == 0) {
			DevJukeboxQueueSong(userID, SongID::Triangle);
			return true;
		}
		
		if(EA::StdC::Strncmp(msg, L"arami", 5) == 0) {
			DevJukeboxQueueSong(userID, SongID::Arami);
			return true;
		}

	}

	return false;
}

void HubGame::SendDbgMsg(ClientHandle clientHd, const wchar* msg)
{
	replication.SendChatMessageToClient(clientHd, L"System", 1, msg);
}

void HubGame::SpawnNPC(CreatureIndex docID, i32 localID, const vec3& pos, const vec3& dir)
{
	WorldHub::ActorCore& actor = world.SpawnNpcActor(docID, localID);
	actor.pos = pos;
	actor.dir = dir;
}
