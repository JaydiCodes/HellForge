#include "../src/jammer_settings.h"

int main()
{
    JammerSettings settings{};
    JammerGetSettings(&settings);
    if (settings.minimum_radius != JAMMER_DEFAULT_MINIMUM_RADIUS || settings.base_range != JAMMER_DEFAULT_BASE_RANGE ||
        settings.extra_range != JAMMER_DEFAULT_EXTRA_RANGE || settings.pulse_ms != JAMMER_DEFAULT_PULSE_MS ||
        settings.block_range != JAMMER_DEFAULT_BLOCK_RANGE || settings.outward_pulse != JAMMER_DEFAULT_OUTWARD_PULSE)
        return 1;
    return JammerSaveSettings(nullptr) ? 2 : 0;
}
