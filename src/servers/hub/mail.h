#pragma once
#include "shop.h"
#include <EASTL/algorithm.h>

enum {
	MAIL_MOVE_MAX_IDS = 128
};

struct MailTakePlan
{
	u64 mailId = 0;
	i64 money = 0;
	i64 ccoin = 0;
	i64 exp = 0;
	i64 guildFund = 0;
	u32 guildId = 0;
	eastl::vector<i32> slots;
	eastl::vector<ProfileItem> items;
	eastl::vector<ItemStackGrow> grown;
	eastl::vector<MailItemWire> taken;
	eastl::vector<MailItemWire> remain;
};

struct MailSendResult
{
	ErrorType result = ErrorType::SUCCESS;
	AccountUID targetUID = AccountUID::INVALID;
	WideString targetNickname;
	ProfileMail mail;
};

bool StoreMailSend(GameStoreBackend& backend, AccountDirectory& directory, AccountUID sender, const WideString& recipient, const ProfileMail& draft, i32 inboxCapacity, i64 expireSec, i64 now, MailSendResult* out);

ErrorType CheckMailText(i32 nicknameLen, i32 subjectLen, i32 contentLen);
bool CheckSystemMailItems(const ItemCatalogue& catalogue, const eastl::vector<MailItem>& items);

struct MailTakeGuild
{
	u32 guildId = 0;
	i64 fund = 0;
};

ErrorType PlanMailTake(const ItemCatalogue& catalogue, const PlayerProfile& profile, u64 mailId, const MailTakeGuild& guild, ItemUIDAllocator& uids, MailTakePlan* out);
void ApplyMailTake(PlayerProfile* profile, const MailTakePlan& plan);
bool WriteMailTake(GameStoreBackend& backend, AccountUID accountUID, const MailTakePlan& plan, i64 at);

ErrorType PlanMailMove(const PlayerProfile& profile, MailMoveType moveType, const u64* mailIds, i32 count, i32 archiveCapacity, eastl::vector<u64>* outMoved);
void ApplyMailMove(PlayerProfile* profile, MailMoveType moveType, const eastl::vector<u64>& mailIds);
bool WriteMailMove(GameStoreBackend& backend, AccountUID accountUID, MailMoveType moveType, const eastl::vector<u64>& mailIds, i64 at);

void CollectExpiredMail(const PlayerProfile& profile, i64 now, eastl::vector<u64>* out);
