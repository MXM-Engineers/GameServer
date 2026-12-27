#include "world.h"

void WorldHub::Init(HubReplication* replication_)
{
	replication = replication_;
	nextActorUID = 1;
}

void WorldHub::Update(Time localTime_)
{
	ProfileFunction();

	localTime = localTime_;

	// update jukebox
	if(jukebox.UID != ActorUID::INVALID) {
		if(jukebox.currentSong.songID != SongID::INVALID) {
			if(TimeDiffSec(TimeDiff(jukebox.playStartTime, localTime)) >= jukebox.currentSong.lengthInSec) {
				jukebox.currentSong = {};
			}
		}

		if(jukebox.currentSong.songID == SongID::INVALID) {
			if(!jukebox.queue.empty()) {
				jukebox.currentSong = jukebox.queue.front();
				jukebox.queue.pop_front();
				jukebox.playStartTime = localTime;
			}
		}

		// replicate
		HubReplication::ActorJukebox rjb;
		rjb.actorUID = jukebox.UID;
		rjb.docID = jukebox.docID;
		rjb.pos = jukebox.pos;
		rjb.dir = jukebox.dir;
		rjb.localID = jukebox.localID;
		rjb.spawnAnim = jukebox.spawnAnim;
		rjb.ownerID = jukebox.ownerID;
		rjb.dirToNearPC = jukebox.dirToNearPC;
		rjb.wanderDist = jukebox.wanderDist;
		rjb.tagID = jukebox.tagID;
		rjb.faction = jukebox.faction;
		rjb.actionState = jukebox.actionState;
		rjb.seed = jukebox.seed;
		rjb.type = jukebox.type;


		if(jukebox.currentSong.songID != SongID::INVALID) {
			rjb.playPosition = (i32)round(TimeDiffSec(TimeDiff(jukebox.playStartTime, localTime)));
			rjb.playStartTime = jukebox.playStartTime;
			rjb.currentSong = { jukebox.currentSong.songID, jukebox.currentSong.requesterNick };
		}
		else {
			rjb.playPosition = 0;
			rjb.playStartTime = Time::ZERO;
			rjb.currentSong = { SongID::INVALID };
		}

		foreach(it, jukebox.queue) {
			rjb.tracks.push_back({ it->songID, it->requesterNick });
		}

		replication->FramePushJukebox(rjb);
	}

	// players
	foreach(it, actorPlayerList) {
		const ActorPlayer& actor = *it;

		HubReplication::ActorPlayer rfl;
		rfl.parentActorUID = actor.parentActorUID;
		rfl.actorUID = actor.UID;
		rfl.docID = actor.docID;
		rfl.pos = actor.pos;
		rfl.dir = actor.dir;
		rfl.eye = actor.eye;
		rfl.rotate = actor.rotate;
		rfl.upperRotate = actor.upperRotate;
		rfl.speed = actor.speed;
		rfl.actionState = actor.actionState;
		rfl.actionParam1 = actor.actionParam1;
		rfl.actionParam2 = actor.actionParam2;
		rfl.classType = actor.classType;
		rfl.skinIndex = actor.skinIndex;
		rfl.spawnAnim = actor.spawnAnim;
		rfl.ownerID = actor.ownerID;
		rfl.dirToNearPC = actor.dirToNearPC;
		rfl.wanderDist = actor.wanderDist;
		rfl.tagID = actor.tagID;
		rfl.faction = actor.faction;
		rfl.seed = actor.seed;


		rfl.name = actor.name;
		rfl.guildTag = actor.guildTag;
		rfl.accountLevel = actor.accountLevel;
		rfl.accountExp = actor.accountExp;
		rfl.displayTitle = actor.displayTitle;
		rfl.statTitle = actor.statTitle;
		rfl.badgeType = actor.badgeType;
		rfl.badgeTierLevel = actor.badgeTierLevel;

		replication->FramePushPlayerActor(rfl);
	}

	// clear action state
	foreach(it, actorPlayerList) {
		it->actionState = ActionStateID::INVALID;
		it->actionParam1 = -1;
		it->actionParam2 = -1;
	}


	// npcs
	foreach(it, actorNpcList) {
		const ActorNpc& actor = *it;

		HubReplication::ActorNpc rfl;
		rfl.actorUID = actor.UID;
		rfl.type = actor.type;
		rfl.docID = actor.docID;
		rfl.pos = actor.pos;
		rfl.dir = actor.dir;
		rfl.localID = actor.localID;
		rfl.faction = actor.faction;
		rfl.spawnAnim = actor.spawnAnim;
		rfl.ownerID = actor.ownerID;
		rfl.dirToNearPC = actor.dirToNearPC;
		rfl.wanderDist = actor.wanderDist;
		rfl.tagID = actor.tagID;
		rfl.actionState = actor.actionState;
		rfl.seed = actor.seed;


		replication->FramePushNpcActor(rfl);
	}
}

ActorUID WorldHub::NewActorUID()
{
	return (ActorUID)nextActorUID++;
}

WorldHub::ActorPlayer& WorldHub::SpawnPlayerActor(i32 clientID, ClassType classType, SkinIndex skinIndex, const wchar* name, const wchar* guildTag)
{
	ActorUID actorUID = NewActorUID();

	actorPlayerList.emplace_back(actorUID, ActorUID::INVALID);
	ActorPlayer& actor = actorPlayerList.back();
	actor.type = 1;
	actor.docID = (CreatureIndex)(100000000 + (i32)classType);
	actor.rotate = 0;
	actor.speed = 0;
	actor.actionState = ActionStateID::INVALID;
	actor.actionParam1 = -1;
	actor.actionParam2 = -1;
	actor.faction = (i32)TeamType::RED;
	actor.classType = classType;
	actor.skinIndex = skinIndex;
	actor.name = name;
	actor.guildTag = guildTag;

	actorPlayerMap.emplace(actorUID, --actorPlayerList.end());
	return actor;
}

WorldHub::ActorPlayer& WorldHub::SpawnPlayerSubActor(i32 clientID, ActorUID parentActorUID, ClassType classType, SkinIndex skinIndex)
{
	const ActorPlayer* parent = FindPlayerActor(parentActorUID);
	ASSERT(parent);

	// TODO: probably should deduplicate this code at some point
	ActorUID actorUID = NewActorUID();

	actorPlayerList.emplace_back(actorUID, parentActorUID);
	ActorPlayer& actor = actorPlayerList.back();
	actor.type = 1;
	actor.docID = (CreatureIndex)(100000000 + (i32)classType);
	actor.rotate = 0;
	actor.speed = 0;
	actor.actionState = ActionStateID::INVALID;
	actor.actionParam1 = -1;
	actor.actionParam2 = -1;
	actor.faction = (i32)TeamType::RED;
	actor.classType = classType;
	actor.skinIndex = skinIndex;
	actor.name = parent->name;
	actor.guildTag = parent->guildTag;
	actor.accountLevel = parent->accountLevel;
	actor.accountExp = parent->accountExp;
	actor.displayTitle = parent->displayTitle;
	actor.statTitle = parent->statTitle;
	actor.badgeType = parent->badgeType;
	actor.badgeTierLevel = parent->badgeTierLevel;

	actorPlayerMap.emplace(actorUID, --actorPlayerList.end());
	return actor;
}

WorldHub::ActorNpc& WorldHub::SpawnNpcActor(CreatureIndex docID, i32 localID)
{
	ActorUID actorUID = NewActorUID();

	actorNpcList.emplace_back(actorUID);
	ActorNpc& actor = actorNpcList.back();
	actor.type = 1;
	actor.docID = (CreatureIndex)docID;
	actor.eye = vec3(0, 0, 0);
	actor.rotate = 0;
	actor.speed = 0;
	actor.actionState = ActionStateID::INVALID;
	actor.actionParam1 = -1;
	actor.actionParam2 = -1;
	actor.localID = localID;
	actor.faction = 0;

	actorNpcMap.emplace(actorUID, --actorNpcList.end());
	return actor;
}

WorldHub::ActorJukebox& WorldHub::SpawnJukeboxActor(CreatureIndex docID, i32 localID, const vec3& pos, const vec3& dir)
{
	ASSERT(jukebox.UID == ActorUID::INVALID);

	new(&jukebox) ActorJukebox(NewActorUID());
	jukebox.type = 1;
	jukebox.docID = (CreatureIndex)docID;
	jukebox.pos = pos;
	jukebox.dir = dir;
	jukebox.eye = vec3(0, 0, 0);
	jukebox.rotate = 0;
	jukebox.speed = 0;
	jukebox.actionState = ActionStateID::INVALID;
	jukebox.actionParam1 = -1;
	jukebox.actionParam2 = -1;
	jukebox.localID = localID;
	return jukebox;
}

WorldHub::ActorPlayer* WorldHub::FindPlayerActor(ActorUID actorUID) const
{
	auto it = actorPlayerMap.find(actorUID);
	if(it == actorPlayerMap.end()) return nullptr;
	return &(*it->second);
}

WorldHub::ActorNpc* WorldHub::FindNpcActor(ActorUID actorUID) const
{
	auto it = actorNpcMap.find(actorUID);
	if(it == actorNpcMap.end()) return nullptr;
	return &(*it->second);
}

WorldHub::ActorNpc* WorldHub::FindNpcActorByCreatureID(CreatureIndex docID)
{
	foreach(it, actorNpcList) {
		if(it->docID == docID) {
			return &(*it);
		}
	}
	return nullptr;
}


bool WorldHub::DestroyPlayerActor(ActorUID actorUID)
{
	auto actorIt = actorPlayerMap.find(actorUID);
	if(actorIt == actorPlayerMap.end()) return false;

	actorPlayerList.erase(actorIt->second);
	actorPlayerMap.erase(actorIt);
	return true;
}
