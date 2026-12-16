#include "game.h"
#include "coordinator.h"
#include <time.h>

static i64 GuildNow()
{
	return (i64)time(nullptr);
}

static const char* GuildPointSourceName(GuildPointSource source)
{
	switch(source) {
		case GuildPointSource::ROLLCALL: return "roll call";
		case GuildPointSource::STAGE: return "stage";
		case GuildPointSource::ARENA: return "arena";
		case GuildPointSource::GM: return "GM";
	}
	return "?";
}

void HubGame::SendGuildPointAndFundToMembers(const GuildRow& guild)
{
	const i64 at = FriendWireTime(GuildNow());
	const i64 points = guild.guildPoint;
	const i64 seasonal = guild.seasonPoint;
	const i64 fund = guild.fund;
	SendToGuild(guild, AccountUID::INVALID, [this, at, points, seasonal, fund](ClientHandle hd) { replication.SendGuildPointAndFund(hd, at, points, seasonal, fund); });
}

void HubGame::SendGuildConstraintToMembers(const GuildRow& guild)
{
	const GuildRules& rules = GetGuildRules();
	const i64 now = GuildNow();
	const GuildConstraint constraint = rules.Constraint(guild, rules.ServerDay(now));
	const i64 at = FriendWireTime(now);
	SendToGuild(guild, AccountUID::INVALID, [this, at, constraint](ClientHandle hd) { replication.SendGuildConstraint(hd, at, constraint); });
}

void HubGame::SendGuildSkillsToMembers(const GuildRow& guild)
{
	const eastl::vector<GuildSkill> skills = guild.skills;
	SendToGuild(guild, AccountUID::INVALID, [this, &skills](ClientHandle hd) { replication.SendGuildSkillList(hd, ErrorType::SUCCESS, skills); });
}

bool HubGame::GuildRollCallDue(const GuildRow& guild, AccountUID accountUID, i64 now)
{
	const GuildMember* member = guild.FindMember(accountUID);
	ASSERT(member);
	return member->lastRollCallDay < GetGuildRules().ServerDay(now);
}

i64 HubGame::AddGuildPoints(u32 guildId, AccountUID memberUID, i64 points, GuildPointSource source)
{
	GuildRow* guild = guilds.Find(guildId);
	ASSERT(guild);
	ASSERT(points >= 0);
	const GuildRules& rules = GetGuildRules();
	const i64 now = GuildNow();
	const i64 day = rules.ServerDay(now);
	GuildRollDay(guild, day);

	GuildMember* member = memberUID != AccountUID::INVALID ? guild->FindMember(memberUID) : nullptr;
	ASSERT(memberUID == AccountUID::INVALID || member);
	ASSERT(source != GuildPointSource::ROLLCALL || (member && member->lastRollCallDay < day));

	i64 add = points;
	if(source == GuildPointSource::STAGE) add = eastl::min(add, eastl::max((i64)rules.DailyStageMax(*guild, day) - guild->dailyStagePoint, (i64)0));
	if(source == GuildPointSource::ARENA) add = eastl::min(add, eastl::max((i64)rules.DailyArenaMax(*guild, day) - guild->dailyArenaPoint, (i64)0));
	add = eastl::min(add, (i64)GUILD_POINT_MAX - guild->guildPoint);
	if(add <= 0 && source != GuildPointSource::ROLLCALL) {
		LOG("HubGame :: guild %u gets no %s points (asked %lld, daily cap or point cap reached)", guildId, GuildPointSourceName(source), (long long)points);
		return 0;
	}

	const i32 prevLevel = guild->level;
	guild->guildPoint += add;
	guild->seasonPoint += add;
	guild->level = eastl::max(prevLevel, rules.LevelForPoints(guild->guildPoint));
	if(source == GuildPointSource::STAGE) guild->dailyStagePoint += (i32)add;
	if(source == GuildPointSource::ARENA) guild->dailyArenaPoint += (i32)add;
	if(source == GuildPointSource::ROLLCALL) {
		guild->dailyRollCallCount++;
		member->lastRollCallDay = day;
	}
	if(member) member->contributedPoint += add;

	const i32 level = guild->level;
	GetGameStore().QueueWrite("AddGuildPoints", [guildId, memberUID, add, source, day, level](GameStoreBackend& b) {
		return b.AddGuildPoints(guildId, memberUID, add, source, day, level);
	});

	LOG("HubGame :: guild %u +%lld points from %s (account=%u day=%lld total=%lld level=%d roll calls today=%d)", guildId, (long long)add, GuildPointSourceName(source),
		(u32)memberUID, (long long)day, (long long)guild->guildPoint, level, guild->dailyRollCallCount);
	SendGuildPointAndFundToMembers(*guild);
	if(level > prevLevel) GuildLevelUp(guild, prevLevel);
	return add;
}

void HubGame::GuildLevelUp(GuildRow* guild, i32 prevLevel)
{
	const GuildRules& rules = GetGuildRules();
	const i64 now = GuildNow();
	const u32 guildId = guild->guildId;
	const i32 level = guild->level;
	ASSERT(level > prevLevel);

	const GuildHistoryEntry entry = MakeGuildHistory(GuildHistoryEvent::LEVELUP, now, WideString(), WideString(), prevLevel, level);
	GetGameStore().QueueWrite("AddGuildHistory", [guildId, entry](GameStoreBackend& b) {
		return b.AddGuildHistory(guildId, entry, GetGuildRules().historyMax);
	});

	const i32 medals = rules.MedalGifts(prevLevel, level);
	LOG("HubGame :: guild %u '%ls' levelled up %d->%d, %d medal(s) of item %u to each of %d member(s)", guildId, guild->name.data(), prevLevel, level, medals, (u32)rules.medalItem, (i32)guild->members.size());
	SendToGuild(*guild, AccountUID::INVALID, [this, prevLevel, level](ClientHandle hd) { replication.SendGuildLevelUp(hd, prevLevel, level); });
	SendGuildConstraintToMembers(*guild);
	if(medals <= 0) return;

	ProfileMail draft;
	draft.gm = true;
	draft.fromNickname = L"System";
	draft.subject = L"Guild level-up gift has arrived!";
	draft.content = WideString(LFMT(L"Congratulations!\nYou have received a guild level-up gift.\n[%ls] reached guild level %d.", guild->name.data(), level));
	MailItem medal;
	medal.docIndex = rules.medalItem;
	medal.count = medals;
	draft.items.push_back(medal);
	foreach_const(it, guild->members) {
		const bool queued = SendSystemMail(it->nickname, draft, AccountUID::INVALID);
		ASSERT(queued);
	}
}

void HubGame::GuildRollCall(Account& account)
{
	GuildRow* guild = guilds.GuildOf(account.UID);
	if(!guild || !GuildRollCallDue(*guild, account.UID, GuildNow())) return;
	AddGuildPoints(guild->guildId, account.UID, GetGuildRules().rollCallPoint, GuildPointSource::ROLLCALL);
}

void HubGame::OnPlayerGuildDonate(ClientHandle clientHd, i64 gold)
{
	Account* account = GuildActor(clientHd);
	PlayerProfile& profile = account->profile;
	const GuildRules& rules = GetGuildRules();
	ErrorType result = guilds.CheckDonate(rules, account->UID, gold, profile.gold);
	if(result == ErrorType::SUCCESS && !account->profileStored) result = ErrorType::GUILD_DB_ERROR;
	GuildRow* guild = guilds.GuildOf(account->UID);
	if(result != ErrorType::SUCCESS) {
		LOG("[client%x] HubGame :: guild donation refused (account=%u gold=%lld wallet=%lld result=%u)", (u32)clientHd, (u32)account->UID, (long long)gold, (long long)profile.gold, (u32)result);
		replication.SendGuildDonateResult(clientHd, result, gold, 0, guild ? guild->fund : 0);
		return;
	}

	const i64 fund = rules.DonationFund(gold);
	const u32 guildId = guild->guildId;
	const AccountUID donor = account->UID;
	const WideString nickname = account->nickname;
	const i64 now = GuildNow();
	GuildMember* member = guild->FindMember(donor);
	ASSERT(member);
	ASSERT(profile.CanSpend(Currency::GOLD, gold));
	profile.Spend(Currency::GOLD, gold);
	guild->fund += fund;
	member->contributedFund += fund;

	const GuildHistoryEntry entry = MakeGuildHistory(GuildHistoryEvent::DONATION, now, nickname, WideString(), (i32)eastl::min(gold, (i64)0x7FFFFFFF), (i32)fund);
	GetGameStore().QueueWrite("DonateToGuild", [guildId, donor, gold, fund, now, entry](GameStoreBackend& b) {
		ErrorType stored = ErrorType::GUILD_DB_ERROR;
		if(!b.DonateToGuild(guildId, donor, gold, fund, now, &stored) || stored != ErrorType::SUCCESS) return false;
		return b.AddGuildHistory(guildId, entry, GetGuildRules().historyMax);
	});

	const i64 total = guild->fund;
	LOG("[client%x] HubGame :: account %u donated %lld gold to guild %u: +%lld fund, total %lld", (u32)clientHd, (u32)donor, (long long)gold, guildId, (long long)fund, (long long)total);
	replication.SendMoney(clientHd, profile.gold, AssetChangeReason::GUILD_DONATION);
	replication.SendGuildDonateResult(clientHd, ErrorType::SUCCESS, gold, fund, total);
	SendToGuild(*guild, AccountUID::INVALID, [this, &nickname, fund, total](ClientHandle hd) { replication.SendGuildFundAdded(hd, nickname, fund, total); });
}

void HubGame::OnPlayerGuildBuySkill(ClientHandle clientHd, u8 type, u8 currentLevel, u8 level)
{
	Account* account = GuildActor(clientHd);
	const GuildRules& rules = GetGuildRules();
	const ErrorType result = guilds.CheckBuySkill(rules, account->UID, type, currentLevel, level);
	GuildRow* guild = guilds.GuildOf(account->UID);
	if(result != ErrorType::SUCCESS) {
		LOG("[client%x] HubGame :: guild skill buy refused (account=%u type=%u current=%u level=%u result=%u)", (u32)clientHd, (u32)account->UID, type, currentLevel, level, (u32)result);
		replication.SendGuildBuySkillResult(clientHd, result, type, level, 0, 0, 0, guild ? guild->fund : 0);
		return;
	}

	const GuildSkillType skillType = (GuildSkillType)type;
	const GuildSkillRule* rule = rules.FindSkill(skillType);
	const GuildSkillLevelRule* levelRule = rules.FindSkillLevel(skillType, level);
	ASSERT(rule && levelRule);
	const i64 now = GuildNow();
	const i64 cost = levelRule->cost;
	GuildSkill skill;
	skill.type = skillType;
	skill.level = level;
	skill.expireAt = GuildSkillIsLimited(skillType) ? now + (i64)rule->limitedHours * GUILD_HOUR_SEC : 0;

	const bool upgraded = guild->FindSkill(skillType) != nullptr;
	bool replaced = false;
	if(GuildSkillIsLimited(skillType)) {
		for(auto it = guild->skills.begin(); it != guild->skills.end();) {
			if(GuildSkillIsLimited(it->type) && it->type != skillType) {
				LOG("HubGame :: guild %u limited skill %d level %d replaced", guild->guildId, (i32)it->type, it->level);
				it = guild->skills.erase(it);
				replaced = true;
				continue;
			}
			++it;
		}
	}
	GuildSkill* existing = guild->FindSkill(skillType);
	if(existing) *existing = skill;
	else guild->skills.push_back(skill);
	guild->fund -= cost;
	rules.RefreshSkillEffects(guild);

	const u32 guildId = guild->guildId;
	const AccountUID buyer = account->UID;
	const WideString nickname = account->nickname;
	const GuildHistoryEntry entry = MakeGuildHistory(upgraded ? GuildHistoryEvent::SKILLUPGRADE : GuildHistoryEvent::SKILLACQUISITION, now, nickname, WideString(), type, level);
	GetGameStore().QueueWrite("BuyGuildSkill", [guildId, buyer, skill, cost, now, entry](GameStoreBackend& b) {
		return b.BuyGuildSkill(guildId, buyer, skill, cost, now) && b.AddGuildHistory(guildId, entry, GetGuildRules().historyMax);
	});

	const i64 total = guild->fund;
	const i64 expiry = FriendWireTime(skill.expireAt);
	const u16 hours = (u16)rule->limitedHours;
	LOG("[client%x] HubGame :: guild %u skill %u level %u %s by account %u for %lld fund (total %lld, expires %lld, member max %d)", (u32)clientHd, guildId, type, level,
		upgraded ? "upgraded" : "acquired", (u32)buyer, (long long)cost, (long long)total, (long long)skill.expireAt, rules.MemberMax(*guild));
	replication.SendGuildBuySkillResult(clientHd, ErrorType::SUCCESS, type, level, expiry, hours, cost, total);
	SendToGuild(*guild, buyer, [this, upgraded, &nickname, type, level, hours, expiry, cost, total](ClientHandle hd) {
		replication.SendGuildSkillBought(hd, upgraded, nickname, type, level, hours, expiry, cost, total);
	});
	if(replaced) SendGuildSkillsToMembers(*guild);
	SendGuildConstraintToMembers(*guild);
}

void HubGame::OnPlayerGuildExtendSkill(ClientHandle clientHd, u8 type, u16 extensionCount, u8 level)
{
	Account* account = GuildActor(clientHd);
	const GuildRules& rules = GetGuildRules();
	const ErrorType result = guilds.CheckExtendSkill(rules, account->UID, type, extensionCount, level);
	GuildRow* guild = guilds.GuildOf(account->UID);
	if(result != ErrorType::SUCCESS) {
		LOG("[client%x] HubGame :: guild skill extension refused (account=%u type=%u extensions=%u level=%u result=%u)", (u32)clientHd, (u32)account->UID, type, extensionCount, level, (u32)result);
		replication.SendGuildExtendSkillResult(clientHd, result, type, level, extensionCount, 0, 0, guild ? guild->fund : 0);
		return;
	}

	const GuildSkillType skillType = (GuildSkillType)type;
	const GuildSkillRule* rule = rules.FindSkill(skillType);
	const GuildSkillLevelRule* levelRule = rules.FindSkillLevel(skillType, level);
	ASSERT(rule && levelRule);
	const i64 now = GuildNow();
	const i64 cost = levelRule->cost;
	GuildSkill* skill = guild->FindSkill(skillType);
	skill->extensionCount++;
	skill->expireAt = eastl::max(skill->expireAt, now) + (i64)rule->limitedHours * GUILD_HOUR_SEC;
	guild->fund -= cost;

	const u32 guildId = guild->guildId;
	const AccountUID buyer = account->UID;
	const WideString nickname = account->nickname;
	const GuildSkill stored = *skill;
	const GuildHistoryEntry entry = MakeGuildHistory(GuildHistoryEvent::SKILLEXTENSION, now, nickname, WideString(), type, level);
	GetGameStore().QueueWrite("ExtendGuildSkill", [guildId, buyer, stored, cost, now, entry](GameStoreBackend& b) {
		return b.ExtendGuildSkill(guildId, buyer, stored, cost, now) && b.AddGuildHistory(guildId, entry, GetGuildRules().historyMax);
	});

	const i64 total = guild->fund;
	const i64 expiry = FriendWireTime(stored.expireAt);
	const u16 count = (u16)stored.extensionCount;
	const u16 hours = (u16)rule->limitedHours;
	LOG("[client%x] HubGame :: guild %u skill %u level %u extended to %lld (extension %u) by account %u for %lld fund (total %lld)", (u32)clientHd, guildId, type, level,
		(long long)stored.expireAt, count, (u32)buyer, (long long)cost, (long long)total);
	replication.SendGuildExtendSkillResult(clientHd, ErrorType::SUCCESS, type, level, count, expiry, cost, total);
	SendToGuild(*guild, buyer, [this, &nickname, type, level, count, hours, expiry, cost, total](ClientHandle hd) {
		replication.SendGuildSkillExtended(hd, nickname, type, level, count, hours, expiry, cost, total);
	});
}

void HubGame::OnPlayerGuildEditTag(ClientHandle clientHd, const wchar* tag, i32 len)
{
	Account* account = GuildActor(clientHd);
	const GuildRules& rules = GetGuildRules();
	const WideString typed(tag, len);
	const ErrorType result = guilds.CheckChangeTag(rules, account->UID, tag, len);
	GuildRow* guild = guilds.GuildOf(account->UID);
	if(result != ErrorType::SUCCESS) {
		LOG("[client%x] HubGame :: guild tag change refused (account=%u tag='%ls' result=%u)", (u32)clientHd, (u32)account->UID, typed.data(), (u32)result);
		replication.SendGuildTagResult(clientHd, result, typed, 0, guild ? guild->fund : 0);
		return;
	}

	const u32 guildId = guild->guildId;
	const AccountUID master = account->UID;
	const WideString oldTag = guild->tag;
	const i64 cost = rules.tagChangeCost;
	const i64 now = GuildNow();
	guild->tag = typed;
	guild->fund -= cost;

	const GuildHistoryEntry entry = MakeGuildHistory(GuildHistoryEvent::TAGCHANGE, now, oldTag, typed, 0, 0);
	GetGameStore().QueueWrite("ChangeGuildTag", [guildId, typed, cost, master, now, entry](GameStoreBackend& b) {
		return b.ChangeGuildTag(guildId, typed, cost, master, now) && b.AddGuildHistory(guildId, entry, GetGuildRules().historyMax);
	});

	const i64 total = guild->fund;
	LOG("[client%x] HubGame :: guild %u tag changed from [%ls] to [%ls] by account %u for %lld fund (total %lld)", (u32)clientHd, guildId, oldTag.data(), typed.data(), (u32)master, (long long)cost, (long long)total);
	replication.SendGuildTagResult(clientHd, ErrorType::SUCCESS, typed, cost, total);
	SendToGuild(*guild, master, [this, &typed, cost, total](ClientHandle hd) { replication.SendGuildTagChanged(hd, typed, cost, total); });
	eastl::vector<AccountUID> members;
	foreach_const(it, guild->members) {
		members.push_back(it->accountUID);
	}
	foreach_const(it, members) {
		SetPlayerGuildTag(*it, typed);
	}
}

void HubGame::SweepGuildSkills(i64 now)
{
	eastl::vector<u32> due;
	guilds.ExpiredSkillGuilds(now, &due);
	if(due.empty()) return;

	GetGameStore().QueueWrite("ExpireGuildSkills", [now](GameStoreBackend& b) {
		return b.ExpireGuildSkills(now);
	});

	foreach_const(id, due) {
		GuildRow* guild = guilds.Find(*id);
		ASSERT(guild);
		for(auto it = guild->skills.begin(); it != guild->skills.end();) {
			if(it->expireAt > 0 && it->expireAt <= now) {
				LOG("HubGame :: guild %u limited skill %d level %d expired (after %d extension(s))", guild->guildId, (i32)it->type, it->level, it->extensionCount);
				it = guild->skills.erase(it);
				continue;
			}
			++it;
		}
		GetGuildRules().RefreshSkillEffects(guild);
		SendGuildSkillsToMembers(*guild);
		SendGuildConstraintToMembers(*guild);
	}
}

void HubGame::RunGuildGrowthGmCommand(ClientHandle clientHd, i64 sub, i64 amount)
{
	Account* account = GuildActor(clientHd);
	GuildRow* guild = guilds.GuildOf(account->UID);
	if(!guild) {
		SendDbgMsg(clientHd, L"You are not in a guild.");
		return;
	}

	const i64 now = GuildNow();
	const u32 guildId = guild->guildId;
	if(sub == 4) {
		const i64 added = AddGuildPoints(guildId, AccountUID::INVALID, amount, GuildPointSource::GM);
		SendDbgMsg(clientHd, LFMT(L"Guild %u: +%lld points, %lld in total, level %d.", guildId, (long long)added, (long long)guild->guildPoint, guild->level));
		return;
	}
	if(sub == 5) {
		const i64 add = eastl::min(amount, (i64)GUILD_FUND_MAX - guild->fund);
		if(add <= 0) {
			SendDbgMsg(clientHd, LFMT(L"Guild %u already holds the most fund (%lld).", guildId, (long long)guild->fund));
			return;
		}
		guild->fund += add;
		const AccountUID actor = account->UID;
		GetGameStore().QueueWrite("ChangeGuildFund", [guildId, add, actor, now](GameStoreBackend& b) {
			return b.ChangeGuildFund(guildId, add, AssetChangeReason::BUILDER_COMMAND, actor, now);
		});
		LOG("[client%x] HubGame :: guild %u +%lld fund (GM grant by account %u), total %lld", (u32)clientHd, guildId, (long long)add, (u32)actor, (long long)guild->fund);
		SendGuildPointAndFundToMembers(*guild);
		SendDbgMsg(clientHd, LFMT(L"Guild %u: +%lld fund, %lld in total.", guildId, (long long)add, (long long)guild->fund));
		return;
	}
	if(sub == 6) {
		i32 count = 0;
		foreach(it, guild->skills) {
			if(it->expireAt > 0) {
				it->expireAt = now;
				count++;
			}
		}
		if(count == 0) {
			SendDbgMsg(clientHd, L"Your guild has no limited skill.");
			return;
		}
		GetGameStore().QueueWrite("RemoveGuildLimitedSkills", [guildId](GameStoreBackend& b) {
			return b.RemoveGuildLimitedSkills(guildId);
		});
		SweepGuildSkills(now);
		SendDbgMsg(clientHd, LFMT(L"Guild %u: %d limited skill(s) expired.", guildId, count));
		return;
	}

	ASSERT(sub == 7);
	GuildMember* member = guild->FindMember(account->UID);
	ASSERT(member);
	const i64 day = GetGuildRules().ServerDay(now);
	if(member->lastRollCallDay != day) {
		SendDbgMsg(clientHd, L"You have no roll call today. Relog to do it.");
		return;
	}
	member->lastRollCallDay = 0;
	if(guild->dailyDay == day && guild->dailyRollCallCount > 0) guild->dailyRollCallCount--;
	const AccountUID me = account->UID;
	GetGameStore().QueueWrite("ResetGuildRollCall", [guildId, me, day](GameStoreBackend& b) {
		return b.ResetGuildRollCall(guildId, me, day);
	});
	LOG("[client%x] HubGame :: roll call of account %u in guild %u forgotten for day %lld (GM)", (u32)clientHd, (u32)me, guildId, (long long)day);
	SendDbgMsg(clientHd, L"Your roll call of today is forgotten. Relog to do it again.");
}
