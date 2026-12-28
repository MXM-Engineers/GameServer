#pragma once
#include "database.h"
#include "account_directory.h"

struct NameFilter;
#include <common/inner_protocol.h>
#include <common/utils.h>

enum class LoginOutcome: i32
{
	SUCCESS = 0,
	NOT_REGISTERED,
	INCORRECT_PASSWORD,
	BANNED,
	DATABASE_FAILURE
};

struct LoginRules
{
	bool autoCreateAccounts = true;
	bool requirePassword = true;
	bool loginNameAsNickname = false;
};

struct LoginSession
{
	AccountUID accountUID = AccountUID::INVALID;
	u32 instantKey = 0;
	bool created = false;
	WideString nickname;
};

struct AccountDB
{
	enum {
		MAX_LOGIN_NAME_LEN = 32,
		MAX_PASSWORD_LEN = 128,
		MIN_NICKNAME_LEN = NICKNAME_MIN_LEN,
		MAX_NICKNAME_LEN = NICKNAME_MAX_LEN
	};

	Database db;
	Mutex mutex;

	bool Open(const char* path);
	bool OpenReadOnly(const char* path);
	void Close();

	LoginOutcome Login(const wchar* loginName, i32 loginNameLen, const wchar* password, i32 passwordLen, const char* clientIp, const LoginRules& rules, LoginSession* out);
	bool FindSession(const wchar* loginName, i32 loginNameLen, LoginSession* out);
	bool FindSessionByNickname(const wchar* nickname, i32 nicknameLen, LoginSession* out);
	bool SetBanned(const wchar* loginName, i32 loginNameLen, bool banned);
	DirectoryLookup FindAccountByNickname(const wchar* nickname, i32 nicknameLen, AccountUID* outUID, WideString* outNickname);
	DirectoryLookup FindNickname(AccountUID accountUID, WideString* outNickname);

	NicknameResult CheckNickname(const wchar* nickname, i32 nicknameLen, AccountUID requester = AccountUID::INVALID, i64 now = 0);
	NicknameResult SetNickname(AccountUID accountUID, const wchar* nickname, i32 nicknameLen);
	NicknameResult RenameNickname(AccountUID accountUID, const wchar* nickname, i32 nicknameLen, i64 now, WideString* outOld);

	const NameFilter* nameFilter = nullptr;
	i64 nicknameReserveSec = 0;

private:
	NicknameResult NicknameRulesLocked(AccountUID requester, const wchar* nickname, i32 nicknameLen, i64 now);
	NicknameResult SetNicknameLocked(AccountUID accountUID, const wchar* nickname, i32 nicknameLen);
};

struct AccountDBDirectory: AccountDirectory
{
	void SetPath(const char* path_);
	void SetNicknameRules(const NameFilter* nameFilter, i64 nicknameReserveSec);
	void Close();

	DirectoryLookup FindByNickname(const wchar* nickname, i32 nicknameLen, AccountUID* outUID, WideString* outNickname) override;
	DirectoryLookup FindNickname(AccountUID accountUID, WideString* outNickname) override;
	NicknameResult CheckNickname(AccountUID requester, const wchar* nickname, i32 nicknameLen, i64 now) override;
	NicknameResult RenameNickname(AccountUID accountUID, const wchar* nickname, i32 nicknameLen, i64 now) override;

private:
	AccountDB accounts;
	AccountDB writer;
	eastl::fixed_string<char,256,true> path;
	bool open = false;
	bool writerOpen = false;

	bool EnsureOpen();
	bool EnsureWriterOpen();
};
