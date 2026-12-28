#include "game.h"
#include "coordinator.h"
#include <mxm/game_content.h>
#include <EASTL/shared_ptr.h>
#include <time.h>

static const i64 SOCIAL_EVENT_KEEP_SEC = 120;
static const i64 FILETIME_UNIX_EPOCH_SEC = 11644473600ll;

struct SocialTaskResult
{
	ErrorType result = ErrorType::SUCCESS;
	AccountUID targetUID = AccountUID::INVALID;
	WideString targetNickname;
	SocialPeer targetPeer;
	i64 at = 0;
	bool autoAccepted = false; // the target had already asked us, so the request became a friendship
};

typedef eastl::shared_ptr<SocialTaskResult> SocialTaskResultPtr;

SocialPeer PeerOf(const Account& account)
{
	SocialPeer peer;
	peer.leaderClass = account.profile.leaderClass;
	peer.accountLevel = account.profile.accountLevel;
	peer.lastLogoutAt = account.profile.lastLogoutAt;
	peer.statusMessage = account.profile.statusMessage;
	return peer;
}

u32 LeaderCreatureIndex(ClassType classType)
{
	const GameXmlContent& content = GetGameXmlContent();
	auto found = content.masterClassTypeMap.find(classType);
	if(found == content.masterClassTypeMap.end()) return 0;
	return (u32)found->second->ID;
}

i64 FriendWireTime(i64 unixTime)
{
	if(unixTime <= 0) return 0;
	return (unixTime + FILETIME_UNIX_EPOCH_SEC) * 10000000ll;
}

static ProfileContact MakeContact(AccountUID accountUID, const WideString& nickname, i64 at, const SocialPeer& peer)
{
	ProfileContact contact;
	contact.accountUID = accountUID;
	contact.nickname = nickname;
	contact.at = at;
	contact.peer = peer;
	return contact;
}

static ProfileFriend MakeFriend(AccountUID accountUID, const WideString& nickname, i64 at, const SocialPeer& peer)
{
	ProfileFriend entry;
	entry.accountUID = accountUID;
	entry.nickname = nickname;
	entry.addedAt = at;
	entry.peer = peer;
	return entry;
}

static RequestWire MakeRequestWire(const ProfileContact& contact)
{
	RequestWire wire;
	wire.nickname = contact.nickname;
	wire.leaderCreatureIndex = LeaderCreatureIndex(contact.peer.leaderClass);
	return wire;
}

HubGame::Player* HubGame::FindPlayer(ClientHandle clientHd)
{
	const i32 userID = plidMap->TryGet(clientHd);
	if(userID == -1 || playerMap[userID] == playerList.end()) return nullptr;
	return &*playerMap[userID];
}

Account* HubGame::FindOnlineAccount(AccountUID accountUID, ClientHandle* outClientHd)
{
	auto found = accountClientHandleMap.find(accountUID);
	if(found == accountClientHandleMap.end()) return nullptr;
	const i32 userID = plidMap->TryGet(found->second);
	if(userID == -1 || !playerAccountData[userID]) return nullptr;
	ASSERT(playerAccountData[userID]->UID == accountUID);
	if(outClientHd) *outClientHd = found->second;
	return playerAccountData[userID];
}

u8 HubGame::PresenceOf(AccountUID accountUID)
{
	ClientHandle clientHd;
	if(!FindOnlineAccount(accountUID, &clientHd)) return FRIEND_STATE_OFFLINE;
	const Player* player = FindPlayer(clientHd);
	ASSERT(player);
	return player->friendState;
}

FriendWire HubGame::MakeFriendWire(const ProfileFriend& entry)
{
	FriendWire wire;
	wire.nickname = entry.nickname;
	wire.isFavorite = entry.favorite ? 1 : 0;
	wire.isComrade = entry.comrade ? 1 : 0;

	ClientHandle clientHd;
	const Account* online = FindOnlineAccount(entry.accountUID, &clientHd);
	if(online) {
		wire.state = FindPlayer(clientHd)->friendState;
		wire.leaderCreatureIndex = LeaderCreatureIndex(online->profile.leaderClass);
		wire.level = (u16)online->profile.accountLevel;
		wire.lastLogoutDate = FriendWireTime(online->profile.lastLogoutAt);
	}
	else {
		wire.state = FRIEND_STATE_OFFLINE;
		wire.leaderCreatureIndex = LeaderCreatureIndex(entry.peer.leaderClass);
		wire.level = (u16)entry.peer.accountLevel;
		wire.lastLogoutDate = FriendWireTime(entry.peer.lastLogoutAt);
	}
	return wire;
}

void HubGame::BuildSocialWire(const PlayerProfile& profile, SocialWire* out)
{
	out->friends.clear();
	out->requests.clear();
	out->blocks.clear();
	foreach_const(it, profile.friends) {
		out->friends.push_back(MakeFriendWire(*it));
	}
	foreach_const(it, profile.requestsIn) {
		out->requests.push_back(MakeRequestWire(*it));
	}
	foreach_const(it, profile.blocks) {
		out->blocks.push_back(it->nickname);
	}
}

void HubGame::ApplySocial(u64 seq, AccountUID accountUID, SocialApply apply, SocialNotify notify)
{
	ClientHandle clientHd;
	Account* account = FindOnlineAccount(accountUID, &clientHd);
	if(account) {
		apply(*account);
		if(notify) notify(*account, clientHd);
		return;
	}

	SocialEvent event;
	event.seq = seq;
	event.accountUID = accountUID;
	event.at = (i64)time(nullptr);
	event.apply = eastl::move(apply);
	socialEvents.push_back(eastl::move(event));
}

void HubGame::ReplaySocialEvents(Account& account)
{
	foreach(it, socialEvents) {
		if(it->accountUID != account.UID || it->seq <= account.profile.storeSeq) continue;
		LOG("HubGame :: account %u: replaying a stored change (seq %llu) stored after its profile was read (seq %llu)", (u32)account.UID, (unsigned long long)it->seq, (unsigned long long)account.profile.storeSeq);
		it->apply(account);
		it->seq = 0;
	}
}

void HubGame::PruneSocialEvents(i64 now)
{
	while(!socialEvents.empty() && now - socialEvents.front().at > SOCIAL_EVENT_KEEP_SEC) {
		socialEvents.pop_front();
	}
}

void HubGame::BroadcastFriendState(const Account& account, u8 state, i64 at)
{
	foreach_const(it, account.profile.friends) {
		ClientHandle friendHd;
		Account* online = FindOnlineAccount(it->accountUID, &friendHd);
		if(!online) continue;
		replication.SendFriendStateChanged(friendHd, account.nickname, state, FriendWireTime(at));
	}
}

void HubGame::BroadcastStatusMessage(const Account& account)
{
	foreach_const(it, account.profile.friends) {
		ClientHandle friendHd;
		Account* online = FindOnlineAccount(it->accountUID, &friendHd);
		if(!online) continue;
		ProfileFriend* me = online->profile.FindFriend(account.UID);
		if(me) me->peer.statusMessage = account.profile.statusMessage;
		replication.SendCommunityStatusMessage(friendHd, account.nickname, account.profile.statusMessage);
	}
}

void HubGame::FriendsOnConnect(ClientHandle clientHd, Account& account)
{
	foreach_const(it, account.profile.friends) {
		const Account* online = FindOnlineAccount(it->accountUID, nullptr);
		const WideString& msg = online ? online->profile.statusMessage : it->peer.statusMessage;
		if(!msg.empty()) replication.SendCommunityStatusMessage(clientHd, it->nickname, msg);
	}

	BroadcastFriendState(account, FRIEND_STATE_ONLINE, (i64)time(nullptr));
	LOG("[client%x] HubGame :: friends loaded (account=%u friends=%d requests=%d blocks=%d)", (u32)clientHd, (u32)account.UID,
		(i32)account.profile.friends.size(), (i32)account.profile.requestsIn.size(), (i32)account.profile.blocks.size());
}

void HubGame::FriendsOnDisconnect(Account& account)
{
	const i64 now = (i64)time(nullptr);
	foreach_const(it, account.profile.friends) {
		Account* online = FindOnlineAccount(it->accountUID, nullptr);
		if(!online) continue;
		ProfileFriend* me = online->profile.FindFriend(account.UID);
		if(me) me->peer.lastLogoutAt = now;
	}
	BroadcastFriendState(account, FRIEND_STATE_OFFLINE, now);
}

static bool NeedsStoredProfile(const Account& account, ClientHandle clientHd, const char* what)
{
	if(account.profileStored) return true;
	WARN("[client%x] HubGame :: %s refused: friends need a stored profile (RequireLoginSession=1)", (u32)clientHd, what);
	return false;
}

void HubGame::OnPlayerFriendRequest(ClientHandle clientHd, const wchar* nickname, i32 len)
{
	const i32 userID = plidMap->Get(clientHd);
	Account* account = playerAccountData[userID];
	ASSERT(account);

	if(!NeedsStoredProfile(*account, clientHd, "friend request")) {
		replication.SendFriendRequestResult(clientHd, ErrorType::FRIEND_REQUEST_DB_ERROR, nickname, len);
		return;
	}
	if(!IsNicknameWellFormed(nickname, len)) {
		replication.SendFriendRequestResult(clientHd, ErrorType::FRIEND_REQUEST_NOT_FOUND, nickname, len);
		return;
	}

	const AccountUID me = account->UID;
	const WideString myNickname = account->nickname;
	const SocialPeer myPeer = PeerOf(*account);
	const WideString typed(nickname, len);
	const SocialLimits limits = socialLimits;
	SocialTaskResultPtr r = eastl::make_shared<SocialTaskResult>();

	GetGameStore().QueueTask("FriendRequest", [me, typed, limits, r](GameStoreBackend& b, AccountDirectory& d) {
		r->at = (i64)time(nullptr);
		const DirectoryLookup found = d.FindByNickname(typed.data(), (i32)typed.size(), &r->targetUID, &r->targetNickname);
		if(found == DirectoryLookup::FAILED) return false;
		if(found == DirectoryLookup::NOT_FOUND) {
			r->result = ErrorType::FRIEND_REQUEST_NOT_FOUND;
			return true;
		}
		if(!b.AddFriendRequest(me, r->targetUID, r->at, limits, &r->result)) return false;
		if(r->result == ErrorType::FRIEND_REQUEST_ALREADY_SENT) {
			ErrorType accepted = ErrorType::FRIEND_RESPONSE_DB_ERROR;
			if(!b.RespondFriendRequest(me, r->targetUID, true, r->at, limits, &accepted)) return false;
			if(accepted == ErrorType::SUCCESS) {
				r->autoAccepted = true;
				r->result = ErrorType::SUCCESS;
			}
			else if(accepted != ErrorType::FRIEND_RESPONSE_NOT_FOUND) {
				r->result = accepted;
			}
		}
		if(r->result != ErrorType::SUCCESS) return true;
		return b.ReadPeer(r->targetUID, &r->targetPeer);
	}, [this, me, myNickname, myPeer, typed, r](bool ok, u64 seq) {
		if(!ok) r->result = ErrorType::FRIEND_REQUEST_DB_ERROR;
		const WideString shown = r->targetNickname.empty() ? typed : r->targetNickname;
		LOG("HubGame :: friend request (account=%u to='%ls' uid=%u result=%u%s)", (u32)me, shown.data(), (u32)r->targetUID, (u32)r->result, r->autoAccepted ? " accepted their waiting request" : "");

		if(r->result != ErrorType::SUCCESS) {
			ClientHandle actorHd;
			if(FindOnlineAccount(me, &actorHd)) replication.SendFriendRequestResult(actorHd, r->result, shown.data(), (i32)shown.size());
			return;
		}

		if(r->autoAccepted) {
			const AccountUID other = r->targetUID;
			const ProfileFriend mine = MakeFriend(other, r->targetNickname, r->at, r->targetPeer);
			const ProfileFriend theirs = MakeFriend(me, myNickname, r->at, myPeer);
			ApplySocial(seq, me, [other, mine](Account& a) {
				a.profile.RemoveRequestIn(other);
				a.profile.RemoveRequestOut(other);
				a.profile.AddFriend(mine);
			}, [this, shown, mine](Account&, ClientHandle hd) {
				replication.SendFriendRequestResult(hd, ErrorType::SUCCESS, shown.data(), (i32)shown.size());
				replication.SendFriendAdded(hd, MakeFriendWire(mine));
			});
			ApplySocial(seq, other, [me, theirs](Account& a) {
				a.profile.RemoveRequestOut(me);
				a.profile.RemoveRequestIn(me);
				a.profile.AddFriend(theirs);
			}, [this, myNickname, theirs](Account&, ClientHandle hd) {
				replication.SendFriendResponded(hd, myNickname, true);
				replication.SendFriendAdded(hd, MakeFriendWire(theirs));
			});
			return;
		}

		const ProfileContact sent = MakeContact(r->targetUID, r->targetNickname, r->at, r->targetPeer);
		const ProfileContact received = MakeContact(me, myNickname, r->at, myPeer);
		ApplySocial(seq, me, [sent](Account& a) { a.profile.AddRequestOut(sent); }, [this, shown](Account&, ClientHandle hd) {
			replication.SendFriendRequestResult(hd, ErrorType::SUCCESS, shown.data(), (i32)shown.size());
		});
		ApplySocial(seq, r->targetUID, [received](Account& a) { a.profile.AddRequestIn(received); }, [this, received](Account&, ClientHandle hd) {
			replication.SendFriendRequested(hd, MakeRequestWire(received));
		});
	});
}

void HubGame::OnPlayerFriendRespond(ClientHandle clientHd, const wchar* nickname, i32 len, bool accept)
{
	const i32 userID = plidMap->Get(clientHd);
	Account* account = playerAccountData[userID];
	ASSERT(account);

	if(!NeedsStoredProfile(*account, clientHd, "friend response")) {
		replication.SendFriendRespondResult(clientHd, ErrorType::FRIEND_RESPONSE_DB_ERROR, nickname, len, accept);
		return;
	}
	const ProfileContact* request = account->profile.FindRequestInByNickname(nickname, len);
	if(!request) {
		replication.SendFriendRespondResult(clientHd, ErrorType::FRIEND_RESPONSE_NOT_FOUND, nickname, len, accept);
		return;
	}

	const AccountUID me = account->UID;
	const WideString myNickname = account->nickname;
	const SocialPeer myPeer = PeerOf(*account);
	const ProfileContact requester = *request;
	const SocialLimits limits = socialLimits;
	SocialTaskResultPtr r = eastl::make_shared<SocialTaskResult>();

	GetGameStore().QueueTask(accept ? "FriendAccept" : "FriendRefuse", [me, requester, accept, limits, r](GameStoreBackend& b, AccountDirectory&) {
		r->at = (i64)time(nullptr);
		if(!b.RespondFriendRequest(me, requester.accountUID, accept, r->at, limits, &r->result)) return false;
		if(r->result != ErrorType::SUCCESS) return true;
		return b.ReadPeer(requester.accountUID, &r->targetPeer);
	}, [this, me, myNickname, myPeer, requester, accept, r](bool ok, u64 seq) {
		if(!ok) r->result = ErrorType::FRIEND_RESPONSE_DB_ERROR;
		const WideString& name = requester.nickname;
		LOG("HubGame :: friend response (account=%u from='%ls' uid=%u accept=%d result=%u)", (u32)me, name.data(), (u32)requester.accountUID, accept, (u32)r->result);

		if(r->result != ErrorType::SUCCESS) {
			ClientHandle actorHd;
			Account* actor = FindOnlineAccount(me, &actorHd);
			if(!actor) return;
			if(r->result == ErrorType::FRIEND_RESPONSE_NOT_FOUND) actor->profile.RemoveRequestIn(requester.accountUID);
			replication.SendFriendRespondResult(actorHd, r->result, name.data(), (i32)name.size(), accept);
			return;
		}

		const AccountUID other = requester.accountUID;
		const ProfileFriend mine = MakeFriend(other, name, r->at, r->targetPeer);
		const ProfileFriend theirs = MakeFriend(me, myNickname, r->at, myPeer);

		ApplySocial(seq, me, [other, accept, mine](Account& a) {
			a.profile.RemoveRequestIn(other);
			a.profile.RemoveRequestOut(other);
			if(accept) a.profile.AddFriend(mine);
		}, [this, name, accept, mine](Account&, ClientHandle hd) {
			replication.SendFriendRespondResult(hd, ErrorType::SUCCESS, name.data(), (i32)name.size(), accept);
			if(accept) replication.SendFriendAdded(hd, MakeFriendWire(mine));
		});

		ApplySocial(seq, other, [me, accept, theirs](Account& a) {
			a.profile.RemoveRequestOut(me);
			a.profile.RemoveRequestIn(me);
			if(accept) a.profile.AddFriend(theirs);
		}, [this, myNickname, accept, theirs](Account&, ClientHandle hd) {
			replication.SendFriendResponded(hd, myNickname, accept);
			if(accept) replication.SendFriendAdded(hd, MakeFriendWire(theirs));
		});
	});
}

void HubGame::OnPlayerFriendRemove(ClientHandle clientHd, const wchar* nickname, i32 len)
{
	const i32 userID = plidMap->Get(clientHd);
	Account* account = playerAccountData[userID];
	ASSERT(account);

	if(!NeedsStoredProfile(*account, clientHd, "friend remove")) {
		replication.SendFriendRemoveResult(clientHd, ErrorType::FRIEND_REMOVE_DB_ERROR, nickname, len);
		return;
	}
	const ProfileFriend* entry = account->profile.FindFriendByNickname(nickname, len);
	if(!entry) {
		replication.SendFriendRemoveResult(clientHd, ErrorType::FRIEND_REMOVE_NOT_FOUND, nickname, len);
		return;
	}

	const AccountUID me = account->UID;
	const WideString myNickname = account->nickname;
	const AccountUID other = entry->accountUID;
	const WideString name = entry->nickname;
	SocialTaskResultPtr r = eastl::make_shared<SocialTaskResult>();

	GetGameStore().QueueTask("FriendRemove", [me, other, r](GameStoreBackend& b, AccountDirectory&) {
		return b.RemoveFriend(me, other, &r->result);
	}, [this, me, myNickname, other, name, r](bool ok, u64 seq) {
		if(!ok) r->result = ErrorType::FRIEND_REMOVE_DB_ERROR;
		LOG("HubGame :: friend remove (account=%u friend='%ls' uid=%u result=%u)", (u32)me, name.data(), (u32)other, (u32)r->result);

		if(r->result != ErrorType::SUCCESS) {
			ClientHandle actorHd;
			Account* actor = FindOnlineAccount(me, &actorHd);
			if(!actor) return;
			if(r->result == ErrorType::FRIEND_REMOVE_NOT_FOUND) actor->profile.RemoveFriend(other);
			replication.SendFriendRemoveResult(actorHd, r->result, name.data(), (i32)name.size());
			return;
		}

		ApplySocial(seq, me, [other](Account& a) { a.profile.RemoveFriend(other); }, [this, name](Account&, ClientHandle hd) {
			replication.SendFriendRemoveResult(hd, ErrorType::SUCCESS, name.data(), (i32)name.size());
			replication.SendFriendRemoved(hd, name);
		});
		ApplySocial(seq, other, [me](Account& a) { a.profile.RemoveFriend(me); }, [this, myNickname](Account&, ClientHandle hd) {
			replication.SendFriendRemoved(hd, myNickname);
		});
	});
}

void HubGame::OnPlayerFriendFlag(ClientHandle clientHd, const wchar* nickname, i32 len, FriendFlag flag, bool on)
{
	const i32 userID = plidMap->Get(clientHd);
	Account* account = playerAccountData[userID];
	ASSERT(account);

	const bool comrade = flag == FriendFlag::COMRADE;
	if(!NeedsStoredProfile(*account, clientHd, comrade ? "comrade flag" : "favourite flag")) {
		replication.SendFriendFlagResult(clientHd, flag, on, comrade ? ErrorType::FRIEND_COMRADE_DB_ERROR : ErrorType::FRIEND_FAVORITE_DB_ERROR, nickname, len);
		return;
	}
	if(!IsNicknameWellFormed(nickname, len)) {
		replication.SendFriendFlagResult(clientHd, flag, on, comrade ? ErrorType::FRIEND_COMRADE_NOT_FOUND : ErrorType::FRIEND_FAVORITE_PARAMETER, nickname, len);
		return;
	}
	if(SameNickname(nickname, len, account->nickname.data(), (i32)account->nickname.size())) {
		replication.SendFriendFlagResult(clientHd, flag, on, comrade ? ErrorType::FRIEND_COMRADE_YOURSELF : ErrorType::FRIEND_FAVORITE_PARAMETER, nickname, len);
		return;
	}
	const ProfileFriend* entry = account->profile.FindFriendByNickname(nickname, len);
	if(!entry) {
		replication.SendFriendFlagResult(clientHd, flag, on, comrade ? ErrorType::FRIEND_COMRADE_NOT_FRIEND : ErrorType::FRIEND_FAVORITE_NOT_FOUND, nickname, len);
		return;
	}

	const AccountUID me = account->UID;
	const AccountUID other = entry->accountUID;
	const WideString name = entry->nickname;
	SocialTaskResultPtr r = eastl::make_shared<SocialTaskResult>();

	GetGameStore().QueueTask(comrade ? "FriendComrade" : "FriendFavorite", [me, other, flag, on, r](GameStoreBackend& b, AccountDirectory&) {
		return b.SetFriendFlag(me, other, flag, on, &r->result);
	}, [this, me, other, name, flag, on, comrade, r](bool ok, u64 seq) {
		if(!ok) r->result = comrade ? ErrorType::FRIEND_COMRADE_DB_ERROR : ErrorType::FRIEND_FAVORITE_DB_ERROR;
		LOG("HubGame :: friend flag (account=%u friend='%ls' flag=%s on=%d result=%u)", (u32)me, name.data(), comrade ? "comrade" : "favorite", on, (u32)r->result);

		if(r->result != ErrorType::SUCCESS) {
			ClientHandle actorHd;
			if(FindOnlineAccount(me, &actorHd)) replication.SendFriendFlagResult(actorHd, flag, on, r->result, name.data(), (i32)name.size());
			return;
		}

		ApplySocial(seq, me, [other, flag, on](Account& a) {
			if(a.profile.FindFriend(other)) a.profile.SetFriendFlag(other, flag, on);
		}, [this, flag, on, name](Account&, ClientHandle hd) {
			replication.SendFriendFlagResult(hd, flag, on, ErrorType::SUCCESS, name.data(), (i32)name.size());
		});
	});
}

void HubGame::OnPlayerBlockAdd(ClientHandle clientHd, const wchar* nickname, i32 len)
{
	const i32 userID = plidMap->Get(clientHd);
	Account* account = playerAccountData[userID];
	ASSERT(account);

	if(!NeedsStoredProfile(*account, clientHd, "block")) {
		replication.SendBlockAddResult(clientHd, ErrorType::BLOCK_USER_DB_ERROR, nickname, len);
		return;
	}
	if(!IsNicknameWellFormed(nickname, len)) {
		replication.SendBlockAddResult(clientHd, ErrorType::BLOCK_USER_NOT_FOUND, nickname, len);
		return;
	}

	const AccountUID me = account->UID;
	const WideString typed(nickname, len);
	const SocialLimits limits = socialLimits;
	const WideString myNickname = account->nickname;
	SocialTaskResultPtr r = eastl::make_shared<SocialTaskResult>();

	GetGameStore().QueueTask("BlockAdd", [me, typed, limits, r](GameStoreBackend& b, AccountDirectory& d) {
		r->at = (i64)time(nullptr);
		const DirectoryLookup found = d.FindByNickname(typed.data(), (i32)typed.size(), &r->targetUID, &r->targetNickname);
		if(found == DirectoryLookup::FAILED) return false;
		if(found == DirectoryLookup::NOT_FOUND) {
			r->result = ErrorType::BLOCK_USER_NOT_FOUND;
			return true;
		}
		if(!b.AddBlock(me, r->targetUID, r->at, limits, &r->result)) return false;
		if(r->result != ErrorType::SUCCESS) return true;
		return b.ReadPeer(r->targetUID, &r->targetPeer);
	}, [this, me, myNickname, typed, r](bool ok, u64 seq) {
		if(!ok) r->result = ErrorType::BLOCK_USER_DB_ERROR;
		const WideString shown = r->targetNickname.empty() ? typed : r->targetNickname;
		LOG("HubGame :: block add (account=%u target='%ls' uid=%u result=%u)", (u32)me, shown.data(), (u32)r->targetUID, (u32)r->result);

		if(r->result != ErrorType::SUCCESS) {
			ClientHandle actorHd;
			if(FindOnlineAccount(me, &actorHd)) replication.SendBlockAddResult(actorHd, r->result, shown.data(), (i32)shown.size());
			return;
		}

		const AccountUID other = r->targetUID;
		const ProfileContact blocked = MakeContact(other, r->targetNickname, r->at, r->targetPeer);
		eastl::shared_ptr<bool> myFriendGone = eastl::make_shared<bool>(false);
		eastl::shared_ptr<bool> theirFriendGone = eastl::make_shared<bool>(false);
		ApplySocial(seq, me, [other, blocked, myFriendGone](Account& a) {
			a.profile.AddBlock(blocked);
			a.profile.RemoveRequestIn(other);
			*myFriendGone = a.profile.RemoveFriend(other);
		}, [this, shown, myFriendGone](Account&, ClientHandle hd) {
			if(*myFriendGone) {
				replication.SendFriendRemoveResult(hd, ErrorType::SUCCESS, shown.data(), (i32)shown.size());
				replication.SendFriendRemoved(hd, shown);
			}
			replication.SendBlockAddResult(hd, ErrorType::SUCCESS, shown.data(), (i32)shown.size());
		});
		ApplySocial(seq, other, [me, theirFriendGone](Account& a) {
			a.profile.RemoveRequestOut(me);
			*theirFriendGone = a.profile.RemoveFriend(me);
		}, [this, myNickname, theirFriendGone](Account&, ClientHandle hd) {
			if(*theirFriendGone) replication.SendFriendRemoved(hd, myNickname);
		});
	});
}

void HubGame::OnPlayerBlockRemove(ClientHandle clientHd, const wchar* nickname, i32 len)
{
	const i32 userID = plidMap->Get(clientHd);
	Account* account = playerAccountData[userID];
	ASSERT(account);

	if(!NeedsStoredProfile(*account, clientHd, "unblock")) {
		replication.SendBlockRemoveResult(clientHd, ErrorType::BLOCK_USER_DB_ERROR, nickname, len);
		return;
	}
	const ProfileContact* entry = account->profile.FindBlockByNickname(nickname, len);
	if(!entry) {
		replication.SendBlockRemoveResult(clientHd, ErrorType::BLOCK_USER_NOT_BLOCKED, nickname, len);
		return;
	}

	const AccountUID me = account->UID;
	const AccountUID other = entry->accountUID;
	const WideString name = entry->nickname;
	SocialTaskResultPtr r = eastl::make_shared<SocialTaskResult>();

	GetGameStore().QueueTask("BlockRemove", [me, other, r](GameStoreBackend& b, AccountDirectory&) {
		return b.RemoveBlock(me, other, &r->result);
	}, [this, me, other, name, r](bool ok, u64 seq) {
		if(!ok) r->result = ErrorType::BLOCK_USER_DB_ERROR;
		LOG("HubGame :: block remove (account=%u target='%ls' uid=%u result=%u)", (u32)me, name.data(), (u32)other, (u32)r->result);

		if(r->result != ErrorType::SUCCESS && r->result != ErrorType::BLOCK_USER_NOT_BLOCKED) {
			ClientHandle actorHd;
			if(FindOnlineAccount(me, &actorHd)) replication.SendBlockRemoveResult(actorHd, r->result, name.data(), (i32)name.size());
			return;
		}

		const ErrorType result = r->result;
		ApplySocial(seq, me, [other](Account& a) { a.profile.RemoveBlock(other); }, [this, name, result](Account&, ClientHandle hd) {
			replication.SendBlockRemoveResult(hd, result, name.data(), (i32)name.size());
		});
	});
}

void HubGame::OnPlayerFriendStateChange(ClientHandle clientHd, u32 state)
{
	const i32 userID = plidMap->Get(clientHd);
	Account* account = playerAccountData[userID];
	ASSERT(account);
	Player* player = FindPlayer(clientHd);
	ASSERT(player);

	if(state != FRIEND_STATE_AFK && state != FRIEND_STATE_BUSY && state != FRIEND_STATE_ONLINE) {
		WARN("[client%x] HubGame :: friend state change refused (account=%u state=%u unknown)", (u32)clientHd, (u32)account->UID, state);
		return;
	}

	const i64 now = (i64)time(nullptr);
	if(player->friendStateAt != 0 && now - player->friendStateAt < friendStateIntervalSec) {
		WARN("[client%x] HubGame :: friend state change refused (account=%u state=%u, %llds after the last change)", (u32)clientHd, (u32)account->UID, state, (long long)(now - player->friendStateAt));
		return;
	}

	player->friendState = (u8)state;
	player->friendStateAt = now;
	LOG("[client%x] HubGame :: friend state changed (account=%u state=%u)", (u32)clientHd, (u32)account->UID, state);
	replication.SendFriendStateChangeResult(clientHd, ErrorType::SUCCESS);
	replication.SendFriendStateChanged(clientHd, account->nickname, (u8)state, FriendWireTime(now));
	BroadcastFriendState(*account, (u8)state, now);
}
