#ifndef SWIN_COMMON_H
#define SWIN_COMMON_H

/**
 * Functions in swin_common.h are implemented once for all platforms.
 *
 * Functions implemented by each platform individually:
 * swinImplInit
 * swinImplPoll
 * swinImplDestroy
 * swinDraw
 * swinSetMouseFlags
 * swinSetMousePosition
 * swinSetWindowSize
 * swinSetWindowPosition
 * swinGetWindowPosition
 * swinSetWindowTitle
 * swinSetWindowFlags
 * swinTimeNano
 * swinGetPlatformState
**/

#if !defined(SWIN_MALLOC) || !defined(SWIN_FREE)
#include <stdlib.h>
#define SWIN_MALLOC malloc
#define SWIN_FREE free
#endif

#ifndef SWIN_ASSERT
#include <assert.h>
#define SWIN_ASSERT assert
#endif

#include "../swin.h"

typedef struct SwinImpl_t* SwinImpl;

struct Swin_t {
    // Window
    u32 width;
    u32 height;
    bool resized;
    bool quit;
    SwinWindowFlagBits windowFlags;
    // Input
    SwinInput input;
    SwinInput prevInput;
    SwinPoint lockedCursorPosition;
    SwinMouseFlagBits mouseFlags;
    // Time
    f32 deltaTime;
    f32 totalTime;
    // Platform internal state
    SwinImpl impl;
};

// Implemented by platform
void swinImplInit(Swin swin, const char* title);
void swinImplDestroy(Swin swin);
bool swinImplPoll(Swin swin);

Swin swinInit(SwinInitInfo info) {
    Swin swin = (Swin)SWIN_MALLOC(sizeof(struct Swin_t));
    *swin = (struct Swin_t){};

    // Default window size
    if (info.width == 0) info.width = 400;
    if (info.height == 0) info.height = 300;
    swin->width = info.width;
    swin->height = info.height;

    // Platform init
    swinImplInit(swin, info.title);

    // Force flags to apply
    swin->mouseFlags = 0xFFFFFFFF, swin->windowFlags = 0xFFFFFFFF;
    swinSetMouseFlags(swin, SwinMouse_Default);
    swinSetWindowFlags(swin, SwinWindow_Default);

    return swin;
}

void swinQuit(Swin swin) {
    if (!swin) return;
    swin->quit = true;
}

bool swinPoll(Swin swin) {
    if (swin->quit) {
        swinImplDestroy(swin);
        SWIN_FREE(swin);
        return false;
    }

    // Update time
    u64 timeNano = swinTimeNano(swin);
    swin->deltaTime = (f32)(timeNano - swin->totalTime * 1000000000.0) / 1000000000.0;
    swin->totalTime = (f32)(timeNano) / 1000000000.0;

    // Reset input deltas
    swin->input.mouseDeltaX = 0;
    swin->input.mouseDeltaY = 0;
    swin->input.scrollDelta = 0;

    // Set prev input
    swin->prevInput = swin->input;

    bool poll = swinImplPoll(swin);

    // Only update cursor lock when mouse moved to avoid infinite move events
    if (swin->mouseFlags & SwinMouse_Locked
        && (swin->input.mouseDeltaX != 0 || swin->input.mouseDeltaY != 0)
    ) {
        swinSetMousePosition(swin, swin->lockedCursorPosition);
    }

    return poll;
}

// -------------------------------------- :Window --------------------------------------

bool swinIsWindowResized(Swin swin) {
    if (!swin->resized) return false;

    swin->resized = false;
    return true;
}

SwinSize swinGetWindowSize(Swin swin) {
    SwinSize size = {};
    size.x = swin->width;
    size.y = swin->height;
    return size;
}

// --------------------------------------- :Time ---------------------------------------

f32 swinTime(Swin swin) {
    return swin->totalTime;
}

f32 swinDeltaTime(Swin swin) {
    return swin->deltaTime;
}

// -------------------------------------- :Input ---------------------------------------

SwinInput swinInput(Swin swin) {
    return swin->input;
}

SwinInput swinPrevInput(Swin swin) {
    return swin->prevInput;
}

SwinMouseFlagBits swinGetMouseFlags(Swin swin) {
    return swin->mouseFlags;
}

SwinKeyCode swinImplNormalizeKeyCode(SwinKeyCode key) {
    if (key >= 'A' && key <= 'Z') key += ('a' - 'A');
    return key;
}

bool swinIsKeyDown(Swin swin, SwinKeyCode key) {
    key = swinImplNormalizeKeyCode(key);

    // TODO: check is valid key
    SwinInput input = swinInput(swin);
    return input.keys[key];
}

bool swinIsKeyJustPressed(Swin swin, SwinKeyCode key) {
    key = swinImplNormalizeKeyCode(key);

    SwinInput input = swinInput(swin);
    SwinInput prevInput = swinPrevInput(swin);
    return input.keys[key] && !prevInput.keys[key];
}

bool swinIsKeyJustReleased(Swin swin, SwinKeyCode key) {
    SwinInput input = swinInput(swin);
    SwinInput prevInput = swinPrevInput(swin);
    return !input.keys[key] && prevInput.keys[key];
}

bool swinIsMouseDown(Swin swin, SwinMouseButton button) {
    SwinInput input = swinInput(swin);
    return input.mouse[button];
}

bool swinIsMouseJustPressed(Swin swin, SwinMouseButton button) {
    SwinInput input = swinInput(swin);
    SwinInput prevInput = swinPrevInput(swin);
    return input.mouse[button] && !prevInput.mouse[button];
}

bool swinIsMouseJustReleased(Swin swin, SwinMouseButton button) {
    SwinInput input = swinInput(swin);
    SwinInput prevInput = swinPrevInput(swin);
    return !input.mouse[button] && prevInput.mouse[button];
}

SwinPoint swinMapKeys(Swin swin, SwinKeyCode forward, SwinKeyCode left, SwinKeyCode back, SwinKeyCode right) {
    SwinPoint dir = {0, 0};
    SwinInput input = swinInput(swin);
    if (input.keys[forward]) dir.y += 1;
    if (input.keys[back]) dir.y -= 1;
    if (input.keys[left]) dir.x -= 1;
    if (input.keys[right]) dir.x += 1;
    return dir;
}

SwinPoint swinGetMousePosition(Swin swin) {
    SwinInput input = swinInput(swin);
    SwinPoint pos = {input.mouseX, input.mouseY};
    return pos;
}

SwinPoint swinGetMouseDelta(Swin swin) {
    SwinInput input = swinInput(swin);
    SwinPoint delta = {input.mouseDeltaX, input.mouseDeltaY};
    return delta;
}

#endif // SWIN_COMMON_H
