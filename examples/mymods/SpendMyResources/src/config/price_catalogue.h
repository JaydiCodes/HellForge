#pragma once
#include "../shop/shop.h"

struct VanillaPriceChoice
{
    uint32_t id;
    const char* name;
    SmrPriceCategory category;
};

inline constexpr VanillaPriceChoice kVanillaPriceChoices[] = {
#include "smr_price_choices.inc"
};

bool IsOptionalVanillaPrice(const VanillaPriceChoice& choice);
