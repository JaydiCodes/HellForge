#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <windows.h>

static BOOL WINAPI TestWriteFile(HANDLE, LPCVOID, DWORD, LPDWORD, LPOVERLAPPED);
static BOOL WINAPI TestFlushFileBuffers(HANDLE);
static BOOL WINAPI TestMoveFileExW(LPCWSTR, LPCWSTR, DWORD);
static BOOL WINAPI TestCloseHandle(HANDLE);
#define WriteFile TestWriteFile
#define FlushFileBuffers TestFlushFileBuffers
#define MoveFileExW TestMoveFileExW
#define CloseHandle TestCloseHandle
#include "../src/jammer_scramble.c"
#undef WriteFile
#undef FlushFileBuffers
#undef MoveFileExW
#undef CloseHandle

struct HfMod { const HfApi* api; };

static volatile LONG fail_write, short_write, fail_flush, fail_move, fail_close, block_write, logs;
static HANDLE write_started, write_continue;
static JammerSettings expected_initial;
static unsigned entities_added, fields_set, callbacks_registered;
static DWORD logging_thread;
static char last_log[256];
static const HfApi* test_api;
static HfMod* test_mod;

static BOOL WINAPI TestWriteFile(HANDLE file, LPCVOID data, DWORD size, LPDWORD written, LPOVERLAPPED overlap)
{
    if (InterlockedCompareExchange(&block_write, 0, 0))
    {
        SetEvent(write_started);
        if (WaitForSingleObject(write_continue, 10000) != WAIT_OBJECT_0)
        {
            SetLastError(ERROR_TIMEOUT);
            return FALSE;
        }
    }
    if (InterlockedCompareExchange(&fail_write, 0, 0))
    {
        SetLastError(ERROR_DISK_FULL);
        return FALSE;
    }
    if (InterlockedCompareExchange(&short_write, 0, 0))
        return WriteFile(file, data, size - 1, written, overlap);
    return WriteFile(file, data, size, written, overlap);
}

static BOOL WINAPI TestFlushFileBuffers(HANDLE file)
{
    if (InterlockedCompareExchange(&fail_flush, 0, 0))
    {
        SetLastError(ERROR_WRITE_FAULT);
        return FALSE;
    }
    return FlushFileBuffers(file);
}

static BOOL WINAPI TestMoveFileExW(LPCWSTR from, LPCWSTR to, DWORD flags)
{
    if (InterlockedCompareExchange(&fail_move, 0, 0))
    {
        SetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    return MoveFileExW(from, to, flags);
}

static BOOL WINAPI TestCloseHandle(HANDLE file)
{
    const BOOL closed = CloseHandle(file);
    if (InterlockedCompareExchange(&fail_close, 0, 0))
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    return closed;
}

static int SameSettings(const JammerSettings* a, const JammerSettings* b)
{
    return a->minimum_radius == b->minimum_radius && a->base_range == b->base_range &&
        a->extra_range == b->extra_range && a->pulse_ms == b->pulse_ms &&
        a->block_range == b->block_range && a->outward_pulse == b->outward_pulse;
}

static void ExpectLive(const JammerSettings* expected)
{
    JammerSettings actual;
    JammerGetSettings(&actual);
    assert(SameSettings(&actual, expected));
}

static void Log(HfMod* mod, const char* format, ...)
{
    (void)mod;
    assert(GetCurrentThreadId() == logging_thread);
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(last_log, sizeof last_log, format, arguments);
    va_end(arguments);
    InterlockedIncrement(&logs);
}

static const char* BuildId(void) { return "25480438"; }

static uint64_t AddEntity(HfMod* mod, const HfEntity* entity)
{
    (void)mod;
    assert(entity->base == SCRAMBLER_MOUNT);
    ExpectLive(&expected_initial);
    ++entities_added;
    return UINT64_C(0xABCD);
}

static int SetField(HfMod* mod, HfRef target, const HfField* field, const HfValue* value)
{
    (void)mod;
    assert(entities_added == 1 && callbacks_registered == 0);
    assert(target == JAMMER_TOWER && field->offset == 12 && value->type == HF_TYPE_F32);
    assert(value->number == expected_initial.minimum_radius);
    ++fields_set;
    return 0;
}

static int OnGameThread(HfMod* mod, HfTickCallback callback, void* user)
{
    (void)mod;
    assert(entities_added == 1 && fields_set == 1 && callback == Tick && user == NULL);
    ExpectLive(&expected_initial);
    ++callbacks_registered;
    return 1;
}

static void PutBytes(const wchar_t* path, const void* text, DWORD size)
{
    HANDLE file = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    assert(file != INVALID_HANDLE_VALUE);
    DWORD written = 0;
    assert(WriteFile(file, text, size, &written, NULL) && written == size);
    assert(CloseHandle(file));
}

static DWORD ReadBytes(const wchar_t* path, char* text, DWORD capacity)
{
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    assert(file != INVALID_HANDLE_VALUE);
    DWORD size = 0;
    assert(ReadFile(file, text, capacity, &size, NULL) && size < capacity);
    assert(CloseHandle(file));
    text[size] = '\0';
    return size;
}

static void NoStagingFiles(const wchar_t* path)
{
    wchar_t pattern[MAX_PATH * 2];
    assert(swprintf(pattern, sizeof pattern / sizeof pattern[0], L"%ls.*.tmp", path) > 0);
    WIN32_FIND_DATAW data;
    HANDLE search = FindFirstFileW(pattern, &data);
    if (search != INVALID_HANDLE_VALUE) FindClose(search);
    assert(search == INVALID_HANDLE_VALUE && GetLastError() == ERROR_FILE_NOT_FOUND);
}

static void FailedSave(const wchar_t* path, const JammerSettings* before, const JammerSettings* next)
{
    char old_file[512], new_file[512];
    const DWORD old_size = ReadBytes(path, old_file, sizeof old_file);
    const LONG old_logs = logs;
    assert(!JammerSaveSettings(next));
    assert(logs == old_logs);
    FlushSettingsFailures(test_api, test_mod);
    assert(logs > old_logs);
    ExpectLive(before);
    const DWORD new_size = ReadBytes(path, new_file, sizeof new_file);
    assert(old_size == new_size && !memcmp(old_file, new_file, old_size));
    NoStagingFiles(path);
}

static void ForceDefaultLive(void)
{
    AcquireSRWLockExclusive(&settings_lock);
    live_settings = default_settings;
    ReleaseSRWLockExclusive(&settings_lock);
}

static void CheckValidation(const wchar_t* path, const HfApi* api, HfMod* mod, const JammerSettings* saved)
{
    const JammerSettings invalid[] = {
        {-1, 300, 60, 1000, 300}, {0, 300, 60, 1000, 300}, {1001, 1000, 0, 1000, 1000}, {50, 0, 60, 1000, 50},
        {50, 1001, 0, 1000, 300}, {50, 300, -1, 1000, 300}, {50, 300, 151, 1000, 300}, {50, 300, 60, 999, 300},
        {50, 300, 60, 10001, 300}, {301, 300, 60, 1000, 300}, {1, 551, 150, 1000, 300},
        {50, 300, 60, 1000, 301}, {50, 300, 60, 1000, 49}, {50, 300, 60, 1000, 0},
        {50, 300, 60, 1000, 300, 2}, {50, 300, 60, 1000, 300, -1},
        {INT_MIN, INT_MAX, INT_MAX, INT_MIN, INT_MAX}
    };
    FailedSave(path, saved, NULL);
    for (unsigned i = 0; i < sizeof invalid / sizeof invalid[0]; ++i) FailedSave(path, saved, &invalid[i]);

    const JammerSettings limits[] = {{1, 1, 0, 1000, 1}, {1000, 1000, 0, 10000, 1000}, {1, 550, 150, 1000, 550},
        {50, 300, 60, 1000, 50}, {50, 300, 60, 1000, 120, 1}};
    for (unsigned i = 0; i < sizeof limits / sizeof limits[0]; ++i)
    {
        assert(JammerSaveSettings(&limits[i]));
        ForceDefaultLive();
        SettingsInitialize(api, mod);
        ExpectLive(&limits[i]);
    }
    assert(TowerRange(&limits[2], JAMMER_MAX_TOWERS) == JAMMER_MAX_EFFECTIVE_RANGE);
    assert(BlockRange(&limits[4], 1) == 120 && BlockRange(&limits[4], 3) == 240 && TowerRange(&limits[4], 3) == 420);
    assert(PulseRadius(&limits[0], TowerRange(&limits[0], 1), 0) == 1);
    for (uint32_t i = 0; i < 4096; ++i)
        assert(PulseRadius(&limits[2], TowerRange(&limits[2], JAMMER_MAX_TOWERS), i << 20) >= 1);
    assert(PulseRadius(&limits[1], TowerRange(&limits[1], 1), 0) == 1000);
    assert(PulseRadius(&limits[1], TowerRange(&limits[1], JAMMER_MAX_TOWERS), UINT32_MAX) == 1000);
    assert(JammerSaveSettings(saved));
}

static void BadFile(const wchar_t* path, const HfApi* api, HfMod* mod, const void* content, DWORD size)
{
    PutBytes(path, content, size);
    const LONG old_logs = logs;
    SettingsInitialize(api, mod);
    assert(logs > old_logs);
    ExpectLive(&default_settings);
    char after[512];
    const DWORD after_size = ReadBytes(path, after, sizeof after);
    assert(after_size == size && !memcmp(after, content, size));
}

static void CheckBadFiles(const wchar_t* path, const HfApi* api, HfMod* mod, const JammerSettings* saved)
{
    static const char* const invalid[] = {
        "version=2\nminimum_radius=50\nbase_range=300\nextra_range=60\npulse_ms=1000\n",
        "version=1\nminimum_radius=99999999999999999999\nbase_range=300\nextra_range=60\npulse_ms=1000\n",
        "version=1\nminimum_radius=301\nbase_range=300\nextra_range=60\npulse_ms=1000\n",
        "version=1\nminimum_radius=0\nbase_range=300\nextra_range=60\npulse_ms=1000\n",
        "version=1\nminimum_radius=50\nbase_range=5001\nextra_range=0\npulse_ms=1000\n",
        "version=1\nminimum_radius=50\nbase_range=300\nextra_range=60\npulse_ms=99\n",
        "version=1\nminimum_radius=50\nbase_range=300\nextra_range=60\npulse_ms=60001\n",
        "version=1\nminimum_radius=1\nbase_range=551\nextra_range=150\npulse_ms=1000\n",
        "version=1\nminimum_radius=50\nbase_range=300\nextra_range=60\n",
        "version=1\nminimum_radius=50\nbase_range=300\nextra_range=60\npulse_ms=1000\nextra=1\n",
        "version=1\nminimum_radius=50\nbase_range=300\nextra_range=60\npulse_ms=1000\nblock_range=301\n",
        "version=1\nminimum_radius=50\nbase_range=300\nextra_range=60\npulse_ms=1000\nblock_range=49\n",
        "version=1\nminimum_radius=50\nbase_range=300\nextra_range=60\npulse_ms=1000\nblock_range=\n",
        "version=1\nminimum_radius=50\nbase_range=300\nextra_range=60\npulse_ms=1000\nblock_range=200\nextra=1\n",
        "version=1\nminimum_radius=50\nbase_range=300\nextra_range=60\npulse_ms=1000\nblock_range=200\noutward_pulse=2\n",
        "version=1\nminimum_radius=50\nbase_range=300\nextra_range=60\npulse_ms=1000\nblock_range=200\noutward_pulse=1\nx=1\n"
    };
    for (unsigned i = 0; i < sizeof invalid / sizeof invalid[0]; ++i)
        BadFile(path, api, mod, invalid[i], (DWORD)strlen(invalid[i]));
    static const char embedded[] =
        "version=1\nminimum_radius=50\nbase_range=300\nextra_range=60\npulse_ms=1000\n\0junk";
    BadFile(path, api, mod, embedded, sizeof embedded - 1);
    char oversized[300];
    memset(oversized, '9', sizeof oversized);
    BadFile(path, api, mod, oversized, sizeof oversized);
    assert(JammerSaveSettings(saved));
}

static void CheckWiderSavedLimits(const wchar_t* path, const HfApi* api, HfMod* mod, const JammerSettings* saved)
{
    const struct { const char* text; JammerSettings expected; } cases[] = {
        {"version=1\nminimum_radius=75\nbase_range=350\nextra_range=55\npulse_ms=249\n", {75, 350, 55, 1000, 350}},
        {"version=1\nminimum_radius=75\nbase_range=350\nextra_range=55\npulse_ms=10001\n", {75, 350, 55, 10000, 350}},
        {"version=1\nminimum_radius=75\nbase_range=1001\nextra_range=55\npulse_ms=1000\n", {75, 1000, 55, 1000, 1000}},
        {"version=1\nminimum_radius=1200\nbase_range=1500\nextra_range=60\npulse_ms=100\n", {1000, 1000, 60, 1000, 1000}},
        {"version=1\nminimum_radius=75\nbase_range=1500\nextra_range=55\npulse_ms=1000\nblock_range=200\n",
            {75, 1000, 55, 1000, 200}}
    };
    for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; ++i)
    {
        const DWORD size = (DWORD)strlen(cases[i].text);
        PutBytes(path, cases[i].text, size);
        const LONG old_logs = logs;
        SettingsInitialize(api, mod);
        assert(logs > old_logs && strstr(last_log, "values adjusted"));
        ExpectLive(&cases[i].expected);
        char after[512];
        assert(ReadBytes(path, after, sizeof after) == size && !memcmp(after, cases[i].text, size));
        assert(JammerSaveSettings(&cases[i].expected));
        ForceDefaultLive();
        SettingsInitialize(api, mod);
        ExpectLive(&cases[i].expected);
    }
    assert(JammerSaveSettings(saved));
}

static void CheckOlderFile(const wchar_t* path, const HfApi* api, HfMod* mod, const JammerSettings* saved)
{
    static const char text[] = "version=1\nminimum_radius=75\nbase_range=350\nextra_range=55\npulse_ms=1250\n";
    const JammerSettings expected = {75, 350, 55, 1250, 350};
    PutBytes(path, text, sizeof text - 1);
    const LONG old_logs = logs;
    SettingsInitialize(api, mod);
    assert(logs == old_logs);
    ExpectLive(&expected);
    static const char random[] =
        "version=1\nminimum_radius=75\nbase_range=350\nextra_range=55\npulse_ms=1250\nblock_range=200\n";
    const JammerSettings expected_random = {75, 350, 55, 1250, 200, 0};
    PutBytes(path, random, sizeof random - 1);
    SettingsInitialize(api, mod);
    assert(logs == old_logs);
    ExpectLive(&expected_random);
    assert(JammerSaveSettings(saved));
}

static void CheckWriteFailures(const wchar_t* path, const wchar_t* root, const JammerSettings* before,
    const JammerSettings* next)
{
    volatile LONG* failures[] = {&fail_write, &short_write, &fail_flush, &fail_move, &fail_close};
    for (unsigned i = 0; i < sizeof failures / sizeof failures[0]; ++i)
    {
        InterlockedExchange(failures[i], 1);
        FailedSave(path, before, next);
        InterlockedExchange(failures[i], 0);
    }
    HANDLE locked = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    assert(locked != INVALID_HANDLE_VALUE);
    FailedSave(path, before, next);
    assert(CloseHandle(locked));

    assert(SetEnvironmentVariableW(L"LOCALAPPDATA", NULL));
    FailedSave(path, before, next);
    wchar_t missing[MAX_PATH];
    assert(swprintf(missing, MAX_PATH, L"%ls\\missing", root) > 0);
    assert(SetEnvironmentVariableW(L"LOCALAPPDATA", missing));
    FailedSave(path, before, next);
    assert(SetEnvironmentVariableW(L"LOCALAPPDATA", root));
}

typedef struct SaveRequest
{
    JammerSettings settings;
    int saved;
} SaveRequest;

static DWORD WINAPI SaveOnce(LPVOID argument)
{
    SaveRequest* request = argument;
    request->saved = JammerSaveSettings(&request->settings);
    return 0;
}

static DWORD WINAPI GetOnce(LPVOID argument)
{
    JammerGetSettings(argument);
    return 0;
}

static void CheckWorkerFailure(const wchar_t* path, const JammerSettings* before, const JammerSettings* next)
{
    char old_file[512], after[512];
    const DWORD old_size = ReadBytes(path, old_file, sizeof old_file);
    const LONG old_logs = logs;
    InterlockedExchange(&fail_write, 1);
    SaveRequest request = {*next, 1};
    HANDLE writer = CreateThread(NULL, 0, SaveOnce, &request, 0, NULL);
    assert(writer && WaitForSingleObject(writer, 10000) == WAIT_OBJECT_0 && !request.saved);
    assert(CloseHandle(writer));
    InterlockedExchange(&fail_write, 0);
    assert(logs == old_logs);
    FlushSettingsFailures(test_api, test_mod);
    assert(logs > old_logs);
    ExpectLive(before);
    const DWORD size = ReadBytes(path, after, sizeof after);
    assert(size == old_size && !memcmp(old_file, after, size));
    NoStagingFiles(path);
}

static void CheckNonblockingRead(const wchar_t* path, const JammerSettings* before, const JammerSettings* next)
{
    char old_file[512], during[512];
    const DWORD old_size = ReadBytes(path, old_file, sizeof old_file);
    write_started = CreateEventW(NULL, TRUE, FALSE, NULL);
    write_continue = CreateEventW(NULL, TRUE, FALSE, NULL);
    assert(write_started && write_continue);
    InterlockedExchange(&block_write, 1);
    SaveRequest request = {*next, 0};
    HANDLE writer = CreateThread(NULL, 0, SaveOnce, &request, 0, NULL);
    assert(writer && WaitForSingleObject(write_started, 10000) == WAIT_OBJECT_0);
    JammerSettings observed = {0};
    HANDLE reader = CreateThread(NULL, 0, GetOnce, &observed, 0, NULL);
    assert(reader && WaitForSingleObject(reader, 1000) == WAIT_OBJECT_0);
    assert(SameSettings(&observed, before));
    const DWORD during_size = ReadBytes(path, during, sizeof during);
    assert(old_size == during_size && !memcmp(old_file, during, old_size));
    InterlockedExchange(&block_write, 0);
    assert(SetEvent(write_continue));
    assert(WaitForSingleObject(writer, 10000) == WAIT_OBJECT_0 && request.saved);
    ExpectLive(next);
    assert(CloseHandle(reader) && CloseHandle(writer) && CloseHandle(write_started) && CloseHandle(write_continue));
    NoStagingFiles(path);
}

static HANDLE concurrent_start;
static volatile LONG writers_left, concurrent_errors, samples;
static JammerSettings concurrent_a, concurrent_b;

static DWORD WINAPI SaveRepeatedly(LPVOID argument)
{
    const JammerSettings* settings = argument;
    assert(WaitForSingleObject(concurrent_start, 10000) == WAIT_OBJECT_0);
    for (unsigned i = 0; i < 12; ++i)
        if (!JammerSaveSettings(settings)) InterlockedIncrement(&concurrent_errors);
    InterlockedDecrement(&writers_left);
    return 0;
}

static DWORD WINAPI ReadRepeatedly(LPVOID argument)
{
    (void)argument;
    assert(WaitForSingleObject(concurrent_start, 10000) == WAIT_OBJECT_0);
    do
    {
        JammerSettings actual;
        JammerGetSettings(&actual);
        if (!SameSettings(&actual, &concurrent_a) && !SameSettings(&actual, &concurrent_b))
            InterlockedIncrement(&concurrent_errors);
        InterlockedIncrement(&samples);
    } while (InterlockedCompareExchange(&writers_left, 0, 0));
    return 0;
}

static void CheckConcurrentSaves(const HfApi* api, HfMod* mod, const JammerSettings* a, const JammerSettings* b)
{
    concurrent_a = *a;
    concurrent_b = *b;
    assert(JammerSaveSettings(a));
    concurrent_start = CreateEventW(NULL, TRUE, FALSE, NULL);
    assert(concurrent_start);
    InterlockedExchange(&writers_left, 2);
    HANDLE threads[4] = {
        CreateThread(NULL, 0, SaveRepeatedly, &concurrent_a, 0, NULL),
        CreateThread(NULL, 0, SaveRepeatedly, &concurrent_b, 0, NULL),
        CreateThread(NULL, 0, ReadRepeatedly, NULL, 0, NULL),
        CreateThread(NULL, 0, ReadRepeatedly, NULL, 0, NULL)
    };
    for (unsigned i = 0; i < 4; ++i) assert(threads[i]);
    assert(SetEvent(concurrent_start));
    assert(WaitForMultipleObjects(4, threads, TRUE, 60000) == WAIT_OBJECT_0);
    assert(!concurrent_errors && samples > 0);
    for (unsigned i = 0; i < 4; ++i) assert(CloseHandle(threads[i]));
    assert(CloseHandle(concurrent_start));
    JammerSettings last;
    JammerGetSettings(&last);
    ForceDefaultLive();
    SettingsInitialize(api, mod);
    ExpectLive(&last);
}

int main(void)
{
    wchar_t base[MAX_PATH], root[MAX_PATH], other[MAX_PATH];
    const DWORD length = GetFullPathNameW(L".", MAX_PATH, base, NULL);
    assert(length && length < MAX_PATH);
    assert(swprintf(root, MAX_PATH, L"%ls\\jammer-settings-test-%lu", base, (unsigned long)GetCurrentProcessId()) > 0);
    assert(CreateDirectoryW(root, NULL));
    assert(SetEnvironmentVariableW(L"LOCALAPPDATA", root));
    assert(swprintf(other, MAX_PATH, L"%ls\\hellforge-jedsdeads-unbalance-pass.json", root) > 0);
    PutBytes(other, "other mod", 9);
    wchar_t* path = SettingsPath();
    assert(path);

    const HfApi api = {.version = 16, .size = sizeof api, .log = Log, .build_id = BuildId,
        .add_entity = AddEntity, .set_field = SetField, .on_game_thread = OnGameThread};
    HfMod mod = {&api};
    test_api = &api;
    test_mod = &mod;
    logging_thread = GetCurrentThreadId();
    JammerGetSettings(NULL);
    ExpectLive(&default_settings);
    assert(!JammerSaveSettings(NULL));
    SettingsInitialize(&api, &mod);
    assert(logs == 1);
    ExpectLive(&default_settings);
    assert(GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES);

    const JammerSettings saved = {75, 350, 55, 1250, 200}, next = {25, 400, 80, 1500, 300, 1};
    assert(JammerSaveSettings(&saved));
    ForceDefaultLive();
    expected_initial = saved;
    assert(!hellforge_mod_init(&api, &mod));
    assert(entities_added == 1 && fields_set == 1 && callbacks_registered == 1);
    ExpectLive(&saved);

    CheckValidation(path, &api, &mod, &saved);
    CheckBadFiles(path, &api, &mod, &saved);
    CheckWiderSavedLimits(path, &api, &mod, &saved);
    CheckOlderFile(path, &api, &mod, &saved);
    CheckWriteFailures(path, root, &saved, &next);
    CheckWorkerFailure(path, &saved, &next);

    wchar_t collision[MAX_PATH * 2];
    assert(swprintf(collision, sizeof collision / sizeof collision[0], L"%ls.%lu.%lu.tmp", path,
        (unsigned long)GetCurrentProcessId(), (unsigned long)(settings_serial + 1)) > 0);
    PutBytes(collision, "untouched", 9);
    assert(JammerSaveSettings(&saved));
    char text[512];
    assert(ReadBytes(collision, text, sizeof text) == 9 && !memcmp(text, "untouched", 9));
    assert(DeleteFileW(collision));
    NoStagingFiles(path);

    CheckNonblockingRead(path, &saved, &next);
    CheckConcurrentSaves(&api, &mod, &saved, &next);
    assert(ReadBytes(other, text, sizeof text) == 9 && !memcmp(text, "other mod", 9));
    NoStagingFiles(path);
    assert(DeleteFileW(path) && DeleteFileW(other));
    free(path);
    assert(RemoveDirectoryW(root));
    puts("Jammer settings tests passed");
    return 0;
}
