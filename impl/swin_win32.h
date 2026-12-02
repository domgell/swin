#ifndef SWIN_WIN32_H
#define SWIN_WIN32_H

#include "../swin.h"
#include "swin_common.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

struct SwinImpl_t {
    HINSTANCE instance;
    HWND wnd;
    HDC dc;
    LARGE_INTEGER timeStart;
    LARGE_INTEGER timeFrequency;
    bool initialized;
};

LRESULT CALLBACK swinImplWin32Proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);

void swinImplInit(Swin swin, const char* title) {
    SwinImpl impl = (SwinImpl)SWIN_MALLOC(sizeof(struct SwinImpl_t));
    *impl = (struct SwinImpl_t){};
    swin->impl = impl;

    // Instance
    swin->impl->instance = GetModuleHandle(NULL);

    // Window class
    WNDCLASSA wc = {};
    wc.lpfnWndProc = swinImplWin32Proc;
    wc.hInstance = swin->impl->instance;
    wc.lpszClassName = title ? title : "Swin"; // Class name cannot be empty
    RegisterClassA(&wc);

    // Window size excluding top menu bar
    RECT windowRect = {};
    windowRect.right = swin->width;
    windowRect.bottom = swin->height;
    AdjustWindowRect(&windowRect, WS_OVERLAPPEDWINDOW, false);
    u32 windowWidth = windowRect.right - windowRect.left;
    u32 windowHeight = windowRect.bottom - windowRect.top;

    // Window
    swin->impl->wnd = CreateWindowA(
        wc.lpszClassName, title, WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT, windowWidth, windowHeight,
        0, 0, swin->impl->instance, 0
    );
    SetWindowLongPtrA(swin->impl->wnd, GWLP_USERDATA, (LONG_PTR)swin);

    // Raw mouse input
    RAWINPUTDEVICE rid = {
        .usUsagePage = 0x01, // Generic Desktop Controls
        .usUsage = 0x02, // Mouse
        .dwFlags = 0,
        .hwndTarget = swin->impl->wnd
    };
    RegisterRawInputDevices(&rid, 1, sizeof(rid));

    // Launch window
    // TODO: Don't ShowWindow until first call to swinPoll()?
    ShowWindow(swin->impl->wnd, SW_SHOW);
    swin->impl->initialized = true;

    // Time
    QueryPerformanceFrequency(&swin->impl->timeFrequency);
    QueryPerformanceCounter(&swin->impl->timeStart);
}

void swinImplDestroy(Swin swin) {
    if (swin->impl->dc) ReleaseDC(swin->impl->wnd, swin->impl->dc);

    DestroyWindow(swin->impl->wnd);

    SWIN_FREE(swin->impl);
}

LRESULT CALLBACK swinImplWin32Proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    // if (SWIN_WIN32_PROC(hwnd, msg, wparam, lparam)) return true;

    Swin swin = (Swin)GetWindowLongPtrA(hwnd, GWLP_USERDATA);

    // Window closed
    if (msg == WM_DESTROY) {
        swin->quit = true;
        PostQuitMessage(0);
        return 0;
    }

    // Window resize
    if (msg == WM_SIZE) {
        u32 w = LOWORD(lparam);
        u32 h = HIWORD(lparam);
        if ((w > 0 && h > 0) && (w != swin->width || h != swin->height)) {
            swin->width = w;
            swin->height = h;
            if (swin->impl->initialized) swin->resized = true;
        }
    }
    // Window lose focus
    else if (msg == WM_KILLFOCUS) {
        // ClipCursor(NULL);
    }
    // Input
    else if (msg == WM_KEYDOWN) swin->input.keys[wparam] = true;
    else if (msg == WM_KEYUP) swin->input.keys[wparam] = false;
    else if (msg == WM_LBUTTONDOWN) swin->input.mouse[0] = true;
    else if (msg == WM_LBUTTONUP) swin->input.mouse[0] = false;
    else if (msg == WM_RBUTTONDOWN) swin->input.mouse[1] = true;
    else if (msg == WM_RBUTTONUP) swin->input.mouse[1] = false;
    else if (msg == WM_MBUTTONDOWN) swin->input.mouse[2] = true;
    else if (msg == WM_MBUTTONUP) swin->input.mouse[2] = false;
    else if (msg == WM_MOUSEWHEEL) swin->input.scrollDelta += GET_WHEEL_DELTA_WPARAM(wparam);
    else if (msg == WM_MOUSEMOVE) {
        swin->input.mouseX = (int)(short)LOWORD(lparam);
        swin->input.mouseY = (int)(short)HIWORD(lparam);
    }
    // Raw input
    else if (msg == WM_INPUT) {
        UINT size = sizeof(RAWINPUT);
        RAWINPUT raw;

        UINT inputSize = GetRawInputData(
            (HRAWINPUT)lparam,
            RID_INPUT,
            &raw,
            &size,
            sizeof(RAWINPUTHEADER)
        );

        if (inputSize == size && raw.header.dwType == RIM_TYPEMOUSE) {
            swin->input.mouseDeltaX += raw.data.mouse.lLastX;
            swin->input.mouseDeltaY += raw.data.mouse.lLastY;
        }
    }
    // Unhandled
    else {
        return DefWindowProcA(hwnd, msg, wparam, lparam);
    }

    return 0;
}

bool swinImplPoll(Swin swin) {
    MSG msg;
    while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) {
            swin->quit = true;
            return true; // Quit on next call to poll
            // return false;
        }

        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }

    return true;
}

void swinDraw(Swin swin, const u32* pixels) {
    SWIN_ASSERT(pixels);

    // Bitmap info
    struct {
        BITMAPINFOHEADER header;
        DWORD masks[3];
    } bmi = {};
    bmi.header.biSize = sizeof(BITMAPINFOHEADER);
    bmi.header.biWidth = (LONG)swin->width;
    bmi.header.biHeight = -(LONG)swin->height;
    bmi.header.biPlanes = 1;
    bmi.header.biBitCount = 32;
    bmi.header.biCompression = BI_RGB;
    bmi.masks[0] = 0x000000FF; // R
    bmi.masks[1] = 0x0000FF00; // G
    bmi.masks[2] = 0x00FF0000; // B

    // Initialize DC on first call
    if (!swin->impl->dc) swin->impl->dc = GetDC(swin->impl->wnd);

    SetDIBitsToDevice(
        swin->impl->dc,
        0, 0,
        swin->width, swin->height,
        0, 0,
        0, swin->height,
        pixels,
        (BITMAPINFO*)&bmi,
        DIB_RGB_COLORS
    );
}

// -------------------------------------- :Input ---------------------------------------

void swinSetMouseFlags(Swin swin, SwinMouseFlagBits flags) {
    SwinMouseFlagBits changed = swin->mouseFlags ^ flags;
    if (!changed) return;

    // Hidden
    if (changed & SwinMouse_Hidden) {
        bool show = !(flags & SwinMouse_Hidden);
        int count;
        do {
            count = ShowCursor(show);
        } while ((show && count < 0) || (!show && count >= 0));
    }

    // Capture
    if (changed & SwinMouse_Capture) {
        if (flags & SwinMouse_Capture) {
            RECT rect;
            GetClientRect(swin->impl->wnd, &rect);
            MapWindowPoints(swin->impl->wnd, NULL, (POINT*)&rect, 2);
            ClipCursor(&rect);
        }
        else {
            ClipCursor(NULL);
        }
    }

    // Locked
    if (changed & SwinMouse_Locked) {
        if (flags & SwinMouse_Locked) {
            swin->lockedCursorPosition = swinGetMousePosition(swin);
            swinSetMousePosition(swin, swin->lockedCursorPosition);
        }
    }

    swin->mouseFlags = flags;
}

void swinSetMousePosition(Swin swin, SwinPoint position) {
    POINT p = {position.x, position.y};
    ClientToScreen(swin->impl->wnd, &p);
    SetCursorPos(p.x, p.y);
}

// -------------------------------------- :Window --------------------------------------

void swinSetWindowSize(Swin swin, SwinSize size) {
    RECT rect = {};
    rect.right = size.x;
    rect.bottom = size.y;

    // Resize
    DWORD style = (DWORD)GetWindowLongA(swin->impl->wnd, GWL_STYLE);
    AdjustWindowRect(&rect, style, false);

    // Adjust position
    int cx = rect.right - rect.left;
    int cy = rect.bottom - rect.top;
    SetWindowPos(swin->impl->wnd, NULL, 0, 0, cx, cy, SWP_NOMOVE | SWP_NOZORDER);
}

void swinSetWindowPosition(Swin swin, SwinPoint position) {
    SetWindowPos(swin->impl->wnd, NULL, position.x, position.y, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
}

SwinPoint swinGetWindowPosition(Swin swin) {
    RECT rect;
    GetWindowRect(swin->impl->wnd, &rect);

    SwinPoint point = {};
    point.x = rect.left;
    point.y = rect.top;
    return point;
}

void swinSetWindowTitle(Swin swin, const char* title) {
    SetWindowTextA(swin->impl->wnd, title);
}

void swinSetWindowFlags(Swin swin, SwinWindowFlagBits flags) {
    SwinWindowFlagBits changed = swin->windowFlags ^ flags;
    if (!changed) return;

    // Fullscreen/Resizable
    DWORD style = WS_OVERLAPPEDWINDOW;
    if ((changed & SwinWindow_Fullscreen) || (changed & SwinWindow_Resizable)) {
        if (!(flags & SwinWindow_Resizable)) style &= ~(WS_THICKFRAME | WS_MAXIMIZEBOX);
        if (flags & SwinWindow_Fullscreen) style = WS_POPUP;
        SetWindowLongPtrA(swin->impl->wnd, GWL_STYLE, style);
    }

    HWND topmost = flags & SwinWindow_Topmost ? HWND_TOPMOST : HWND_NOTOPMOST;

    // Fullscreen/Topmost
    if (flags & SwinWindow_Fullscreen) {
        HMONITOR monitor = MonitorFromWindow(swin->impl->wnd, MONITOR_DEFAULTTONEAREST);

        MONITORINFO info = {};
        info.cbSize = sizeof(info);
        GetMonitorInfoA(monitor, &info);

        SetWindowPos(
            swin->impl->wnd, topmost,
            info.rcMonitor.left,
            info.rcMonitor.top,
            info.rcMonitor.right - info.rcMonitor.left,
            info.rcMonitor.bottom - info.rcMonitor.top,
            SWP_FRAMECHANGED | SWP_SHOWWINDOW
        );
    }
    else {
        RECT rect = {};
        rect.right = swin->width;
        rect.bottom = swin->height;
        AdjustWindowRect(&rect, style, false);

        SetWindowPos(
            swin->impl->wnd, topmost,
            0, 0,
            rect.right - rect.left,
            rect.bottom - rect.top,
            SWP_FRAMECHANGED | SWP_NOMOVE | SWP_SHOWWINDOW
        );
    }

    swin->windowFlags = flags;
}

// SwinPoint swinWindowToScreen(Swin swin, SwinPoint window_point) {
//     POINT p = {window_point.x, window_point.y};
//     ClientToScreen(swin->impl->wnd, &p);
//
//     SwinPoint screen_point = {};
//     screen_point.x = p.x;
//     screen_point.y = p.y;
//     return screen_point;
// }
//
// SwinPoint swinScreenToWindow(Swin swin, SwinPoint screen_point) {
//     POINT p = {screen_point.x, screen_point.y};
//     ScreenToClient(swin->impl->wnd, &p);
//
//     SwinPoint window_point = {};
//     window_point.x = p.x;
//     window_point.y = p.y;
//     return window_point;
// }

// --------------------------------------- :Time ---------------------------------------

u64 swinTimeNano(Swin swin) {
    LARGE_INTEGER currentTime;
    QueryPerformanceCounter(&currentTime);

    u64 elapsedTicks = currentTime.QuadPart - swin->impl->timeStart.QuadPart;
    u64 elapsedNano = (elapsedTicks * 1000000000) / swin->impl->timeFrequency.QuadPart;

    return elapsedNano;
}

// ------------------------------------- :Platform -------------------------------------

SwinPlatformState swinGetPlatformState(Swin swin) {
    SwinPlatformState state = {};
    state.platform = SwinPlatform_Win32;
    state.win32.instance = swin->impl->instance;
    state.win32.wnd = swin->impl->wnd;
    return state;
}

#endif // SWIN_WIN32_H