#pragma once
#include <stdint.h>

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
    REQUISITION_SLIPS = 0, COMMON_SAMPLES = 1, RARE_SAMPLES = 2, SUPER_SAMPLES = 3, FORGE_CREDITS = 4,
    CURRENCY_COUNT = sizeof kCurrencies / sizeof kCurrencies[0]
};
