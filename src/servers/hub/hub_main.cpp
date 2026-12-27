#include <common/platform.h>
#include <mxm/game_content.h>

#include "coordinator.h"
#include "config.h"
#include "instance.h"
#include "level.h"
#include "guild.h"
#include "master_unlock.h"
#include "title.h"
#include "skin.h"

Server* g_Server = nullptr;
Listener* g_Listener = nullptr;

int main(int argc, char** argv)
{
	PlatformInit();
	LogInit("hub_server.log");
	LogNetTrafficInit("hub_server_nt.log"/*, 0x0*/);
	TimeInit();

	// TODO: linux thread affinity (sched_setaffinity)
	EA::Thread::SetThreadAffinityMask((EA::Thread::ThreadAffinityMask)1 << (i32)CoreAffinity::MAIN);

	LoadConfig();

	LOG(".: Hub server :.");

	Config().Print();

	bool r = SetCloseSignalHandler([](){
		g_Server->running = false;
		g_Listener->Stop();
	});

	if(!r) {
		LOG("ERROR: Could not set control handler");
		return 1;
	}

	r = GameXmlContentLoad((MapIndex)Config().LobbyMap);
	if(!r) {
		LOG("ERROR: failed to load game xml content");
		return 1;
	}

	r = ExpTableLoad(L"gamedata", GetGameXmlContent().itemCatalogue);
	if(!r) {
		LOG("ERROR: failed to load the account exp table");
		return 1;
	}

	Path clientDataDir;
	clientDataDir.append_convert(Config().ClientDataPath);
	{
		eastl::vector<MasterDoc> masters;
		foreach_const(it, GetGameXmlContent().masters) {
			MasterDoc doc;
			doc.docIndex = (u32)it->ID;
			doc.classType = it->classType;
			doc.className = it->className.data();
			masters.push_back(doc);
		}
		r = MasterUnlockRulesLoad(L"gamedata", clientDataDir.data(), Config().ClientLocale, masters);
		if(!r || !GetGameXmlContent().itemCatalogue.FindItem(GetMasterUnlockRules().levelUpCoin)) {
			LOG("ERROR: failed to load the master unlock prices");
			return 1;
		}
		r = SkinRulesLoad(clientDataDir.data(), Config().ClientLocale, masters);
		foreach_const(it, GetSkinRules().skins) {
			if(it->chipItem != ItemDocIndex::INVALID && !GetGameXmlContent().itemCatalogue.FindItem(it->chipItem)) r = false;
		}
		if(!r) {
			LOG("ERROR: failed to load the skin prices");
			return 1;
		}
	}

	r = TitleTableLoad(clientDataDir.data());
	if(!r) {
		LOG("ERROR: failed to load the title table");
		return 1;
	}

	GuildLimits guildLimits;
	guildLimits.baseMemberMax = Config().GuildBaseMemberMax;
	guildLimits.dissolutionDelaySec = Config().GuildDissolutionDelaySec;
	guildLimits.invitationsPerGuildMax = Config().GuildInvitationsPerGuildMax;
	guildLimits.invitationsPerPlayerMax = Config().GuildInvitationsPerPlayerMax;
	guildLimits.joinRequestsPerGuildMax = Config().GuildJoinRequestsPerGuildMax;
	guildLimits.joinRequestsPerPlayerMax = Config().GuildJoinRequestsPerPlayerMax;
	guildLimits.applicationExpirySec = Config().GuildApplicationExpirySec;
	guildLimits.historyMax = Config().GuildHistoryMax;
	guildLimits.dayResetHour = Config().GuildDayResetHourUtc;
	guildLimits.skillExtensionMax = Config().GuildSkillExtensionMax;
	guildLimits.pointSeasonSec = Config().GuildPointSeasonSec;
	guildLimits.rpSeasonSec = Config().GuildRpSeasonSec;
	r = GuildRulesLoad(L"gamedata", clientDataDir.data(), guildLimits) && GuildRulesValidate(GetGuildRules(), GetGameXmlContent().itemCatalogue);
	if(!r) {
		LOG("ERROR: failed to load the guild rules");
		return 1;
	}

	static Server server;
	r = server.Init();
	if(!r) {
		LOG("ERROR: failed to initialize server");
		return 1;
	}
	g_Server = &server;
	server.doTraceNetwork = Config().TraceNetwork;

	Listener listenLobby(&server);
	g_Listener = &listenLobby;

	r = listenLobby.Init(Config().ListenPort);
	if(!r) {
		LOG("ERROR: Could not init lobby listener");
		return 1;
	}

	static Coordinator coordinator;
	r = coordinator.Init(&server);

	if(!r) {
		LOG("ERROR: Could not init coordinator");
		return 1;
	}

	// listen on main thread
	listenLobby.Listen();

	LOG("Cleaning up...");

	coordinator.Cleanup();
	server.Cleanup();

	SaveConfig();
	LOG("Done.");
	return 0;
}
