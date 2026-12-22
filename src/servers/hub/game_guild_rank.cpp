#include "game.h"
#include "coordinator.h"
#include <mxm/game_content.h>
#include <EASTL/algorithm.h>
#include <time.h>

static const char* RankingName(GuildRankingType type)
{
	return type == GuildRankingType::GUILDPOINT ? "guild point" : "guild battle";
}

void HubGame::InitGuildRankSeasons(i64 now)
{
	eastl::vector<GuildRankSeason> loaded;
	GetGameStore().TakeLoadedGuildRankSeasons(&loaded);
	guildRanks.Load(&loaded);

	for(u8 t = (u8)GuildRankingType::GUILDPOINT; t <= (u8)GuildRankingType::GUILDRP; t++) {
		if(!GuildRankingServed(t)) continue;
		const GuildRankingType type = (GuildRankingType)t;
		const GuildRankSeason* current = guildRanks.Current(type);
		if(current) {
			LOG("HubGame :: %s ranking season %d runs from %lld to %lld (%lld s left)", RankingName(type), current->seasonNo, (long long)current->beginAt, (long long)current->endAt, (long long)(current->endAt - now));
			continue;
		}
		const GuildRankSeason* last = guildRanks.LastClosed(type);
		ASSERT_MSG(!last, "a guild ranking type has closed seasons but no open one");
		const GuildRankSeason first = GuildFirstSeason(type, now, GetGuildRules().SeasonSec(type));
		guildRanks.seasons.push_back(first);
		GetGameStore().QueueWrite("OpenGuildRankSeason", [first](GameStoreBackend& b) {
			return b.OpenGuildRankSeason(first);
		});
		LOG("HubGame :: %s ranking season 1 opened, it ends at %lld", RankingName(type), (long long)first.endAt);
	}
}

bool HubGame::GuildRankingServed(u8 rankingType) const
{
	return GuildRankingTypeValid(rankingType);
}

const GuildLiveRanking& HubGame::LiveGuildRanking(GuildRankingType type, i64 now)
{
	ASSERT(GuildRankingServed((u8)type));
	const GuildRankSeason* current = guildRanks.Current(type);
	ASSERT(current);
	GuildLiveRanking& live = guildLiveRankings[(i32)type - 1];
	if(live.builtAt > 0 && live.seasonNo == current->seasonNo && now - live.builtAt < GetGuildRules().rankingRefreshSec && now >= live.builtAt) return live;

	GuildBuildRanking(guilds, type, guildRanks.LastClosed(type), &live.entries);
	live.builtAt = now;
	live.seasonNo = current->seasonNo;
	return live;
}

GuildSearchWire HubGame::MakeGuildSearchWire(const GuildRow& guild) const
{
	GuildSearchWire w;
	w.name = guild.name;
	w.tag = guild.tag;
	w.emblemIndex = guild.emblemIndex;
	w.level = (u8)guild.level;
	w.joinType = (u8)guild.joinType;
	w.memberNum = (u8)guild.members.size();
	w.memberMax = (u8)GetGuildRules().MemberMax(guild);
	w.interest = guild.interest;
	return w;
}

void HubGame::OnPlayerGuildGetRankSeasons(ClientHandle clientHd, u8 rankingType)
{
	eastl::vector<const GuildRankSeason*> seasons;
	if(!GuildRankingServed(rankingType)) {
		const ErrorType result = GuildRankingTypeValid(rankingType) ? ErrorType::SUCCESS : ErrorType::GUILD_PARAMETER_ERROR;
		LOG("[client%x] HubGame :: guild ranking seasons of type %u: not served, empty list (result=%u)", (u32)clientHd, rankingType, (u32)result);
		replication.SendGuildRankSeasons(clientHd, result, rankingType, seasons);
		return;
	}
	guildRanks.Recent((GuildRankingType)rankingType, GUILD_RANK_SEASON_LIST_MAX, &seasons);
	LOG("[client%x] HubGame :: guild ranking seasons of type %u: %d season(s), current %d", (u32)clientHd, rankingType, (i32)seasons.size(), seasons.empty() ? 0 : seasons.front()->seasonNo);
	replication.SendGuildRankSeasons(clientHd, ErrorType::SUCCESS, rankingType, seasons);
}

void HubGame::OnPlayerGuildGetRankList(ClientHandle clientHd, u8 rankingType, u16 seasonNo, u32 pageNo, u8 rowsPerPage)
{
	const ErrorType check = !GuildRankingTypeValid(rankingType) || rowsPerPage < 1 || rowsPerPage > GUILD_RANK_ROWS_MAX || pageNo < 1 || pageNo > 0x7FFFFFFF ? ErrorType::GUILD_PARAMETER_ERROR :
		!GuildRankingServed(rankingType) ? ErrorType::GUILD_NOT_SUPPORTED :
		!guildRanks.Find((GuildRankingType)rankingType, seasonNo) ? ErrorType::GUILD_PARAMETER_ERROR : ErrorType::SUCCESS;
	if(check != ErrorType::SUCCESS) {
		WARN("[client%x] HubGame :: guild ranking list refused (type=%u season=%u page=%u rows=%u result=%u)", (u32)clientHd, rankingType, seasonNo, pageNo, rowsPerPage, (u32)check);
		replication.SendGuildRankList(clientHd, check, rankingType, seasonNo, 0, rowsPerPage, 0, 0, nullptr, 0);
		return;
	}

	const GuildRankingType type = (GuildRankingType)rankingType;
	const GuildRankSeason* season = guildRanks.Find(type, seasonNo);
	const i64 now = (i64)time(nullptr);
	const eastl::vector<GuildRankEntry>* entries = &season->entries;
	i64 updatedAt = season->endAt;
	if(!season->closed) {
		const GuildLiveRanking& live = LiveGuildRanking(type, now);
		entries = &live.entries;
		updatedAt = live.builtAt;
	}
	const GuildPage page = GuildPageOf((i32)entries->size(), (i32)pageNo, rowsPerPage);
	LOG("[client%x] HubGame :: guild ranking list (type=%u season=%u%s page=%d/%d rows=%d of %d)", (u32)clientHd, rankingType, seasonNo, season->closed ? "" : " live",
		page.pageNo, page.maxPage, page.count, (i32)entries->size());
	replication.SendGuildRankList(clientHd, ErrorType::SUCCESS, rankingType, seasonNo, page.pageNo, rowsPerPage, page.maxPage, FriendWireTime(updatedAt), entries->data() + page.first, page.count);
}

void HubGame::OnPlayerGuildGetRank(ClientHandle clientHd, u8 rankingType, u16 seasonNo, const wchar* guildName, i32 len)
{
	GuildRankEntry entry;
	entry.name.assign(guildName, len);
	const ErrorType check = !GuildRankingTypeValid(rankingType) ? ErrorType::GUILD_PARAMETER_ERROR :
		!GuildRankingServed(rankingType) ? ErrorType::GUILD_NOT_SUPPORTED :
		!guildRanks.Find((GuildRankingType)rankingType, seasonNo) ? ErrorType::GUILD_PARAMETER_ERROR : ErrorType::SUCCESS;
	if(check != ErrorType::SUCCESS) {
		WARN("[client%x] HubGame :: guild rank refused (type=%u season=%u guild='%ls' result=%u)", (u32)clientHd, rankingType, seasonNo, entry.name.data(), (u32)check);
		replication.SendGuildRank(clientHd, check, rankingType, seasonNo, entry);
		return;
	}

	const GuildRankingType type = (GuildRankingType)rankingType;
	const GuildRankSeason* season = guildRanks.Find(type, seasonNo);
	const GuildRow* guild = guilds.FindByName(guildName, len);
	const eastl::vector<GuildRankEntry>& entries = season->closed ? season->entries : LiveGuildRanking(type, (i64)time(nullptr)).entries;
	const GuildRankEntry* found = nullptr;
	if(guild) found = GuildRankEntryOf(entries, guild->guildId);
	if(!found) {
		const WideString key = GuildNameKey(guildName, len);
		foreach_const(it, entries) {
			if(GuildNameKey(it->name.data(), (i32)it->name.size()) == key) found = &*it;
		}
	}
	if(found) entry = *found;
	else if(guild) {
		const GuildMember* owner = guild->FindMember(guild->ownerUID);
		ASSERT(owner);
		entry.guildId = guild->guildId;
		entry.tag = guild->tag;
		entry.name = guild->name;
		entry.ownerNickname = owner->nickname;
		entry.value = season->closed ? 0 : GuildRankValue(*guild, type);
	}
	LOG("[client%x] HubGame :: guild rank (type=%u season=%u guild='%ls' rank=%d prev=%d value=%lld)", (u32)clientHd, rankingType, seasonNo, entry.name.data(), entry.rankNo, entry.prevRankNo, (long long)entry.value);
	replication.SendGuildRank(clientHd, ErrorType::SUCCESS, rankingType, seasonNo, entry);
}

void HubGame::OnPlayerGuildGetRankRewards(ClientHandle clientHd, u8 rankingType)
{
	if(!GuildRankingServed(rankingType)) {
		const ErrorType result = GuildRankingTypeValid(rankingType) ? ErrorType::GUILD_NOT_SUPPORTED : ErrorType::GUILD_PARAMETER_ERROR;
		WARN("[client%x] HubGame :: guild ranking rewards of type %u refused (result=%u)", (u32)clientHd, rankingType, (u32)result);
		replication.SendGuildRankRewards(clientHd, result, rankingType, eastl::vector<GuildRankRewardBand>());
		return;
	}
	const eastl::vector<GuildRankRewardBand>& bands = GetGuildRules().RankRewards((GuildRankingType)rankingType);
	LOG("[client%x] HubGame :: guild ranking rewards of type %u: %d band(s)", (u32)clientHd, rankingType, (i32)bands.size());
	replication.SendGuildRankRewards(clientHd, ErrorType::SUCCESS, rankingType, bands);
}

void HubGame::OnPlayerGuildGetRecommended(ClientHandle clientHd, u8 requestedCount)
{
	Account* account = GuildActor(clientHd);
	eastl::vector<const GuildRow*> found;
	GuildRecommend(GetGuildRules(), guilds, account->UID, requestedCount, &found);
	eastl::vector<GuildSearchWire> rows;
	foreach_const(it, found) {
		rows.push_back(MakeGuildSearchWire(**it));
	}
	LOG("[client%x] HubGame :: recommended guilds (account=%u asked=%u sent=%d)", (u32)clientHd, (u32)account->UID, requestedCount, (i32)rows.size());
	replication.SendGuildRecommended(clientHd, ErrorType::SUCCESS, rows);
}

void HubGame::OnPlayerGuildSearch(ClientHandle clientHd, const GuildSearchRequest& req)
{
	Account* account = GuildActor(clientHd);
	GuildSearchQuery query;
	ErrorType result = GuildSearchQueryFrom(req.word, req.wordLen, req.useLevel, req.useInterest, req.minLevel, req.maxLevel, req.interest, &query);
	if(result == ErrorType::SUCCESS && (req.rowsPerPage < 1 || req.rowsPerPage > GUILD_RANK_ROWS_MAX || req.pageNo < 1 || req.pageNo > 0x7FFFFFFF || req.useMember > 1)) result = ErrorType::GUILD_PARAMETER_ERROR;
	if(result != ErrorType::SUCCESS) {
		WARN("[client%x] HubGame :: guild search refused (account=%u word='%ls' page=%u rows=%u result=%u)", (u32)clientHd, (u32)account->UID, WideString(req.word, req.wordLen).data(), req.pageNo, req.rowsPerPage, (u32)result);
		replication.SendGuildSearchResult(clientHd, result, 0, req.rowsPerPage, 0, eastl::vector<GuildSearchWire>());
		return;
	}

	eastl::vector<const GuildRow*> found;
	GuildSearch(guilds, query, &found);
	const GuildPage page = GuildPageOf((i32)found.size(), (i32)req.pageNo, req.rowsPerPage);
	eastl::vector<GuildSearchWire> rows;
	for(i32 i = 0; i < page.count; i++) {
		rows.push_back(MakeGuildSearchWire(*found[page.first + i]));
	}
	LOG("[client%x] HubGame :: guild search (account=%u word='%ls' level=%d:%d-%d interest=%d:0x%x member filter=%u:%u) %d found, page %d/%d with %d", (u32)clientHd, (u32)account->UID,
		query.word.data(), query.useLevel, query.minLevel, query.maxLevel, query.useInterest, query.interest, req.useMember, req.memberFilter, (i32)found.size(), page.pageNo, page.maxPage, page.count);
	replication.SendGuildSearchResult(clientHd, ErrorType::SUCCESS, page.pageNo, req.rowsPerPage, page.maxPage, rows);
}

void HubGame::SweepGuildRankSeasons(i64 now)
{
	for(u8 t = (u8)GuildRankingType::GUILDPOINT; t <= (u8)GuildRankingType::GUILDRP; t++) {
		if(!GuildRankingServed(t)) continue;
		const GuildRankSeason* current = guildRanks.Current((GuildRankingType)t);
		ASSERT(current);
		if(now >= current->endAt) CloseGuildRankSeason((GuildRankingType)t, now, "its end date passed");
	}
}

void HubGame::CloseGuildRankSeason(GuildRankingType type, i64 now, const char* why)
{
	ASSERT(GuildRankingServed((u8)type));
	const GuildRules& rules = GetGuildRules();
	eastl::vector<GuildRankEntry> entries;
	GuildBuildRanking(guilds, type, guildRanks.LastClosed(type), &entries);

	GuildRankSeason closed, next;
	guildRanks.Close(type, now, rules.SeasonSec(type), entries, &closed, &next);
	GetGameStore().QueueWrite("CloseGuildRankSeason", [closed, next](GameStoreBackend& b) {
		return b.CloseGuildRankSeason(closed, next);
	});
	foreach(g, guilds.guilds) {
		if(type == GuildRankingType::GUILDPOINT) g->seasonPoint = 0;
		else g->rp = 0;
	}
	guildLiveRankings[(i32)type - 1] = GuildLiveRanking();

	eastl::vector<GuildRankRewardMail> mails;
	GuildRankRewardMails(rules, closed, guilds, &mails);
	LOG("HubGame :: %s ranking season %d closed (%s): %d ranked guild(s), %d reward mail(s); season %d runs until %lld", RankingName(type), closed.seasonNo, why,
		(i32)closed.entries.size(), (i32)mails.size(), next.seasonNo, (long long)next.endAt);
	foreach_const(it, closed.entries) {
		LOG("HubGame ::   rank %d (prev %d): guild %u '%ls' [%ls] with %lld", it->rankNo, it->prevRankNo, it->guildId, it->name.data(), it->tag.data(), (long long)it->value);
	}
	foreach_const(it, mails) {
		LOG("HubGame :: %s ranking reward to '%ls': gold=%lld exp=%lld ccoin=%lld fund=%d", RankingName(type), it->nickname.data(), (long long)it->mail.money, (long long)it->mail.exp, (long long)it->mail.ccoin, it->mail.guildFund);
		const bool queued = SendSystemMail(it->nickname, it->mail, AccountUID::INVALID);
		ASSERT(queued);
	}
	if(type == GuildRankingType::GUILDPOINT) {
		foreach_const(g, guilds.guilds) {
			SendGuildPointAndFundToMembers(*g);
		}
	}
}

void HubGame::RunGuildRankGmCommand(ClientHandle clientHd, i64 rankingType)
{
	if(rankingType < 0 || rankingType > 0xFF || !GuildRankingServed((u8)rankingType)) {
		SendDbgMsg(clientHd, LFMT(L"Ranking type %lld is not served by this hub.", (long long)rankingType));
		return;
	}
	const GuildRankingType type = (GuildRankingType)rankingType;
	const i32 seasonNo = guildRanks.Current(type)->seasonNo;
	LOG("[client%x] HubGame :: GM closes %s ranking season %d now", (u32)clientHd, RankingName(type), seasonNo);
	CloseGuildRankSeason(type, (i64)time(nullptr), "GM command");
	const GuildRankSeason* closed = guildRanks.Find(type, seasonNo);
	ASSERT(closed);
	SendDbgMsg(clientHd, LFMT(L"Season %d closed with %d ranked guild(s); season %d is open.", seasonNo, (i32)closed->entries.size(), seasonNo + 1));
}

void HubGame::GrantMailGuildFund(ClientHandle clientHd, const Account& account, u32 guildId, i64 fund, u64 mailId)
{
	GuildRow* guild = guilds.Find(guildId);
	ASSERT(guild);
	ASSERT(fund > 0 && guild->fund + fund <= GUILD_FUND_MAX);
	guild->fund += fund;
	LOG("[client%x] HubGame :: guild %u +%lld fund from mail %llu taken by account %u, total %lld", (u32)clientHd, guildId, (long long)fund, (unsigned long long)mailId, (u32)account.UID, (long long)guild->fund);
	SendGuildPointAndFundToMembers(*guild);
}

i32 HubGame::GuildRpRankNo(const GuildRow& guild)
{
	const GuildRankEntry* entry = GuildRankEntryOf(LiveGuildRanking(GuildRankingType::GUILDRP, (i64)time(nullptr)).entries, guild.guildId);
	return entry ? entry->rankNo : -1;
}

void HubGame::OnPlayerGuildGetPlayingPvpList(ClientHandle clientHd, u16 pageNo, u8 rowsPerPage)
{
	const ErrorType result = pageNo < 1 || rowsPerPage < 1 || rowsPerPage > GUILD_RANK_ROWS_MAX ? ErrorType::GUILD_PARAMETER_ERROR : ErrorType::SUCCESS;
	const GuildPage page = GuildPageOf(0, pageNo, eastl::max((i32)rowsPerPage, 1));
	LOG("[client%x] HubGame :: playing guild battles (page=%u rows=%u result=%u): none, there are no guild battle matches on this server", (u32)clientHd, pageNo, rowsPerPage, (u32)result);
	replication.SendGuildPlayingPvpList(clientHd, result, result == ErrorType::SUCCESS ? (u16)page.pageNo : 0, rowsPerPage, result == ErrorType::SUCCESS ? (u16)page.maxPage : 0);
}

void HubGame::OnPlayerGuildWatchPvp(ClientHandle clientHd, u32 instanceId)
{
	LOG("[client%x] HubGame :: watch guild battle %u refused: spectating is not supported (538)", (u32)clientHd, instanceId);
	replication.SendGuildWatchPvpResult(clientHd, ErrorType::GUILD_NOT_SUPPORTED, instanceId);
}

bool HubGame::IsGuildPvpEntry(EntrySystemID entry) const
{
	foreach_const(it, GetGameXmlContent().entrySystems) {
		if(it->ID == (i32)entry) return it->entryType == "ENTRY_TYPE_GUILDPVP";
	}
	return false;
}

bool HubGame::RecordGuildPvpResult(u32 guildId, GuildPvpResultType result, const WideString& opponentName, const eastl::vector<AccountUID>& players)
{
	ASSERT(result >= GuildPvpResultType::WIN && result <= GuildPvpResultType::NOGAME);
	GuildRow* guild = guilds.Find(guildId);
	if(!guild) {
		WARN("HubGame :: guild battle result for unknown guild %u dropped", guildId);
		return false;
	}
	const bool counted = result != GuildPvpResultType::NOGAME;
	GuildPvpOutcome outcome;
	outcome.result = result;
	outcome.rpDelta = eastl::max(GetGuildRules().PvpRpGain(result), -guild->rp);
	if(counted) {
		foreach_const(it, players) {
			if(guild->FindMember(*it) && eastl::find(outcome.members.begin(), outcome.members.end(), *it) == outcome.members.end()) outcome.members.push_back(*it);
		}
	}
	outcome.history = MakeGuildHistory(GuildHistoryEvent::GUILDPVPPLAY, (i64)time(nullptr), WideString(), opponentName, (i32)result, outcome.rpDelta);

	guild->rp += outcome.rpDelta;
	if(result == GuildPvpResultType::WIN) guild->pvpWin++;
	if(result == GuildPvpResultType::DRAW) guild->pvpDraw++;
	if(result == GuildPvpResultType::LOSE) guild->pvpLose++;
	foreach_const(it, outcome.members) {
		GuildMember* member = guild->FindMember(*it);
		ASSERT(member);
		member->pvpPlay++;
		if(result == GuildPvpResultType::WIN) member->pvpWin++;
	}
	GetGameStore().QueueWrite("RecordGuildPvpResult", [guildId, outcome](GameStoreBackend& b) {
		return b.RecordGuildPvpResult(guildId, outcome, GetGuildRules().historyMax);
	});
	LOG("HubGame :: guild %u guild battle result %u against '%ls': %+d RP (now %d, record %d/%d/%d), %d member(s) counted", guildId, (u32)result, opponentName.data(), outcome.rpDelta, guild->rp,
		guild->pvpWin, guild->pvpDraw, guild->pvpLose, (i32)outcome.members.size());
	return true;
}

void HubGame::RunGuildPvpGmCommand(ClientHandle clientHd, i64 result)
{
	Account* account = GuildActor(clientHd);
	const GuildRow* guild = guilds.GuildOf(account->UID);
	if(!guild) {
		SendDbgMsg(clientHd, L"You are not in a guild.");
		return;
	}
	if(result < (i64)GuildPvpResultType::WIN || result > (i64)GuildPvpResultType::NOGAME) {
		SendDbgMsg(clientHd, L"Usage: #guild 9 <1 win | 2 draw | 3 lose | 4 no game>");
		return;
	}
	eastl::vector<AccountUID> players;
	foreach_const(it, guild->members) {
		if(FindOnlineAccount(it->accountUID, nullptr)) players.push_back(it->accountUID);
	}
	const u32 guildId = guild->guildId;
	LOG("[client%x] HubGame :: GM records a test guild battle result %lld for guild %u", (u32)clientHd, (long long)result, guildId);
	RecordGuildPvpResult(guildId, (GuildPvpResultType)result, WideString(L"Sparring Partner"), players);
	const GuildRow* after = guilds.Find(guildId);
	SendDbgMsg(clientHd, LFMT(L"Guild %u: test guild battle result %lld recorded, %d RP, record %d/%d/%d, %d online member(s) counted.", guildId, (long long)result, after->rp,
		after->pvpWin, after->pvpDraw, after->pvpLose, (i32)players.size()));
}
