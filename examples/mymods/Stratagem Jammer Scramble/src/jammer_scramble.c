#include "hellforge_mod.h"
#include "jammer_settings.h"
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

#define JAMMER_TOWER UINT64_C(0x23C85E970FB46685)
#define SCRAMBLER_MOUNT UINT64_C(0xB971B1141E1CBFAC)
#define SCRAMBLER_UNIT UINT64_C(0xB29AF893B9C188A9)
#define UNIT_RESOURCE_TYPE UINT64_C(0xE0A48D0BE9A7453F)
#define LOCAL_NETWORK_ID 0x7FFFu
#define MAX_TOWERS JAMMER_MAX_TOWERS
#define POLL_MS 100
/* An outward pulse holds its maximum for two polls, so a late frame cannot skip it. */
#define PULSE_HOLD_MS (2 * POLL_MS)

static const JammerSettings default_settings = {JAMMER_DEFAULT_MINIMUM_RADIUS, JAMMER_DEFAULT_BASE_RANGE,
    JAMMER_DEFAULT_EXTRA_RANGE, JAMMER_DEFAULT_PULSE_MS, JAMMER_DEFAULT_BLOCK_RANGE,
    JAMMER_DEFAULT_OUTWARD_PULSE};
static JammerSettings live_settings = {JAMMER_DEFAULT_MINIMUM_RADIUS, JAMMER_DEFAULT_BASE_RANGE,
    JAMMER_DEFAULT_EXTRA_RANGE, JAMMER_DEFAULT_PULSE_MS, JAMMER_DEFAULT_BLOCK_RANGE,
    JAMMER_DEFAULT_OUTWARD_PULSE};
static SRWLOCK settings_lock = SRWLOCK_INIT;
static SRWLOCK settings_save_lock = SRWLOCK_INIT;
static int settings_initialized;
static DWORD settings_serial;
/* The loader's per-mod log state is shared with gameplay, so failures drain on the game thread. */
static SRWLOCK settings_log_lock = SRWLOCK_INIT;
static char settings_logs[16][256];
static unsigned settings_log_head, settings_log_count, settings_log_dropped;
static volatile LONG settings_log_pending;

static void SettingsFailure(const char* detail, DWORD error)
{
    char message[256] = {0};
    if (error) snprintf(message, sizeof message, "Jammer: %s (Windows error %lu).", detail, (unsigned long)error);
    else snprintf(message, sizeof message, "Jammer: %s.", detail);
    OutputDebugStringA(message);
    OutputDebugStringA("\n");
    AcquireSRWLockExclusive(&settings_log_lock);
    if (settings_log_count < sizeof settings_logs / sizeof settings_logs[0])
    {
        const unsigned slot = (settings_log_head + settings_log_count++) % (sizeof settings_logs / sizeof settings_logs[0]);
        memcpy(settings_logs[slot], message, sizeof message);
    }
    else if (settings_log_dropped < UINT_MAX) ++settings_log_dropped;
    InterlockedExchange(&settings_log_pending, 1);
    ReleaseSRWLockExclusive(&settings_log_lock);
}

static void FlushSettingsFailures(const HfApi* api, HfMod* mod)
{
    if (!api || !api->log || !InterlockedCompareExchange(&settings_log_pending, 0, 0)) return;
    for (unsigned i = 0; i < sizeof settings_logs / sizeof settings_logs[0] + 1; ++i)
    {
        char message[256] = {0};
        AcquireSRWLockExclusive(&settings_log_lock);
        if (settings_log_count)
        {
            memcpy(message, settings_logs[settings_log_head], sizeof message);
            settings_log_head = (settings_log_head + 1) % (sizeof settings_logs / sizeof settings_logs[0]);
            --settings_log_count;
        }
        else if (settings_log_dropped)
        {
            snprintf(message, sizeof message, "Jammer: %u additional settings failures.", settings_log_dropped);
            settings_log_dropped = 0;
        }
        else InterlockedExchange(&settings_log_pending, 0);
        ReleaseSRWLockExclusive(&settings_log_lock);
        if (!message[0]) return;
        api->log(mod, "%s", message);
    }
}

static DWORD SettingsError(DWORD fallback)
{
    const DWORD error = GetLastError();
    return error ? error : fallback;
}

static int SettingsValidFor(const JammerSettings* settings, int maximum_minimum, int maximum_base,
    int minimum_pulse, int maximum_pulse)
{
    return settings &&
        settings->minimum_radius >= JAMMER_MINIMUM_RADIUS_MIN && settings->minimum_radius <= maximum_minimum &&
        settings->base_range >= JAMMER_BASE_RANGE_MIN && settings->base_range <= maximum_base &&
        settings->extra_range >= JAMMER_EXTRA_RANGE_MIN && settings->extra_range <= JAMMER_EXTRA_RANGE_MAX &&
        (settings->outward_pulse == 0 || settings->outward_pulse == 1) &&
        settings->pulse_ms >= minimum_pulse && settings->pulse_ms <= maximum_pulse &&
        settings->minimum_radius <= settings->block_range && settings->block_range <= settings->base_range &&
        (int64_t)settings->base_range + (int64_t)(MAX_TOWERS - 1) * settings->extra_range <= JAMMER_MAX_EFFECTIVE_RANGE;
}

static int SettingsValid(const JammerSettings* settings)
{
    return SettingsValidFor(settings, JAMMER_MINIMUM_RADIUS_MAX, JAMMER_BASE_RANGE_MAX,
        JAMMER_PULSE_MS_MIN, JAMMER_PULSE_MS_MAX);
}

static wchar_t* SettingsPath(void)
{
    static const wchar_t filename[] = L"hellforge-jedsdead-jammer-overhaul.ini";
    const DWORD needed = GetEnvironmentVariableW(L"LOCALAPPDATA", NULL, 0);
    if (!needed || needed > 32767 - sizeof filename / sizeof filename[0] - 1)
    {
        SetLastError(needed ? ERROR_FILENAME_EXCED_RANGE : ERROR_ENVVAR_NOT_FOUND);
        return NULL;
    }
    const size_t capacity = (size_t)needed + sizeof filename / sizeof filename[0] + 1;
    wchar_t* path = malloc(capacity * sizeof *path);
    if (!path)
    {
        SetLastError(ERROR_OUTOFMEMORY);
        return NULL;
    }
    DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", path, needed);
    if (!length || length >= needed)
    {
        free(path);
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return NULL;
    }
    if (path[length - 1] != L'\\' && path[length - 1] != L'/') path[length++] = L'\\';
    memcpy(path + length, filename, sizeof filename);
    return path;
}

static int ParseSetting(const char** cursor, const char* name, int* value)
{
    const size_t length = strlen(name);
    if (strncmp(*cursor, name, length) || (*cursor)[length] != '=') return 0;
    const char* start = *cursor + length + 1;
    char* end;
    errno = 0;
    const long number = strtol(start, &end, 10);
    if (start == end || errno == ERANGE || number < INT_MIN || number > INT_MAX) return 0;
    if (*end == '\r') ++end;
    if (*end == '\n') ++end;
    else if (*end) return 0;
    *cursor = end;
    *value = (int)number;
    return 1;
}

static int ParseSettings(const char* text, JammerSettings* settings)
{
    int version;
    if (!(ParseSetting(&text, "version", &version) && version == 1 &&
        ParseSetting(&text, "minimum_radius", &settings->minimum_radius) &&
        ParseSetting(&text, "base_range", &settings->base_range) &&
        ParseSetting(&text, "extra_range", &settings->extra_range) &&
        ParseSetting(&text, "pulse_ms", &settings->pulse_ms))) return 0;
    /* Older files end early: base_range was the pulse cap, and every pulse was random. */
    settings->block_range = settings->base_range;
    settings->outward_pulse = 0;
    if (*text && !ParseSetting(&text, "block_range", &settings->block_range)) return 0;
    if (*text && !ParseSetting(&text, "outward_pulse", &settings->outward_pulse)) return 0;
    return !*text;
}

static void LoadSettings(JammerSettings* settings)
{
    wchar_t* path = SettingsPath();
    if (!path)
    {
        SettingsFailure("cannot locate LOCALAPPDATA; using default settings", GetLastError());
        return;
    }
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    const DWORD open_error = file == INVALID_HANDLE_VALUE ? SettingsError(ERROR_OPEN_FAILED) : ERROR_SUCCESS;
    free(path);
    if (file == INVALID_HANDLE_VALUE)
    {
        if (open_error != ERROR_FILE_NOT_FOUND) SettingsFailure("cannot read settings; using defaults", open_error);
        return;
    }
    char text[256];
    DWORD bytes = 0;
    const int read_ok = ReadFile(file, text, sizeof text - 1, &bytes, NULL);
    DWORD error = read_ok ? ERROR_SUCCESS : SettingsError(ERROR_READ_FAULT);
    if (!CloseHandle(file) && !error) error = SettingsError(ERROR_INVALID_HANDLE);
    if (error)
    {
        SettingsFailure("cannot read settings; using defaults", error);
        return;
    }
    text[bytes] = '\0';
    JammerSettings loaded;
    if (bytes == sizeof text - 1 || memchr(text, '\0', bytes) || !ParseSettings(text, &loaded))
    {
        SettingsFailure("invalid settings file; using defaults", 0);
        return;
    }
    int adjusted = 0;
    /* Preserve other custom values when a saved setting exceeds the current limits. */
    if (!SettingsValid(&loaded) && SettingsValidFor(&loaded, 5000, 5000, 100, 60000))
    {
        if (loaded.base_range > JAMMER_BASE_RANGE_MAX) loaded.base_range = JAMMER_BASE_RANGE_MAX;
        if (loaded.minimum_radius > JAMMER_MINIMUM_RADIUS_MAX) loaded.minimum_radius = JAMMER_MINIMUM_RADIUS_MAX;
        if (loaded.block_range > loaded.base_range) loaded.block_range = loaded.base_range;
        if (loaded.minimum_radius > loaded.block_range) loaded.minimum_radius = loaded.block_range;
        if (loaded.pulse_ms < JAMMER_PULSE_MS_MIN) loaded.pulse_ms = JAMMER_PULSE_MS_MIN;
        if (loaded.pulse_ms > JAMMER_PULSE_MS_MAX) loaded.pulse_ms = JAMMER_PULSE_MS_MAX;
        adjusted = 1;
    }
    if (!SettingsValid(&loaded))
    {
        SettingsFailure("invalid settings file; using defaults", 0);
        return;
    }
    if (adjusted) SettingsFailure("saved settings exceeded current limits; values adjusted", 0);
    *settings = loaded;
}

static HANDLE CreateSettingsStaging(const wchar_t* path, wchar_t** staging)
{
    const size_t capacity = wcslen(path) + 64;
    wchar_t* name = malloc(capacity * sizeof *name);
    if (!name)
    {
        SetLastError(ERROR_OUTOFMEMORY);
        return INVALID_HANDLE_VALUE;
    }
    DWORD error = ERROR_FILE_EXISTS;
    for (unsigned i = 0; i < 128; ++i)
    {
        ++settings_serial;
        if (swprintf(name, capacity, L"%ls.%lu.%lu.tmp", path, (unsigned long)GetCurrentProcessId(),
            (unsigned long)settings_serial) < 0)
        {
            error = ERROR_INSUFFICIENT_BUFFER;
            break;
        }
        HANDLE file = CreateFileW(name, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        if (file != INVALID_HANDLE_VALUE)
        {
            *staging = name;
            return file;
        }
        error = SettingsError(ERROR_CANNOT_MAKE);
        if (error != ERROR_FILE_EXISTS && error != ERROR_ALREADY_EXISTS) break;
    }
    free(name);
    SetLastError(error);
    return INVALID_HANDLE_VALUE;
}

static int WriteSettings(const wchar_t* path, const JammerSettings* settings)
{
    char text[256];
    const int size = snprintf(text, sizeof text, "version=1\nminimum_radius=%d\nbase_range=%d\nextra_range=%d\n"
        "pulse_ms=%d\nblock_range=%d\noutward_pulse=%d\n", settings->minimum_radius, settings->base_range, settings->extra_range,
        settings->pulse_ms, settings->block_range, settings->outward_pulse);
    if (size < 0 || (size_t)size >= sizeof text)
    {
        SettingsFailure("cannot format settings; previous values kept", 0);
        return 0;
    }
    wchar_t* staging = NULL;
    HANDLE file = CreateSettingsStaging(path, &staging);
    if (file == INVALID_HANDLE_VALUE)
    {
        SettingsFailure("cannot create settings staging file; previous values kept", GetLastError());
        return 0;
    }
    DWORD written = 0, error = ERROR_SUCCESS;
    if (!WriteFile(file, text, (DWORD)size, &written, NULL)) error = SettingsError(ERROR_WRITE_FAULT);
    else if (written != (DWORD)size) error = ERROR_WRITE_FAULT;
    else if (!FlushFileBuffers(file)) error = SettingsError(ERROR_WRITE_FAULT);
    if (!CloseHandle(file) && !error) error = SettingsError(ERROR_INVALID_HANDLE);
    if (!error && !MoveFileExW(staging, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        error = SettingsError(ERROR_WRITE_FAULT);
    if (error)
    {
        SettingsFailure("cannot save settings; previous values kept", error);
        if (!DeleteFileW(staging)) SettingsFailure("cannot remove settings staging file", GetLastError());
    }
    free(staging);
    return !error;
}

static void SettingsInitialize(const HfApi* api, HfMod* mod)
{
    AcquireSRWLockExclusive(&settings_save_lock);
    JammerSettings loaded = default_settings;
    LoadSettings(&loaded);
    AcquireSRWLockExclusive(&settings_lock);
    live_settings = loaded;
    ReleaseSRWLockExclusive(&settings_lock);
    settings_initialized = 1;
    ReleaseSRWLockExclusive(&settings_save_lock);
    FlushSettingsFailures(api, mod);
}

HF_MOD_EXPORT void JammerGetSettings(JammerSettings* out)
{
    if (!out) return;
    AcquireSRWLockShared(&settings_lock);
    *out = live_settings;
    ReleaseSRWLockShared(&settings_lock);
}

HF_MOD_EXPORT int JammerSaveSettings(const JammerSettings* settings)
{
    AcquireSRWLockExclusive(&settings_save_lock);
    if (!settings_initialized || !settings)
    {
        SettingsFailure("invalid or uninitialized settings; previous values kept", 0);
        ReleaseSRWLockExclusive(&settings_save_lock);
        return 0;
    }
    const JammerSettings next = *settings;
    if (!SettingsValid(&next))
    {
        SettingsFailure("invalid settings; previous values kept", 0);
        ReleaseSRWLockExclusive(&settings_save_lock);
        return 0;
    }
    wchar_t* path = SettingsPath();
    if (!path)
    {
        SettingsFailure("cannot locate LOCALAPPDATA; previous values kept", GetLastError());
        ReleaseSRWLockExclusive(&settings_save_lock);
        return 0;
    }
    const int saved = WriteSettings(path, &next);
    free(path);
    if (saved)
    {
        AcquireSRWLockExclusive(&settings_lock);
        live_settings = next;
        ReleaseSRWLockExclusive(&settings_lock);
    }
    ReleaseSRWLockExclusive(&settings_save_lock);
    return saved;
}

static const uint64_t scrambler_package = UINT64_C(0xA2A2EB28BC511575);

typedef struct SpawnRequest
{
    uint32_t authority, network;
    float pose[16];
    void* context;
    void* options;
} SpawnRequest;
HF_ASSERT_OFFSET(SpawnRequest, context, 0x48);
HF_ASSERT_SIZE(SpawnRequest, 0x58);

typedef struct EntityDescriptor
{
    uint64_t resource;
    uint32_t entity, unit, network;
} EntityDescriptor;

typedef struct AreaIndex
{
    uint64_t resource;
    uint32_t record, unused;
} AreaIndex;
HF_ASSERT_SIZE(AreaIndex, 16);

typedef struct Pair
{
    /* The game can retain the spawn context until this particular mount is gone. */
    _Alignas(16) uint8_t context[0x8A0];
    uint32_t tower, mount, unit;
    int confirmed, removing, refused, waiting_position, waiting_descriptor;
} Pair;

typedef struct Manager
{
    uintptr_t descriptors, enabled;
    uint32_t count;
} Manager;

static struct
{
    uint32_t* (*spawn)(uint32_t*, uint64_t, SpawnRequest*);
    const void* (*describe)(uint32_t);
    uint8_t (*unit_loaded)(uint64_t, uint64_t);
    const float* (*position)(uint32_t, int32_t);
    void (*remove)(void*, uint32_t);
    void (*request_package)(uintptr_t, const uint64_t*, uint32_t);
    int (*package_loaded)(uint64_t);
    uintptr_t game, exe;
} native;

static Pair pairs[MAX_TOWERS];
static uint64_t tower_mount;
static uintptr_t tracked_world, held_system, mount_radius_address;
static uint64_t next_poll, next_pulse, requested_at;
static uint32_t pulse_rng;
static unsigned pulse_towers;
static JammerSettings pulse_settings;
static float mount_radius, outward_radius;
static const char *last_scan, *last_range, *last_wait;
static int bind_failed, capacity_reported;
static int initial_minimum = JAMMER_DEFAULT_MINIMUM_RADIUS, idle_minimum = JAMMER_DEFAULT_MINIMUM_RADIUS;
static int idle_attempted = JAMMER_DEFAULT_MINIMUM_RADIUS, idle_clean = 1;
static uint64_t next_idle_retry;

static int Pin(HfMod* mod, uintptr_t address, const char* name, const char* pattern)
{
    const HfApi* api = HF_API(mod);
    if (api->code_matches(address, pattern)) return 1;
    api->log(mod, "Jammer: %s does not match the reviewed build.", name);
    return 0;
}

static int Bind(HfMod* mod)
{
    const HfApi* api = HF_API(mod);
    const uintptr_t game = api->module_base("game.dll", NULL);
    const uintptr_t exe = api->module_base("helldivers2.exe", NULL);
    if (!game || !exe)
    {
        api->log(mod, "Jammer: game modules are unavailable.");
        return 0;
    }
    if (!Pin(mod, game + 0xFD9710, "RequestEntitySpawn", "4C 8B DC 49 89 5B 10 49 89 73 20 57 48 81 EC A0 00 00 00") ||
        !Pin(mod, game + 0xFD9D40, "EntityDescriptor", "48 83 EC 08 3B 0D 02 9F 4A 02 0F 84 9B 00 00 00") ||
        !Pin(mod, game + 0xFDC310, "RemoveEntity", "48 89 5C 24 08 57 48 83 EC 30 3B 15 4C 82 4A 02") ||
        !Pin(mod, exe + 0x321930, "CanGetResource", "48 83 EC 28 48 89 4C 24 38 4C 8D 44 24 30 48 8B 0D C3 E8 6E 01") ||
        !Pin(mod, exe + 0x1FD190, "UnitNodeWorldPosition", "40 53 48 83 EC 20 48 63 DA E8 22 07 EA FF 48 8B C8") ||
        !Pin(mod, game + 0x51992A, "blocker manager", "48 8B 1D 37 CC E0 02 48 8B F9 44 8B") ||
        !Pin(mod, game + 0xA10987, "scramble manager", "48 8B 1D 22 5B 91 02 8B C8 49 8B 43 68") ||
        !Pin(mod, game + 0x4F4C67, "scramble settings", "48 8B 0D 2A 73 F7 02 44 8B C0 41 83 E0 07 45 33 C9 45 8B D1 4C 8B 99 08 25 F1 00") ||
        !Pin(mod, game + 0x12FE350, "package request", "45 85 C0 0F 84 75 01 00 00 41 56 41 57 48 83 EC 38 48 89 5C 24 50 4C 8B FA 48 89 6C 24 58 4C 8B F1") ||
        !Pin(mod, exe + 0x321330, "package residency", "48 83 EC 28 48 8B 05 CD EE 6E 01 48 8B D1 48 8B 88 00 04 00 00 48 8B 89 08 02 00 00 E8 2F C7 2E 00") ||
        !Pin(mod, exe + 0x60DA80, "package list", "48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 18 8B B9 80 00 00 00"))
        return 0;

    native.spawn = (uint32_t* (*)(uint32_t*, uint64_t, SpawnRequest*))(game + 0xFD9710);
    native.describe = (const void* (*)(uint32_t))(game + 0xFD9D40);
    native.remove = (void (*)(void*, uint32_t))(game + 0xFDC310);
    native.unit_loaded = (uint8_t (*)(uint64_t, uint64_t))(exe + 0x321930);
    native.position = (const float* (*)(uint32_t, int32_t))(exe + 0x1FD190);
    native.request_package = (void (*)(uintptr_t, const uint64_t*, uint32_t))(game + 0x12FE350);
    native.package_loaded = (int (*)(uint64_t))(exe + 0x321330);
    native.game = game;
    native.exe = exe;
    return 1;
}

static void Report(HfMod* mod, const char** last, const char* why)
{
    if (why && why != *last) HF_API(mod)->log(mod, "Jammer: %s", why);
    *last = why;
}

static int Ptr(const HfApi* api, uintptr_t address, uintptr_t* out)
{
    return !api->read(address, out, sizeof *out) && *out;
}

static int ReadManager(const HfApi* api, uintptr_t cell, Manager* out)
{
    uintptr_t address;
    return Ptr(api, cell, &address) &&
        !api->read(address + 0xC, &out->count, sizeof out->count) && out->count <= 4096 &&
        (!out->count || (Ptr(api, address + 0x30, &out->descriptors) && Ptr(api, address + 0x40, &out->enabled)));
}

static int ReadActive(const HfApi* api, const Manager* manager, uint32_t i, EntityDescriptor* out)
{
    uintptr_t row;
    uint8_t enabled;
    memset(out, 0, sizeof *out);
    if (api->read(manager->enabled + i, &enabled, sizeof enabled)) return 0;
    if (!enabled) return 1;
    if (api->read(manager->descriptors + i * sizeof row, &row, sizeof row)) return 0;
    return row && !api->read(row, out, sizeof *out);
}

static const char* ScanTowers(const HfApi* api, EntityDescriptor* towers, unsigned* count)
{
    Manager manager;
    if (!ReadManager(api, native.game + 0x3326568, &manager)) return "blocker manager unavailable.";
    *count = 0;
    for (uint32_t i = 0; i < manager.count; ++i)
    {
        EntityDescriptor tower;
        if (!ReadActive(api, &manager, i, &tower)) return "blocker scan incomplete; retaining existing pairs.";
        if (tower.resource != JAMMER_TOWER || !tower.entity || tower.entity == UINT32_MAX) continue;
        if (*count == MAX_TOWERS) return "too many active towers; retaining existing pairs.";
        towers[(*count)++] = tower;
    }
    return NULL;
}

static float ExtraRange(const JammerSettings* settings, unsigned count)
{
    return count > 1 ? (float)settings->extra_range * (count - 1) : 0;
}

static float TowerRange(const JammerSettings* settings, unsigned count)
{
    return (float)settings->base_range + ExtraRange(settings, count);
}

static float BlockRange(const JammerSettings* settings, unsigned count)
{
    return (float)settings->block_range + ExtraRange(settings, count);
}

static float PulseRadius(const JammerSettings* settings, float cap, uint32_t roll)
{
    const float sample = (float)(roll >> 8) * (1.0f / (1u << 24));
    /* A triangular draw with its peak at the minimum makes longer pulses rarer. */
    const float minimum = (float)settings->minimum_radius;
    return minimum + (cap - minimum) * (1.0f - sqrtf(1.0f - sample));
}

static float OutwardRadius(const JammerSettings* settings, float cap, uint64_t elapsed)
{
    const float minimum = (float)settings->minimum_radius;
    const uint64_t travel = (uint64_t)settings->pulse_ms - PULSE_HOLD_MS;
    return elapsed >= travel ? cap : minimum + (cap - minimum) * ((float)elapsed / (float)travel);
}

static void IdleBlocker(HfMod* mod, uint64_t now, int minimum)
{
    if (idle_clean && idle_minimum == minimum) return;
    if (next_idle_retry && now < next_idle_retry && idle_attempted == minimum) return;
    int updated;
    if (minimum == initial_minimum)
    {
        const HfField radius = HF_FIELD(StratagemBlocker, radius);
        updated = HF_API(mod)->set_live(mod, JAMMER_TOWER, &radius, NULL, 0);
    }
    else updated = hf_live(mod, JAMMER_TOWER, StratagemBlocker, radius, HF_F32((float)minimum), 0);
    idle_attempted = minimum;
    if (updated)
    {
        idle_minimum = minimum;
        idle_clean = 1;
        next_idle_retry = 0;
    }
    else next_idle_retry = now + 5000;
}

static void PulseBlocker(HfMod* mod, uint64_t now, unsigned count, const JammerSettings* settings)
{
    if (!count)
    {
        IdleBlocker(mod, now, settings->minimum_radius);
        next_pulse = 0;
        pulse_towers = 0;
        return;
    }
    idle_clean = 0;
    next_idle_retry = 0;
    if (settings->outward_pulse != pulse_settings.outward_pulse) next_pulse = 0;
    if (next_pulse && settings->pulse_ms != pulse_settings.pulse_ms)
        next_pulse = next_pulse - (uint64_t)pulse_settings.pulse_ms + (uint64_t)settings->pulse_ms;
    int refresh = count != pulse_towers || settings->minimum_radius != pulse_settings.minimum_radius ||
        settings->block_range != pulse_settings.block_range || settings->extra_range != pulse_settings.extra_range;
    const int restarted = now >= next_pulse;
    if (restarted)
    {
        const uint64_t interval = (uint64_t)settings->pulse_ms;
        const uint64_t late = next_pulse ? (now - next_pulse) % interval : 0;
        next_pulse = now + interval - late;
        if (!pulse_rng)
        {
            pulse_rng = (uint32_t)now ^ GetCurrentProcessId();
            if (!pulse_rng) pulse_rng = 1;
        }
        pulse_rng ^= pulse_rng << 13;
        pulse_rng ^= pulse_rng >> 17;
        pulse_rng ^= pulse_rng << 5;
        refresh = 1;
    }
    pulse_settings = *settings;
    if (settings->outward_pulse)
    {
        const uint64_t elapsed = restarted ? 0 : now - (next_pulse - (uint64_t)settings->pulse_ms);
        const float radius = OutwardRadius(settings, BlockRange(settings, count), elapsed);
        /* Each live edit writes a log line, so skip the ones that change nothing. */
        if (!refresh && radius == outward_radius) return;
        pulse_towers = count;
        outward_radius = radius;
        hf_live(mod, JAMMER_TOWER, StratagemBlocker, radius, HF_F32(radius), 0);
        return;
    }
    if (!refresh) return;

    /* A range or count change rescales the same roll without restarting the pulse. */
    pulse_towers = count;
    const float radius = PulseRadius(settings, BlockRange(settings, count), pulse_rng);
    hf_live(mod, JAMMER_TOWER, StratagemBlocker, radius, HF_F32(radius), 0);
}

static int RegisteredMount(const HfApi* api, uintptr_t world)
{
    uintptr_t types;
    if (!Ptr(api, world + 0xF12EA0, &types)) return 0;
    for (unsigned i = 0; i < 4096; ++i)
    {
        const uintptr_t row = types + ((tower_mount + i) & 4095) * 32;
        uint64_t resource;
        uint32_t short_id;
        if (api->read(row, &resource, sizeof resource) || !resource) return 0;
        if (resource == tower_mount)
            return !api->read(row + 0x18, &short_id, sizeof short_id) && short_id != UINT32_MAX;
    }
    return 0;
}

static const char* MountRadius(HfMod* mod, uintptr_t world, unsigned count, const JammerSettings* settings)
{
    const HfApi* api = HF_API(mod);
    uintptr_t table;
    AreaIndex index[8];
    uint32_t record = UINT32_MAX;
    int has_base = 0;
    if (!Ptr(api, world + 0xF12508, &table) || api->read(table, index, sizeof index))
        return "scramble settings unavailable.";
    for (unsigned i = 0; i < 8; ++i)
    {
        if (index[i].resource == tower_mount) record = index[i].record;
        if (index[i].resource == SCRAMBLER_MOUNT) has_base = 1;
    }
    /* The four vanilla records precede any loader-owned copies. Never write a shared radius. */
    if (!has_base || record < 4 || record >= 4 + 512) return "tower mount did not get a private scramble record.";
    for (unsigned i = 0; i < 8; ++i)
        if (index[i].resource && index[i].resource != tower_mount && index[i].record == record)
            return "tower mount shares its scramble record.";

    const uintptr_t address = table + sizeof index + (size_t)record * 28 + 12;
    float radius;
    const float wanted = TowerRange(settings, count);
    if (api->read(address, &radius, sizeof radius)) return "tower mount radius unreadable.";
    if (radius != wanted)
    {
        if (radius != 150.0f && (address != mount_radius_address || radius != mount_radius))
            return "tower mount radius has an unexpected value.";
        if (api->write(address, &wanted, sizeof wanted)) return "tower mount radius could not be updated.";
        api->log(mod, "Jammer: %u active towers; tower scramble radius %.0f m.", count, wanted);
    }
    mount_radius_address = address;
    mount_radius = wanted;
    return NULL;
}

static const char* Preload(HfMod* mod, uint64_t now)
{
    const HfApi* api = HF_API(mod);
    uintptr_t system, entries, engine, manager, resources;
    uint32_t count;
    if (!Ptr(api, native.exe + 0x1A10208, &engine) || !Ptr(api, engine + 0x400, &manager) ||
        !Ptr(api, manager + 0x208, &resources) || api->read(resources + 0x80, &count, sizeof count) ||
        count > 8192 || (count && !Ptr(api, resources + 0x88, &entries)) ||
        !Ptr(api, native.game + 0x347CEB0, &system)) return "waiting for the package system.";
    if (held_system != system)
    {
        uint32_t capacity, used = 0;
        if (!Ptr(api, system, &entries) || api->read(system + 8, &capacity, sizeof capacity) ||
            capacity < 16 || capacity > 65536 || (capacity & (capacity - 1)))
            return "package reference map unavailable.";
        /* The native request has no full-table fallback. Leave the same margin as the loader. */
        uint64_t rows[128][2];
        for (uint32_t i = 0; i < capacity;)
        {
            const uint32_t n = capacity - i < 128 ? capacity - i : 128;
            if (api->read(entries + i * sizeof rows[0], rows, n * sizeof rows[0]))
                return "package reference map unreadable.";
            for (uint32_t j = 0; j < n; ++j) used += rows[j][0] != 0;
            i += n;
        }
        if (used >= capacity * 3 / 4) return "scrambler preload deferred; package reference map is at least 75% full.";
        native.request_package(system, &scrambler_package, 1);
        held_system = system;
        requested_at = now;
        api->log(mod, "Jammer: requested scrambler package %016llX.", (unsigned long long)scrambler_package);
    }
    if (!native.package_loaded(scrambler_package) || !native.unit_loaded(UNIT_RESOURCE_TYPE, SCRAMBLER_UNIT))
        return now - requested_at >= 90000 ? "scrambler assets still not ready after 90 seconds; not spawning." :
            "waiting for the scrambler package and unit.";
    return NULL;
}

static int Describe(const HfApi* api, uint32_t entity, EntityDescriptor* out)
{
    if (!entity || entity == UINT32_MAX) return 0;
    const void* row = native.describe(entity);
    if (!row) return 0;
    if (api->read((uintptr_t)row, out, sizeof *out)) return -1;
    return out->entity == entity && out->resource;
}

static int Matches(const EntityDescriptor* descriptor, const Pair* pair)
{
    return descriptor->resource == tower_mount && descriptor->unit == pair->unit;
}

static int AreaActive(const HfApi* api, uint32_t mount);

static void Retire(HfMod* mod, uintptr_t world, Pair* pair, int active)
{
    const HfApi* api = HF_API(mod);
    if (!pair->mount) return;
    EntityDescriptor descriptor;
    const int found = Describe(api, pair->mount, &descriptor);
    if (found < 0)
    {
        if (pair->waiting_descriptor != 1)
            api->log(mod, "Jammer: mount %u's descriptor is unreadable; retaining its pair.", pair->mount);
        pair->waiting_descriptor = 1;
        return;
    }
    if (!pair->confirmed)
    {
        if (!found || descriptor.resource != tower_mount || !descriptor.unit || descriptor.unit == UINT32_MAX)
        {
            const int why = found && descriptor.resource != tower_mount ? 2 : 1;
            if (pair->waiting_descriptor != why)
            {
                if (why == 2)
                    api->log(mod, "Jammer: mount %u currently names entity type %016llX; waiting to confirm it.",
                        pair->mount, (unsigned long long)descriptor.resource);
                else api->log(mod, "Jammer: waiting for tower %u mount %u's descriptor and unit.", pair->tower, pair->mount);
            }
            pair->waiting_descriptor = why;
            return;
        }
        pair->unit = descriptor.unit;
        pair->confirmed = 1;
        if (descriptor.network != LOCAL_NETWORK_ID)
            api->log(mod, "Jammer: mount %u has network ID %u; removal requires local authority.",
                pair->mount, descriptor.network);
        api->log(mod, "Jammer: tower %u paired with mount %u; %s.", pair->tower, pair->mount,
            AreaActive(api, pair->mount) ? "scramble area active" : "area not confirmed active");
    }
    else if (!found || !Matches(&descriptor, pair))
    {
        api->log(mod, "Jammer: tower %u mount %u is gone.", pair->tower, pair->mount);
        pair->mount = pair->unit = 0;
        pair->confirmed = pair->removing = pair->waiting_descriptor = 0;
        return;
    }
    pair->waiting_descriptor = 0;
    if (!active && pair->removing != 1)
    {
        if (api->is_authority(mod, pair->mount) != 1)
        {
            if (!pair->removing) api->log(mod, "Jammer: waiting to confirm ownership of mount %u.", pair->mount);
            pair->removing = -1;
            return;
        }
        pair->removing = 1;
        native.remove((void*)world, pair->mount);
        api->log(mod, "Jammer: tower %u removal requested for mount %u.", pair->tower, pair->mount);
    }
}

static const EntityDescriptor* FindTower(const EntityDescriptor* towers, unsigned count, uint32_t entity)
{
    for (unsigned i = 0; i < count; ++i)
        if (towers[i].entity == entity) return &towers[i];
    return NULL;
}

static int AreaActive(const HfApi* api, uint32_t mount)
{
    Manager manager;
    if (!ReadManager(api, native.game + 0x33264B0, &manager)) return 0;
    for (uint32_t i = 0; i < manager.count; ++i)
    {
        EntityDescriptor descriptor;
        if (!ReadActive(api, &manager, i, &descriptor)) return 0;
        if (descriptor.entity == mount && descriptor.resource == tower_mount) return 1;
    }
    return 0;
}

static void Spawn(HfMod* mod, const EntityDescriptor* tower, Pair* pair)
{
    const HfApi* api = HF_API(mod);
    float p[3];
    const float* root = tower->unit && tower->unit != UINT32_MAX ? native.position(tower->unit, 0) : NULL;
    if (!root || api->read((uintptr_t)root, p, sizeof p) ||
        !isfinite(p[0]) || !isfinite(p[1]) || !isfinite(p[2]))
    {
        if (!pair->waiting_position) api->log(mod, "Jammer: waiting for tower %u's root position.", tower->entity);
        pair->waiting_position = 1;
        return;
    }
    pair->waiting_position = 0;

    /* Every modded peer mirrors the replicated tower state; this mount is never sent over the network. */
    SpawnRequest request = {1, LOCAL_NETWORK_ID, {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0,
        p[0], p[1], p[2], 1}, pair->context, NULL};
    memset(pair->context, 0, sizeof pair->context);
    uint32_t entity = 0;
    native.spawn(&entity, tower_mount, &request);
    if (!entity || entity == UINT32_MAX || entity == tower->entity)
    {
        pair->refused = 1;
        api->log(mod, "Jammer: tower %u spawn returned invalid mount ID %u.", tower->entity, entity);
        return;
    }
    pair->mount = entity;
    pair->unit = 0;
    pair->confirmed = pair->removing = pair->waiting_descriptor = 0;
    api->log(mod, "Jammer: tower %u requested mount %u at (%.2f, %.2f, %.2f).", tower->entity, entity,
        p[0], p[1], p[2]);
}

static const char* SpawnReady(HfMod* mod, uintptr_t world, uint64_t now)
{
    const HfApi* api = HF_API(mod);
    if (!RegisteredMount(api, world)) return "tower mount is not registered in this world.";
    static const uint8_t zero[0x8A0];
    uint8_t defaults[sizeof zero];
    if (api->read(world + 0xF3EF28, defaults, sizeof defaults) || memcmp(defaults, zero, sizeof defaults))
        return "world spawn context is not the reviewed one.";
    return Preload(mod, now);
}

static void Tick(HfMod* mod, float dt, void* user)
{
    (void)dt;
    (void)user;
    const HfApi* api = HF_API(mod);
    const uint64_t now = GetTickCount64();
    if (now < next_poll) return;
    next_poll = now + POLL_MS;
    FlushSettingsFailures(api, mod);
    JammerSettings settings;
    JammerGetSettings(&settings);

    const uintptr_t world = (uintptr_t)hf_global_EntityManager(mod);
    if (world != tracked_world)
    {
        PulseBlocker(mod, now, 0, &settings);
        memset(pairs, 0, sizeof pairs);
        capacity_reported = 0;
        last_scan = last_range = last_wait = NULL;
        tracked_world = world;
    }
    if (!world) return;

    EntityDescriptor towers[MAX_TOWERS];
    unsigned count = 0;
    if (api->game_state(mod) == HF_STATE_MISSION)
    {
        if (bind_failed || (!native.game && (bind_failed = !Bind(mod)))) return;
        const char* why = ScanTowers(api, towers, &count);
        Report(mod, &last_scan, why);
        if (why) return;
    }

    PulseBlocker(mod, now, count, &settings);
    if (next_pulse && next_pulse < next_poll) next_poll = next_pulse;
    const char* range_error = count || (mount_radius_address && mount_radius != (float)settings.base_range) ?
        MountRadius(mod, world, count, &settings) : NULL;
    Report(mod, &last_range, range_error);
    for (unsigned i = 0; i < MAX_TOWERS; ++i)
    {
        Pair* pair = &pairs[i];
        if (!pair->tower) continue;
        const int active = FindTower(towers, count, pair->tower) != NULL;
        Retire(mod, world, pair, active);
        if (!active && !pair->mount) pair->tower = 0;
    }
    if (range_error) return;

    int checked = 0, ready = 0;
    for (unsigned i = 0; i < count; ++i)
    {
        Pair* pair = NULL;
        for (unsigned j = 0; j < MAX_TOWERS; ++j)
        {
            if (pairs[j].tower == towers[i].entity) { pair = &pairs[j]; break; }
            if (!pair && !pairs[j].tower) pair = &pairs[j];
        }
        if (!pair)
        {
            if (!capacity_reported) api->log(mod, "Jammer: waiting for a free tower pair slot.");
            capacity_reported = 1;
            continue;
        }
        if (!pair->tower)
        {
            pair->tower = towers[i].entity;
            pair->refused = 0;
            pair->waiting_position = 0;
        }
        if (pair->mount || pair->refused) continue;
        if (!checked)
        {
            const char* why = SpawnReady(mod, world, now);
            Report(mod, &last_wait, why);
            ready = why == NULL;
            checked = 1;
        }
        if (ready) Spawn(mod, &towers[i], pair);
    }
}

HF_MOD_EXPORT int hellforge_mod_init(const HfApi* api, HfMod* mod)
{
    if (api->version < 16 || strcmp(api->build_id(), "25480438"))
    {
        api->log(mod, "Jammer: requires SDK 16 and game build 25480438.");
        return 1;
    }
    SettingsInitialize(api, mod);
    JammerSettings settings;
    JammerGetSettings(&settings);
    initial_minimum = idle_minimum = idle_attempted = settings.minimum_radius;
    idle_clean = 1;
    next_idle_retry = 0;
    static const HfEntity mount = {.size = sizeof mount, .base = SCRAMBLER_MOUNT,
        .name = "jedsdead/jammer_overhaul/tower_scrambler", .own_all = 1};
    tower_mount = api->add_entity(mod, &mount);
    if (!tower_mount || hf_set(mod, JAMMER_TOWER, StratagemBlocker, radius, HF_F32((float)settings.minimum_radius)) ||
        hf_on_game_thread(mod, Tick, NULL))
    {
        api->log(mod, "Jammer: could not register the tower mount, game-thread callback, or blocker edit.");
        return 1;
    }
    api->log(mod, "Jammer: %d-%d m %s hard-block pulse every %d ms and %d m scramble; both caps gain %d m per extra tower.",
        settings.minimum_radius, settings.block_range, settings.outward_pulse ? "outward" : "random", settings.pulse_ms,
        settings.base_range, settings.extra_range);
    return 0;
}
