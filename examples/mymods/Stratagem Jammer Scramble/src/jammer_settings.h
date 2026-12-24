#ifndef JAMMER_SETTINGS_H
#define JAMMER_SETTINGS_H

#define JAMMER_DEFAULT_MINIMUM_RADIUS 50
#define JAMMER_DEFAULT_BASE_RANGE 300
#define JAMMER_DEFAULT_EXTRA_RANGE 60
#define JAMMER_DEFAULT_PULSE_MS 1000
#define JAMMER_DEFAULT_BLOCK_RANGE JAMMER_DEFAULT_BASE_RANGE
#define JAMMER_DEFAULT_OUTWARD_PULSE 0

/* The native blocker skips its distance check for zero or negative radii. */
#define JAMMER_MINIMUM_RADIUS_MIN 1
#define JAMMER_MINIMUM_RADIUS_MAX 1000
#define JAMMER_BASE_RANGE_MIN 1
#define JAMMER_BASE_RANGE_MAX 1000
#define JAMMER_EXTRA_RANGE_MIN 0
#define JAMMER_EXTRA_RANGE_MAX 150
#define JAMMER_PULSE_MS_MIN 1000
#define JAMMER_PULSE_MS_MAX 10000
#define JAMMER_MAX_TOWERS 64
#define JAMMER_MAX_EFFECTIVE_RANGE 10000

#ifdef _WIN32
#define JAMMER_SETTINGS_API __declspec(dllexport)
#else
#define JAMMER_SETTINGS_API
#endif

typedef struct JammerSettings
{
    int minimum_radius;
    int base_range;
    int extra_range;
    int pulse_ms;
    int block_range; /* Longest hard-block pulse with one active tower. */
    int outward_pulse; /* 1: grow from minimum to maximum each interval. 0: pick a random radius each interval. */
} JammerSettings;

#ifdef __cplusplus
extern "C" {
#endif

/* minimum_radius <= block_range <= base_range;
 * base_range + (JAMMER_MAX_TOWERS - 1) * extra_range <= JAMMER_MAX_EFFECTIVE_RANGE. */
JAMMER_SETTINGS_API void JammerGetSettings(JammerSettings* out);
JAMMER_SETTINGS_API int JammerSaveSettings(const JammerSettings* settings);

#ifdef __cplusplus
}
#endif

#endif
