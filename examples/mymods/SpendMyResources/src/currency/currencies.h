#pragma once
#include "../spend_my_resources_api.h"

static const struct {
    uint32_t id;
    const char* name;
} kCurrencies[] = {
    {0xD7150EECu, "Requisition slips"},
    {0xEDF6EAF5u, "Common samples"},
    {0xB1ED1C41u, "Rare samples"},
    {0xDAC0E9DBu, "Super samples"},
    {0x6C3C83C1u, "Forge Credits"}
};
enum {
    REQUISITION_SLIPS = SMR_CURRENCY_REQUISITION, COMMON_SAMPLES = SMR_CURRENCY_COMMON_SAMPLES,
    RARE_SAMPLES = SMR_CURRENCY_RARE_SAMPLES, SUPER_SAMPLES = SMR_CURRENCY_SUPER_SAMPLES,
    FORGE_CREDITS = SMR_CURRENCY_FORGE_CREDITS,
    CURRENCY_COUNT = sizeof kCurrencies / sizeof kCurrencies[0]
};
