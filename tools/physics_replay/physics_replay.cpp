#include <common/base.h>
#include <common/logger.h>
#include <common/utils.h>
#include <mxm/core.h>
#include <mxm/game_content.h>
#include <servers/game/physics.h>
#include <servers/game/replication.h>
#include <servers/game/world.h>
#include <tinyxml2.h>
#include <EASTL/fixed_map.h>
#include <EASTL/fixed_set.h>
#include <EASTL/fixed_vector.h>
#include <EASTL/utility.h>

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>


using namespace tinyxml2;

static constexpr u32 kMaxPlayers = 10;
static constexpr u32 kMaxTargets = 10;
static constexpr CreatureIndex CI_WALL = CreatureIndex(110042602);
#ifdef _WIN32
#include <windows.h>
#ifdef _MSC_VER
#include <crtdbg.h>
#endif

static LONG WINAPI ReplayUnhandledException(EXCEPTION_POINTERS* info)
{
	const DWORD code = (info && info->ExceptionRecord) ? info->ExceptionRecord->ExceptionCode : 0;
	fprintf(stderr, "physics_replay: error: unhandled exception 0x%08lx\n", (unsigned long)code);
	fflush(stderr);
	TerminateProcess(GetCurrentProcess(), 1);
	return EXCEPTION_EXECUTE_HANDLER;
}
#endif

static void HeadlessProcess()
{
#ifdef _WIN32
	SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
	SetUnhandledExceptionFilter(ReplayUnhandledException);
#ifdef _MSC_VER
	_set_error_mode(_OUT_TO_STDERR);
	_set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
	_CrtSetReportMode(_CRT_WARN, 0);
	_CrtSetReportMode(_CRT_ERROR, 0);
	_CrtSetReportMode(_CRT_ASSERT, 0);
	_CrtSetReportFile(_CRT_WARN, _CRTDBG_FILE_STDERR);
	_CrtSetReportFile(_CRT_ERROR, _CRTDBG_FILE_STDERR);
	_CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
#endif
#endif
}

static bool Fail(const char* fmt, ...)
{
	fputs("physics_replay: error: ", stderr);
	va_list args;
	va_start(args, fmt);
	vfprintf(stderr, fmt, args);
	va_end(args);
	fputc('\n', stderr);
	return false;
}

static bool ReqInt(const XMLElement* e, const char* name, int* out)
{
	if(!e || e->QueryIntAttribute(name, out) != XML_SUCCESS) return Fail("%s missing int %s", e ? e->Name() : "?", name);
	return true;
}

static bool ReqU32(const XMLElement* e, const char* name, u32* out)
{
	unsigned v = 0;
	if(!e || e->QueryUnsignedAttribute(name, &v) != XML_SUCCESS) return Fail("%s missing u32 %s", e ? e->Name() : "?", name);
	*out = (u32)v;
	return true;
}

static bool ReqU64(const XMLElement* e, const char* name, u64* out)
{
	uint64_t v = 0;
	if(!e || e->QueryUnsigned64Attribute(name, &v) != XML_SUCCESS) return Fail("%s missing u64 %s", e ? e->Name() : "?", name);
	*out = (u64)v;
	return true;
}

static bool ReqF32(const XMLElement* e, const char* name, f32* out)
{
	if(!e || e->QueryFloatAttribute(name, out) != XML_SUCCESS) return Fail("%s missing f32 %s", e ? e->Name() : "?", name);
	return true;
}

static bool ReqF64(const XMLElement* e, const char* name, f64* out)
{
	if(!e || e->QueryDoubleAttribute(name, out) != XML_SUCCESS) return Fail("%s missing f64 %s", e ? e->Name() : "?", name);
	return true;
}

static bool ReqStr(const XMLElement* e, const char* name, const char** out)
{
	if(!e) return Fail("missing element for %s", name);
	*out = e->Attribute(name);
	if(!*out) return Fail("%s missing %s", e->Name(), name);
	return true;
}

static bool ParseKind(const char* s, World::InputKind* out)
{
	if(!s) return false;
	if(strcmp(s, "Movement") == 0) { *out = World::InputKind::Movement; return true; }
	if(strcmp(s, "Rotation") == 0) { *out = World::InputKind::Rotation; return true; }
	if(strcmp(s, "Action") == 0) { *out = World::InputKind::Action; return true; }
	if(strcmp(s, "Jump") == 0) { *out = World::InputKind::Jump; return true; }
	if(strcmp(s, "Tag") == 0) { *out = World::InputKind::Tag; return true; }
	if(strcmp(s, "Cast") == 0) { *out = World::InputKind::Cast; return true; }
	return false;
}

struct UidMaps
{
	eastl::fixed_map<u32, u32, 64, true> origToReal;
	eastl::fixed_map<u32, u32, 64, true> realToOrig;
};

static bool ResolveOrig(const UidMaps& maps, World& world, u32 orig, u32* real)
{
	auto it = maps.origToReal.find(orig);
	if(it != maps.origToReal.end()) {
		*real = it->second;
		return true;
	}
	const ActorUID uid = (ActorUID)orig;
	if(world.FindMasterActor(uid) || world.FindNpcActor(uid) || world.actorDynamicMap.find(uid) != world.actorDynamicMap.end()) {
		*real = orig;
		return true;
	}
	return Fail("unknown actor_uid %u", orig);
}

static u32 OrigOf(const UidMaps& maps, u32 real)
{
	auto it = maps.realToOrig.find(real);
	if(it != maps.realToOrig.end()) return it->second;
	return real;
}

static void MapUid(UidMaps& maps, u32 orig, u32 real)
{
	maps.origToReal[orig] = real;
	maps.realToOrig[real] = orig;
}

struct OutFile
{
	FILE* file = nullptr;
	char runId[256];
	u64 seq = 0;
};

static bool WriteEvent(OutFile& out, u64 qpc, const char* event, const char* fields)
{
	char line[4096];
	const int n = snprintf(line, sizeof(line),
		"{\"schema\":1,\"source\":\"server\",\"run_id\":\"%s\",\"pid\":0,\"qpc_ns\":%llu,\"seq\":%llu,\"event\":\"%s\"%s%s}\n",
		out.runId,
		(unsigned long long)qpc,
		(unsigned long long)++out.seq,
		event,
		(fields && fields[0]) ? "," : "",
		fields ? fields : "");
	if(n <= 0 || (size_t)n >= sizeof(line)) return Fail("record too large event=%s", event);
	if(fwrite(line, 1, (size_t)n, out.file) != (size_t)n) return Fail("write failed");
	return true;
}

static bool ParseTargets(const XMLElement* e, World& world, const UidMaps& maps, World::Player::Input& input)
{
	for(const XMLElement* t = e->FirstChildElement(); t; t = t->NextSiblingElement()) {
		if(strcmp(t->Name(), "Target") != 0) return Fail("unexpected %s child %s", e->Name(), t->Name());
		u32 orig = 0;
		if(!ReqU32(t, "uid", &orig)) return false;
		u32 real = 0;
		if(!ResolveOrig(maps, world, orig, &real)) return false;
		if(input.cast.targetList.size() >= kMaxTargets) return Fail("Target exceeds capacity %u", kMaxTargets);
		input.cast.targetList.push_back((ActorUID)real);
	}
	return true;
}

static bool ParseInputFields(const XMLElement* e, World::InputKind kind, World::Player::Input& input)
{
	input = World::Player::Input{};
	if(!ReqF32(e, "dx", &input.moveDir.x)) return false;
	if(!ReqF32(e, "dy", &input.moveDir.y)) return false;
	if(!ReqF32(e, "speed", &input.speed)) return false;
	if(!ReqF32(e, "mx", &input.moveTo.x)) return false;
	if(!ReqF32(e, "my", &input.moveTo.y)) return false;
	if(!ReqF32(e, "mz", &input.moveTo.z)) return false;
	if(!ReqF32(e, "upper_yaw", &input.rot.upperYaw)) return false;
	if(!ReqF32(e, "upper_pitch", &input.rot.upperPitch)) return false;
	if(!ReqF32(e, "body_yaw", &input.rot.bodyYaw)) return false;
	int action = -1;
	if(!ReqInt(e, "action", &action)) return false;
	input.action = (ActionStateID)action;
	if(!ReqInt(e, "action_param1", &input.actionParam1)) return false;
	if(!ReqInt(e, "action_param2", &input.actionParam2)) return false;
	if(!ReqF32(e, "jump_dx", &input.jumpMoveDir.x)) return false;
	if(!ReqF32(e, "jump_dy", &input.jumpMoveDir.y)) return false;
	if(!ReqF32(e, "jump_yaw", &input.jumpRotate)) return false;
	int skill = -1;
	if(!ReqInt(e, "skill_id", &skill)) return false;
	input.cast.skillID = (SkillID)skill;
	if(!ReqF32(e, "cast_x", &input.cast.pos.x)) return false;
	if(!ReqF32(e, "cast_y", &input.cast.pos.y)) return false;
	if(!ReqF32(e, "cast_z", &input.cast.pos.z)) return false;
	f32 clientT = 0.f;
	if(e->QueryFloatAttribute("client_t", &clientT) == XML_SUCCESS) {
		input.clientTime = clientT;
		input.cast.clientTime = clientT;
	}
	input.jump = kind == World::InputKind::Jump ? 1 : 0;
	input.tag = kind == World::InputKind::Tag ? 1 : 0;
	int jump = input.jump;
	int tag = input.tag;
	if(e->Attribute("jump") && e->QueryIntAttribute("jump", &jump) != XML_SUCCESS) return Fail("invalid jump flag");
	if(e->Attribute("tag") && e->QueryIntAttribute("tag", &tag) != XML_SUCCESS) return Fail("invalid tag flag");
	if((jump != 0 && jump != 1) || (tag != 0 && tag != 1)) return Fail("invalid input flags");
	input.jump = u8(jump);
	input.tag = u8(tag);
	return true;
}

struct EnvSnap
{
	bool present = false;
	u8 mainSlot = 0;
	vec3 pos = vec3(0);
	vec3 vel = vec3(0);
	bool grounded = false;
};

struct ManifestPlayer
{
	u32 index = 0;
	u32 mainUid = 0;
	u32 subUid = 0;
	i32 mainClass = 0;
	i32 subClass = 0;
	u8 team = 0;
	vec3 spawn = vec3(0);
	f32 yaw = 0.f;
	bool seen = false;
};

static bool RestoreEnv(World& world, u32 ownerIndex, const EnvSnap* prev)
{
	for(auto& player : world.players) {
		if(player.index == ownerIndex) continue;
		const EnvSnap& snap = prev[player.index];
		if(!snap.present) continue;
		if(player.mainCharaID != snap.mainSlot) {
			player.mainCharaID = snap.mainSlot;
			const auto& character = GetGameXmlContent().GetMaster(player.Main().classType).character;
			world.physics.ResizeDynamicBody(player.body, f32(character.getActorRadius()), f32(character.getActorHeight()));
		}
		PhysicsBodyState state = world.physics.CaptureBodyState(*player.body);
		state.center.x = snap.pos.x;
		state.center.y = snap.pos.y;
		state.center.z = snap.pos.z + state.feetOffset;
		state.vel = snap.vel;
		state.grounded = snap.grounded;
		world.physics.RestoreBodyState(*player.body, state);
	}
	return true;
}

static bool EmitPostSim(OutFile& out, World& world, const UidMaps& maps, u32 playerCount, i32 gameId, u64 qpc, u32 updateSeq)
{
	const f64 simT = TimeDurationSec(Time::ZERO, world.localTime);
	for(auto& p : world.players) {
		if(p.index >= playerCount) return Fail("player_index %u out of range", p.index);
		const PhysicsDynamicBody& body = *p.body;
		const vec3 pos = body.GetWorldPos();
		const vec3 rot = vec3(p.movement.rot.upperYaw, p.movement.rot.upperPitch, p.movement.rot.bodyYaw);
		const u32 actorUid = OrigOf(maps, (u32)p.Main().UID);
		char fields[2048];
		const int n = snprintf(fields, sizeof(fields),
			"\"game_id\":%d,\"player_index\":%u,\"user_id\":%u,\"client_hd\":%u,\"actor_uid\":%u,\"master_slot\":%u"
			",\"pos_server\":[%.9g,%.9g,%.9g],\"vel\":[%.9g,%.9g,%.9g],\"grounded\":%d"
			",\"move_dir\":[%.9g,%.9g],\"move_speed\":%.9g,\"input_speed\":%.9g"
			",\"move_to\":[%.9g,%.9g,%.9g],\"rot\":[%.9g,%.9g,%.9g]"
			",\"main_chara_id\":%u,\"has_jumped\":%d,\"forced_move\":%d,\"sim_t\":%.17g,\"update_seq\":%u,\"controller_id\":0",
			gameId, p.index, (u32)p.userID, (u32)p.clientHd, actorUid, (u32)p.mainCharaID,
			pos.x, pos.y, pos.z, body.vel.x, body.vel.y, body.vel.z, body.grounded ? 1 : 0,
			p.movement.moveDir.x, p.movement.moveDir.y, p.movement.moveSpeed, p.input.speed,
			p.input.moveTo.x, p.input.moveTo.y, p.input.moveTo.z, rot.x, rot.y, rot.z,
			(u32)p.mainCharaID, p.movement.hasJumped ? 1 : 0, p.movement.forcedMove ? 1 : 0, simT, updateSeq);
		if(n <= 0 || (size_t)n >= sizeof(fields)) return Fail("post_sim too large");
		if(!WriteEvent(out, qpc, "post_sim", fields)) return false;
	}
	return true;
}

static bool EmitTagApplies(OutFile& out, World& world, const UidMaps& maps, i32 gameId, u64 qpc, u8* prevSlot, u32 playerCount)
{
	const f64 simT = TimeDurationSec(Time::ZERO, world.localTime);
	for(auto& p : world.players) {
		if(p.index >= playerCount) continue;
		if(prevSlot[p.index] == p.mainCharaID) continue;
		prevSlot[p.index] = p.mainCharaID;
		char fields[512];
		const int n = snprintf(fields, sizeof(fields),
			"\"game_id\":%d,\"player_index\":%u,\"actor_uid\":%u,\"main_chara_id\":%u,\"class_type\":%d,\"sim_t\":%.17g",
			gameId, p.index, OrigOf(maps, (u32)p.Main().UID), (u32)p.mainCharaID, (i32)p.Main().classType, simT);
		if(n <= 0 || (size_t)n >= sizeof(fields)) return Fail("tag_apply too large");
		if(!WriteEvent(out, qpc, "tag_apply", fields)) return false;
	}
	return true;
}

static bool EmitSkillMeta(OutFile& out, World& world, const UidMaps& maps, i32 gameId, u64 qpc)
{
	Replication::Frame* frame = world.replication->frameCur;
	if(!frame) return true;
	for(const auto& cast : frame->skillCastList) {
		char fields[1536];
		const int n = snprintf(fields, sizeof(fields),
			"\"game_id\":%d,\"actor_uid\":%u,\"skill_id\":%d,\"action_state\":%d"
			",\"cast_pos\":[%.9g,%.9g,%.9g],\"caster_pos\":[%.9g,%.9g,%.9g],\"client_t\":%.9g",
			gameId, OrigOf(maps, (u32)cast.casterUID), (i32)cast.skillID, (i32)cast.actionID,
			cast.castPos.x, cast.castPos.y, cast.castPos.z, cast.casterPos.x, cast.casterPos.y, cast.casterPos.z, cast.clientTime);
		if(n <= 0 || (size_t)n >= sizeof(fields)) return Fail("cast_accept too large");
		if(!WriteEvent(out, qpc, "cast_accept", fields)) return false;
	}
	for(const auto& exec : frame->skillExecList) {
		char fields[1536];
		const int n = snprintf(fields, sizeof(fields),
			"\"game_id\":%d,\"actor_uid\":%u,\"skill_id\":%d,\"action_state\":%d"
			",\"cast_pos\":[%.9g,%.9g,%.9g],\"exec_start\":[%.9g,%.9g,%.9g],\"exec_end\":[%.9g,%.9g,%.9g]"
			",\"move_dir\":[%.9g,%.9g],\"speed\":%.9g,\"move_duration\":%.9g",
			gameId, OrigOf(maps, (u32)exec.casterUID), (i32)exec.skillID, (i32)exec.actionID,
			exec.castPos.x, exec.castPos.y, exec.castPos.z, exec.startPos.x, exec.startPos.y, exec.startPos.z,
			exec.endPos.x, exec.endPos.y, exec.endPos.z, exec.moveDir.x, exec.moveDir.y, exec.speed, exec.moveDuration);
		if(n <= 0 || (size_t)n >= sizeof(fields)) return Fail("skill_exec too large");
		if(!WriteEvent(out, qpc, "skill_exec", fields)) return false;
	}
	return true;
}

static bool RunReplay(const char* inputPath, const char* outputPath)
{
	XMLDocument doc;
	if(doc.LoadFile(inputPath) != XML_SUCCESS) return Fail("failed to load %s: %s", inputPath, doc.ErrorStr());
	const XMLElement* root = doc.FirstChildElement("Replay");
	if(!root) return Fail("root Replay missing");
	int version = 0;
	if(!ReqInt(root, "version", &version)) return false;
	if(version != 1) return Fail("version %d unsupported", version);
	const char* runId = nullptr;
	if(!ReqStr(root, "run_id", &runId)) return false;
	if(strchr(runId, '"') || strchr(runId, '\\') || strchr(runId, '\n')) return Fail("run_id has illegal characters");
	if(strlen(runId) >= 256) return Fail("run_id too long");
	int gameId = 0;
	if(!ReqInt(root, "game_id", &gameId)) return false;
	int mapIndex = 0;
	if(!ReqInt(root, "map_index", &mapIndex)) return false;
	if(mapIndex != (int)MapIndex::PVP_DEATHMATCH) return Fail("map_index %d is not DeathMatch", mapIndex);
	int ownerIndex = 0;
	if(!ReqInt(root, "owner_index", &ownerIndex)) return false;
	const char* timingMode = nullptr;
	if(!ReqStr(root, "timing_mode", &timingMode)) return false;
	const bool exact = strcmp(timingMode, "exact") == 0;
	const bool legacy = strcmp(timingMode, "legacy-derived") == 0;
	if(!exact && !legacy) return Fail("timing_mode %s unsupported", timingMode);
	u32 rngState = 0;
	if(!ReqU32(root, "rng_state", &rngState) || rngState == 0) return Fail("invalid rng_state");
	SetRandState(rngState);

	eastl::fixed_set<i32, 16, false> wallIds;
	eastl::fixed_vector<eastl::pair<i32, i32>, 32, false> gates;
	const XMLElement* scene = root->FirstChildElement("Scene");
	if(scene) {
		for(const XMLElement* child = scene->FirstChildElement(); child; child = child->NextSiblingElement()) {
			if(strcmp(child->Name(), "Wall") == 0) {
				int areaId = 0;
				if(!ReqInt(child, "area_id", &areaId)) return false;
				if(wallIds.find(areaId) != wallIds.end()) return Fail("duplicate Wall area_id %d", areaId);
				wallIds.insert(areaId);
			}
			else if(strcmp(child->Name(), "Gate") == 0) {
				int localId = 0;
				int action = 0;
				if(!ReqInt(child, "local_id", &localId)) return false;
				if(!ReqInt(child, "action", &action)) return false;
				if(gates.size() >= gates.capacity()) return Fail("too many Gate elements");
				gates.push_back({ localId, action });
			}
			else return Fail("unexpected Scene child %s", child->Name());
		}
	}

	ManifestPlayer players[kMaxPlayers];
	u32 playerCount = 0;
	const XMLElement* playersEl = root->FirstChildElement("Players");
	if(!playersEl) return Fail("Players missing");
	for(const XMLElement* p = playersEl->FirstChildElement(); p; p = p->NextSiblingElement()) {
		if(strcmp(p->Name(), "Player") != 0) return Fail("unexpected Players child %s", p->Name());
		int index = 0;
		if(!ReqInt(p, "index", &index)) return false;
		if(index < 0 || index >= (int)kMaxPlayers) return Fail("Player index %d out of range", index);
		if(players[index].seen) return Fail("duplicate Player index %d", index);
		players[index].seen = true;
		players[index].index = (u32)index;
		if(!ReqU32(p, "main_uid", &players[index].mainUid)) return false;
		if(!ReqU32(p, "sub_uid", &players[index].subUid)) return false;
		if(!ReqInt(p, "main_class", &players[index].mainClass)) return false;
		if(!ReqInt(p, "sub_class", &players[index].subClass)) return false;
		int team = 0;
		if(!ReqInt(p, "team", &team)) return false;
		if(team != 0 && team != 1) return Fail("Player team %d invalid", team);
		players[index].team = (u8)team;
		if(!ReqF32(p, "x", &players[index].spawn.x)) return false;
		if(!ReqF32(p, "y", &players[index].spawn.y)) return false;
		if(!ReqF32(p, "z", &players[index].spawn.z)) return false;
		if(!ReqF32(p, "yaw", &players[index].yaw)) return false;
		if((u32)index + 1 > playerCount) playerCount = (u32)index + 1;
	}
	if(playerCount == 0) return Fail("no Player elements");
	for(u32 i = 0; i < playerCount; ++i) {
		if(!players[i].seen) return Fail("Player index gap at %u", i);
	}
	if(ownerIndex < 0 || (u32)ownerIndex >= playerCount) return Fail("owner_index %d out of range", ownerIndex);

	const XMLElement* records = root->FirstChildElement("Records");
	if(!records) return Fail("Records missing");

	LogInit("physics_replay.log", 0);
	TimeInit();
	if(!GameXmlContentLoad()) return Fail("GameXmlContentLoad failed");
	if(!PhysicsInit()) return Fail("PhysicsInit failed");

	const GameXmlContent& content = GetGameXmlContent();
	for(u32 i = 0; i < playerCount; ++i) {
		if(content.masterClassTypeMap.find((ClassType)players[i].mainClass) == content.masterClassTypeMap.end())
			return Fail("unknown main_class %d", players[i].mainClass);
		if(content.masterClassTypeMap.find((ClassType)players[i].subClass) == content.masterClassTypeMap.end())
			return Fail("unknown sub_class %d", players[i].subClass);
	}

	std::unique_ptr<Replication> replica(new Replication());
	replica->Init(nullptr);
	replica->inGameID = gameId;
	replica->mapIndex = MapIndex::PVP_DEATHMATCH;
	World world;
	world.Init(replica.get());
	world.LoadDeathMatchBase();

	for(const auto& gate : gates) {
		World::ActorDynamic* found = nullptr;
		foreach(it, world.actorDynamicList) {
			if(it->localID == gate.first) {
				found = &(*it);
				break;
			}
		}
		if(!found) return Fail("Gate local_id %d not in map dynamics", gate.first);
		found->action = (ActionStateID)gate.second;
	}

	eastl::fixed_set<i32, 16, false> spawnedWalls;
	foreach(it, content.mapPvpDeathMatch.areas) {
		if(wallIds.find(it->ID) == wallIds.end()) continue;
		auto& actor = world.SpawnDynamic(CI_WALL, it->ID);
		actor.pos = it->pos;
		actor.rot = it->rot;
		spawnedWalls.insert(it->ID);
	}
	foreach_const(id, wallIds) {
		if(spawnedWalls.find(*id) == spawnedWalls.end()) return Fail("Wall area_id %d not in map.areas", *id);
	}

	UidMaps maps;
	for(u32 i = 0; i < playerCount; ++i) {
		World::PlayerDescription desc{};
		desc.userID = UserID(i + 1);
		desc.clientHd = (i == (u32)ownerIndex) ? ClientHandle(1) : ClientHandle::INVALID;
		desc.name.assign(L"replay");
		desc.guildTag.assign(L"");
		desc.team = players[i].team;
		desc.masters = { (ClassType)players[i].mainClass, (ClassType)players[i].subClass };
		const auto& master0 = content.GetMaster(desc.masters[0]);
		const auto& master1 = content.GetMaster(desc.masters[1]);
		desc.colliderSize[0] = { (u16)master0.character.getColliderRadius(), (u16)master0.character.getColliderHeight() };
		desc.colliderSize[1] = { (u16)master1.character.getColliderRadius(), (u16)master1.character.getColliderHeight() };
		desc.skills.fill(SkillID::INVALID);
		World::Player& created = world.CreatePlayer(desc, players[i].spawn, RotationHumanoid{ 0.f, 0.f, players[i].yaw });
		if(created.index != i) return Fail("created player_index %u expected %u", created.index, i);
		if(desc.clientHd != ClientHandle::INVALID) replica->OnPlayerConnect(desc.clientHd, created.index);
		MapUid(maps, players[i].mainUid, (u32)created.characters[0]->UID);
		MapUid(maps, players[i].subUid, (u32)created.characters[1]->UID);
	}

	OutFile out;
	memcpy(out.runId, runId, strlen(runId) + 1);
	out.file = fopen(outputPath, "wb");
	if(!out.file) return Fail("failed to open %s", outputPath);
	if(setvbuf(out.file, nullptr, _IONBF, 0) != 0) {
		fclose(out.file);
		return Fail("unbuffered output failed");
	}

	char initFields[256];
	snprintf(initFields, sizeof(initFields), "\"game_id\":%d,\"map_index\":%d,\"player_count\":%u,\"sim_t\":0",
		gameId, mapIndex, playerCount);
	if(!WriteEvent(out, 0, "instance_init", initFields)) {
		fclose(out.file);
		return false;
	}
	for(u32 i = 0; i < playerCount; ++i) {
		const World::Player& wp = world.GetPlayer(i);
		char fields[1024];
		snprintf(fields, sizeof(fields),
			"\"game_id\":%d,\"player_index\":%u,\"user_id\":%u,\"client_hd\":%u,\"master_uid\":%u,\"sub_uid\":%u,\"main_class\":%d,\"sub_class\":%d,\"team\":%u,\"is_bot\":%d,\"spawn\":[%.9g,%.9g,%.9g],\"rot\":[%.9g,%.9g,%.9g]",
			gameId, i, (u32)wp.userID, (u32)wp.clientHd, players[i].mainUid, players[i].subUid,
			players[i].mainClass, players[i].subClass, (u32)players[i].team, wp.clientHd == ClientHandle::INVALID ? 1 : 0,
			players[i].spawn.x, players[i].spawn.y, players[i].spawn.z, 0.f, 0.f, players[i].yaw);
		if(!WriteEvent(out, 0, "player_join", fields)) {
			fclose(out.file);
			return false;
		}
	}

	u8 prevSlot[kMaxPlayers];
	for(u32 i = 0; i < playerCount; ++i) prevSlot[i] = world.GetPlayer(i).mainCharaID;
	u32 begins = 0;
	u32 inputs = 0;
	u32 frames = 0;

	for(const XMLElement* rec = records->FirstChildElement(); rec; rec = rec->NextSiblingElement()) {
		if(strcmp(rec->Name(), "Begin") == 0) {
			u32 orig = 0;
			f64 serverT = 0;
			if(!ReqU32(rec, "actor_uid", &orig)) { fclose(out.file); return false; }
			if(!ReqF64(rec, "server_t", &serverT)) { fclose(out.file); return false; }
			u32 real = 0;
			if(!ResolveOrig(maps, world, orig, &real)) { fclose(out.file); return false; }
			World::ActorMaster* actor = world.FindMasterActor((ActorUID)real);
			if(!actor || !actor->parent) { fclose(out.file); Fail("Begin actor_uid %u is not a master", orig); return false; }
			world.BeginPlayerTimeline(actor->parent->clientHd, (ActorUID)real, serverT);
			if(!world.history->players[actor->parent->index].enabled) {
				fclose(out.file);
				Fail("BeginPlayerTimeline did not enable actor_uid %u", orig);
				return false;
			}
			++begins;
		}
		else if(strcmp(rec->Name(), "Input") == 0) {
			u32 orig = 0;
			const char* kindStr = nullptr;
			f64 receivedT = 0;
			if(!ReqU32(rec, "actor_uid", &orig)) { fclose(out.file); return false; }
			if(!ReqStr(rec, "kind", &kindStr)) { fclose(out.file); return false; }
			if(!ReqF64(rec, "received_t", &receivedT)) { fclose(out.file); return false; }
			f32 clientT = 0.f;
			if(!ReqF32(rec, "client_t", &clientT)) { fclose(out.file); return false; }
			World::InputKind kind;
			if(!ParseKind(kindStr, &kind)) { fclose(out.file); Fail("unknown Input kind %s", kindStr); return false; }
			u32 real = 0;
			if(!ResolveOrig(maps, world, orig, &real)) { fclose(out.file); return false; }
			World::ActorMaster* actor = world.FindMasterActor((ActorUID)real);
			if(!actor || !actor->parent) { fclose(out.file); Fail("Input actor_uid %u is not a master", orig); return false; }
			World::Player::Input input{};
			if(!ParseInputFields(rec, kind, input)) { fclose(out.file); return false; }
			input.clientTime = clientT;
			input.cast.clientTime = clientT;
			if(!ParseTargets(rec, world, maps, input)) { fclose(out.file); return false; }
			int variantIndex = -1;
			if(rec->Attribute("variant_index") && rec->QueryIntAttribute("variant_index", &variantIndex) != XML_SUCCESS) {
				fclose(out.file);
				Fail("Input variant_index invalid");
				return false;
			}
			const bool timestamped = kind == World::InputKind::Movement || kind == World::InputKind::Cast;
			if(!world.QueuePlayerInput(*actor->parent, (ActorUID)real, kind, input, receivedT, timestamped, variantIndex)) {
				fclose(out.file);
				Fail("QueuePlayerInput rejected actor_uid=%u kind=%s received_t=%.17g", orig, kindStr, receivedT);
				return false;
			}
			++inputs;
		}
		else if(strcmp(rec->Name(), "Frame") == 0) {
			u64 qpc = 0;
			u32 updateSeq = 0;
			u64 localNs = 0;
			f64 serverT = 0;
			if(!ReqU64(rec, "qpc_ns", &qpc)) { fclose(out.file); return false; }
			if(!ReqU32(rec, "update_seq", &updateSeq)) { fclose(out.file); return false; }
			if(!ReqU64(rec, "local_time_ns", &localNs)) { fclose(out.file); return false; }
			if(!ReqF64(rec, "server_t", &serverT)) { fclose(out.file); return false; }
			bool sawActor = false;
			bool sawBot = false;
			EnvSnap frameEnv[kMaxPlayers];
			for(const XMLElement* child = rec->FirstChildElement(); child; child = child->NextSiblingElement()) {
				if(strcmp(child->Name(), "Actor") == 0) {
					sawActor = true;
					if(exact) { fclose(out.file); Fail("Actor snapshot forbidden in exact timing_mode"); return false; }
					int playerIndex = 0;
					int mainSlot = 0;
					int grounded = 0;
					if(!ReqInt(child, "player_index", &playerIndex)) { fclose(out.file); return false; }
					if(!ReqInt(child, "main_slot", &mainSlot)) { fclose(out.file); return false; }
					if(playerIndex < 0 || (u32)playerIndex >= playerCount) { fclose(out.file); Fail("Actor player_index %d invalid", playerIndex); return false; }
					if(playerIndex == ownerIndex) { fclose(out.file); Fail("owner Actor snapshot forbidden"); return false; }
					EnvSnap& snap = frameEnv[playerIndex];
					if(!ReqF32(child, "x", &snap.pos.x)) { fclose(out.file); return false; }
					if(!ReqF32(child, "y", &snap.pos.y)) { fclose(out.file); return false; }
					if(!ReqF32(child, "z", &snap.pos.z)) { fclose(out.file); return false; }
					if(!ReqF32(child, "vx", &snap.vel.x)) { fclose(out.file); return false; }
					if(!ReqF32(child, "vy", &snap.vel.y)) { fclose(out.file); return false; }
					if(!ReqF32(child, "vz", &snap.vel.z)) { fclose(out.file); return false; }
					if(!ReqInt(child, "grounded", &grounded)) { fclose(out.file); return false; }
					if(mainSlot != 0 && mainSlot != 1) { fclose(out.file); Fail("Actor main_slot %d invalid", mainSlot); return false; }
					snap.mainSlot = (u8)mainSlot;
					snap.grounded = grounded != 0;
					snap.present = true;
				}
				else if(strcmp(child->Name(), "Dynamic") == 0) {
					int localId = 0;
					int action = 0;
					if(!ReqInt(child, "local_id", &localId) || !ReqInt(child, "action", &action)) {
						fclose(out.file);
						return false;
					}
					World::ActorDynamic* actor = nullptr;
					for(auto& candidate: world.actorDynamicList) {
						if(candidate.localID == localId) actor = &candidate;
					}
					if(!actor) {
						fclose(out.file);
						return Fail("unknown Dynamic local_id %d", localId);
					}
					actor->action = ActionStateID(action);
				}
				else if(strcmp(child->Name(), "BotInput") == 0) {
					sawBot = true;
					if(legacy) { fclose(out.file); Fail("BotInput forbidden in legacy-derived timing_mode"); return false; }
					int playerIndex = 0;
					const char* kindStr = nullptr;
					if(!ReqInt(child, "player_index", &playerIndex)) { fclose(out.file); return false; }
					if(!ReqStr(child, "kind", &kindStr)) { fclose(out.file); return false; }
					if(playerIndex < 0 || (u32)playerIndex >= playerCount) { fclose(out.file); Fail("BotInput player_index %d invalid", playerIndex); return false; }
					if(playerIndex == ownerIndex) { fclose(out.file); Fail("BotInput for owner forbidden"); return false; }
					World::InputKind kind;
					if(!ParseKind(kindStr, &kind)) { fclose(out.file); Fail("unknown BotInput kind %s", kindStr); return false; }
					World::Player::Input input{};
					if(!ParseInputFields(child, kind, input)) { fclose(out.file); return false; }
					if(!ParseTargets(child, world, maps, input)) { fclose(out.file); return false; }
					world.GetPlayer((u32)playerIndex).input = input;
				}
				else {
					fclose(out.file);
					Fail("unexpected Frame child %s", child->Name());
					return false;
				}
			}
			if(legacy && sawActor && !RestoreEnv(world, (u32)ownerIndex, frameEnv)) {
				fclose(out.file);
				return false;
			}
			(void)sawBot;
			if(rec->Attribute("rng_state")) {
				u32 frameRng = 0;
				if(!ReqU32(rec, "rng_state", &frameRng) || frameRng == 0) {
					fclose(out.file);
					return Fail("invalid Frame rng_state");
				}
				SetRandState(frameRng);
			}
			else if(exact) {
				fclose(out.file);
				return Fail("exact Frame rng_state missing");
			}
			world.replication->frameCur->Clear();
			world.Update(Time(localNs), serverT);
			if(!EmitTagApplies(out, world, maps, gameId, qpc, prevSlot, playerCount)) { fclose(out.file); return false; }
			if(!EmitPostSim(out, world, maps, playerCount, gameId, qpc, updateSeq)) { fclose(out.file); return false; }
			if(!EmitSkillMeta(out, world, maps, gameId, qpc)) { fclose(out.file); return false; }
			++frames;
		}
		else {
			fclose(out.file);
			Fail("unexpected Records child %s", rec->Name());
			return false;
		}
	}

	fclose(out.file);
	world.Cleanup();
	PhysContext().Shutdown();
	if(frames == 0 || inputs == 0 || begins == 0) return Fail("capture needs frames, inputs and timeline start");
	printf("physics_replay: ok inputs=%u frames=%u begins=%u\n", inputs, frames, begins);
	return true;
}

int main(int argc, char** argv)
{
	HeadlessProcess();
	if(argc != 3) {
		fputs("physics_replay: error: usage physics_replay INPUT.xml OUTPUT.ndjson\n", stderr);
		return 1;
	}
	return RunReplay(argv[1], argv[2]) ? 0 : 1;
}
