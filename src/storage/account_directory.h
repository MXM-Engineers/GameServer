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

enum class NicknameResult: i32
{
	OK = 0,
	INVALID_FORMAT,
	TAKEN,
	BANNED_WORD,
	RESERVED,
	DATABASE_FAILURE
};

struct AccountDirectory
{
	virtual ~AccountDirectory() {}

	virtual DirectoryLookup FindByNickname(const wchar* nickname, i32 nicknameLen, AccountUID* outUID, WideString* outNickname) = 0;
	virtual DirectoryLookup FindNickname(AccountUID accountUID, WideString* outNickname) = 0;
	virtual NicknameResult CheckNickname(AccountUID requester, const wchar* nickname, i32 nicknameLen, i64 now) = 0;
	virtual NicknameResult RenameNickname(AccountUID accountUID, const wchar* nickname, i32 nicknameLen, i64 now) = 0;
};

bool IsNicknameWellFormed(const wchar* nickname, i32 nicknameLen);
ErrorType NicknameErrorType(NicknameResult result);
bool SameNickname(const wchar* a, i32 aLen, const wchar* b, i32 bLen);
