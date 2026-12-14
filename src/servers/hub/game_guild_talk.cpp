#include "game.h"
#include "coordinator.h"
#include <time.h>

static i64 GuildNowMs()
{
	return (i64)TimeDurationMs(Time::ZERO, TimeRelNow());
}

void HubGame::OnPlayerGuildEditNotice(ClientHandle clientHd, const wchar* notice, i32 len)
{
	Account* account = GuildActor(clientHd);
	const i64 nowMs = GuildNowMs();
	const ErrorType result = guilds.CheckEditNotice(GetGuildRules(), account->UID, notice, len, nowMs);
	if(result != ErrorType::SUCCESS) {
		LOG("[client%x] HubGame :: guild notice refused (account=%u len=%d result=%u)", (u32)clientHd, (u32)account->UID, len, (u32)result);
		replication.SendGuildNoticeResult(clientHd, result, WideString());
		return;
	}

	GuildRow* guild = guilds.GuildOf(account->UID);
	guild->notice.assign(notice, len);
	guild->noticeEditedMs = nowMs;
	const u32 guildId = guild->guildId;
	const WideString text = guild->notice;
	GetGameStore().QueueWrite("SetGuildNotice", [guildId, text](GameStoreBackend& b) {
		return b.SetGuildNotice(guildId, text);
	});

	LOG("[client%x] HubGame :: guild %u notice set by account %u (%d letters)", (u32)clientHd, guildId, (u32)account->UID, len);
	replication.SendGuildNoticeResult(clientHd, ErrorType::SUCCESS, text);
	SendToGuild(*guild, account->UID, [this, &text](ClientHandle hd) { replication.SendGuildNotice(hd, text); });
}

void HubGame::OnPlayerGuildEditIntro(ClientHandle clientHd, const wchar* intro, i32 len)
{
	Account* account = GuildActor(clientHd);
	const i64 nowMs = GuildNowMs();
	const ErrorType result = guilds.CheckEditIntro(GetGuildRules(), account->UID, intro, len, nowMs);
	if(result != ErrorType::SUCCESS) {
		LOG("[client%x] HubGame :: guild intro refused (account=%u len=%d result=%u)", (u32)clientHd, (u32)account->UID, len, (u32)result);
		replication.SendGuildIntroResult(clientHd, result, WideString());
		return;
	}

	GuildRow* guild = guilds.GuildOf(account->UID);
	guild->intro.assign(intro, len);
	guild->introEditedMs = nowMs;
	const u32 guildId = guild->guildId;
	const WideString text = guild->intro;
	GetGameStore().QueueWrite("SetGuildIntro", [guildId, text](GameStoreBackend& b) {
		return b.SetGuildIntro(guildId, text);
	});

	LOG("[client%x] HubGame :: guild %u intro set by account %u (%d letters)", (u32)clientHd, guildId, (u32)account->UID, len);
	replication.SendGuildIntroResult(clientHd, ErrorType::SUCCESS, text);
}

void HubGame::OnPlayerGuildSetInterest(ClientHandle clientHd, const u8* interestBytes)
{
	Account* account = GuildActor(clientHd);
	const ErrorType result = guilds.CheckSetInterest(account->UID, interestBytes);
	if(result != ErrorType::SUCCESS) {
		LOG("[client%x] HubGame :: guild interest refused (account=%u result=%u)", (u32)clientHd, (u32)account->UID, (u32)result);
		replication.SendGuildInterestResult(clientHd, result, 0);
		return;
	}

	u8 interest = 0;
	const bool parsed = GuildInterestFromBytes(interestBytes, &interest);
	ASSERT(parsed);
	GuildRow* guild = guilds.GuildOf(account->UID);
	guild->interest = interest;
	const u32 guildId = guild->guildId;
	GetGameStore().QueueWrite("SetGuildInterest", [guildId, interest](GameStoreBackend& b) {
		return b.SetGuildInterest(guildId, interest);
	});

	LOG("[client%x] HubGame :: guild %u interest set to 0x%02x by account %u", (u32)clientHd, guildId, interest, (u32)account->UID);
	replication.SendGuildInterestResult(clientHd, ErrorType::SUCCESS, interest);
}

void HubGame::SendGuildEmblemList(ClientHandle clientHd, const GuildRow& guild)
{
	eastl::vector<i32> emblems;
	GetGuildRules().OwnedEmblems(guild, &emblems);
	replication.SendGuildEmblemList(clientHd, ErrorType::SUCCESS, emblems);
}

void HubGame::OnPlayerGuildChat(ClientHandle clientHd, const wchar* msg, i32 len)
{
	Account* account = GuildActor(clientHd);
	const GuildRow* guild = guilds.GuildOf(account->UID);
	if(!guild) {
		WARN("[client%x] HubGame :: guild chat from account %u, who is in no guild, dropped", (u32)clientHd, (u32)account->UID);
		return;
	}
	if(len < 1 || len > GUILD_CHAT_MAX_LEN) {
		WARN("[client%x] HubGame :: guild chat from account %u with %d letters dropped (1..%d)", (u32)clientHd, (u32)account->UID, len, (i32)GUILD_CHAT_MAX_LEN);
		return;
	}

	i32 reached = 0;
	const u8 staffType = (u8)account->profile.staffType;
	SendToGuild(*guild, AccountUID::INVALID, [&](ClientHandle hd) {
		replication.SendChatMessageFrom(hd, (i32)EChatType::GUILD, account->nickname, staffType, msg, len);
		reached++;
	});
	LOG("[client%x] HubGame :: guild chat from %ls in guild %u reached %d online member(s)", (u32)clientHd, account->nickname.data(), guild->guildId, reached);
}

void HubGame::GuildOnLeaderChange(const Account& account)
{
	GuildRow* guild = guilds.GuildOf(account.UID);
	if(!guild) return;
	GuildMember* member = guild->FindMember(account.UID);
	ASSERT(member);
	RefreshGuildMemberSnapshot(member, account);
	const u16 leaderClass = (u16)account.profile.leaderClass;
	SendToGuild(*guild, AccountUID::INVALID, [&](ClientHandle hd) {
		replication.SendGuildMemberLeaderClass(hd, account.nickname, leaderClass);
	});
	LOG("HubGame :: guild %u: %ls now leads with class %u", guild->guildId, account.nickname.data(), leaderClass);
}

void HubGame::GrantGuildEmblem(ClientHandle clientHd, i32 emblemIndex)
{
	Account* account = GuildActor(clientHd);
	const ErrorType result = guilds.CheckGrantEmblem(GetGuildRules(), account->UID, emblemIndex);
	if(result != ErrorType::SUCCESS) {
		SendDbgMsg(clientHd, LFMT(L"Emblem %d refused (error %u). Event emblems: 200101, 300101; each once per guild.", emblemIndex, (u32)result));
		return;
	}

	GuildRow* guild = guilds.GuildOf(account->UID);
	guild->acquiredEmblems.push_back(emblemIndex);
	const u32 guildId = guild->guildId;
	const i64 now = (i64)time(nullptr);
	const GuildAssetChangeReason reason = GuildAssetChangeReason::EVENT;
	GetGameStore().QueueWrite("AddGuildEmblem", [guildId, emblemIndex, reason, now](GameStoreBackend& b) {
		ErrorType stored = ErrorType::GUILD_DB_ERROR;
		return b.AddGuildEmblem(guildId, emblemIndex, reason, now, &stored) && stored == ErrorType::SUCCESS;
	});

	LOG("[client%x] HubGame :: guild %u acquired emblem %d (GM grant by account %u)", (u32)clientHd, guildId, emblemIndex, (u32)account->UID);
	SendToGuild(*guild, AccountUID::INVALID, [this, emblemIndex, reason](ClientHandle hd) { replication.SendGuildEmblemAdded(hd, emblemIndex, reason); });
	SendDbgMsg(clientHd, LFMT(L"Guild %u now owns emblem %d.", guildId, emblemIndex));
}

void HubGame::AddGuildHistorySamples(ClientHandle clientHd)
{
	Account* account = GuildActor(clientHd);
	const GuildRow* guild = guilds.GuildOf(account->UID);
	if(!guild) {
		SendDbgMsg(clientHd, L"You are not in a guild.");
		return;
	}

	const i64 now = (i64)time(nullptr);
	const WideString& me = account->nickname;
	eastl::vector<GuildHistoryEntry> entries;
	entries.push_back(MakeGuildHistory(GuildHistoryEvent::TAGCHANGE, now, guild->tag, L"NEW", 0, 0));
	entries.push_back(MakeGuildHistory(GuildHistoryEvent::NICKCHANGE, now, me, L"Renamed", 0, 0));
	entries.push_back(MakeGuildHistory(GuildHistoryEvent::MISSIONCOMPLETE, now, me, WideString(), 304000101, 500));
	entries.push_back(MakeGuildHistory(GuildHistoryEvent::DONATION, now, me, WideString(), 1000, 10));
	entries.push_back(MakeGuildHistory(GuildHistoryEvent::LEVELUP, now, WideString(), WideString(), 1, 2));
	entries.push_back(MakeGuildHistory(GuildHistoryEvent::SKILLACQUISITION, now, me, WideString(), 1, 1));
	entries.push_back(MakeGuildHistory(GuildHistoryEvent::SKILLUPGRADE, now, me, WideString(), 1, 2));
	entries.push_back(MakeGuildHistory(GuildHistoryEvent::SKILLEXTENSION, now, me, WideString(), 21, 1));
	for(i32 result = 1; result <= 4; result++) {
		entries.push_back(MakeGuildHistory(GuildHistoryEvent::GUILDPVPPLAY, now, WideString(), L"Rival Guild", result, 0));
	}

	const u32 guildId = guild->guildId;
	GetGameStore().QueueWrite("AddGuildHistorySamples", [guildId, entries](GameStoreBackend& b) {
		foreach_const(it, entries) {
			if(!b.AddGuildHistory(guildId, *it, GetGuildRules().historyMax)) return false;
		}
		return true;
	});
	LOG("[client%x] HubGame :: %d sample history entries added to guild %u by account %u", (u32)clientHd, (i32)entries.size(), guildId, (u32)account->UID);
	SendDbgMsg(clientHd, LFMT(L"%d sample history entries added to guild %u. Reopen the guild window to see them.", (i32)entries.size(), guildId));
}
