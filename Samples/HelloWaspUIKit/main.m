/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SPDX-FileCopyrightText: 2026 The Wasp Authors */
/*
 * HelloWaspUIKit - an iOS host (UIKit), in Objective-C, on the C ABI only.
 * Wasp3D, the Lua plugin and TheForge are linked statically (no runtime code
 * loading on iOS). The engine renders into a UIView whose layer is a
 * CAMetalLayer (WASP_SURFACE_UIKIT); a CADisplayLink drives the frames.
 * The scene is Samples/Common/DemoScene.c; its content is in the app bundle.
 *
 * Launch argument "--frames N": render N frames, print stats, exit with 0 only
 * if every frame presented (used by CI in the iOS Simulator).
 */
#include "DemoScene.h"

#import <QuartzCore/CAMetalLayer.h>
#import <UIKit/UIKit.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

@interface WaspMetalView : UIView
@end

@implementation WaspMetalView
+ (Class)layerClass {
    return [CAMetalLayer class];
}
@end

@interface WaspViewController : UIViewController
@end

@implementation WaspViewController {
    WaspEngine* _engine;
    DemoScene _demo;
    CADisplayLink* _displayLink;
    CFTimeInterval _last;
    long _maxFrames, _frames, _presented;
    CGSize _pixels;
}

- (void)loadView {
    self.view = [[WaspMetalView alloc] initWithFrame:[UIScreen mainScreen].bounds];
}

- (CGSize)drawablePixels {
    const CGFloat scale = self.view.window ? self.view.window.screen.nativeScale : [UIScreen mainScreen].nativeScale;
    self.view.contentScaleFactor = scale;
    return CGSizeMake(self.view.bounds.size.width * scale, self.view.bounds.size.height * scale);
}

- (void)viewDidLoad {
    [super viewDidLoad];
    NSArray<NSString*>* arguments = [NSProcessInfo processInfo].arguments;
    const NSUInteger index = [arguments indexOfObject:@"--frames"];
    if (index != NSNotFound && index + 1 < arguments.count) _maxFrames = arguments[index + 1].integerValue;

    WaspEngineDesc desc;
    memset(&desc, 0, sizeof(desc));
    desc.apiVersion = WASP_API_VERSION;
    desc.appName = "HelloWaspUIKit";
    desc.renderBackend = WASP_RENDER_BACKEND_THEFORGE;
    if (wasp_engine_create(&desc, &_engine) != WASP_OK) {
        fprintf(stderr, "engine creation failed: %s\n", wasp_last_error());
        exit(1);
    }
    printf("Wasp3D %s, renderer: %s\n", wasp_version_string(), wasp_engine_renderer_name(_engine));
    fflush(stdout);
}

- (void)viewDidAppear:(BOOL)animated {
    [super viewDidAppear:animated];
    if (_displayLink) return;
    _pixels = [self drawablePixels];
    ((CAMetalLayer*)self.view.layer).drawableSize = _pixels;

    WaspRenderSurfaceDesc surface;
    memset(&surface, 0, sizeof(surface));
    surface.type = WASP_SURFACE_UIKIT;
    surface.window = (__bridge void*)self.view;
    surface.width = (uint32_t)_pixels.width;
    surface.height = (uint32_t)_pixels.height;
    surface.vsync = 1;
    if (wasp_engine_set_render_surface(_engine, &surface) != WASP_OK) {
        fprintf(stderr, "set surface failed: %s\n", wasp_last_error());
        exit(1);
    }
    NSString* content = [[NSBundle mainBundle].resourcePath stringByAppendingPathComponent:@"Content"];
    if (DemoSceneCreate(_engine, content.fileSystemRepresentation, &_demo) != 0) exit(1);

    _last = CACurrentMediaTime();
    _displayLink = [CADisplayLink displayLinkWithTarget:self selector:@selector(frame:)];
    [_displayLink addToRunLoop:[NSRunLoop mainRunLoop] forMode:NSRunLoopCommonModes];
}

- (void)viewDidLayoutSubviews {
    [super viewDidLayoutSubviews];
    if (!_displayLink) return;
    const CGSize pixels = [self drawablePixels];
    if (CGSizeEqualToSize(pixels, _pixels)) return;
    _pixels = pixels;
    ((CAMetalLayer*)self.view.layer).drawableSize = pixels;
    wasp_engine_resize_render_surface(_engine, (uint32_t)pixels.width, (uint32_t)pixels.height);
}

- (void)frame:(CADisplayLink*)link {
    const CFTimeInterval now = link.timestamp;
    _presented += DemoSceneFrame(&_demo, (float)(now - _last));
    _last = now;
    ++_frames;
    if (_maxFrames > 0 && _frames >= _maxFrames) {
        [_displayLink invalidate];
        DemoPrintStats(_engine, _frames, _presented);
        const int code = _presented == _frames ? 0 : 2;
        wasp_engine_destroy(_engine);
        _engine = NULL;
        exit(code);
    }
}
@end

@interface WaspAppDelegate : UIResponder <UIApplicationDelegate>
@property(strong, nonatomic) UIWindow* window;
@end

@implementation WaspAppDelegate
- (BOOL)application:(UIApplication*)application didFinishLaunchingWithOptions:(NSDictionary*)launchOptions {
    (void)application;
    (void)launchOptions;
    self.window = [[UIWindow alloc] initWithFrame:[UIScreen mainScreen].bounds];
    self.window.rootViewController = [WaspViewController new];
    [self.window makeKeyAndVisible];
    return YES;
}
@end

int main(int argc, char* argv[]) {
    @autoreleasepool {
        return UIApplicationMain(argc, argv, nil, NSStringFromClass([WaspAppDelegate class]));
    }
}
