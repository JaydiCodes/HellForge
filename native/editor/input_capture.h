#pragma once
#include <windows.h>
#include <bitset>
#include <cstring>
#include "imgui.h"

namespace editorinput
{
using RawInputBufferFn = UINT (WINAPI*)(PRAWINPUT, PUINT, UINT);

inline bool IsInput(UINT message)
{
    return (message >= WM_KEYFIRST && message <= WM_KEYLAST) || (message >= WM_MOUSEFIRST && message <= WM_MOUSELAST) ||
        message == WM_INPUT || message == WM_MOUSEHOVER || message == WM_MOUSELEAVE || message == WM_NCMOUSEMOVE;
}

// The first click after opening may not have a preceding move.
inline void MouseAt(HWND window, UINT message, LPARAM l)
{
    if ((message >= WM_LBUTTONDOWN && message <= WM_MBUTTONDBLCLK) || (message >= WM_XBUTTONDOWN && message <= WM_XBUTTONDBLCLK))
    {
        ImGui::GetIO().AddMousePosEvent((float)(short)LOWORD(l), (float)(short)HIWORD(l));
    }
    else if (message == WM_MOUSEWHEEL || message == WM_MOUSEHWHEEL)
    {
        POINT at = {(short)LOWORD(l), (short)HIWORD(l)};
        ScreenToClient(window, &at);
        ImGui::GetIO().AddMousePosEvent((float)at.x, (float)at.y);
    }
}

inline bool GameLeftRelease(USHORT buttons, bool captured, bool& gameLeftDown)
{
    if (!captured && (buttons & RI_MOUSE_LEFT_BUTTON_DOWN)) gameLeftDown = true;
    if (!(buttons & RI_MOUSE_LEFT_BUTTON_UP)) return false;
    const bool paired = gameLeftDown;
    gameLeftDown = false;
    return paired;
}

inline bool ForwardRawRelease(LPARAM handle, bool captured, bool& gameLeftDown)
{
    RAWINPUT input = {};
    UINT size = sizeof input;
    UINT read = GetRawInputData((HRAWINPUT)handle, RID_INPUT, &input, &size, sizeof(RAWINPUTHEADER));
    return read >= offsetof(RAWINPUT, data) + sizeof(RAWMOUSE) && read != (UINT)-1 &&
        input.header.dwType == RIM_TYPEMOUSE &&
        GameLeftRelease(input.data.mouse.usButtonFlags, captured, gameLeftDown) &&
        input.data.mouse.usButtonFlags == RI_MOUSE_LEFT_BUTTON_UP;
}

struct Route { bool toOverlay, blockGame; };

// A key that closed the overlay still needs its release to stop repeating.
inline bool FollowOverlayKeys(UINT message, WPARAM key, bool captured)
{
    static std::bitset<256> down;
    if (message == WM_KILLFOCUS)
    {
        const bool hadKeys = down.any();
        down.reset();
        return hadKeys;
    }
    if (key >= down.size()) return false;
    if (message == WM_KEYUP || message == WM_SYSKEYUP)
    {
        const bool wasDown = down.test(key);
        down.reset(key);
        return wasDown;
    }
    if (captured && (message == WM_KEYDOWN || message == WM_SYSKEYDOWN)) down.set(key);
    return false;
}

// Ready can open the overlay mid-click, but overlay clicks must not send an unmatched release to the game.
inline Route RouteMessage(UINT message, WPARAM key, LPARAM l, bool captured)
{
    static bool gameLeftDown, gameRawLeftDown, overlayLeftDown;
    if (message == WM_LBUTTONDOWN || message == WM_LBUTTONDBLCLK)
        (captured ? overlayLeftDown : gameLeftDown) = true;
    if (message == WM_LBUTTONUP)
    {
        const bool overlayRelease = overlayLeftDown;
        overlayLeftDown = false;
        const bool gameRelease = GameLeftRelease(RI_MOUSE_LEFT_BUTTON_UP, captured, gameLeftDown);
        return {captured || overlayRelease, (captured || overlayRelease) && !gameRelease};
    }
    if (message == WM_INPUT)
    {
        const bool gameRelease = ForwardRawRelease(l, captured, gameRawLeftDown);
        return {false, captured && !gameRelease};
    }
    if (message == WM_KILLFOCUS) gameLeftDown = gameRawLeftDown = false;
    const bool keyboardUpdate = FollowOverlayKeys(message, key, captured);
    return {captured || keyboardUpdate, captured && IsInput(message)};
}

inline bool KeepBufferedRelease(const RAWINPUT& input, bool captured)
{
    // Raw input belongs to the calling thread's message queue.
    static thread_local bool gameLeftDown;
    return input.header.dwType == RIM_TYPEMOUSE &&
        GameLeftRelease(input.data.mouse.usButtonFlags, captured, gameLeftDown) && captured;
}

inline constexpr size_t RawInputStride(size_t bytes)
{
    return (bytes + sizeof(ULONG_PTR) - 1) & ~(sizeof(ULONG_PTR) - 1);
}

inline UINT ReadRawInput(RawInputBufferFn read, PRAWINPUT data, PUINT size, UINT header, bool captured)
{
    if (data == nullptr || size == nullptr) return read(data, size, header);
    const size_t capacity = *size;
    const UINT count = read(data, size, header);
    if (count == (UINT)-1) return count;
    BYTE* base = reinterpret_cast<BYTE*>(data);
    size_t offset = 0;
    UINT kept = 0;
    constexpr size_t packet = offsetof(RAWINPUT, data) + sizeof(RAWMOUSE);
    for (UINT i = 0; i < count && capacity - offset >= sizeof(RAWINPUTHEADER); ++i)
    {
        const auto* input = reinterpret_cast<const RAWINPUT*>(base + offset);
        const size_t bytes = input->header.dwSize;
        if (bytes < sizeof(RAWINPUTHEADER) || bytes > capacity - offset) break;
        if (bytes >= packet && KeepBufferedRelease(*input, captured))
        {
            RAWINPUT release = {};
            release.header = input->header;
            release.header.dwSize = (DWORD)packet;
            release.data.mouse.usButtonFlags = RI_MOUSE_LEFT_BUTTON_UP;
            memcpy(base + kept * RawInputStride(packet), &release, packet);
            ++kept;
        }
        const size_t stride = RawInputStride(bytes);
        if (stride > capacity - offset) break;
        offset += stride;
    }
    return captured ? kept : count;
}
}
