/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SPDX-FileCopyrightText: 2026 The Wasp Authors */
/*
 * HelloWaspCocoa - a macOS host (AppKit), in Objective-C, on the C ABI only.
 * The host owns the window and the loop; the engine renders into a layer-backed
 * NSView whose layer is a CAMetalLayer (WASP_SURFACE_COCOA). The scene is
 * Samples/Common/DemoScene.c. A plain executable, no app bundle.
 *
 *   HelloWaspCocoa              run until the window is closed
 *   HelloWaspCocoa --frames 120 render 120 frames, print stats, exit
 *                               (exit code 0 only if every frame presented)
 */
#include "DemoScene.h"

#import <AppKit/AppKit.h>
#import <QuartzCore/CAMetalLayer.h>

#include <stdio.h>
#include <string.h>

@interface WaspMetalView : NSView
@end

@implementation WaspMetalView
- (instancetype)initWithFrame:(NSRect)frame {
    if ((self = [super initWithFrame:frame])) self.wantsLayer = YES;
    return self;
}
- (CALayer*)makeBackingLayer {
    return [CAMetalLayer layer];
}
- (BOOL)wantsUpdateLayer {
    return YES;
}
@end

@interface WaspWindowDelegate : NSObject <NSWindowDelegate>
@property(nonatomic) BOOL closed;
@property(nonatomic) WaspEngine* engine;
@end

@implementation WaspWindowDelegate
- (void)windowWillClose:(NSNotification*)notification {
    (void)notification;
    self.closed = YES;
}
- (void)windowDidResize:(NSNotification*)notification {
    NSWindow* window = notification.object;
    NSView* view = window.contentView;
    const NSSize pixels = [view convertSizeToBacking:view.bounds.size];
    ((CAMetalLayer*)view.layer).drawableSize = pixels;
    if (self.engine) wasp_engine_resize_render_surface(self.engine, (uint32_t)pixels.width, (uint32_t)pixels.height);
}
@end

int main(int argc, char** argv) {
    @autoreleasepool {
        const long maxFrames = DemoParseFrames(argc, argv); /* 0 = until closed */
        long frame = 0, presented = 0;
        WaspEngine* engine = NULL;
        WaspEngineDesc desc;
        WaspRenderSurfaceDesc surface;
        DemoScene demo;

        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
        [NSApp finishLaunching];

        NSWindow* window = [[NSWindow alloc]
            initWithContentRect:NSMakeRect(0, 0, 1280, 720)
                      styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskResizable |
                                NSWindowStyleMaskMiniaturizable
                        backing:NSBackingStoreBuffered
                          defer:NO];
        WaspWindowDelegate* delegate = [WaspWindowDelegate new];
        WaspMetalView* view = [[WaspMetalView alloc] initWithFrame:window.contentLayoutRect];
        window.title = @"Hello Wasp";
        window.delegate = delegate;
        window.releasedWhenClosed = NO;
        window.contentView = view;
        [window center];
        [window makeKeyAndOrderFront:nil];
        [NSApp activateIgnoringOtherApps:YES];

        memset(&desc, 0, sizeof(desc));
        desc.apiVersion = WASP_API_VERSION;
        desc.appName = "HelloWaspCocoa";
        desc.pluginDirectory = ".";
        desc.renderBackend = WASP_RENDER_BACKEND_THEFORGE;
        if (wasp_engine_create(&desc, &engine) != WASP_OK) {
            fprintf(stderr, "engine creation failed: %s\n", wasp_last_error());
            return 1;
        }
        printf("Wasp3D %s, renderer: %s\n", wasp_version_string(), wasp_engine_renderer_name(engine));

        const NSSize pixels = [view convertSizeToBacking:view.bounds.size];
        ((CAMetalLayer*)view.layer).drawableSize = pixels;
        memset(&surface, 0, sizeof(surface));
        surface.type = WASP_SURFACE_COCOA;
        surface.window = (__bridge void*)view;
        surface.width = (uint32_t)pixels.width;
        surface.height = (uint32_t)pixels.height;
        surface.vsync = 1;
        if (wasp_engine_set_render_surface(engine, &surface) != WASP_OK) {
            fprintf(stderr, "set surface failed: %s\n", wasp_last_error());
            wasp_engine_destroy(engine);
            return 1;
        }
        delegate.engine = engine;
        if (DemoSceneCreate(engine, "Content", &demo) != 0) {
            wasp_engine_destroy(engine);
            return 1;
        }

        CFTimeInterval last = CACurrentMediaTime();
        while (!delegate.closed && (maxFrames == 0 || frame < maxFrames)) {
            @autoreleasepool {
                NSEvent* event;
                while ((event = [NSApp nextEventMatchingMask:NSEventMaskAny
                                                   untilDate:[NSDate distantPast]
                                                      inMode:NSDefaultRunLoopMode
                                                     dequeue:YES]))
                    [NSApp sendEvent:event];
                if (delegate.closed) break;
                const CFTimeInterval now = CACurrentMediaTime();
                presented += DemoSceneFrame(&demo, (float)(now - last));
                last = now;
                ++frame;
            }
        }

        DemoPrintStats(engine, frame, presented);
        delegate.engine = NULL;
        wasp_engine_destroy(engine);
        [window close];
        return (frame > 0 && presented == frame) ? 0 : 2;
    }
}
