#include "game.h"
#include "coordinator.h"
#include <EASTL/shared_ptr.h>

struct UserInfoLookup
{
	ErrorType result = ErrorType::SUCCESS;
	AccountUID uid = AccountUID::INVALID;
	PlayerCard card;
	UserInfoWire wire;
};

static UserInfoWire UserInfoFromAccount(const Account& account)
{
	UserInfoWire wire;
	wire.nickname = account.nickname;
	wire.statusMessage = account.profile.statusMessage;
	wire.level = account.profile.accountLevel;
	wire.leaderClass = account.profile.leaderClass;
	wire.leaderSkin = account.profile.leaderSkin;
	return wire;
}

void HubGame::LookupUserInfo(ClientHandle clientHd, const wchar* nickname, i32 len, bool leaderInfo)
{
	const i32 userID = plidMap->Get(clientHd);
	const Account* account = playerAccountData[userID];
	ASSERT(account);
	const AccountUID me = account->UID;
	const char* what = leaderInfo ? "friend leader info" : "user info";
	const ErrorType notFound = leaderInfo ? ErrorType::REQUEST_LEADER_INFO_NOT_FOUND : ErrorType::USER_NOT_FOUND;

	UserInfoWire typed;
	typed.nickname.assign(nickname, len);

	if(leaderInfo && SameNickname(nickname, len, account->nickname.data(), (i32)account->nickname.size())) {
		WARN("[client%x] HubGame :: %s refused (account=%u nickname='%ls' result=%u)", (u32)clientHd, what, (u32)me, typed.nickname.data(), (u32)ErrorType::REQUEST_LEADER_INFO_YOURSELF);
		replication.SendFriendRequestLeaderInfoResult(clientHd, ErrorType::REQUEST_LEADER_INFO_YOURSELF, typed);
		return;
	}
	if(!IsNicknameWellFormed(nickname, len)) {
		WARN("[client%x] HubGame :: %s refused (account=%u nickname='%ls' result=%u)", (u32)clientHd, what, (u32)me, typed.nickname.data(), (u32)notFound);
		if(leaderInfo) replication.SendFriendRequestLeaderInfoResult(clientHd, notFound, typed);
		else replication.SendGetUserInfoResult(clientHd, notFound, typed);
		return;
	}

	eastl::shared_ptr<UserInfoLookup> r = eastl::make_shared<UserInfoLookup>();
	r->wire = typed;
	GetGameStore().QueueTask(leaderInfo ? "FriendLeaderInfo" : "UserInfo", [r, typed, notFound](GameStoreBackend& b, AccountDirectory& d) {
		const DirectoryLookup found = d.FindByNickname(typed.nickname.data(), (i32)typed.nickname.size(), &r->uid, &r->wire.nickname);
		if(found == DirectoryLookup::FAILED) return false;
		if(found == DirectoryLookup::NOT_FOUND) {
			r->wire.nickname = typed.nickname;
			r->result = notFound;
			return true;
		}
		if(!b.ReadPlayerCard(r->uid, &r->card)) return false;
		if(!r->card.stored) r->result = notFound;
		return true;
	}, [this, me, leaderInfo, what, r](bool ok, u64) {
		ClientHandle actorHd;
		if(!FindOnlineAccount(me, &actorHd)) return;
		if(!ok) r->result = leaderInfo ? ErrorType::REQUEST_LEADER_INFO_DB_ERROR : ErrorType::USER_NOT_FOUND;

		bool online = false;
		if(r->result == ErrorType::SUCCESS) {
			ClientHandle targetHd;
			const Account* target = FindOnlineAccount(r->uid, &targetHd);
			if(target) {
				r->wire = UserInfoFromAccount(*target);
				online = true;
			}
			else {
				r->wire.statusMessage = r->card.statusMessage;
				r->wire.level = r->card.accountLevel;
				r->wire.leaderClass = r->card.leaderClass;
				r->wire.leaderSkin = r->card.leaderSkin;
			}
		}

		LOG("[client%x] HubGame :: %s (account=%u nickname='%ls' uid=%u online=%d level=%d leader=%d skin=%d result=%u)", (u32)actorHd, what, (u32)me, r->wire.nickname.data(), (u32)r->uid,
			online, r->wire.level, (i32)r->wire.leaderClass, (i32)r->wire.leaderSkin, (u32)r->result);
		if(leaderInfo) replication.SendFriendRequestLeaderInfoResult(actorHd, r->result, r->wire);
		else replication.SendGetUserInfoResult(actorHd, r->result, r->wire);
	});
}

void HubGame::OnPlayerGetUserInfo(ClientHandle clientHd, const wchar* nickname, i32 len)
{
	LookupUserInfo(clientHd, nickname, len, false);
}

void HubGame::OnPlayerFriendRequestLeaderInfo(ClientHandle clientHd, const wchar* nickname, i32 len)
{
	LookupUserInfo(clientHd, nickname, len, true);
}
