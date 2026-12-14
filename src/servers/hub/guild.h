#pragma once
#include <common/base.h>
#include <common/protocol.h>
#include <storage/game_store.h>
#include <EASTL/vector.h>
#include <EASTL/functional.h>

enum {
	GUILD_REGULAR_CLASS_ICON = 4,
	GUILD_CLASS_NAME_MAX_LEN = 16,
	GUILD_RIGHT_INVITE = 1 << 0,
	GUILD_RIGHT_KICK = 1 << 1,
	GUILD_RIGHT_EDIT_CLASS = 1 << 2,
	GUILD_RIGHT_ASSIGN_CLASS = 1 << 3,
	GUILD_RIGHT_NOTICE = 1 << 4,
	GUILD_RIGHT_INTRO = 1 << 5,
	GUILD_RIGHT_INTEREST = 1 << 6,
	GUILD_RIGHT_FUND = 1 << 7,
	GUILD_RIGHT_JOIN_TYPE = 1 << 8,
	GUILD_RIGHT_EMBLEM = 1 << 9,
	GUILD_TEXT_EDIT_COOLDOWN_MS = 10000,
	GUILD_TEXT_EDIT_SLACK_MS = 1000,
	GUILD_CHAT_MAX_LEN = 100,
	GUILD_EMBLEM_CATEGORY_DIVISOR = 10000,
	GUILD_EMBLEM_LEVEL_DIVISOR = 100,
	GUILD_EMBLEM_CATEGORY_BASE = 10,
	GUILD_EMBLEM_LEVEL_TOP = 99
};

struct GuildLimits
{
	i32 baseMemberMax = 10;
	i64 dissolutionDelaySec = 86400;
	i32 invitationsPerGuildMax = 20;
	i32 invitationsPerPlayerMax = 10;
	i32 joinRequestsPerGuildMax = 30;
	i32 joinRequestsPerPlayerMax = 5;
	i64 applicationExpirySec = 7 * 86400;
	i32 historyMax = 100;
};

struct GuildNameFilter
{
	enum class Kind: u8
	{
		NONE = 0,
		ADJACENT = 1,
		ANY = 2,
		START = 3,
		WORD = 4
	};

	struct Node
	{
		wchar c = 0;
		i32 firstChild = 0;
		i32 childCount = 0;
		Kind kind = Kind::NONE;
	};

	eastl::vector<Node> nodes;
	i32 rootCount = 0;

	bool Load(const wchar* filePath);
	bool LoadFromText(const char* text, i32 size);
	bool Contains(const wchar* text, i32 len) const;
	i32 WordCount() const;
};

struct GuildRules
{
	i32 requiredAccountLevel = 0;
	i64 creationGold = 0;
	i32 classMax = 0;
	i32 baseMemberMax = 10;
	i64 dissolutionDelaySec = 0;
	i32 invitationsPerGuildMax = 20;
	i32 invitationsPerPlayerMax = 10;
	i32 joinRequestsPerGuildMax = 30;
	i32 joinRequestsPerPlayerMax = 5;
	i64 applicationExpirySec = 7 * 86400;
	i32 historyMax = 100;
	eastl::vector<i32> validEmblems;
	GuildNameFilter filter;
	GuildNameFilter chatFilter;

	bool Load(const wchar* dataDir, const wchar* clientDataDir);
	void ApplyLimits(const GuildLimits& limits);
	bool IsValidEmblem(i32 emblemIndex) const;
	i32 DefaultEmblem() const;
	GuildClass RegularClass() const;
	i32 MemberMax(const GuildRow& guild) const;
	i32 EmblemLevelMax(const GuildRow& guild) const;
	bool OwnsEmblem(const GuildRow& guild, i32 emblemIndex) const;
	void OwnedEmblems(const GuildRow& guild, eastl::vector<i32>* out) const;
};

i32 GuildEmblemCategory(i32 emblemIndex);
i32 GuildEmblemLevel(i32 emblemIndex);

bool GuildLimitsValid(const GuildLimits& limits);
bool GuildRulesLoad(const wchar* dataDir, const wchar* clientDataDir, const GuildLimits& limits);
const GuildRules& GetGuildRules();

ErrorType CheckGuildName(const GuildRules& rules, const wchar* name, i32 len);
ErrorType CheckGuildTag(const GuildRules& rules, const wchar* tag, i32 len);
ErrorType CheckGuildClassName(const GuildRules& rules, const wchar* name, i32 len);
ErrorType CheckGuildText(const GuildRules& rules, const wchar* text, i32 len, i32 maxLen, ErrorType illegal);
bool GuildInterestFromBytes(const u8* bytes, u8* out);
GuildHistoryEntry MakeGuildHistory(GuildHistoryEvent eventType, i64 at, const WideString& strParam1, const WideString& strParam2, i32 lParam1, i32 lParam2);
bool GuildRightsFromBytes(const u8* bytes, u16* out);
u16 GuildRightsOf(const GuildRow& guild, AccountUID accountUID);
i32 GuildFreeClassId(const GuildRow& guild);

struct GuildStatusRow
{
	WideString nickname;
	u8 onlineStatus;
};

typedef eastl::function<u8(AccountUID)> GuildPresence;

void GuildStatusRows(const GuildRow& guild, const GuildPresence& presence, eastl::vector<GuildStatusRow>* out);

struct GuildRegistry
{
	eastl::vector<GuildRow> guilds;
	eastl::vector<AccountUID> pendingCreators;
	eastl::vector<WideString> pendingNameKeys;

	void Load(eastl::vector<GuildRow>* rows);

	GuildRow* Find(u32 guildId);
	const GuildRow* Find(u32 guildId) const;
	GuildRow* FindByName(const wchar* name, i32 len);
	const GuildRow* FindByName(const wchar* name, i32 len) const;
	GuildRow* GuildOf(AccountUID accountUID);
	const GuildRow* GuildOf(AccountUID accountUID) const;

	ErrorType CheckCreate(const GuildRules& rules, AccountUID accountUID, i32 accountLevel, i64 gold, const wchar* name, i32 nameLen, const wchar* tag, i32 tagLen) const;
	void BeginCreate(AccountUID accountUID, const WideString& nameKey);
	void EndCreate(AccountUID accountUID, const WideString& nameKey);
	void Add(const GuildRow& guild);

	ErrorType CheckSetEmblem(const GuildRules& rules, AccountUID accountUID, i32 emblemIndex) const;
	ErrorType CheckLeave(AccountUID accountUID) const;
	ErrorType CheckDissolve(AccountUID accountUID) const;
	ErrorType CheckCancelDissolve(AccountUID accountUID) const;

	void Remove(u32 guildId);
	void DueDissolutions(i64 now, eastl::vector<u32>* out) const;

	i32 InvitationCountOf(AccountUID inviteeUID) const;
	i32 JoinRequestCountOf(AccountUID candidateUID) const;
	void RemoveApplicationsOf(AccountUID accountUID);
	i32 ExpireApplications(i64 createdUpTo);

	ErrorType CheckInvite(const GuildRules& rules, AccountUID inviter) const;
	ErrorType CheckInviteTarget(const GuildRules& rules, AccountUID inviter, AccountUID invitee) const;
	ErrorType CheckRespondInvitation(const GuildRules& rules, AccountUID invitee, const wchar* guildName, i32 len, bool accept) const;
	ErrorType CheckJoin(const GuildRules& rules, AccountUID candidate, const wchar* guildName, i32 len) const;
	ErrorType CheckListJoinRequests(AccountUID actor) const;
	ErrorType CheckRespondJoinRequest(const GuildRules& rules, AccountUID actor, const wchar* nickname, i32 len, bool accept) const;
	ErrorType CheckKick(AccountUID actor, const wchar* nickname, i32 len) const;
	ErrorType CheckSetJoinType(AccountUID actor, u8 joinType) const;
	ErrorType CheckCreateClass(const GuildRules& rules, AccountUID actor, const wchar* name, i32 len, u16 rights) const;
	ErrorType CheckEditClass(const GuildRules& rules, AccountUID actor, i32 classId, const wchar* name, i32 len, u16 rights) const;
	ErrorType CheckDeleteClass(AccountUID actor, i32 classId) const;
	ErrorType CheckAssignClass(AccountUID actor, const wchar* nickname, i32 len, i32 oldClassId, i32 newClassId) const;
	ErrorType CheckDelegate(AccountUID actor, const wchar* nickname, i32 len) const;
	ErrorType CheckEditNotice(const GuildRules& rules, AccountUID actor, const wchar* text, i32 len, i64 nowMs) const;
	ErrorType CheckEditIntro(const GuildRules& rules, AccountUID actor, const wchar* text, i32 len, i64 nowMs) const;
	ErrorType CheckSetInterest(AccountUID actor, const u8* bytes) const;
	ErrorType CheckGrantEmblem(const GuildRules& rules, AccountUID actor, i32 emblemIndex) const;
};

bool GuildTextEditCoolingDown(i64 editedMs, i64 nowMs);
