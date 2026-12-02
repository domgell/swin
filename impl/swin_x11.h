#ifndef SWIN_X11_H
#define SWIN_X11_H

#include "swin.h"
#include "swin_common.h"

#include <time.h>

#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/XInput2.h>

struct SwinImpl_t {
    Display* display;
    Window window;
    GC gc;
    XImage* gcImage;
    i32 screen;
    i32 xiOpcode;
};

SwinPlatformState swinGetPlatformState(Swin swin) {
    SwinPlatformState state = {};
    state.platform = SwinPlatform_X11;
    state.x11.display = swin->impl->display;
    state.x11.window = swin->impl->window;
    return state;
}

void swinImplX11InitImage(Swin swin) {
    // Destroy previous
    if (swin->impl->gcImage)
        XDestroyImage(swin->impl->gcImage);

    Visual* visual = DefaultVisual(swin->impl->display, swin->impl->screen);
    i32 depth = DefaultDepth(swin->impl->display, swin->impl->screen);

    swin->impl->gcImage = XCreateImage(swin->impl->display, visual, depth, ZPixmap, 0, NULL,
        swin->width, swin->height, 32, 0);
    SWIN_ASSERT(swin->impl->gcImage && "Failed to create XImage");

    usize imgByteSize = swin->impl->gcImage->bytes_per_line * swin->impl->gcImage->height;
    char* imgData = (char*)SWIN_MALLOC(imgByteSize);
    SWIN_ASSERT(imgData && "Failed to allocate image data");
    memset(imgData, 0, imgByteSize);

    swin->impl->gcImage->data = imgData;
}

u8 swinImplX11ConvertKey(KeySym key) {
    switch (key) {
    case XK_Escape: return Swin_Esc;
    case XK_Control_L: return Swin_CtrlLeft;
    case XK_Control_R: return Swin_CtrlRight;

    case XK_Shift_L: return Swin_ShiftLeft;
    case XK_Shift_R: return Swin_ShiftRight;

    case XK_Left: return Swin_ArrowLeft;
    case XK_Right: return Swin_ArrowRight;
    case XK_Up: return Swin_ArrowUp;
    case XK_Down: return Swin_ArrowDown;

    case XK_space: return Swin_Space;

    default: break;
    }

    if (key >= XK_0 && key <= XK_9) return (char)key;
    if (key >= XK_a && key <= XK_z) return (char)key;
    // NOTE: letter keycodes should already have been normalized earlier
    if (key >= XK_A && key <= XK_Z) return (char)(key + ('a' - 'A'));

    return 0;
}

void swinX11SetMouseButton(Swin swin, u32 btn, bool value) {
    if (btn == Button1) swin->input.mouse[SwinMouseButton_Left] = value;
    else if (btn == Button2) swin->input.mouse[SwinMouseButton_Middle] = value;
    else if (btn == Button3) swin->input.mouse[SwinMouseButton_Right] = value;
    else if (btn == Button4) swin->input.mouse[SwinMouseButton_Side1] = value;
    else if (btn == Button5) swin->input.mouse[SwinMouseButton_Side2] = value;
}

void swinImplX11InitXI2(i32* xiOpcode, Display* display) {
    i32 event, error, major = 2, minor = 0;

    SWIN_ASSERT(XQueryExtension(display, "XInputExtension", xiOpcode, &event, &error)
        && "XInput extension not available");
    SWIN_ASSERT(XIQueryVersion(display, &major, &minor) == Success
        && "XInput2 not available");

    u8 mask[XIMaskLen(XI_RawMotion)] = {};
    XISetMask(mask, XI_RawMotion);

    XIEventMask evmask = {};
    evmask.deviceid = XIAllMasterDevices;
    evmask.mask_len = sizeof(mask);
    evmask.mask = mask;

    XISelectEvents(display, DefaultRootWindow(display), &evmask, 1);
}

// --------------------------------------- :Init ---------------------------------------

void swinImplInit(Swin swin, const char* title) {
    SwinImpl impl = (SwinImpl)SWIN_MALLOC(sizeof(struct SwinImpl_t));
    *impl = (struct SwinImpl_t){};
    swin->impl = impl;

    // Display
    impl->display = XOpenDisplay(NULL);
    SWIN_ASSERT(impl->display && "Failed to open X11 display");

    // Window
    impl->screen = DefaultScreen(impl->display);
    impl->window = XCreateSimpleWindow(
        impl->display,
        RootWindow(impl->display, impl->screen),
        0, 0,
        swin->width,
        swin->height,
        1,
        BlackPixel(impl->display, impl->screen),
        WhitePixel(impl->display, impl->screen)
    );

    XStoreName(impl->display, impl->window, title);

    XSelectInput(impl->display, impl->window,
        ExposureMask |
        KeyPressMask |
        KeyReleaseMask |
        ButtonPressMask |
        ButtonReleaseMask |
        PointerMotionMask |
        StructureNotifyMask
    );
    XMapWindow(impl->display, impl->window);
    XFlush(impl->display);

    swinImplX11InitXI2(&impl->xiOpcode, impl->display);
}

void swinImplDestroy(Swin swin) {
    if (swin->impl->gcImage)
        XDestroyImage(swin->impl->gcImage);

    if (swin->impl->gc) XFreeGC(swin->impl->display, swin->impl->gc);

    if (swin->impl->window) XDestroyWindow(swin->impl->display, swin->impl->window);
    if (swin->impl->display) XCloseDisplay(swin->impl->display);
    SWIN_FREE(swin->impl);
}

bool swinImplPoll(Swin swin) {
    // Update time
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    f64 currentTime = (f64)ts.tv_sec + (f64)ts.tv_nsec / 1000000000.0;
    swin->deltaTime = (f32)(currentTime - swin->timeCurrent);
    swin->totalTime = (f32)(currentTime - swin->timeStart);
    swin->timeCurrent = currentTime;

    while (XPending(swin->impl->display)) {
        XEvent event;
        XNextEvent(swin->impl->display, &event);

        // Window resize
        if (event.type == ConfigureNotify) {
            u32 new_width = (u32)event.xconfigure.width;
            u32 new_height = (u32)event.xconfigure.height;

            if (swin->width != new_width || swin->height != new_height) {
                swin->width = new_width;
                swin->height = new_height;
                swin->resized = true;

                // Resize gc image
                if (swin->impl->gc) swinImplX11InitImage(swin);
            }
        }
        else if (event.type == KeyPress) {
            u8 key = swinImplX11ConvertKey(XLookupKeysym(&event.xkey, 0));
            if (key) swin->input.keys[key] = true;
        }
        else if (event.type == KeyRelease) {
            u8 key = swinImplX11ConvertKey(XLookupKeysym(&event.xkey, 0));
            if (key) swin->input.keys[key] = false;
        }
        else if (event.type == ButtonPress) {
            swinX11SetMouseButton(swin, event.xbutton.button, true);
        }
        else if (event.type == ButtonRelease) {
            swinX11SetMouseButton(swin, event.xbutton.button, false);
        }
        else if (event.type == MotionNotify) {
            swin->input.mouseX = event.xmotion.x;
            swin->input.mouseY = event.xmotion.y;

            // Only update cursor lock when mouse moved to avoid infinite move events
            if (swin->mouseFlags & SwinMouse_Locked &&
                (swin->input.mouseDeltaX != 0 || swin->input.mouseDeltaY != 0)) {
                swinSetMousePosition(swin, swin->lockedCursorPosition);
            }
        }
        // XInput2
        else if (event.xcookie.extension == swin->impl->xiOpcode) {
            if (!XGetEventData(swin->impl->display, &event.xcookie)) continue;

            XIRawEvent* data = (XIRawEvent*)event.xcookie.data;
            i32 value_index = 0;

            for (u32 i = 0; i < data->valuators.mask_len * 8; i++) {
                if (!XIMaskIsSet(data->valuators.mask, i)) continue;

                // Mouse delta
                f64 value = data->raw_values[value_index++];
                if (i == 0) swin->input.mouseDeltaX += value;
                else if (i == 1) swin->input.mouseDeltaY += value;
            }

            XFreeEventData(swin->impl->display, &event.xcookie);
        }
    }

    return true;
}

void swinDraw(Swin swin, const u32* pixels) {
    // Initialize graphics context on first call
    if (!swin->impl->gc) {
        swin->impl->gc = XCreateGC(swin->impl->display, swin->impl->window, 0, NULL);
        SWIN_ASSERT(swin->impl->gc && "Failed to create X11 graphics context");
        swinImplX11InitImage(swin);
    }

    usize copySize = swin->width * swin->height * sizeof(u32);
    memcpy(swin->impl->gcImage->data, pixels, copySize);

    XPutImage(swin->impl->display, swin->impl->window, swin->impl->gc, swin->impl->gcImage,
        0, 0, 0, 0, swin->width, swin->height);

    // XFlush(swin->display);
}

// -------------------------------------- :Input ---------------------------------------

void swinImplSetMouseHidden(Swin swin, bool hidden) {
    // Set cursor icon to empty 1x1 image
    if (hidden) {
        Pixmap cursorBitmap = XCreateBitmapFromData(swin->impl->display, swin->impl->window, "\0", 1, 1);

        XColor color = {};
        Cursor invisibleCursor = XCreatePixmapCursor(swin->impl->display,
            cursorBitmap, cursorBitmap, &color, &color, 0, 0);

        XDefineCursor(swin->impl->display, swin->impl->window, invisibleCursor);

        XFreeCursor(swin->impl->display, invisibleCursor);
        XFreePixmap(swin->impl->display, cursorBitmap);
    }
    // Reset cursor image
    else {
        XUndefineCursor(swin->impl->display, swin->impl->window);
    }
}

void swinImplSetMouseCapture(Swin swin, bool capture) {
    if (capture) {
        XGrabPointer(swin->impl->display, swin->impl->window,
            True, ButtonPressMask | ButtonReleaseMask | PointerMotionMask,
            GrabModeAsync, GrabModeAsync, swin->impl->window, None, CurrentTime);
    }
    else {
        XUngrabPointer(swin->impl->display, CurrentTime);
    }
}

void swinSetMousePosition(Swin swin, SwinPoint position) {
    swin->input.mouseX = position.x;
    swin->input.mouseY = position.y;
    XWarpPointer(swin->impl->display, None, swin->impl->window, 0, 0, 0, 0, position.x, position.y);

    // XFlush(swin->display);
}

// -------------------------------------- :Window --------------------------------------

void swinSetWindowTitle(Swin swin, const char* title) {
    XStoreName(swin->impl->display, swin->impl->window, title);

    // XFlush(swin->display);
}

void swinSetWindowFlags(Swin swin, SwinWindowFlagBits flags) {
    if (swin->windowFlags == flags) return;

    Atom wmState = XInternAtom(swin->impl->display, "_NET_WM_STATE", false);

    // Fullscreen
    if ((swin->windowFlags ^ flags) & SwinWindow_Fullscreen) {
        Atom fullscreenAtom = XInternAtom(swin->impl->display, "_NET_WM_STATE_FULLSCREEN", false);
        XEvent fsEv = {};
        fsEv.type = ClientMessage;
        fsEv.xclient.window = swin->impl->window;
        fsEv.xclient.message_type = wmState;
        fsEv.xclient.format = 32;
        fsEv.xclient.data.l[0] = flags & SwinWindow_Fullscreen;
        fsEv.xclient.data.l[1] = fullscreenAtom;
        XSendEvent(swin->impl->display, DefaultRootWindow(swin->impl->display), false,
            SubstructureRedirectMask | SubstructureNotifyMask, &fsEv);
    }

    // Resizable
    if ((swin->windowFlags ^ flags) & SwinWindow_Resizable) {
        XSizeHints sizeHints = {};
        if (flags & SwinWindow_Resizable) {
            sizeHints.flags = PMinSize;
        }
        else {
            sizeHints.min_width = swin->width;
            sizeHints.min_height = swin->height;
            sizeHints.max_width = swin->width;
            sizeHints.max_height = swin->height;
            sizeHints.flags = PMinSize | PMaxSize;
        }
        XSetWMNormalHints(swin->impl->display, swin->impl->window, &sizeHints);
    }

    // Topmost
    if ((swin->windowFlags ^ flags) & SwinWindow_Topmost) {
        Atom topmostAtom = XInternAtom(swin->impl->display, "_NET_WM_STATE_ABOVE", false);
        XEvent topEv = {};
        topEv.type = ClientMessage;
        topEv.xclient.window = swin->impl->window;
        topEv.xclient.message_type = wmState;
        topEv.xclient.format = 32;
        topEv.xclient.data.l[0] = (flags & SwinWindow_Topmost) ? 1 : 0;
        topEv.xclient.data.l[1] = (long)topmostAtom;
        topEv.xclient.data.l[2] = 0;
        topEv.xclient.data.l[3] = 1;
        XSendEvent(swin->impl->display, DefaultRootWindow(swin->impl->display), false,
            SubstructureNotifyMask | SubstructureRedirectMask, &topEv);
    }

    // NoTopbar
    if ((swin->windowFlags ^ flags) & SwinWindow_NoTopbar) {
        Atom motifHintsAtom = XInternAtom(swin->impl->display, "_MOTIF_WM_HINTS", false);
        struct {
            u64 flags;
            u64 functions;
            u64 decorations;
            i64 input_mode;
            u64 status;
        } motifHints = {};
        motifHints.flags = (1L << 1);
        motifHints.decorations = (flags & SwinWindow_NoTopbar) ? 0 : 1;
        XChangeProperty(swin->impl->display, swin->impl->window, motifHintsAtom, motifHintsAtom, 32,
            PropModeReplace, (u8*)&motifHints, 5);
    }

    swin->windowFlags = flags;
}

void swinSetWindowSize(Swin swin, SwinSize size) {
    XResizeWindow(swin->impl->display, swin->impl->window, size.x, size.y);
}

void swinSetWindowPosition(Swin swin, SwinPoint position) {
    XMoveWindow(swin->impl->display, swin->impl->window, position.x, position.y);

    // XFlush(swin->impl->display);
}

#endif // SWIN_X11_H