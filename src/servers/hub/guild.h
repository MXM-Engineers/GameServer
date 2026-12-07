#pragma once
#include <common/base.h>
#include <common/protocol.h>
#include <storage/game_store.h>
#include <EASTL/vector.h>
#include <EASTL/functional.h>

enum {
	GUILD_HISTORY_LIST_MAX = 100,
	GUILD_REGULAR_CLASS_ICON = 4,
	GUILD_RIGHT_EMBLEM = 1 << 9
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
	i32 baseMemberMax = 10;
	i64 dissolutionDelaySec = 0;
	eastl::vector<i32> validEmblems;
	GuildNameFilter filter;

	bool Load(const wchar* dataDir, const wchar* clientDataDir);
	bool IsValidEmblem(i32 emblemIndex) const;
	i32 DefaultEmblem() const;
	GuildClass RegularClass() const;
};

bool GuildRulesLoad(const wchar* dataDir, const wchar* clientDataDir, i32 baseMemberMax, i64 dissolutionDelaySec);
const GuildRules& GetGuildRules();

ErrorType CheckGuildName(const GuildRules& rules, const wchar* name, i32 len);
ErrorType CheckGuildTag(const GuildRules& rules, const wchar* tag, i32 len);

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
};
