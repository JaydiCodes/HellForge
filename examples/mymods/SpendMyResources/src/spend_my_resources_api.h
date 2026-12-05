#pragma once
#include <stdint.h>

enum {
    SMR_CURRENCY_REQUISITION = 0,
    SMR_CURRENCY_COMMON_SAMPLES = 1,
    SMR_CURRENCY_RARE_SAMPLES = 2,
    SMR_CURRENCY_SUPER_SAMPLES = 3,
    SMR_CURRENCY_FORGE_CREDITS = 4
};

enum {
    SMR_API_APPLIED = 0,
    SMR_API_QUEUED = 1,
    SMR_API_NOT_READY = 2,
    SMR_API_WRONG_THREAD = 3,
    SMR_API_BUSY = 4,
    SMR_API_INVALID_ARGUMENT = 5,
    SMR_API_UNKNOWN_KEY = 6,
    SMR_API_INSUFFICIENT_FUNDS = 7,
    SMR_API_CAP_EXCEEDED = 8,
    SMR_API_WALLET_FAILED = 9
};

#ifdef __cplusplus
extern "C" {
#endif

typedef struct SmrApiV1 {
    /* The game thread only. A positive delta adds funds, a negative delta deducts them.
     * APPLIED means the local wallet was saved. Do not retry WALLET_FAILED: the shop is disabled. */
    int32_t (*adjust_wallet)(uint32_t currency, int64_t delta);
    /* QUEUED means accepted for the next safe ship update, not yet applied.
     * Item and enemy names are case-sensitive JSON keys. All overrides expire at session end. */
    int32_t (*set_exchange_rate)(uint32_t currency, uint32_t points);
    int32_t (*set_kill_reward)(const char* enemy, uint32_t requisition);
    int32_t (*set_price)(const char* item, uint32_t requisition);
} SmrApiV1;

#define SMR_API_DLL L"spend_my_resources.dll"
#define SMR_API_EXPORT_V1 "smr_get_api_v1"
typedef const SmrApiV1* (*SmrGetApiV1Fn)(void);

#ifdef __cplusplus
}
#endif
