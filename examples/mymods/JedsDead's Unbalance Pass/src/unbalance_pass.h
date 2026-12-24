#pragma once
#include "hellforge_mod.h"
#include "unbalance_counts.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { UNBALANCE_DEFAULT_MITIGATION = 60 };
typedef struct UnbalanceTarget {
    size_t section;
    const char* name;
    uint32_t timing;
} UnbalanceTarget;

typedef struct UnbalanceSelection {
    int enabled, swaps, mitigation;
    uint8_t sections[UNBALANCE_SECTION_COUNT];
    uint8_t targets[UNBALANCE_TARGET_COUNT];
} UnbalanceSelection;

typedef enum UnbalanceState {
    UNBALANCE_BLOCKED, UNBALANCE_WAITING, UNBALANCE_READY, UNBALANCE_PENDING,
    UNBALANCE_ACCEPTED, UNBALANCE_REJECTED, UNBALANCE_MISMATCH
} UnbalanceState;

typedef enum UnbalanceMitigationState {
    UNBALANCE_MITIGATION_OFF, UNBALANCE_MITIGATION_WAITING, UNBALANCE_COOP, UNBALANCE_SOLO,
    UNBALANCE_REFUSED, UNBALANCE_RESTORE_REFUSED
} UnbalanceMitigationState;

const char* UnbalanceSectionName(size_t index);
const UnbalanceTarget* UnbalanceTargetInfo(size_t index);
void UnbalanceDefaultSelection(UnbalanceSelection* selection);
int UnbalanceInit(const HfApi* api, HfMod* mod, const UnbalanceSelection* selection, int staleStats);

/* Keep the persistence context valid until status leaves PENDING. Persistence follows the game-thread checks and
 * successful SDK writes; returning zero undoes the request without accepting new settings. */
int UnbalanceRequest(const UnbalanceSelection* selection, int (*persist)(void*), void* user);
UnbalanceState UnbalanceStatus(char* error, size_t capacity);
UnbalanceMitigationState UnbalanceMitigationStatus(void);

#ifdef __cplusplus
}
#endif
