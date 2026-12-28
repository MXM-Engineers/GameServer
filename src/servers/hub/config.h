#pragma once
#include <common/base.h>

struct CConfigHub
{
	i32 ListenPort = 11900;
	i32 PublicIP[4] = { 127, 0, 0, 1 };
	i32 DevMode = false;
	i32 DevQuickConnect = false;
	i32 TraceNetwork = false;
	i32 LobbyMap = 160000042; // TODO: restore
	char AccountsDatabasePath[256] = "accounts.db";
	char GameDatabasePath[256] = "game.db";
	char ClientDataPath[256] = "";
	char ClientLocale[16] = "USA";
	i32 RequireLoginSession = true;
	i32 DevSeedProfile = false;
	i32 NewAccountTutorialState = -1;
	i32 FixedDataTutorialEntry = 210036002;
	eastl::fixed_vector<i32,16> serviceRuleDefaultUnlockClass = { 35, 3 };
	i32 ServiceRuleDefaultMoney = 1000;
	i32 ServiceRuleDefaultMoneyBM = 30;
	i32 ServiceRuleDefaultGearIndex = 132199998;
	i32 ServiceRuleDefaultGearCount = 2;
	i32 ItemBasicDefaultGearOptionGroup = 723002202;
	eastl::fixed_vector<i32,16> serviceRuleDefaultLineCount = { 4, 4, 4 };
	i32 ServiceRuleWarehouseDefaultLineCount = 1;
	eastl::fixed_vector<i32,16> servicePriceInvenUnlockGold = { 1800, 3500 };
	eastl::fixed_vector<i32,16> servicePriceWarehouseUnlockCCoin = { 50, 100, 150, 300, 350, 500, 550, 700 };
	eastl::fixed_vector<i32,16> servicePriceInvenUnlockCCoin = { 150, 300, 350, 500, 550, 700, 750, 1000, 1500, 2000 };
	i32 FixedDataJukeboxCoinIndex = 137120001;
	i32 ServiceRuleMaxFriendCount = 99;
	i32 ServiceRuleComradeCountPerDay = 3;
	i32 RecommendedFriendMax = 5;
	i32 NicknameReserveDays = 7;
	i32 ServiceRuleMaxBlockCount = 99;
	i32 ServiceRuleCommunityChangeStateIntervalMS = 10000;
	i32 FriendRequestMaxPending = 99;
	i32 DefaultMailCapacity = 50;
	i32 MailExpireDays = 30;
	i32 MailExpirySweepSec = 60;
	i32 GuildBaseMemberMax = 10;
	i32 GuildDissolutionDelaySec = 86400;
	i32 GuildDissolutionSweepSec = 10;
	i32 GuildInvitationsPerGuildMax = 20;
	i32 GuildInvitationsPerPlayerMax = 10;
	i32 GuildJoinRequestsPerGuildMax = 30;
	i32 GuildJoinRequestsPerPlayerMax = 5;
	i32 GuildApplicationExpirySec = 604800;
	i32 GuildHistoryMax = 100;
	i32 GuildDayResetHourUtc = 0;
	i32 GuildSkillExtensionMax = 30;
	i32 GuildPointSeasonSec = 604800;
	i32 GuildRpSeasonSec = 604800;
	eastl::fixed_vector<i32,16> regionBanMaster = {};
	eastl::fixed_vector<i32,16> regionNewMaster = {};
	eastl::fixed_vector<i32,16> eventBanMaster = {};

	bool ParseLine(const char* line);
	// returns false on failing to open the config file
	bool LoadConfigFile();
	bool SaveConfigFile();
	void Print() const;
};

const CConfigHub& Config();
CConfigHub& ConfigMutable();
bool LoadConfig();
bool SaveConfig();


#define CONFIG_PATH "hub.cfg"
