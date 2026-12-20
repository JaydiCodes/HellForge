#ifdef NDEBUG
#undef NDEBUG
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <algorithm>
#include <cassert>
#include <string>

static std::wstring windowsFolder;
static UINT WINAPI TestWindowsDirectory(LPWSTR buffer, UINT size)
{
    if (size <= windowsFolder.size()) return static_cast<UINT>(windowsFolder.size() + 1);
    std::copy(windowsFolder.begin(), windowsFolder.end(), buffer);
    buffer[windowsFolder.size()] = 0;
    return static_cast<UINT>(windowsFolder.size());
}

#define JD_MENU_BALANCE
#define GetWindowsDirectoryW TestWindowsDirectory
#include "../frontend.cpp"
#undef GetWindowsDirectoryW

static unsigned logs;
static void Log(HfMod*, const char*, ...) { ++logs; }
static void Close() {}
static void SaveSoon(int) {}
static void Modal(bool) {}
unsigned UnbalanceMenuKey() { return VK_F10; }

static void PutFile(const std::wstring& path, const std::string& data)
{
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    assert(file != INVALID_HANDLE_VALUE);
    DWORD written = 0;
    assert(WriteFile(file, data.data(), static_cast<DWORD>(data.size()), &written, nullptr));
    assert(written == data.size() && CloseHandle(file));
}

static void CheckFallback()
{
    ImGui::CreateContext();
    const unsigned before = logs;
    assert(ui::BuildFonts(1.2f));
    const ImGuiIO& io = ImGui::GetIO();
    assert(io.FontDefault && io.Fonts->IsBuilt() && titleFont == io.FontDefault && logs > before);
    ImGui::DestroyContext();
}

int main()
{
    wchar_t temporary[MAX_PATH], unique[MAX_PATH];
    const DWORD temporaryLength = GetTempPathW(MAX_PATH, temporary);
    assert(temporaryLength && temporaryLength < MAX_PATH);
    assert(swprintf(unique, MAX_PATH, L"%lsjeds-menu-test-%lu", temporary, GetCurrentProcessId()) > 0);
    windowsFolder = unique;
    const std::wstring fonts = windowsFolder + L"\\Fonts";
    const std::wstring font = fonts + L"\\verdana.ttf";
    const std::wstring preferences = windowsFolder + L"\\hellforge-jedsdead-menu.json";
    assert(CreateDirectoryW(windowsFolder.c_str(), nullptr) && CreateDirectoryW(fonts.c_str(), nullptr));
    assert(SetEnvironmentVariableW(L"LOCALAPPDATA", windowsFolder.c_str()));

    HfApi api{};
    api.log = Log;
    editorapp::Host context{&api, nullptr, {}, {}, Close, SaveSoon, Modal};
    editorapp::Init(context);
    assert(hf_overlay_hotkey == VK_F10);
    const Shortcut* f4 = FindShortcut(VK_F4);
    assert(f4 && SaveShortcut(*f4));
    editorapp::Init(context);
    assert(hf_overlay_hotkey == VK_F4);
    PutFile(preferences, "{");
    editorapp::Init(context);
    assert(hf_overlay_hotkey == VK_F10);
    assert(!SaveShortcut(*f4) && hf_overlay_hotkey == VK_F10);
    assert(DeleteFileW(preferences.c_str()));

    CheckFallback();
    PutFile(font, "");
    CheckFallback();
    PutFile(font, std::string(200, 'x'));
    CheckFallback();
    std::string malformed(200, '\0');
    malformed[1] = 1;
    PutFile(font, malformed);
    CheckFallback();

    wchar_t system[MAX_PATH];
    const UINT length = GetWindowsDirectoryW(system, MAX_PATH);
    if (length && length < MAX_PATH)
    {
        const std::wstring systemFont = std::wstring(system, length) + L"\\Fonts\\verdana.ttf";
        if (GetFileAttributesW(systemFont.c_str()) != INVALID_FILE_ATTRIBUTES)
        {
            assert(CopyFileW(systemFont.c_str(), font.c_str(), FALSE));
            ImGui::CreateContext();
            assert(ui::BuildFonts(1.2f) && ImGui::GetIO().Fonts->IsBuilt());
            assert(ImGui::GetIO().FontDefault && titleFont && titleFont != ImGui::GetIO().FontDefault);
            ImGui::DestroyContext();
        }
    }

    assert(DeleteFileW(font.c_str()));
    assert(RemoveDirectoryW(fonts.c_str()) && RemoveDirectoryW(windowsFolder.c_str()));
    return 0;
}
