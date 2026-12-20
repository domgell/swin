#ifndef SWIN_MACOS_H
#define SWIN_MACOS_H

#include "../swin.h"
#include "swin_common.h"

#include <objc/runtime.h>
#include <objc/message.h>
#include <CoreGraphics/CGGeometry.h>
#include <CoreGraphics/CoreGraphics.h>
#include <CoreFoundation/CoreFoundation.h>

struct SwinImpl_t {
    id app;
    id window;
    id pool;
    id imageView;
    id delegateInstance;
    Class delegateClass;
    u64 startTime;
    bool cursorHidden;
};

void swinImplMacosOnWindowClose(id self, SEL cmd, id notification);
void swinImplMacosOnWindowResize(id self, SEL cmd, id notification);
SwinKeyCode swinImplMacosGetKeyboardEvent(Swin swin, id event);
id swinImplMacosObjcStr(const char* str);

void swinImplInit(Swin swin, const char* title) {
    SwinImpl impl = (SwinImpl)SWIN_MALLOC(sizeof(struct SwinImpl_t));
    *impl = (struct SwinImpl_t){};
    swin->impl = impl;

    // Pool
    impl->pool = ((id(*)(id, SEL))objc_msgSend)(
        (id)objc_getClass("NSAutoreleasePool"),
        sel_registerName("new"));

    // App
    impl->app = ((id(*)(id, SEL))objc_msgSend)(
        (id)objc_getClass("NSApplication"),
        sel_registerName("sharedApplication")
    );
    ((void(*)(id, SEL, long))objc_msgSend)(
        impl->app,
        sel_registerName("setActivationPolicy:"),
        0
    );

    // Window
    CGRect frame = CGRectMake(0, 0, swin->width, swin->height);
    impl->window = ((id(*)(id, SEL))objc_msgSend)(
        (id)objc_getClass("NSWindow"),
        sel_registerName("alloc")
    );
    impl->window = ((id(*)(id, SEL, CGRect, unsigned long, unsigned long, BOOL))objc_msgSend)(
        impl->window,
        sel_registerName("initWithContentRect:styleMask:backing:defer:"),
        frame,
        15,
        2,
        NO
    );
    // Image view
    impl->imageView = ((id(*)(id, SEL))objc_msgSend)(
        (id)objc_getClass("NSImageView"),
        sel_registerName("alloc")
    );
    impl->imageView = ((id(*)(id, SEL, CGRect))objc_msgSend)(
        impl->imageView,
        sel_registerName("initWithFrame:"),
        CGRectMake(0, 0, swin->width, swin->height)
    );
    ((void(*)(id, SEL, id))objc_msgSend)(
        impl->window,
        sel_registerName("setContentView:"),
        impl->imageView
    );
    ((void(*)(id, SEL, long))objc_msgSend)(
        impl->imageView,
        sel_registerName("setImageScaling:"),
        1 // NSImageScaleAxesIndependently
    );

    // Receive mouse delta
    ((void(*)(id, SEL, BOOL))objc_msgSend)(
        impl->window,
        sel_registerName("setAcceptsMouseMovedEvents:"),
        YES
    );

    // Title
    if (title) {
        ((void(*)(id, SEL, id))objc_msgSend)(
            impl->window,
            sel_registerName("setTitle:"),
            swinImplMacosObjcStr(title)
        );
    }

    // Delegate class
    impl->delegateClass = objc_allocateClassPair(
        objc_getClass("NSObject"),
        "SwinWindowDelegate",
        0
    );
    class_addIvar(
        impl->delegateClass,
        "swin",
        sizeof(void*),
        __builtin_ctz(sizeof(void*)),
        "^v"
    );
    class_addMethod(
        impl->delegateClass,
        sel_registerName("windowWillClose:"),
        (IMP)swinImplMacosOnWindowClose,
        "v@:@"
    );
    class_addMethod(
        impl->delegateClass,
        sel_registerName("windowDidResize:"),
        (IMP)swinImplMacosOnWindowResize,
        "v@:@"
    );
    objc_registerClassPair(impl->delegateClass);

    // Set delegate instance
    impl->delegateInstance = ((id(*)(id, SEL))objc_msgSend)(
        (id)impl->delegateClass,
        sel_registerName("new")
    );
    object_setInstanceVariable(
        impl->delegateInstance,
        "swin",
        swin
    );
    ((void(*)(id, SEL, id))objc_msgSend)(
        impl->window,
        sel_registerName("setDelegate:"),
        impl->delegateInstance
    );

    ((void(*)(id, SEL, id))objc_msgSend)(
        impl->window,
        sel_registerName("makeKeyAndOrderFront:"),
        nil);
    ((void(*)(id, SEL, BOOL))objc_msgSend)(
        impl->app,
        sel_registerName("activateIgnoringOtherApps:"),
        YES);

    impl->startTime = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
}

void swinImplDestroy(Swin swin) {
}

bool swinImplMacosMouseInWindow(Swin swin, id event) {
    CGPoint windowPoint = ((CGPoint(*)(id, SEL))objc_msgSend)(
        event,
        sel_registerName("locationInWindow")
    );
    CGPoint viewPoint = ((CGPoint(*)(id, SEL, CGPoint, id))objc_msgSend)(
        swin->impl->imageView,
        sel_registerName("convertPoint:fromView:"),
        windowPoint,
        nil
    );

    return viewPoint.x > 0 && viewPoint.x < (f64)swin->width
        && viewPoint.y > 0 && viewPoint.y < (f64)swin->height;
}

id swinImplMacosObjcStr(const char* str) {
    return ((id (*)(id, SEL, const char*))objc_msgSend)(
        (id)objc_getClass("NSString"),
        sel_registerName("stringWithUTF8String:"), str
    );
}

bool swinImplPoll(Swin swin) {
    id distantPast = ((id(*)(id, SEL))objc_msgSend)(
        (id)objc_getClass("NSDate"),
        sel_registerName("distantPast")
    );

    while (true) {
        id event = ((id(*)(id, SEL, unsigned long long, id, id, BOOL))objc_msgSend)(
            swin->impl->app,
            sel_registerName("nextEventMatchingMask:untilDate:inMode:dequeue:"),
            ~0ULL,
            distantPast,
            (id)kCFRunLoopDefaultMode,
            YES
        );

        if (!event) break;

        bool sendEvent = true;

        u32 type = ((u32(*)(id, SEL))objc_msgSend)(event, sel_registerName("type"));

        enum {
            NSLeftMouseDown = 1,
            NSLeftMouseUp = 2,
            NSRightMouseDown = 3,
            NSRightMouseUp = 4,
            NSMouseMoved = 5,
            NSLeftMouseDragged = 6,
            NSRightMouseDragged = 7,
            NSKeyDown = 10,
            NSKeyUp = 11,
            NSFlagsChanged = 12,
            NSScrollWheel = 22,
            NSOtherMouseDown = 25,
            NSOtherMouseUp = 26,
            NSOtherMouseDragged = 27,
        };

        bool mouseInside = swinImplMacosMouseInWindow(swin, event);

        // Mouse buttons
        if (type == NSLeftMouseDown && mouseInside) swin->input.mouse[SwinMouseButton_Left] = true;
        else if (type == NSLeftMouseUp) swin->input.mouse[SwinMouseButton_Left] = false;
        else if (type == NSRightMouseDown && mouseInside) swin->input.mouse[SwinMouseButton_Right] = true;
        else if (type == NSRightMouseUp) swin->input.mouse[SwinMouseButton_Right] = false;
            // Scroll wheel
        else if (type == NSScrollWheel) {
            f64 dy = ((f64(*)(id, SEL))objc_msgSend)(event, sel_registerName("scrollingDeltaY"));
            swin->input.scrollDelta += (i32)dy;
        }
        // Mouse delta
        if (mouseInside && (
                type == NSMouseMoved
                || type == NSLeftMouseDragged
                || type == NSRightMouseDragged
                || type == NSOtherMouseDragged)
        ) {
            // NOTE: only retrieves raw mouse delta when SwinMouse_Locked is set
            f64 dx = ((f64(*)(id, SEL))objc_msgSend)(event, sel_registerName("deltaX"));
            f64 dy = ((f64(*)(id, SEL))objc_msgSend)(event, sel_registerName("deltaY"));
            swin->input.mouseDeltaX += (i32)dx;
            swin->input.mouseDeltaY -= (i32)dy;
        }
        // Keyboard
        else if (type == NSKeyDown || type == NSKeyUp) {
            SwinKeyCode key = swinImplMacosGetKeyboardEvent(swin, event);
            if (key) swin->input.keys[key] = type == NSKeyDown;
            sendEvent = false; // Prevent beeps and boops
        }

        if (sendEvent) {
            ((void(*)(id, SEL, id))objc_msgSend)(
                swin->impl->app,
                sel_registerName("sendEvent:"),
                event
            );
        }
    }

    ((void(*)(id, SEL))objc_msgSend)(
        swin->impl->app,
        sel_registerName("updateWindows")
    );

    // Dragging or resizing window doesn't emit mouse up events
    // Reset mouse up states manually
    u64 pressed = ((u64(*)(id, SEL))objc_msgSend)(
        (id)objc_getClass("NSEvent"),
        sel_registerName("pressedMouseButtons")
    );
    for (u32 i = 0; i < 5; i++) {
        if (!(pressed & (1ULL << i))) swin->input.mouse[i] = false;
    }

    // Get mouse position
    CGPoint mouseScreenPos = ((CGPoint(*)(id, SEL))objc_msgSend)(
        (id)objc_getClass("NSEvent"),
        sel_registerName("mouseLocation")
    );
    CGPoint mouseWindowPos = ((CGPoint(*)(id, SEL, CGPoint))objc_msgSend)(
        swin->impl->window,
        sel_registerName("convertPointFromScreen:"),
        mouseScreenPos
    );
    CGPoint mouseViewPos = ((CGPoint(*)(id, SEL, CGPoint, id))objc_msgSend)(
        swin->impl->imageView,
        sel_registerName("convertPoint:fromView:"),
        mouseWindowPos,
        nil
    );
    swin->input.mouseX = mouseViewPos.x;
    swin->input.mouseY = swin->height - mouseViewPos.y; // Convert to top-left origin

    // Manually capture cursor within window bounds
    if (swin->mouseFlags & SwinMouse_Capture && (swin->input.mouseDeltaX != 0 || swin->input.mouseDeltaY != 0)) {
        f32 maxX = swin->width - 1.0;
        f32 maxY = swin->height - 1.0;

        SwinPoint p = {};
        p.x = swin->input.mouseX < 0.0 ? 0.0 : (swin->input.mouseX > maxX ? maxX : swin->input.mouseX);
        p.y = swin->input.mouseY < 0.0 ? 0.0 : (swin->input.mouseY > maxY ? maxY : swin->input.mouseY);
        swinSetMousePosition(swin, p);
    }

    return true;
}

void swinDraw(Swin swin, const u32* pixels) {
    SWIN_ASSERT(pixels);

    id pool = ((id(*)(id, SEL))objc_msgSend)(
        (id)objc_getClass("NSAutoreleasePool"),
        sel_registerName("new")
    );

    // Create RGBA8Unorm bitmap
    id bitmap = ((id(*)(id, SEL))objc_msgSend)(
        (id)objc_getClass("NSBitmapImageRep"),
        sel_registerName("alloc")
    );
    bitmap = ((id(*)(id, SEL, u8**, long, long, long, long, BOOL, BOOL, id, long, long))objc_msgSend)(
        bitmap,
        sel_registerName(
            "initWithBitmapDataPlanes:pixelsWide:pixelsHigh:bitsPerSample:samplesPerPixel:hasAlpha:isPlanar:colorSpaceName:bytesPerRow:bitsPerPixel:"),
        NULL,
        (long)swin->width,
        (long)swin->height,
        8,
        4,
        YES,
        NO,
        swinImplMacosObjcStr("NSDeviceRGBColorSpace"),
        (long)(swin->width * 4),
        32
    );

    // Set bitmap data
    u8* bitmapData = ((u8*(*)(id, SEL))objc_msgSend)(
        bitmap,
        sel_registerName("bitmapData")
    );
    memcpy(bitmapData, pixels, swin->width * swin->height * 4);

    // Create image
    id image = ((id(*)(id, SEL))objc_msgSend)(
        (id)objc_getClass("NSImage"),
        sel_registerName("alloc")
    );
    image = ((id(*)(id, SEL, CGSize))objc_msgSend)(
        image,
        sel_registerName("initWithSize:"),
        CGSizeMake(swin->width, swin->height)
    );

    // Draw image
    ((void(*)(id, SEL, id))objc_msgSend)(
        image,
        sel_registerName("addRepresentation:"),
        bitmap
    );
    ((void(*)(id, SEL, id))objc_msgSend)(
        swin->impl->imageView,
        sel_registerName("setImage:"),
        image
    );
    ((void(*)(id, SEL, BOOL))objc_msgSend)(
        swin->impl->imageView,
        sel_registerName("setNeedsDisplay:"),
        YES
    );

    // Cleanup
    ((void(*)(id, SEL))objc_msgSend)(image, sel_registerName("release"));
    ((void(*)(id, SEL))objc_msgSend)(bitmap, sel_registerName("release"));
    ((void(*)(id, SEL))objc_msgSend)(pool, sel_registerName("drain"));
}

// -------------------------------------- :Input ---------------------------------------

SwinKeyCode swinImplMacosGetKeyboardEvent(Swin swin, id event) {
    u16 keyCode = ((u16(*)(id, SEL))objc_msgSend)(
        event,
        sel_registerName("keyCode")
    );

    if (keyCode == 0x35) return SwinKey_Esc;
    if (keyCode == 0x3B) return SwinKey_CtrlLeft;
    if (keyCode == 0x3E) return SwinKey_CtrlRight;
    if (keyCode == 0x38) return SwinKey_ShiftLeft;
    if (keyCode == 0x3C) return SwinKey_ShiftRight;
    if (keyCode == 0x7B) return SwinKey_ArrowLeft;
    if (keyCode == 0x7C) return SwinKey_ArrowRight;
    if (keyCode == 0x7E) return SwinKey_ArrowUp;
    if (keyCode == 0x7D) return SwinKey_ArrowDown;
    if (keyCode == 0x31) return SwinKey_Space;

    // Convert to string
    id chars = ((id(*)(id, SEL))objc_msgSend)(
        event,
        sel_registerName("charactersIgnoringModifiers")
    );
    if (!chars) return 0;
    const char* utf8 = ((const char *(*)(id, SEL))objc_msgSend)(
        chars,
        sel_registerName("UTF8String")
    );
    if (!utf8 || !utf8[0]) return 0;

    u32 key = (u8)utf8[0];
    key = swinImplNormalizeKeyCode(key);
    if (key > 255) return 0;

    return key;
}

void swinSetMouseFlags(Swin swin, SwinMouseFlagBits flags) {
    SwinMouseFlagBits changed = swin->mouseFlags ^ flags;
    if (!changed) return;

    // Hidden
    if (changed & SwinMouse_Hidden) {
        bool hide = flags & SwinMouse_Hidden;

        // Cocoa maintains internal mouse hide counter
        if (swin->impl->cursorHidden != hide) {
            swin->impl->cursorHidden = hide;
            SEL selector = sel_registerName(hide ? "hide" : "unhide");
            ((void(*)(id, SEL))objc_msgSend)((id)objc_getClass("NSCursor"), selector);
        }
    }

    // Capture
    if (changed & SwinMouse_Capture) {
        bool capture = flags & SwinMouse_Capture;
        CGAssociateMouseAndMouseCursorPosition(!capture);
    }

    // Locked
    if (changed & SwinMouse_Locked) {
        bool locked = flags & SwinMouse_Locked;
        CGAssociateMouseAndMouseCursorPosition(!locked);

        if (locked) {
            swin->lockedCursorPosition = swinGetMousePosition(swin);
            swinSetMousePosition(swin, swin->lockedCursorPosition);
        }
    }

    swin->mouseFlags = flags;
}

void swinSetMousePosition(Swin swin, SwinPoint position) {
    swin->input.mouseX = position.x;
    swin->input.mouseY = position.y;

    // Window space (top-left origin) -> view space (bottom-left origin) -> screen space
    CGPoint viewPoint = CGPointMake(position.x, (double)swin->height - position.y);
    CGPoint windowPoint = ((CGPoint(*)(id, SEL, CGPoint, id))objc_msgSend)(
        swin->impl->imageView,
        sel_registerName("convertPoint:toView:"),
        viewPoint,
        nil
    );
    CGPoint screenPoint = ((CGPoint(*)(id, SEL, CGPoint))objc_msgSend)(
        swin->impl->window,
        sel_registerName("convertPointToScreen:"),
        windowPoint
    );

    // Convert to top-left origin
    f32 mainHeight = CGDisplayBounds(CGMainDisplayID()).size.height;
    CGPoint target = CGPointMake(screenPoint.x, mainHeight - screenPoint.y);
    // Set mouse position
    CGWarpMouseCursorPosition(target);

    // Don't ignore mouse events right after settings mouse position
    CGAssociateMouseAndMouseCursorPosition(true);
}

// -------------------------------------- :Window --------------------------------------

void swinImplMacosOnWindowClose(id self, SEL cmd, id notification) {
    void* swinPtr = NULL;
    object_getInstanceVariable(self, "swin", &swinPtr);
    SWIN_ASSERT(swinPtr);
    Swin swin = (Swin)swinPtr;

    swin->quit = true;
}

void swinImplMacosOnWindowResize(id self, SEL cmd, id notification) {
    void* swinPtr = NULL;
    object_getInstanceVariable(self, "swin", &swinPtr);
    SWIN_ASSERT(swinPtr);
    Swin swin = (Swin)swinPtr;

    // NOTE: uses DPI scaled width & height
    CGRect bounds = ((CGRect(*)(id, SEL))objc_msgSend)(
        swin->impl->imageView,
        sel_registerName("bounds")
    );
    u32 w = bounds.size.width;
    u32 h = bounds.size.height;

    // Window minimized
    if (w == 0 || h == 0) return;
    // Same size as current
    if (w == swin->width && h == swin->height) return;

    swin->width = w;
    swin->height = h;
}

void swinSetWindowSize(Swin swin, SwinSize size) {
    CGSize cgSize = CGSizeMake(size.x, size.y);

    ((void(*)(id, SEL, CGSize))objc_msgSend)(
        swin->impl->window,
        sel_registerName("setContentSize:"),
        cgSize
    );
}

void swinSetWindowPosition(Swin swin, SwinPoint position) {
    CGPoint origin = CGPointMake(position.x, position.y);

    ((void(*)(id, SEL, CGPoint, BOOL))objc_msgSend)(
        swin->impl->window,
        sel_registerName("setFrameOrigin:"),
        origin,
        YES
    );
}

SwinPoint swinGetWindowPosition(Swin swin) {
    CGRect frame = ((CGRect(*)(id, SEL))objc_msgSend)(
        swin->impl->window,
        sel_registerName("frame")
    );

    SwinPoint point = {};
    point.x = frame.origin.x;
    point.y = frame.origin.y;
    return point;
}

void swinSetWindowTitle(Swin swin, const char* title) {
    ((void(*)(id, SEL, id))objc_msgSend)(
        swin->impl->window,
        sel_registerName("setTitle:"),
        swinImplMacosObjcStr(title)
    );
}

void swinSetWindowFlags(Swin swin, SwinWindowFlagBits flags) {
    SwinWindowFlagBits changed = swin->windowFlags ^ flags;
    if (!changed) return;

    // Fullscreen
    if (changed & SwinWindow_Fullscreen) {
        u64 styleMask = ((u64(*)(id, SEL))objc_msgSend)(
            swin->impl->window,
            sel_registerName("styleMask")
        );

        u32 fullscreenBit = 14;
        bool current = (styleMask & (1UL << fullscreenBit)) != 0;
        bool target = (flags & SwinWindow_Fullscreen) != 0;

        if (current != target) {
            ((void(*)(id, SEL, id))objc_msgSend)(
                swin->impl->window,
                sel_registerName("toggleFullScreen:"),
                nil
            );
        }
    }

    // Resizable
    if (changed & SwinWindow_Resizable) {
        u64 styleMask = ((u64(*)(id, SEL))objc_msgSend)(
            swin->impl->window,
            sel_registerName("styleMask")
        );

        u32 resizableBit = 3;
        if (flags & SwinWindow_Resizable) styleMask |= (1UL << resizableBit);
        else styleMask &= ~(1UL << resizableBit);

        ((void(*)(id, SEL, unsigned long))objc_msgSend)(
            swin->impl->window,
            sel_registerName("setStyleMask:"),
            styleMask
        );
    }

    // Topmost
    if (changed & SwinWindow_Topmost) {
        u32 topLevelFlag = 3;
        i64 level = (flags & SwinWindow_Topmost) ? topLevelFlag : 0;

        ((void(*)(id, SEL, i64))objc_msgSend)(
            swin->impl->window,
            sel_registerName("setLevel:"),
            level
        );
    }

    swin->windowFlags = flags;
}

// --------------------------------------- :Time ---------------------------------------

u64 swinTimeNano(Swin swin) {
    return clock_gettime_nsec_np(CLOCK_UPTIME_RAW) - swin->impl->startTime;
}

// ------------------------------------- :Platform -------------------------------------

SwinPlatformState swinGetPlatformState(Swin swin) {
    SwinPlatformState state = {};
    state.platform = SwinPlatform_MacOS;
    SWIN_ASSERT(0 && "TODO: Not implemented");
    return state;
}

#endif // SWIN_MACOS_H
