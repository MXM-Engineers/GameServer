#pragma once
#include <common/base.h>
#include <common/protocol.h>
#include <common/network.h>
#include <common/utils.h>
#include <EASTL/fixed_list.h>
#include <EASTL/fixed_hash_map.h>
#include "world.h"
#include "game.h"
#include "debug/window.h"
#include <math.h>

inline bool IsFinite(f32 v)
{
	return isfinite(v);
}

struct AccountData;

struct Game
{
	enum {
		MAX_PLAYERS = 16
	};

	struct SpawnPoint
	{
		vec3 pos;
		vec3 rot;
	};

	struct Player
	{
		const ClientHandle clientHd;
		const AccountUID accountUID;
		const WideString& name;
		const u32 playerIndex;
		bool returnSent = false;
		u8 staffType = 0; // 0 normal, 1 GM, 2 NC

		Player(ClientHandle clientHd_, AccountUID accountUID_, const WideString& name_, u32 playerIndex_):
			clientHd(clientHd_),
			accountUID(accountUID_),
			name(name_),
			playerIndex(playerIndex_)
		{

		}

		inline bool IsBot() const { return clientHd == ClientHandle::INVALID; }
	};

	struct Bot
	{
		const u32 playerIndex;
		Time tNextAction = Time::ZERO;

		explicit Bot(u32 playerIndex_): playerIndex(playerIndex_) {}
	};

	enum class Phase: u8
	{
		WaitingForFirstPlayer,
		WaitingForReady,
		PreGame,
		Game
	};

	World world;
	Replication replication;

	eastl::fixed_list<Player,MAX_PLAYERS,false> playerList;
	hash_map<ClientHandle, decltype(playerList)::iterator,MAX_PLAYERS> playerMap;

	eastl::array<eastl::fixed_vector<SpawnPoint,128,false>, (i32)Faction::_COUNT> mapSpawnPoints;

	Time startTime;
	Time tGameStarted = Time::ZERO;
	bool gameEnded = false;
	Time tGameEnded = Time::ZERO;
	bool sentBackToLobby = false;
	void EndGame();
	Time localTime;

	Time phaseTime = Time::ZERO;
	Phase phase = Phase::WaitingForFirstPlayer;

	Dbg::GameUID dbgGameUID;

	World::Player* lego = nullptr;
	vec2 legoDir = vec2(1, 0);
	i32 legoAngle = 0;
	u32 legoLastStep = 0;

	World::Player* clone = nullptr;

	eastl::fixed_list<Bot,MAX_PLAYERS,false> botList;

	void Init(Server* server_, const In::MQ_CreateGame& gameInfo, const eastl::array<ClientHandle,MAX_PLAYERS>& playerClientHdList);
	void Cleanup();

	void Update(Time localTime_);

	bool LoadMap();

	void OnPlayerDisconnect(ClientHandle clientHd);
	void OnPlayerReadyToLoad(ClientHandle clientHd);
	void OnPlayerGetCharacterInfo(ClientHandle clientHd, ActorUID actorUID);
	void OnPlayerUpdatePosition(ClientHandle clientHd, ActorUID actorUID, const vec3& pos, const vec2& dir, const RotationHumanoid& rot, f32 speed, ActionStateID action, f32 clientTime);
	void OnPlayerUpdateRotation(ClientHandle clientHd, ActorUID actorUID, const RotationHumanoid& rot);
	void OnPlayerChatMessage(ClientHandle clientHd, i32 chatType, const wchar* msg, i32 msglen);
	void OnPlayerChatWhisper(ClientHandle clientHd, const wchar* destNick, const wchar* msg);
	void OnPlayerGmCommand(ClientHandle clientHd, const wchar* text, i32 len);
	void OnPlayerSetLeaderCharacter(ClientHandle clientHd, LocalActorID characterID, SkinIndex skinIndex);
	void OnPlayerSyncActionState(ClientHandle clientHd, ActorUID actorUID, ActionStateID state, i32 param1, i32 param2, f32 rotate, f32 upperRotate);
	void OnPlayerLoadingComplete(ClientHandle clientHd);
	void OnPlayerGameIsReady(ClientHandle clientHd);
	void OnPlayerGameMapLoaded(ClientHandle clientHd);
	void OnPlayerTag(ClientHandle clientHd, ActorUID actorUID);
	void OnPlayerReturnToChannel(ClientHandle clientHd);
	void OnPlayerJump(ClientHandle clientHd, ActorUID actorUID, f32 rotate, f32 moveDirX, f32 moveDirY, i32 actionID = 0);
	void OnPlayerWeaponFire(ClientHandle clientHd, f32 aimYaw);
	void OnPlayerWeaponStateRelay(ClientHandle clientHd, ActorUID ownerUID, i32 state, u8 chargeLevel, u8 firingCombo);
	void OnPlayerWeaponShot(ClientHandle clientHd, const vec3& origin, const vec2& dir, f32 distance, const u8* rawPacket, i32 rawSize);
	void OnPlayerCastSkill(ClientHandle clientHd, ActorUID actorUID, const PlayerInputCastSkill& cast, const Cl::CQ_PlayerCastSkill::PosStruct& posInfo);
	void OnPlayerToggleSkill(ClientHandle clientHd, SkillID skillID, bool on);
	void OnPlayerInteraction(ClientHandle clientHd, ActorUID targetUID, LocalActorID selfLocal);
	bool IsWeaponFireObject(ClientHandle clientHd, const wchar* name, u16 len);
	void OnPlayerExecuteSkill(ClientHandle clientHd, SkillID skillID, const vec3& targetPos, LocalActorID target);

	bool ParseChatCommand(ClientHandle clientHd, const wchar* msg, const i32 len);
	void SendDbgMsg(ClientHandle clientHd, const wchar* msg);
};
