#pragma once
#include <common/inner_protocol.h>
#include <common/utils.h>

enum {
	NICKNAME_MIN_LEN = 2,
	NICKNAME_MAX_LEN = 16
};

enum class DirectoryLookup: u8
{
	FOUND = 0,
	NOT_FOUND,
	FAILED
};

struct AccountDirectory
{
	virtual ~AccountDirectory() {}

	virtual DirectoryLookup FindByNickname(const wchar* nickname, i32 nicknameLen, AccountUID* outUID, WideString* outNickname) = 0;
	virtual DirectoryLookup FindNickname(AccountUID accountUID, WideString* outNickname) = 0;
};

bool IsNicknameWellFormed(const wchar* nickname, i32 nicknameLen);
bool SameNickname(const wchar* a, i32 aLen, const wchar* b, i32 bLen);
