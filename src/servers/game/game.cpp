#include "game.h"

#include <EAStdC/EAString.h>
#include <EAStdC/EAScanf.h>
#include <common/utils.h>
#include <common/gm_command.h>

#include <mxm/game_content.h>
#include "config.h"

const CreatureIndex CI_DOOR = CreatureIndex(110040546);
const CreatureIndex CI_WALL = CreatureIndex(110042602);
static const f32 MAX_CLIENT_SNAP_DIST = 1500.0f;

static bool IsClientOnLoopback(const Server* server, ClientHandle clientHd)
{
	auto found = server->clientHandle2IDMap.find(clientHd);
	if(found == server->clientHandle2IDMap.end()) return false;
	return server->clientInfo[found->second].ip[0] == 127;
}

void Game::Init(Server* server_, const In::MQ_CreateGame& gameInfo, const eastl::array<ClientHandle, MAX_PLAYERS>& playerClientHdList)
{
	replication.Init(server_);
	ASSERT((i32)gameInfo.playerCount <= (i32)world.players.max_size());
	ASSERT(gameInfo.gameType != GameType::INVALID);
	ASSERT(gameInfo.areaIndex != AreaIndex(0));
	ASSERT(gameInfo.stageIndex != StageIndex(0));
	ASSERT(gameInfo.mapIndex != MapIndex(0));
	replication.inGameID = (i32)(u64)gameInfo.sortieUID;
	replication.gameType = gameInfo.gameType;
	replication.areaIndex = gameInfo.areaIndex;
	replication.stageIndex = gameInfo.stageIndex;
	replication.mapIndex = gameInfo.mapIndex;
	if(Config().DevForcedMap != 0) {
		replication.mapIndex = (MapIndex)Config().DevForcedMap;
	}
	replication.canEscape = gameInfo.canEscape;
	replication.isTrespass = 0;
	replication.surrenderAbleTime = gameInfo.surrenderAbleTime;
	replication.stageSkills.fill(SkillID::INVALID);
	replication.supportKitIndex = -1;
	world.Init(&replication);

	LoadMap();

	const GameXmlContent& xml = GetGameXmlContent();

	// create players
	i32 spawnPointIndex[2] = { 0 };

	for(int pi = 0; pi < gameInfo.playerCount; pi++) {
		const In::MQ_CreateGame::Player& p = gameInfo.players[pi];
		if(p.team != 0 && p.team != 1) continue; // skip spectators

		World::PlayerDescription desc;
		desc.userID = UserID(pi+1);
		desc.clientHd = playerClientHdList[pi];
		desc.name.assign(p.name.data, p.name.len);
		desc.guildTag = L"Alpha";
		desc.team = p.team;
		desc.masters = p.masters;
		desc.skins = p.skins;
		desc.skills = p.skills;
		desc.weapons = p.weapons;
		desc.weaponGrades = p.weaponGrades;
		desc.masterGearNo = p.masterGearNo;
		desc.characterType = p.characterType;

		LOG("Spawn :: preparing %ls masters=(%d, %d)", desc.name.data(), (i32)p.masters[0], (i32)p.masters[1]);
		const auto& master0 = xml.GetMaster(p.masters[0]);
		const auto& master1 = xml.GetMaster(p.masters[1]);

		desc.colliderSize[0] = {
			(u16)master0.character.getColliderRadius(),
			(u16)master0.character.getColliderHeight(),
		};
		desc.colliderSize[1] = {
			(u16)master1.character.getColliderRadius(),
			(u16)master1.character.getColliderHeight(),
		};

		const auto& spawnPoints = mapSpawnPoints[p.team];
		const SpawnPoint& spawnPoint = spawnPoints[spawnPointIndex[p.team]++ % spawnPoints.size()];

		LOG("Spawn :: %ls team=%d masters=(%d, %d) skins=(%d, %d) weapons=(%d, %d)", desc.name.data(), (i32)desc.team, (i32)desc.masters[0], (i32)desc.masters[1], (i32)desc.skins[0], (i32)desc.skins[1], (i32)desc.weapons[0], (i32)desc.weapons[1]);
		World::Player& worldPlayer = world.CreatePlayer(desc, spawnPoint.pos, RotationHumanoid{0.f, 0.f, MxmYawToWorldYaw(spawnPoint.rot.z)});

		playerList.emplace_back(desc.clientHd, p.accountUID, desc.name, worldPlayer.index);
		playerList.back().staffType = p.staffType;
		if(desc.clientHd != ClientHandle::INVALID) {
			playerMap.emplace(desc.clientHd, --playerList.end());

			replication.OnPlayerConnect(desc.clientHd, worldPlayer.index);
			replication.PlayerRegisterMasterActor(desc.clientHd, worldPlayer.Main().UID, worldPlayer.mainClass);
			replication.PlayerRegisterMasterActor(desc.clientHd, worldPlayer.Sub().UID, worldPlayer.subClass);
		}
		else {
			botList.emplace_back(worldPlayer.index);
		}
	}

	dbgGameUID = Dbg::PushNewGame("PVP_DeathMatch");
}

void Game::Cleanup()
{
	world.Cleanup();
}

void Game::Update(Time localTime_)
{
	ProfileFunction();
	localTime = localTime_;
	Dbg::PushNewFrame(dbgGameUID);

	// update clone
	if(clone) {
		clone->input = world.GetPlayer(0).input; // TODO: hardcoded hack
		// TODO: maybe don't replicate cloned players, just their master?
	}

	if(lego) {
		enum Step {
			Move = 0,
			Stop = 1,
		};

		f64 localTimeSec = TimeDiffSec(localTime);
		u32 step = ((u64)localTimeSec % 5) == 0;

		if(legoLastStep == Step::Stop && step == Step::Move) {
			f32 a = Randf01() * 2 * PI;
			legoDir = vec2(cosf(a), sinf(a));
			legoAngle = (legoAngle+1) % 4;
		}

		if(step == Step::Move) { // move
			f32 a = legoAngle * PI/2;
			lego->input.rot.upperYaw = a;
			lego->input.rot.bodyYaw = a;
			lego->input.moveTo = lego->body->GetWorldPos() + vec3(legoDir * 1000.f, 0);
			lego->input.speed = 626;
		}
		else { // stop
			lego->input.moveTo = vec3(0);
			lego->input.speed = 0;
		}

		legoLastStep = step;
	}

	switch(phase) {
		case Phase::WaitingForReady: {
			if(phaseTime < localTime) {
				phase = Phase::PreGame;
				phaseTime = TimeAdd(localTime, TimeMsToTime(10000));

				foreach_const(p, playerList) {
					replication.SendPreGameLevelEvents(p->clientHd);
				}
			}
		} break;

		case Phase::PreGame: {
			if(phaseTime < localTime) {
				phase = Phase::Game;

				// TODO: delete when inactive
				for(auto it = world.actorDynamicList.begin(); it != world.actorDynamicList.end();) {
					if(it->docID == CI_DOOR) { // door
						it->action = ActionStateID::DYNAMIC_OPEN;

						//world.actorDynamicMap.erase(it->UID);
						//it = world.actorDynamicList.erase(it);
						++it;
					}
					else {
						++it;
					}
				}

				foreach_const(p, playerList) {
					replication.SendGameStart(p->clientHd);
				}
				tGameStarted = localTime;
				world.ApplyAllPassives();
			}
		} break;

		case Phase::Game: {
			if(!gameEnded && tGameStarted != Time::ZERO) {
				f32 limit = GetGameXmlContent().GetStageTimeLimit((i32)replication.stageIndex);
				if(limit <= 0) limit = 300.0f;
				if(TimeDiffSec(TimeDiff(tGameStarted, localTime)) >= limit) EndGame();
			}
			if(gameEnded && !sentBackToLobby && TimeDiffSec(TimeDiff(tGameEnded, localTime)) >= 20.0) {
				sentBackToLobby = true;
				foreach_const(p, playerList) {
					if(p->clientHd != ClientHandle::INVALID) OnPlayerReturnToChannel(p->clientHd);
				}
				LOG("Game :: players sent back to the lobby");
			}
#if 1
			// bot random actions
			if(!gameEnded) foreach(bot, botList) {
				if(localTime > bot->tNextAction) {
					bot->tNextAction = TimeAdd(localTime, TimeMsToTime(Randf01() * 5 * 1000));
					World::Player& wpl = world.GetPlayer(bot->playerIndex);

					struct Action {
						enum Enum: i32 {
							Move = 0,
							Tag,
							Jump,
							_Count
						};
					};

					eastl::array<f32,Action::_Count> actionWeight = {0.f};
					actionWeight[Action::Move] = 8;
					actionWeight[Action::Tag] = 2;
					actionWeight[Action::Jump] = 0;

					f32 actionSpace = 0;
					foreach_const(w, actionWeight) actionSpace += *w;

					Action::Enum actionID = Action::Move;

					f32 rs = Randf01() * actionSpace;
					actionSpace = 0;
					for(int wi = 0; wi < Action::_Count; wi++) {
						if(rs >= actionSpace && rs < actionSpace + actionWeight[wi]) {
							actionID = (Action::Enum)wi;
							break;
						}
						actionSpace += actionWeight[wi];
					}

					switch(actionID) {
						case Action::Move: {
							f32 angle = Randf01() * 2*PI;
							f32 dist = (f32)RandInt(250, 1000);
							vec2 off = vec2(cosf(angle) * dist, sinf(angle) * dist);
							wpl.input.moveTo = wpl.body->GetWorldPos() + vec3(off, 0);
							wpl.input.rot.upperYaw = angle;
							wpl.input.rot.upperPitch = 0;
							wpl.input.rot.bodyYaw = angle;
							wpl.input.speed = 600;
						} break;

						case Action::Tag: {
							wpl.input.tag = true;
						} break;

						case Action::Jump: {
							wpl.input.jump = true;
						} break;
					}
				}
			}
#endif

			// Dynamic walls going up and down randomly
			/*
			foreach(it, world.actorDynamicList) {
				if(it->docID == CI_WALL && TimeDiffSec(TimeDiff(it->tLastActionChange, localTime)) > 4.0) { // wall
					if(RandInt(0, 150) == 0) {
						if(it->action == ActionStateID::DYNAMIC_NORMAL_STAND || it->action == ActionStateID::DYNAMIC_CLOSE) {
							it->action = ActionStateID::DYNAMIC_OPEN;
						}
						else {
							it->action = ActionStateID::DYNAMIC_CLOSE;
						}

						it->tLastActionChange = localTime;
					}
				}
			}
			*/

		} break;
	}

	world.Update(localTime);

	foreach_const(player, world.players) {
		Dbg::PlayerMaster e;
		e.UID = (u32)player->userID;
		e.name = player->name;
		e.pos = player->body->GetWorldPos();
		e.rot = player->input.rot;
		e.moveDir = NormalizeSafe(player->input.moveTo - player->body->GetWorldPos());
		e.moveDest = player->input.moveTo;
		e.color = vec3(1, 0, 1);
		Dbg::Push(dbgGameUID, e);
	}

	foreach_const(npc, world.actorNpcList) {
		Dbg::Npc n;
		n.UID = (u32)npc->UID;
		n.pos = npc->pos;
		n.rot = {}; // TODO: fill
		Dbg::Push(dbgGameUID, n);
	}

	foreach_const(dyn, world.actorDynamicList) {
		Dbg::Dynamic n;
		n.UID = (u32)dyn->UID;
		n.docID = dyn->docID;
		n.pos = dyn->pos;
		n.rot = dyn->rot;
		Dbg::Push(dbgGameUID, n);
	}

	Dbg::PushPhysics(dbgGameUID, world.physics);

	replication.FrameEnd();
}

bool Game::LoadMap()
{
	// TODO: Should probably part of world?
	auto& phys = PhysContext();
	world.physics.CreateStaticCollider("PVP_DeathMatch01_Collision", vec3(0));
	world.physics.CreateStaticCollider("PVP_Deathmatch01_GuardrailMob", vec3(0));
	// --------------------------------

	const GameXmlContent& content = GetGameXmlContent();

	foreach(it, content.mapPvpDeathMatch.creatures) {
		// don't spawn "spawn points"
		if(it->IsSpawnPoint()) {
			if(it->faction != Faction::INVALID) {
				mapSpawnPoints[(i32)it->faction].push_back(SpawnPoint{ it->pos, it->rot });
			}
			continue;
		}

		// spawn npc
		World::ActorNpc& actor = world.SpawnNpcActor(it->docID, it->localID);
		actor.pos = it->pos;
		actor.rot = it->rot;
		actor.faction = it->faction;
		actor.spawnAnim = it->spawnAnim;
		actor.wanderDist = it->wanderDist;
		actor.tagID = it->tagID;
		actor.ownerID = it->ownerID;
		actor.dirToNearPC = it->dirToNearPC;
		actor.actionState = it->actionState;
		actor.entityType = it->entityType;
		actor.seed = (i32)RandUint();

	}

	foreach(it, content.mapPvpDeathMatch.dynamic) {
		// spawn dynamic
		auto& actor = world.SpawnDynamic(it->docID, it->localID);
		actor.pos = it->pos;
		actor.rot = it->rot;
		actor.faction = it->faction;
		actor.spawnAnim = it->spawnAnim;
		actor.wanderDist = it->wanderDist;
		actor.tagID = it->tagID;
		actor.ownerID = it->ownerID;
		actor.dirToNearPC = it->dirToNearPC;
		actor.action = it->actionState;
		actor.entityType = it->entityType;
		actor.seed = (i32)RandUint();

	}

	// spawn walls dynamically

	// NOTE: Found in "Data/Design/Level/PVP/PVP_DeathMatch/EVENTNODES/LEVELEVENT_SERVER.XML"
	const eastl::fixed_set<i32,12,false> configurations[] = {
		{ 179, 178, 177, 176, 175, 174, 173, 172, 171, 170 }, // 10 A type
		{ 40, 41, 45, 46, 39, 48, 37, 49, 36, 38, 51, 50 }, // 12 A type
		{ 39, 48, 45, 40, 37, 49, 38, 50 }, // 8 A type
		{ 39, 45, 46, 49, 36, 51 }, // 6 B type
		{ 40, 45, 48, 37, 38, 50 }, // 6 A type
		{ 48, 37, 41, 51 }, // 4 C type
		{ 48, 37, 45, 38 }, // 4 B type
		{ 51, 41, 48, 36 }, // 4 A type
	};

	const eastl::array<const char*, ARRAY_COUNT(configurations)> configurationName = {
		"10 A type",
		"12 A type",
		"8 A type",
		"6 B type",
		"6 A type",
		"4 C type",
		"4 B type",
		"4 A type",
	};

	const i32 chosenConf = RandInt(0, ARRAY_COUNT(configurations)-1);
	const auto& wallConf = configurations[chosenConf];
	const char* wallConfName = configurationName[chosenConf];

	LOG("LoadMap> chosen wall configuration = '%s'", wallConfName);

	foreach(it, content.mapPvpDeathMatch.areas) {
		if(wallConf.find(it->ID) != wallConf.end()) {
			auto& actor = world.SpawnDynamic(CI_WALL, it->ID);
			actor.pos = it->pos;
			actor.rot = it->rot;
			world.physics.CreateStaticCollider("PvP_Death_NM_Wall04_GuardrailMob", it->pos, it->rot);
		}
	}
	return true;
}

void Game::OnPlayerDisconnect(ClientHandle clientHd)
{
	Player& player = *playerMap.at(clientHd);

	// TODO: KILL MASTERS
	replication.OnPlayerDisconnect(clientHd);
}

void Game::OnPlayerReadyToLoad(ClientHandle clientHd)
{
	replication.SendLoadPvpMap(clientHd, replication.mapIndex);
}

void Game::OnPlayerGetCharacterInfo(ClientHandle clientHd, ActorUID actorUID)
{
	Player& p = *playerMap.at(clientHd);
	const World::Player& player = world.GetPlayer(p.playerIndex);
	ASSERT(player.clientHd == clientHd);

	foreach_const(chit, player.characters) {
		const World::ActorMaster& chara = **chit;

		if(chara.UID == actorUID) {
			replication.SendCharacterInfo(clientHd, chara.UID, CreatureIndex(100000000 + (i32)chara.classType), chara.classType, chara.hp, chara.hpMax);



			return;
		}
	}

	WARN("Client sent an invalid actorUID (clientHd=%x actorUID=%u)", clientHd, (u32)actorUID);
}

void Game::OnPlayerUpdatePosition(ClientHandle clientHd, ActorUID actorUID, const vec3& pos, const vec2& dir, const RotationHumanoid& rot, f32 speed, ActionStateID action, f32 clientTime)
{
	ProfileFunction();

	Player& p = *playerMap.at(clientHd);
	World::Player& player = world.GetPlayer(p.playerIndex);
	ASSERT(player.clientHd == clientHd);

	if(!IsFinite(pos.x) || !IsFinite(pos.y) || !IsFinite(pos.z) || !IsFinite(dir.x) || !IsFinite(dir.y) || !IsFinite(speed)) {
		WARN("Client sent a non finite position (clientHd=%x actorUID=%u)", clientHd, (u32)actorUID);
		return;
	}

	bool found = false;
	foreach_const(chit, player.characters) {
		const World::ActorMaster& chara = **chit;
		if(chara.UID == actorUID) {
			found = true;
			break;
		}
	}

	// NOTE: the client is not aware that we spawned a new actor for them yet, we ignore this packet
	// LordSk (30/08/2020)
	if(!found) {
		WARN("Client sent an invalid actorUID (clientID=%x actorUID=%u)", clientHd, (u32)actorUID);
		return;
	}

	const f64 serverTime = TimeDiffSec(TimeRelNow());

	static f64 prevClientTime = 0;
	static f64 prevServerTime = 0;
	static vec3 prevPos = vec3(0);
	static vec3 prevBodyPos = vec3(0);
	static f64 accumulatedSpeedDiff = 0.0;

	if(dir == vec2(0)) {
		accumulatedSpeedDiff = 0.0;
	}
	else {
		f64 clientDelta = clientTime - prevClientTime;
		f64 serverDelta = serverTime - prevServerTime;
		vec3 posDelta = prevPos - pos;
		vec3 posBodyDelta = prevBodyPos - player.body->GetWorldPos();

		vec2 delta = vec2(pos - player.body->GetWorldPos());
		f64 speedClient = glm::length(posDelta) / clientDelta;
		f64 speedServer = glm::length(posBodyDelta) / serverDelta;
		if(speedClient - speedServer > 0) {
			accumulatedSpeedDiff += speedClient - speedServer;
		}

		LOG("Position diff = %f", glm::length(delta));
		LOG("Speed client = %g", speedClient);
		LOG("Speed server = %g", speedServer);
		LOG("Speed diff accumulated = %g", accumulatedSpeedDiff);
	}

	prevClientTime = clientTime;
	prevServerTime = serverTime;
	prevPos = pos;
	prevBodyPos = player.body->GetWorldPos();


	player.lastClientPos = pos;
	player.clientPosCount++;
	if(player.carriedBy >= 0) return;
	if(action != ActionStateID::INVALID && action != player.lastClientAction) {
		player.lastClientAction = action;
		player.lastClientActionSince = world.localTime;
	}
	if((world.localTime < player.dashUntil || world.localTime < player.ccUntil) && glm::length(pos - player.body->GetWorldPos()) <= MAX_CLIENT_SNAP_DIST) {
		player.body->collider->setFootPosition(PxExtendedVec3(pos.x, pos.y, pos.z));
		player.body->vel = vec3(0);
	}

	// TODO: check for movement hacking
	if(dir.x == 0 && dir.y == 0) {
		player.input.moveTo = pos;
	}
	else {
		player.input.moveTo = pos + vec3(glm::normalize(vec2(dir)) * speed, 0);
	}
	player.input.rot = rot;
	player.input.speed = speed;
}

void Game::OnPlayerUpdateRotation(ClientHandle clientHd, ActorUID actorUID, const RotationHumanoid& rot)
{
	Player& p = *playerMap.at(clientHd);
	World::Player& player = world.GetPlayer(p.playerIndex);
	ASSERT(player.clientHd == clientHd);

	bool found = false;
	foreach_const(chit, player.characters) {
		const World::ActorMaster& chara = **chit;
		if(chara.UID == actorUID) {
			found = true;
			break;
		}
	}

	// NOTE: the client is not aware that we spawned a new actor for them yet, we ignore this packet
	// LordSk (30/08/2020)
	if(!found) {
		WARN("Client sent an invalid actorUID (clientHd=%x actorUID=%u)", clientHd, (u32)actorUID);
		return;
	}

	player.input.rot = rot;
}

void Game::OnPlayerChatMessage(ClientHandle clientHd, i32 chatType, const wchar* msg, i32 msgLen)
{
	// command
	if(ParseChatCommand(clientHd, msg, msgLen)) {
		return; // we're done here
	}

	// TODO: chat types
	// TODO: senderStaffType
	// TODO: Actual chat system

	Player& p = *playerMap.at(clientHd);
	replication.SendChatMessageToAll(p.name.data(), chatType, msg, msgLen);
}

void Game::OnPlayerChatWhisper(ClientHandle clientHd, const wchar* destNick, const wchar* msg)
{
	const Player* destPlayer = nullptr;
	foreach_const(pl, playerList) {
		if(pl->name.compare(destNick) == 0) {
			destPlayer = &*pl;
			break;
		}
	}

	if(!destPlayer || destPlayer->IsBot()) {
		replication.SendChatWhisperConfirmToClient(clientHd, destNick, msg, ErrorType::WHISPER_SEND_NOT_FOUND);
		return;
	}

	replication.SendChatWhisperConfirmToClient(clientHd, destNick, msg, ErrorType::SUCCESS);
	Player& p = *playerMap.at(clientHd);
	replication.SendChatWhisperToClient(destPlayer->clientHd, p.name.data(), msg);
}

void Game::OnPlayerGmCommand(ClientHandle clientHd, const wchar* text, i32 len)
{
	auto found = playerMap.find(clientHd);
	if(found == playerMap.end()) return;
	const Player& p = *found->second;

	GmCommand cmd;
	const bool parsed = ParseGmCommand(text, len, &cmd);
	if(parsed && cmd.name == L"recpacket") return; // sent by ordinary clients in record mode, not a GM action

	if(p.staffType == 0) {
		LOG("[client%x] GM :: %ls is not staff, refused '%ls'", (u32)clientHd, p.name.data(), text);
		SendDbgMsg(clientHd, L"GM commands need a GM or NC account.");
		return;
	}
	LOG("[client%x] GM :: %ls (staff %d) runs '%ls'", (u32)clientHd, p.name.data(), (i32)p.staffType, text);

	if(!parsed) {
		SendDbgMsg(clientHd, L"Usage: #<command> <number>... Type #help for the list.");
		return;
	}

	// actor 0 means the sender's current master
	const auto targetOf = [&](i64 arg) {
		return arg == 0 ? world.GetPlayer(p.playerIndex).Main().UID : ActorUID((u32)arg);
	};

	if(cmd.name == L"help") {
		SendDbgMsg(clientHd, GmCommandHelpText());
	}
	else if(cmd.name == L"status" || cmd.name == L"removestatus") {
		if(cmd.args.size() != 2) {
			SendDbgMsg(clientHd, LFMT(L"Usage: #%ls <actor> <statusId>", cmd.name.data()));
			return;
		}
		const ActorUID target = targetOf(cmd.args[0]);
		const i32 statusID = (i32)cmd.args[1];
		const bool add = cmd.name == L"status";
		const World::GmResult r = add ? world.GmApplyStatus(p.playerIndex, target, statusID) : world.GmRemoveStatus(target, statusID);
		switch(r) {
			case World::GmResult::OK: SendDbgMsg(clientHd, LFMT(L"Status %d %ls actor %u.", statusID, add ? L"applied to" : L"removed from", (u32)target)); break;
			case World::GmResult::NO_ACTOR: SendDbgMsg(clientHd, LFMT(L"No player master with actor id %u.", (u32)target)); break;
			case World::GmResult::NO_STATUS: SendDbgMsg(clientHd, LFMT(add ? L"Status %d is not in the game data." : L"Actor has no active status %d.", statusID)); break;
			case World::GmResult::REFUSED: SendDbgMsg(clientHd, LFMT(L"Status %d did not take (target dead, untargetable or resisted).", statusID)); break;
		}
	}
	else if(cmd.name == L"ai.exclude") {
		if(cmd.args.size() != 2 || (cmd.args[1] != 0 && cmd.args[1] != 1)) {
			SendDbgMsg(clientHd, L"Usage: #ai.exclude <actor> 0|1");
			return;
		}
		const ActorUID target = targetOf(cmd.args[0]);
		if(world.GmSetAiExcluded(target, cmd.args[1] == 1) != World::GmResult::OK) {
			SendDbgMsg(clientHd, LFMT(L"No player master with actor id %u.", (u32)target));
			return;
		}
		SendDbgMsg(clientHd, LFMT(cmd.args[1] == 1 ? L"Bots now ignore actor %u." : L"Bots see actor %u again.", (u32)target));
	}
	else if(cmd.name == L"setstageskill") {
		SendDbgMsg(clientHd, L"#setstageskill is not supported yet.");
	}
	else if(cmd.name == L"missiongo" || cmd.name == L"missionend") {
		SendDbgMsg(clientHd, LFMT(L"#%ls: PvE missions are not served yet.", cmd.name.data()));
	}
	else if(cmd.name == L"uselua") {
		SendDbgMsg(clientHd, L"#uselua: this server has no Lua scripting.");
	}
	else {
		SendDbgMsg(clientHd, LFMT(L"Unknown GM command #%ls. Type #help for the list.", cmd.name.data()));
	}
}

void Game::OnPlayerSetLeaderCharacter(ClientHandle clientHd, LocalActorID characterID, SkinIndex skinIndex)
{

}

void Game::OnPlayerSyncActionState(ClientHandle clientHd, ActorUID actorUID, ActionStateID state, i32 param1, i32 param2, f32 rotate, f32 upperRotate)
{
	Player& p = *playerMap.at(clientHd);
	World::Player& player = world.GetPlayer(p.playerIndex);
	ASSERT(player.clientHd == clientHd);

	bool found = false;
	foreach_const(chit, player.characters) {
		const World::ActorMaster& chara = **chit;
		if(chara.UID == actorUID) {
			found = true;
			break;
		}
	}

	// NOTE: the client is not aware that we spawned a new actor for them yet, we ignore this packet
	// LordSk (30/08/2020)
	if(!found) {
		WARN("Client sent an invalid actorUID (clientHd=%x actorUID=%u)", clientHd, (u32)actorUID);
		return;
	}

	// TODO: check hacking
	player.input.rot.bodyYaw = rotate;
	player.input.rot.upperYaw = upperRotate;
	player.input.action = state;
	player.input.actionParam1 = param1;
	player.input.actionParam2 = param2;
}

void Game::OnPlayerLoadingComplete(ClientHandle clientHd)
{

}

void Game::OnPlayerGameMapLoaded(ClientHandle clientHd)
{

}

void Game::OnPlayerTag(ClientHandle clientHd, ActorUID actorUID)
{
	Player& p = *playerMap.at(clientHd);
	World::Player& player = world.GetPlayer(p.playerIndex);
	ASSERT(player.clientHd == clientHd);

	// TODO: cooldown
	player.input.tag = 1;
}

void Game::EndGame()
{
	gameEnded = true;
	tGameEnded = localTime;
	world.frozen = true;
	eastl::fixed_vector<Replication::EndPlayer,10,false> list;
	i32 red = 0, blue = 0;
	for(u32 i = 0; i < world.PlayerCount(); i++) {
		World::Player& p = world.GetPlayer(i);
		Replication::EndPlayer e;
		e.userID = p.userID;
		e.clientHd = p.clientHd;
		e.name = p.name.data();
		e.team = p.team;
		e.kills = p.kills;
		e.deaths = p.deaths;
		e.masters[0] = CreatureIndex(100000000 + (i32)p.mainClass);
		e.masters[1] = CreatureIndex(100000000 + (i32)p.subClass);
		list.push_back(e);
		if(p.team == 0) red += p.kills; else blue += p.kills;
	}
	LOG("Game :: time over, red %d - blue %d", red, blue);
	replication.SendGameEnd(list.data(), (i32)list.size(), red, blue, (u32)(TimeDiffSec(TimeDiff(tGameStarted, localTime)) * 1000.0));
}

void Game::OnPlayerReturnToChannel(ClientHandle clientHd)
{
	auto found = playerMap.find(clientHd);
	if(found == playerMap.end()) {
		WARN("Client is not a player of this game (clientHd=%x)", clientHd);
		return;
	}
	Player& p = *found->second;
	if(p.returnSent) return;
	p.returnSent = true;

	World::Player& player = world.GetPlayer(p.playerIndex);
	const i32* configIP = Config().HubServerPublicIP[0] != 0 ? Config().HubServerPublicIP : Config().HostIP;
	i32 hubIP[4] = { configIP[0], configIP[1], configIP[2], configIP[3] };
	if(hubIP[0] == 0 && IsClientOnLoopback(replication.server, clientHd)) {
		hubIP[0] = 127;
		hubIP[1] = 0;
		hubIP[2] = 0;
		hubIP[3] = 1;
	}
	replication.SendDoConnectChannel(clientHd, player.name.data(), hubIP, (u16)Config().HubServerPort);
}

void Game::OnPlayerJump(ClientHandle clientHd, ActorUID actorUID, f32 rotate, f32 moveDirX, f32 moveDirY, i32 actionID)
{
	Player& p = *playerMap.at(clientHd);
	World::Player& player = world.GetPlayer(p.playerIndex);
	ASSERT(player.clientHd == clientHd);

	(void)actionID;
	player.input.jump = 1;
}

void Game::OnPlayerWeaponFire(ClientHandle clientHd, f32 aimYaw)
{
	Player& p = *playerMap.at(clientHd);
	World::Player& player = world.GetPlayer(p.playerIndex);
	ASSERT(player.clientHd == clientHd);

	player.weaponFired = true;
	player.weaponAimYaw = aimYaw;
	world.OnWeaponAimPacket(player, aimYaw);
}

void Game::OnPlayerWeaponStateRelay(ClientHandle clientHd, ActorUID ownerUID, i32 state, u8 chargeLevel, u8 firingCombo)
{
	Player& p = *playerMap.at(clientHd);
	World::Player& player = world.GetPlayer(p.playerIndex);
	ASSERT(player.clientHd == clientHd);

	if(ownerUID == ActorUID::INVALID) ownerUID = player.Main().UID;
	world.OnWeaponState(player, state, chargeLevel, firingCombo);
	const WeaponIndex weapon = player.mainCharaID == 0 ? player.mainWeapon : player.subWeapon;
	replication.RelayWeaponState(clientHd, ownerUID, (i32)weapon, state, player.chargeLevel, firingCombo);
}

void Game::OnPlayerInteraction(ClientHandle clientHd, ActorUID targetUID, LocalActorID selfLocal)
{
	Player& p = *playerMap.at(clientHd);
	World::Player& player = world.GetPlayer(p.playerIndex);
	ASSERT(player.clientHd == clientHd);
	LOG("Interaction :: %ls self=%u target uid=%u", player.name.data(), (u32)selfLocal, (u32)targetUID);
	if(targetUID != ActorUID::INVALID) world.PlayerInteract(player, targetUID);
}

void Game::OnPlayerToggleSkill(ClientHandle clientHd, SkillID skillID, bool on)
{
	Player& p = *playerMap.at(clientHd);
	World::Player& player = world.GetPlayer(p.playerIndex);
	ASSERT(player.clientHd == clientHd);
	LOG("Toggle :: %ls request skill=%d %s", player.name.data(), (i32)skillID, on ? "on" : "off");
	if(on) world.ToggleOn(player, skillID, player.body->GetWorldPos());
	else world.ToggleOff(player);
}

bool Game::IsWeaponFireObject(ClientHandle clientHd, const wchar* name, u16 len)
{
	Player& p = *playerMap.at(clientHd);
	const World::Player& player = world.GetPlayer(p.playerIndex);
	ASSERT(player.clientHd == clientHd);
	const WeaponIndex weapon = (player.mainCharaID & 1) == 0 ? player.mainWeapon : player.subWeapon;
	const WeaponFiring* wf = GetGameXmlContent().FindWeaponFiring((i32)weapon, player.Main().stance);
	if(wf && wf->fireDummy.empty()) return len == 10 && EA::StdC::Strncmp(name, L"Scene Root", 10) == 0;
	if(!wf) return false;
	auto matches = [name, len](const eastl::fixed_string<char,32,false>& dummy) {
		if(dummy.size() != len) return false;
		for(u16 i = 0; i < len; i++) if((wchar)dummy[i] != name[i]) return false;
		return true;
	};
	return matches(wf->fireDummy) || (!wf->chargeDummy.empty() && matches(wf->chargeDummy));
}

void Game::OnPlayerWeaponShot(ClientHandle clientHd, const vec3& origin, const vec2& dir, f32 distance, const u8* rawPacket, i32 rawSize)
{
	Player& p = *playerMap.at(clientHd);
	World::Player& player = world.GetPlayer(p.playerIndex);
	ASSERT(player.clientHd == clientHd);

	auto sid = replication.server->clientHandle2IDMap.find(clientHd);
	if(sid == replication.server->clientHandle2IDMap.end()) {
		WARN("Client is no longer connected (clientHd=%x)", clientHd);
		return;
	}
	const auto& ip = replication.server->clientInfo[sid->second].ip;
	const auto& host = Config().HostIP;
	const bool isHost = ip[0] == 127 || (ip[0] == host[0] && ip[1] == host[1] && ip[2] == host[2] && ip[3] == host[3]);
	player.shotLeadSec = isHost ? 0.0f : Config().ShotLeadMs / 1000.0f;

	world.OnWeaponShotPacket(player, origin, dir, distance, rawPacket, rawSize);
}

void Game::OnPlayerCastSkill(ClientHandle clientHd, ActorUID actorUID, const PlayerInputCastSkill& cast, const Cl::CQ_PlayerCastSkill::PosStruct& posInfo)
{
	Player& p = *playerMap.at(clientHd);
	World::Player& player = world.GetPlayer(p.playerIndex);
	ASSERT(player.clientHd == clientHd);

	player.input.cast = cast;
	player.input.cast.clientTime = posInfo.clientTime;

	RotationHumanoid rot = { posInfo.rot.x, posInfo.rot.y, posInfo.rot.z };
	// TODO: convert clientTime to localTime
	OnPlayerUpdatePosition(clientHd, actorUID, f2v(posInfo.pos), f2v(posInfo.moveDir), rot, posInfo.speed, ActionStateID::INVALID, 0);

	LOG("OnPlayerCastSkill :: (%f, %f, %f) targets=%d rot=(%.3f, %.3f, %.3f) moveDir=(%.2f, %.2f)", cast.pos.x, cast.pos.y, cast.pos.z, (i32)cast.targetList.size(), posInfo.rot.x, posInfo.rot.y, posInfo.rot.z, posInfo.moveDir.x, posInfo.moveDir.y);
}

void Game::OnPlayerExecuteSkill(ClientHandle clientHd, SkillID skillID, const vec3& targetPos, LocalActorID target)
{
	Player& p = *playerMap.at(clientHd);
	World::Player& player = world.GetPlayer(p.playerIndex);
	if(player.casting.skillID == skillID) {
		if(targetPos.x != 0 || targetPos.y != 0) player.casting.castPos = targetPos;
		if(target != LocalActorID::INVALID) {
			const ActorUID uid = replication.GetWorldActorUID(clientHd, target);
			if(uid != ActorUID::INVALID) player.casting.target = uid;
		}
	}
	LOG("Cast :: %ls execute request skill=%d (casting %d) pos=(%.0f, %.0f) target=%d", player.name.data(), (i32)skillID, (i32)player.casting.skillID, targetPos.x, targetPos.y, (i32)player.casting.target);
	replication.SendExecuteSkillAck(clientHd, player.Main().UID, skillID);
	if(player.casting.skillID == skillID) world.ReleaseCast(player);
}

void Game::OnPlayerGameIsReady(ClientHandle clientHd)
{
	const i32 READY_WAIT = 3000;

	Player& p = *playerMap.at(clientHd);
	World::Player& player = world.GetPlayer(p.playerIndex);
	ASSERT(player.clientHd == clientHd);

	if(phase == Phase::WaitingForFirstPlayer) {
		phase = Phase::WaitingForReady;
		phaseTime = TimeAdd(localTime, TimeMsToTime(READY_WAIT));
		replication.SendGameReady(clientHd, READY_WAIT, 0, player.userID);
	}
	else {
		replication.SendGameReady(clientHd, READY_WAIT, MAX(0, READY_WAIT - (i32)TimeDurationMs(localTime, phaseTime)), player.userID);
	}
}


bool Game::ParseChatCommand(ClientHandle clientHd, const wchar* msg, const i32 len)
{
	if(!Config().DevMode) return false; // don't allow command when dev mode is not enabled

	// null terminate
	eastl::fixed_string<wchar,1024,true> msgBuff;
	msgBuff.assign(msg, len);
	msg = msgBuff.data();

	Player& p = *playerMap.at(clientHd);

	static ActorUID lastLegoActorUID = ActorUID::INVALID;

	if(msg[0] == L'!') {
		msg++;

		if(EA::StdC::Strcmp(msg, L"lego") == 0) {
			// TODO: restore?
			/*
			World::Player* playerActor = world.FindPlayer(player.actorUID); // TODO: find currently active actor
			ASSERT(playerActor);
			const vec3 pos = playerActor->Main().body->pos;

			World::Player& actor = world.SpawnPlayerMasters(-1, L"legomage15", L"MEME", (ClassType)18, SkinIndex::DEFAULT, ClassType::Lua, SkinIndex::DEFAULT, pos);
			actor.input.rot = playerActor->input.rot;

			// trigger second emote
			actor.input.actionState = ActionStateID::EMOTION_BEHAVIORSTATE;
			actor.input.actionParam1 = 2;

			lastLegoActorUID = actor.UID;

			SendDbgMsg(clientID, LFMT(L"Actor spawned at (%g, %g, %g)", pos.x, pos.y, pos.z));
			return true;
			*/
		}

		if(EA::StdC::Strcmp(msg, L"delete") == 0) {
			// TODO: restore?
			/*
			world.DestroyPlayerActor(lastLegoActorUID);

			SendDbgMsg(clientID, LFMT(L"Actor destroyed (%u)", lastLegoActorUID));
			return true;
			*/
		}

		i32 event = 0;
		if(EA::StdC::Sscanf(msg, L"e %d", &event) == 1) {
			replication.SendChatMessageToClient(clientHd, L"Dbg", EChatType::NOTICE_CHAT, LFMT(L"Event (%d)", event));
			replication.SendClientLevelEvent(clientHd, event);
			return true;
		}

		i32 eventSeq = 0;
		if(EA::StdC::Sscanf(msg, L"es %d", &eventSeq) == 1) {
			replication.SendChatMessageToClient(clientHd, L"Dbg", EChatType::NOTICE_CHAT, LFMT(L"Event Sequence (%d)", eventSeq));
			replication.SendClientLevelEventSeq(clientHd, eventSeq);
			return true;
		}

		// Spawn a wall
		// NOTE: Walls probably spawn on an "area point" (Area.xml)
		if(EA::StdC::Strcmp(msg, L"wall") == 0) {
			World::Player& playerActor = world.GetPlayer(p.playerIndex); // TODO: find currently active actor
			const vec3 pos = playerActor.body->GetWorldPos();

			// is lovalID used for anything?
			static i32 localID = 37;
			World::ActorDynamic& dyn = world.SpawnDynamic(CreatureIndex(110042602), localID++);
			dyn.pos = pos;

			SendDbgMsg(clientHd, LFMT(L"Actor spawned at (%g, %g, %g)", pos.x, pos.y, pos.z));
			return true;
		}

		// TODO:
		// - Spawn all walls
		// - Make them have a physical body (box)
	}

	return false;
}

void Game::SendDbgMsg(ClientHandle clientHd, const wchar* msg)
{
	replication.SendChatMessageToClient(clientHd, L"System", EChatType::NOTICE, msg);
}
