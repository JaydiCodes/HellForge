#include "json.h"
#include "../src/shop/shop.h"
#include "../src/access/access_items.h"
#include <algorithm>
#include <charconv>
#include <cstdio>
#include <string_view>

static bool ParseId(std::string_view text, int base, uint32_t& id)
{
    const auto* end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, id, base);
    return result.ec == std::errc{} && result.ptr == end;
}

int main(int argc, char** argv)
{
    using namespace hfjson;
    if (argc != 2)
    {
        fprintf(stderr, "Usage: picker_prices_test <path to mappings/catalog.json>\n");
        return 2;
    }
    std::string text, why;
    Value catalogue;
    if (!ReadFile(Wide(argv[1]), &text, &why) || !Parse(text, &catalogue, &why))
    {
        fprintf(stderr, "Cannot read stratagem catalogue: %s\n", why.c_str());
        return 2;
    }
    const Value* stratagems = catalogue.Find("stratagems", Value::Object);
    if (!stratagems || stratagems->members.empty())
    {
        fprintf(stderr, "Catalogue has no stratagem records.\n");
        return 2;
    }
    unsigned mismatches = 0;
    const AccessItem* begin = kLoadoutPrices;
    const AccessItem* end = begin + PRICE_COUNT;
    for (const auto& [name, entry] : stratagems->members)
    {
        uint32_t type, stable = 0;
        const std::string note = entry.GetString("note");
        constexpr std::string_view marker = "stable id ";
        const size_t markerAt = note.rfind(marker);
        const auto stableText = markerAt == std::string::npos ? std::string_view{} :
            std::string_view(note).substr(markerAt + marker.size());
        if (!ParseId(entry.GetString("id"), 10, type) ||
            (markerAt != std::string::npos && !ParseId(stableText, 16, stable)))
        {
            fprintf(stderr, "Invalid stratagem ID for \"%s\".\n", name.c_str());
            return 2;
        }
        const auto* routed = std::find_if(begin, end,
            [type](const AccessItem& price) { return price.kind == PRICE_STRATAGEM && price.id == type; });
        // The catalogue's B-100 name labels the mission grant, not the selectable backpack.
        const uint32_t shopType = type == HF_STRATAGEM_B100_PORTABLE_HELLBOMB ? HF_STRATAGEM_HELLBOMB_BACKPACK : type;
        for (const auto* price = begin; price != end; ++price)
        {
            if (price->kind == PRICE_STRATAGEM && name == price->name && price->id != shopType)
            {
                printf("FAIL \"%s\": stratagem ID %u, expected %u.\n", price->name, price->id, shopType);
                ++mismatches;
            }
            if (price->kind != PRICE_WEAPON || (name != price->name && (!stable || price->id != stable))) continue;
            if (routed != end)
                printf("COVERED \"%s\": stratagem type %u uses \"%s\".\n", price->name, type, routed->name);
            else
            {
                printf("FAIL \"%s\": weapon price cannot reach stratagem \"%s\" (type %u).\n",
                    price->name, name.c_str(), type);
                ++mismatches;
            }
        }
    }
    printf("Picker price audit: %u mismatch(es) across %u built-in price entries.\n", mismatches, unsigned(PRICE_COUNT));
    return mismatches != 0;
}
