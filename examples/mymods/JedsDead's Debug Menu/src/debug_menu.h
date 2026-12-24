#pragma once
#include "hellforge_mod.h"

#ifdef __cplusplus
extern "C" {
#endif

#define DBG_DROP_CODE "LLLLL"
#define DBG_SWAP_CODE "RRRRR"

typedef enum DbgCategory {
    DBG_PRIMARY, DBG_SIDEARM, DBG_SUPPORT_WEAPON, /* delivered by the Debug Drop */
    DBG_SUPPORT, DBG_DEFENSE, DBG_OFFENSE,        /* stratagems of the game and of other mods */
    DBG_CATEGORY_COUNT
} DbgCategory;

typedef struct DbgItem {
    DbgCategory category;
    uint32_t id;      /* a loadout item, or a StratagemType */
    uint64_t entity;  /* a weapon's entity resource, or 0 */
    const char* name;
    const char* mod;  /* the id of the mod that added it, or NULL */
} DbgItem;

typedef enum DbgState { DBG_IDLE, DBG_WORKING, DBG_READY, DBG_FAILED } DbgState;
typedef struct DbgStatus {
    DbgState state;
    int available;    /* 1 in a mission */
    int entries;      /* stratagems on the mission list, or -1 when unknown */
    char message[256];
} DbgStatus;

typedef enum DbgSwap {
    DBG_SWAP_UNCHANGED, /* no mod changed the round */
    DBG_SWAP_OK,        /* the changed round is what the weapon fires */
    DBG_SWAP_WRONG,     /* a changed record, but another round is fired */
    DBG_SWAP_UNRESOLVED /* the game named no round */
} DbgSwap;
typedef struct DbgCheck {
    uint64_t resource;
    uint32_t base, expected, fired;
    DbgSwap result;
    int held;
    char name[64];
} DbgCheck;

enum { DBG_MAX_CHECKS = 32, DBG_MISSION_ENTRIES = 16 };

int DbgInit(const HfApi* api, HfMod* mod);
/* The list is fixed once it holds stratagems and mod content, which need the loaded game. */
const DbgItem* DbgItems(size_t* count);
/* reuse: a stratagem takes over the Debug Stratagem's slot instead of a new one. Eagles always get their own. */
int DbgRequest(const DbgItem* item, int reuse);
void DbgGetStatus(DbgStatus* status);
size_t DbgChecks(DbgCheck* checks, size_t capacity);
void DbgClearChecks(void);
const char* DbgProjectileName(uint32_t type);

#ifdef __cplusplus
}
#endif
