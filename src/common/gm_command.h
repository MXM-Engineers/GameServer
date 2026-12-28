#pragma once
#include <common/base.h>

// A '#' builder line. The retail client sends it in CN_CommunityChat 60028 (cmdType 4), e.g.
// "#status 21035 1200070181" from /hideplayer. Only GM and NC staff accounts may run them.
struct GmCommand
{
	eastl::fixed_string<wchar,32,false> name;
	eastl::fixed_vector<i64,4,false> args;
};

// Splits "#name 1 2 3" into a name and up to 4 integer arguments.
// Returns false when the line does not start with '#', the name is empty or an argument is not a number.
inline bool ParseGmCommand(const wchar* text, i32 len, GmCommand* out)
{
	out->name.clear();
	out->args.clear();

	for(i32 k = 0; k < len; k++) {
		if(text[k] == 0) { len = k; break; }
	}

	i32 i = 0;
	while(i < len && text[i] == L' ') i++;
	if(i >= len || text[i] != L'#') return false;
	i++;

	while(i < len && text[i] != L' ') {
		if(out->name.size() >= 31) return false;
		out->name.push_back(text[i++]);
	}
	if(out->name.empty()) return false;

	while(i < len) {
		while(i < len && text[i] == L' ') i++;
		if(i >= len) break;
		if(out->args.size() >= 4) return false;

		bool negative = false;
		if(text[i] == L'-') { negative = true; i++; }
		if(i >= len || text[i] < L'0' || text[i] > L'9') return false;
		i64 value = 0;
		while(i < len && text[i] >= L'0' && text[i] <= L'9') {
			value = value * 10 + (text[i++] - L'0');
			if(value > 0xFFFFFFFFll) return false;
		}
		if(i < len && text[i] != L' ') return false;
		out->args.push_back(negative ? -value : value);
	}
	return true;
}

inline const wchar* GmCommandHelpText()
{
	return L"GM commands: #status <actor> <statusId>, #removestatus <actor> <statusId>, #ai.exclude <actor> 0|1 "
		L"(actor 0 = yourself; these work in a match), #setstageskill 0|1 <id>, #missiongo <n>, #missionend, #uselua 0|1";
}

inline const wchar* GmCommandHubHelpText()
{
	return L"Hub commands: #exp <amount> (grant account exp, level-up rewards included), #setlevel <level> [exp] (set the account level, no rewards), #guild (your guild), #guild 1 (dissolve your disbanding guild now), #guild 2 <emblem> (grant an event emblem), #guild 3 (sample history entries), #title <index> (grant a title), #badge <type> [tier] (grant a badge and put it on, 0 takes it off), #comrade [n] (use comrade slots of today), #forcerename <nickname> (log a player out to pick a new nickname at login)";
}
