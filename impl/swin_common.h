#ifndef SWIN_COMMON_H
#define SWIN_COMMON_H

#include <string.h>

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
    f64 timeCurrent;
    f64 timeStart;
    f32 deltaTime;
    f32 totalTime;
    // Platform internal state
    SwinImpl impl;
};

// Implemented by platform
void swinImplInit(Swin swin, const char* title);
void swinImplDestroy(Swin swin);
bool swinImplPoll(Swin swin);
void swinImplSetMouseHidden(Swin swin, bool hidden);
void swinImplSetMouseCapture(Swin swin, bool capture);

Swin swinInit(SwinInitInfo info) {
    Swin swin = (Swin)SWIN_MALLOC(sizeof(struct Swin_t));
    *swin = (struct Swin_t){};

    // Default window size
    if (info.width == 0) info.width = 400;
    if (info.height == 0) info.height = 300;

    // Default title
    if (!info.title) info.title = "swin";

    swin->width = info.width;
    swin->height = info.height;

    swin->windowFlags = info.windowFlags;
    swin->mouseFlags = info.mouseFlags;

    swinImplInit(swin, info.title);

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

    // Reset input deltas
    swin->input.mouseDeltaX = 0;
    swin->input.mouseDeltaY = 0;
    swin->input.scrollDelta = 0;

    // Set prev input
    memcpy(&swin->prevInput, &swin->input, sizeof(SwinInput));

    return swinImplPoll(swin);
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

void swinSetMouseFlags(Swin swin, SwinMouseFlagBits flags) {
    if (swin->mouseFlags == flags) return;

    if ((swin->mouseFlags ^ flags) & SwinMouse_Hidden) {
        swinImplSetMouseHidden(swin, flags & SwinMouse_Hidden);
    }

    if ((swin->mouseFlags ^ flags) & SwinMouse_Capture) {
        swinImplSetMouseCapture(swin, flags & SwinMouse_Capture);
    }

    // Locked
    if (swin->mouseFlags ^ flags & SwinMouse_Locked) {
        if (flags & SwinMouse_Locked) {
            swin->lockedCursorPosition = swinGetMousePosition(swin);
            swinSetMousePosition(swin, swin->lockedCursorPosition);
        }
    }

    swin->mouseFlags = flags;
}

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