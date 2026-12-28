#include "config.h"
#include <EASTL/fixed_string.h>
#include <EAStdC/EASprintf.h>

template<size_t N>
static bool ParseIdList(const char* line, const char (&key)[N], eastl::fixed_vector<i32,16>& out)
{
	const size_t keyLen = N - 1;
	if(strncmp(line, key, keyLen) != 0) return false;
	out.clear();
	const char* p = line + keyLen;
	while(*p) {
		while(*p == ' ' || *p == ',') p++;
		if(!*p) break;
		char* end = nullptr;
		long v = strtol(p, &end, 10);
		if(end == p) break;
		if(out.size() < out.capacity()) out.push_back((i32)v);
		p = end;
	}
	return true;
}

bool CConfigHub::ParseLine(const char* line)
{
	if(EA::StdC::Sscanf(line, "ListenPort=%d", &ListenPort) == 1) return true;
	if(EA::StdC::Sscanf(line, "PublicIP=%d.%d.%d.%d", &PublicIP[0], &PublicIP[1], &PublicIP[2], &PublicIP[3]) == 4) return true;
	if(EA::StdC::Sscanf(line, "DevMode=%d", &DevMode) == 1) return true;
	if(EA::StdC::Sscanf(line, "DevQuickConnect=%d", &DevQuickConnect) == 1) return true;
	if(EA::StdC::Sscanf(line, "TraceNetwork=%d", &TraceNetwork) == 1) return true;
	if(EA::StdC::Sscanf(line, "LobbyMap=%d", &LobbyMap) == 1) return true;
	if(EA::StdC::Sscanf(line, "AccountsDatabasePath=%255s", AccountsDatabasePath) == 1) return true;
	if(EA::StdC::Sscanf(line, "GameDatabasePath=%255s", GameDatabasePath) == 1) return true;
	if(EA::StdC::Sscanf(line, "ClientDataPath=%255s", ClientDataPath) == 1) return true;
	if(EA::StdC::Sscanf(line, "ClientLocale=%15s", ClientLocale) == 1) return true;
	if(EA::StdC::Sscanf(line, "RequireLoginSession=%d", &RequireLoginSession) == 1) return true;
	if(EA::StdC::Sscanf(line, "DevSeedProfile=%d", &DevSeedProfile) == 1) return true;
	if(EA::StdC::Sscanf(line, "NewAccountTutorialState=%d", &NewAccountTutorialState) == 1) return true;
	if(EA::StdC::Sscanf(line, "FixedDataTutorialEntry=%d", &FixedDataTutorialEntry) == 1) return true;
	if(ParseIdList(line, "ServiceRuleDefaultUnlockClass=", serviceRuleDefaultUnlockClass)) return true;
	if(EA::StdC::Sscanf(line, "ServiceRuleDefaultMoney=%d", &ServiceRuleDefaultMoney) == 1) return true;
	if(EA::StdC::Sscanf(line, "ServiceRuleDefaultMoneyBM=%d", &ServiceRuleDefaultMoneyBM) == 1) return true;
	if(EA::StdC::Sscanf(line, "ServiceRuleDefaultGearIndex=%d", &ServiceRuleDefaultGearIndex) == 1) return true;
	if(EA::StdC::Sscanf(line, "ServiceRuleDefaultGearCount=%d", &ServiceRuleDefaultGearCount) == 1) return true;
	if(EA::StdC::Sscanf(line, "ItemBasicDefaultGearOptionGroup=%d", &ItemBasicDefaultGearOptionGroup) == 1) return true;
	if(ParseIdList(line, "ServiceRuleDefaultLineCount=", serviceRuleDefaultLineCount)) return true;
	if(EA::StdC::Sscanf(line, "ServiceRuleWarehouseDefaultLineCount=%d", &ServiceRuleWarehouseDefaultLineCount) == 1) return true;
	if(ParseIdList(line, "ServicePriceInvenUnlockGold=", servicePriceInvenUnlockGold)) return true;
	if(ParseIdList(line, "ServicePriceInvenUnlockCCoin=", servicePriceInvenUnlockCCoin)) return true;
	if(ParseIdList(line, "ServicePriceWarehouseUnlockCCoin=", servicePriceWarehouseUnlockCCoin)) return true;
	if(EA::StdC::Sscanf(line, "FixedDataJukeboxCoinIndex=%d", &FixedDataJukeboxCoinIndex) == 1) return true;
	if(EA::StdC::Sscanf(line, "ServiceRuleMaxFriendCount=%d", &ServiceRuleMaxFriendCount) == 1) return true;
	if(EA::StdC::Sscanf(line, "ServiceRuleComradeCountPerDay=%d", &ServiceRuleComradeCountPerDay) == 1) return true;
	if(EA::StdC::Sscanf(line, "RecommendedFriendMax=%d", &RecommendedFriendMax) == 1) return true;
	if(EA::StdC::Sscanf(line, "NicknameReserveDays=%d", &NicknameReserveDays) == 1) return true;
	if(EA::StdC::Sscanf(line, "ServiceRuleMaxBlockCount=%d", &ServiceRuleMaxBlockCount) == 1) return true;
	if(EA::StdC::Sscanf(line, "ServiceRuleCommunityChangeStateIntervalMS=%d", &ServiceRuleCommunityChangeStateIntervalMS) == 1) return true;
	if(EA::StdC::Sscanf(line, "FriendRequestMaxPending=%d", &FriendRequestMaxPending) == 1) return true;
	if(EA::StdC::Sscanf(line, "DefaultMailCapacity=%d", &DefaultMailCapacity) == 1) return true;
	if(EA::StdC::Sscanf(line, "MailExpireDays=%d", &MailExpireDays) == 1) return true;
	if(EA::StdC::Sscanf(line, "MailExpirySweepSec=%d", &MailExpirySweepSec) == 1) return true;
	if(EA::StdC::Sscanf(line, "GuildBaseMemberMax=%d", &GuildBaseMemberMax) == 1) return true;
	if(EA::StdC::Sscanf(line, "GuildDissolutionDelaySec=%d", &GuildDissolutionDelaySec) == 1) return true;
	if(EA::StdC::Sscanf(line, "GuildDissolutionSweepSec=%d", &GuildDissolutionSweepSec) == 1) return true;
	if(EA::StdC::Sscanf(line, "GuildInvitationsPerGuildMax=%d", &GuildInvitationsPerGuildMax) == 1) return true;
	if(EA::StdC::Sscanf(line, "GuildInvitationsPerPlayerMax=%d", &GuildInvitationsPerPlayerMax) == 1) return true;
	if(EA::StdC::Sscanf(line, "GuildJoinRequestsPerGuildMax=%d", &GuildJoinRequestsPerGuildMax) == 1) return true;
	if(EA::StdC::Sscanf(line, "GuildJoinRequestsPerPlayerMax=%d", &GuildJoinRequestsPerPlayerMax) == 1) return true;
	if(EA::StdC::Sscanf(line, "GuildApplicationExpirySec=%d", &GuildApplicationExpirySec) == 1) return true;
	if(EA::StdC::Sscanf(line, "GuildHistoryMax=%d", &GuildHistoryMax) == 1) return true;
	if(EA::StdC::Sscanf(line, "GuildDayResetHourUtc=%d", &GuildDayResetHourUtc) == 1) return true;
	if(EA::StdC::Sscanf(line, "GuildSkillExtensionMax=%d", &GuildSkillExtensionMax) == 1) return true;
	if(EA::StdC::Sscanf(line, "GuildPointSeasonSec=%d", &GuildPointSeasonSec) == 1) return true;
	if(EA::StdC::Sscanf(line, "GuildRpSeasonSec=%d", &GuildRpSeasonSec) == 1) return true;
	if(ParseIdList(line, "RegionBanMaster=", regionBanMaster)) return true;
	if(ParseIdList(line, "RegionNewMaster=", regionNewMaster)) return true;
	if(ParseIdList(line, "EventBanMaster=", eventBanMaster)) return true;
	return false;
}

// returns false on failing to open the config file
bool CConfigHub::LoadConfigFile()
{
	i32 fileSize;
	u8* fileData = fileOpenAndReadAll(CONFIG_PATH, &fileSize);
	if(!fileData) {
		LOG("WARNING(LoadConfigFile): failed to open '%s', using default config", CONFIG_PATH);
		return false;
	}
	defer(memFree(fileData));

	eastl::fixed_string<char,2048,true> contents;
	contents.assign((char*)fileData, fileSize);

	auto endLine = contents.find('\n');

	// parse at least one line
	if(endLine == -1) {
		bool r = ParseLine(contents.data());
		if(!r) {
			LOG("WARNING(LoadConfigFile): failed to parse line '%s'", contents.data());
			return true;
		}
	}

	do {
		auto line = contents.left(endLine);
		bool r = ParseLine(line.data());
		if(!r) {
			LOG("WARNING(LoadConfigFile): failed to parse line '%s'", line.data());
		}

		contents = contents.substr(endLine+1, contents.size());
		endLine = contents.find('\n');
	} while(endLine != -1);

	// last line
	if(contents.size() > 0) {
		bool r = ParseLine(contents.data());
		if(!r) {
			LOG("WARNING(LoadConfigFile): failed to parse line '%s'", contents.data());
		}
	}

	return true;
}

static void AppendIdList(eastl::fixed_string<char,4096,false>& out, const char* key, const eastl::fixed_vector<i32,16>& list)
{
	out.append_sprintf("%s=", key);
	for(auto id : list) out.append_sprintf("%d,", id);
	out.append_sprintf("\n");
}

bool CConfigHub::SaveConfigFile()
{
	eastl::fixed_string<char,4096,false> out;
	out.append_sprintf("ListenPort=%d\n", ListenPort);
	out.append_sprintf("PublicIP=%d.%d.%d.%d\n", PublicIP[0], PublicIP[1], PublicIP[2], PublicIP[3]);
	out.append_sprintf("DevMode=%d\n", DevMode);
	out.append_sprintf("DevQuickConnect=%d\n", DevQuickConnect);
	out.append_sprintf("TraceNetwork=%d\n", TraceNetwork);
	out.append_sprintf("LobbyMap=%d\n", LobbyMap);
	out.append_sprintf("AccountsDatabasePath=%s\n", AccountsDatabasePath);
	out.append_sprintf("GameDatabasePath=%s\n", GameDatabasePath);
	out.append_sprintf("ClientDataPath=%s\n", ClientDataPath);
	out.append_sprintf("ClientLocale=%s\n", ClientLocale);
	out.append_sprintf("RequireLoginSession=%d\n", RequireLoginSession);
	out.append_sprintf("DevSeedProfile=%d\n", DevSeedProfile);
	out.append_sprintf("NewAccountTutorialState=%d\n", NewAccountTutorialState);
	out.append_sprintf("FixedDataTutorialEntry=%d\n", FixedDataTutorialEntry);
	AppendIdList(out, "ServiceRuleDefaultUnlockClass", serviceRuleDefaultUnlockClass);
	out.append_sprintf("ServiceRuleDefaultMoney=%d\n", ServiceRuleDefaultMoney);
	out.append_sprintf("ServiceRuleDefaultMoneyBM=%d\n", ServiceRuleDefaultMoneyBM);
	out.append_sprintf("ServiceRuleDefaultGearIndex=%d\n", ServiceRuleDefaultGearIndex);
	out.append_sprintf("ServiceRuleDefaultGearCount=%d\n", ServiceRuleDefaultGearCount);
	out.append_sprintf("ItemBasicDefaultGearOptionGroup=%d\n", ItemBasicDefaultGearOptionGroup);
	AppendIdList(out, "ServiceRuleDefaultLineCount", serviceRuleDefaultLineCount);
	out.append_sprintf("ServiceRuleWarehouseDefaultLineCount=%d\n", ServiceRuleWarehouseDefaultLineCount);
	AppendIdList(out, "ServicePriceInvenUnlockGold", servicePriceInvenUnlockGold);
	AppendIdList(out, "ServicePriceInvenUnlockCCoin", servicePriceInvenUnlockCCoin);
	AppendIdList(out, "ServicePriceWarehouseUnlockCCoin", servicePriceWarehouseUnlockCCoin);
	out.append_sprintf("FixedDataJukeboxCoinIndex=%d\n", FixedDataJukeboxCoinIndex);
	out.append_sprintf("ServiceRuleMaxFriendCount=%d\n", ServiceRuleMaxFriendCount);
	out.append_sprintf("ServiceRuleComradeCountPerDay=%d\n", ServiceRuleComradeCountPerDay);
	out.append_sprintf("RecommendedFriendMax=%d\n", RecommendedFriendMax);
	out.append_sprintf("NicknameReserveDays=%d\n", NicknameReserveDays);
	out.append_sprintf("ServiceRuleMaxBlockCount=%d\n", ServiceRuleMaxBlockCount);
	out.append_sprintf("ServiceRuleCommunityChangeStateIntervalMS=%d\n", ServiceRuleCommunityChangeStateIntervalMS);
	out.append_sprintf("FriendRequestMaxPending=%d\n", FriendRequestMaxPending);
	out.append_sprintf("DefaultMailCapacity=%d\n", DefaultMailCapacity);
	out.append_sprintf("MailExpireDays=%d\n", MailExpireDays);
	out.append_sprintf("MailExpirySweepSec=%d\n", MailExpirySweepSec);
	out.append_sprintf("GuildBaseMemberMax=%d\n", GuildBaseMemberMax);
	out.append_sprintf("GuildDissolutionDelaySec=%d\n", GuildDissolutionDelaySec);
	out.append_sprintf("GuildDissolutionSweepSec=%d\n", GuildDissolutionSweepSec);
	out.append_sprintf("GuildInvitationsPerGuildMax=%d\n", GuildInvitationsPerGuildMax);
	out.append_sprintf("GuildInvitationsPerPlayerMax=%d\n", GuildInvitationsPerPlayerMax);
	out.append_sprintf("GuildJoinRequestsPerGuildMax=%d\n", GuildJoinRequestsPerGuildMax);
	out.append_sprintf("GuildJoinRequestsPerPlayerMax=%d\n", GuildJoinRequestsPerPlayerMax);
	out.append_sprintf("GuildApplicationExpirySec=%d\n", GuildApplicationExpirySec);
	out.append_sprintf("GuildHistoryMax=%d\n", GuildHistoryMax);
	out.append_sprintf("GuildDayResetHourUtc=%d\n", GuildDayResetHourUtc);
	out.append_sprintf("GuildSkillExtensionMax=%d\n", GuildSkillExtensionMax);
	out.append_sprintf("GuildPointSeasonSec=%d\n", GuildPointSeasonSec);
	out.append_sprintf("GuildRpSeasonSec=%d\n", GuildRpSeasonSec);
	AppendIdList(out, "RegionBanMaster", regionBanMaster);
	AppendIdList(out, "RegionNewMaster", regionNewMaster);
	AppendIdList(out, "EventBanMaster", eventBanMaster);

	bool r = fileSaveBuff(CONFIG_PATH, out.data(), out.size());
	if(!r) {
		LOG("WARNING(SaveConfigFile): failed to save '%s'", CONFIG_PATH);
		return false;
	}
	return true;
}

static void LogIdList(const char* key, const eastl::fixed_vector<i32,16>& list)
{
	eastl::fixed_string<char,256,false> tmp;
	for(auto id : list) tmp.append_sprintf("%d,", id);
	LOG("	%s=%s", key, tmp.data());
}

void CConfigHub::Print() const
{
	LOG("Config = {");
	LOG("	ListenPort=%d", ListenPort);
	LOG("	PublicIP=%d.%d.%d.%d", PublicIP[0], PublicIP[1], PublicIP[2], PublicIP[3]);
	LOG("	DevMode=%d", DevMode);
	LOG("	DevQuickConnect=%d", DevQuickConnect);
	LOG("	TraceNetwork=%d", TraceNetwork);
	LOG("	LobbyMap=%d", LobbyMap);
	LOG("	AccountsDatabasePath=%s", AccountsDatabasePath);
	LOG("	GameDatabasePath=%s", GameDatabasePath);
	LOG("	ClientDataPath=%s", ClientDataPath);
	LOG("	ClientLocale=%s", ClientLocale);
	LOG("	RequireLoginSession=%d", RequireLoginSession);
	LOG("	DevSeedProfile=%d", DevSeedProfile);
	LOG("	NewAccountTutorialState=%d", NewAccountTutorialState);
	LOG("	FixedDataTutorialEntry=%d", FixedDataTutorialEntry);
	LogIdList("ServiceRuleDefaultUnlockClass", serviceRuleDefaultUnlockClass);
	LOG("	ServiceRuleDefaultMoney=%d", ServiceRuleDefaultMoney);
	LOG("	ServiceRuleDefaultMoneyBM=%d", ServiceRuleDefaultMoneyBM);
	LOG("	ServiceRuleDefaultGearIndex=%d", ServiceRuleDefaultGearIndex);
	LOG("	ServiceRuleDefaultGearCount=%d", ServiceRuleDefaultGearCount);
	LOG("	ItemBasicDefaultGearOptionGroup=%d", ItemBasicDefaultGearOptionGroup);
	LogIdList("ServiceRuleDefaultLineCount", serviceRuleDefaultLineCount);
	LOG("	ServiceRuleWarehouseDefaultLineCount=%d", ServiceRuleWarehouseDefaultLineCount);
	LogIdList("ServicePriceInvenUnlockGold", servicePriceInvenUnlockGold);
	LogIdList("ServicePriceInvenUnlockCCoin", servicePriceInvenUnlockCCoin);
	LogIdList("ServicePriceWarehouseUnlockCCoin", servicePriceWarehouseUnlockCCoin);
	LOG("	FixedDataJukeboxCoinIndex=%d", FixedDataJukeboxCoinIndex);
	LOG("	ServiceRuleMaxFriendCount=%d", ServiceRuleMaxFriendCount);
	LOG("	ServiceRuleComradeCountPerDay=%d", ServiceRuleComradeCountPerDay);
	LOG("	RecommendedFriendMax=%d", RecommendedFriendMax);
	LOG("	NicknameReserveDays=%d", NicknameReserveDays);
	LOG("	ServiceRuleMaxBlockCount=%d", ServiceRuleMaxBlockCount);
	LOG("	ServiceRuleCommunityChangeStateIntervalMS=%d", ServiceRuleCommunityChangeStateIntervalMS);
	LOG("	FriendRequestMaxPending=%d", FriendRequestMaxPending);
	LOG("	DefaultMailCapacity=%d", DefaultMailCapacity);
	LOG("	MailExpireDays=%d", MailExpireDays);
	LOG("	MailExpirySweepSec=%d", MailExpirySweepSec);
	LOG("	GuildBaseMemberMax=%d", GuildBaseMemberMax);
	LOG("	GuildDissolutionDelaySec=%d", GuildDissolutionDelaySec);
	LOG("	GuildDissolutionSweepSec=%d", GuildDissolutionSweepSec);
	LOG("	GuildInvitationsPerGuildMax=%d", GuildInvitationsPerGuildMax);
	LOG("	GuildInvitationsPerPlayerMax=%d", GuildInvitationsPerPlayerMax);
	LOG("	GuildJoinRequestsPerGuildMax=%d", GuildJoinRequestsPerGuildMax);
	LOG("	GuildJoinRequestsPerPlayerMax=%d", GuildJoinRequestsPerPlayerMax);
	LOG("	GuildApplicationExpirySec=%d", GuildApplicationExpirySec);
	LOG("	GuildHistoryMax=%d", GuildHistoryMax);
	LOG("	GuildDayResetHourUtc=%d", GuildDayResetHourUtc);
	LOG("	GuildSkillExtensionMax=%d", GuildSkillExtensionMax);
	LOG("	GuildPointSeasonSec=%d", GuildPointSeasonSec);
	LOG("	GuildRpSeasonSec=%d", GuildRpSeasonSec);
	LogIdList("RegionBanMaster", regionBanMaster);
	LogIdList("RegionNewMaster", regionNewMaster);
	LogIdList("EventBanMaster", eventBanMaster);
	LOG("}");
}

static CConfigHub* g_Config = nullptr;

const CConfigHub& Config()
{
	return *g_Config;
}

CConfigHub& ConfigMutable()
{
	return *g_Config;
}

bool LoadConfig()
{
	static CConfigHub cfg;
	g_Config = &cfg;
	return g_Config->LoadConfigFile();
}

bool SaveConfig()
{
	return g_Config->SaveConfigFile();
}
