#include "account_directory.h"

bool IsNicknameWellFormed(const wchar* nickname, i32 nicknameLen)
{
	if(nicknameLen < NICKNAME_MIN_LEN || nicknameLen > NICKNAME_MAX_LEN) return false;
	for(i32 i = 0; i < nicknameLen; i++) {
		if(nickname[i] <= 0x20 || nickname[i] == 0x7F || nickname[i] == L'@') return false;
	}
	return true;
}

static wchar FoldAscii(wchar c)
{
	if(c >= L'A' && c <= L'Z') return (wchar)(c - L'A' + L'a');
	return c;
}

bool SameNickname(const wchar* a, i32 aLen, const wchar* b, i32 bLen)
{
	if(aLen != bLen) return false;
	for(i32 i = 0; i < aLen; i++) {
		if(FoldAscii(a[i]) != FoldAscii(b[i])) return false;
	}
	return true;
}
