// PodStudio on macOS: a window, a Metal view, and Dear ImGui's own Mac and Metal backends. The shape follows main_win32.cpp (same
// startup order, same debug flags) and Dear ImGui's examples/example_apple_metal.
//
// The window is measured in points, like any Mac app, so px() stays at 1. For sharp text on a retina screen the fonts are drawn at the
// screen's backing scale and shown at its inverse (see theme::setup).
//
// `--screenshot out.png` draws one screen into an offscreen Metal texture and writes a PNG, with no window and no screen access. CI
// uses it, and it works on your own Mac too.
#import <Cocoa/Cocoa.h>
#import <ImageIO/ImageIO.h>
#import <Metal/Metal.h>
#import <MetalKit/MetalKit.h>
#import <QuartzCore/QuartzCore.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "imgui.h"
#include "imgui_impl_metal.h"
#include "imgui_impl_osx.h"

#include "app.h"
#include "theme.h"

namespace {

// ---- command line: the same flags as the Windows build, plus the screenshot ones
struct Options {
    int page = -1;                 // --page N
    int theme = -1;                // --theme light|dark   (0 light, 1 dark)
    int sidebar = -1;              // --sidebar collapsed|open   (1 collapsed, 0 open)
    bool scroll_bottom = false;    // --scroll bottom
    bool mic_advanced = false;     // --mic advanced
    std::string screenshot;        // --screenshot out.png
    int width = 1140, height = 700;  // --size WxH, for --screenshot
    float retina = 1.f;            // --retina: draw the screenshot at 2x
    float ui_scale = 1.f;          // PODSTUDIO_UI_SCALE
};
Options g_opt;

void parse_args() {
    NSArray<NSString*>* a = [[NSProcessInfo processInfo] arguments];
    auto val = [&](NSUInteger i) -> std::string { return i + 1 < a.count ? std::string([a[i + 1] UTF8String]) : std::string(); };
    for (NSUInteger i = 1; i < a.count; i++) {
        const std::string k = [a[i] UTF8String];
        if (k == "--page") g_opt.page = std::atoi(val(i).c_str());
        else if (k == "--theme") g_opt.theme = val(i) == "light" ? 0 : 1;
        else if (k == "--sidebar") g_opt.sidebar = val(i) == "collapsed" ? 1 : 0;
        else if (k == "--scroll") g_opt.scroll_bottom = val(i) == "bottom";
        else if (k == "--mic") g_opt.mic_advanced = val(i) == "advanced";
        else if (k == "--screenshot") g_opt.screenshot = val(i);
        else if (k == "--size") std::sscanf(val(i).c_str(), "%dx%d", &g_opt.width, &g_opt.height);
        else if (k == "--retina") g_opt.retina = 2.f;
    }
    if (const char* s = std::getenv("PODSTUDIO_UI_SCALE")) {                // for CI and for trying other sizes
        const float f = float(std::atof(s));
        if (f >= 0.5f && f <= 2.0f) g_opt.ui_scale = f;
    }
}

void apply_flags(ps::App& app) {
    if (g_opt.page >= 0) app.debug_set_page(g_opt.page);
    if (g_opt.theme >= 0) app.debug_set_theme(g_opt.theme == 1);
    if (g_opt.sidebar >= 0) app.debug_set_sidebar(g_opt.sidebar == 1);
    if (g_opt.scroll_bottom) app.debug_scroll_bottom();
    if (g_opt.mic_advanced) app.debug_mic_advanced();
}

MTLClearColor clear_color() {                                               // the page colour, from the theme
    const unsigned c = theme::kBg;
    return MTLClearColorMake(double((c >> 16) & 255) / 255.0, double((c >> 8) & 255) / 255.0, double(c & 255) / 255.0, 1.0);
}

std::unique_ptr<ps::App> g_app;                                              // created after ImGui and the fonts, like on Windows

// ---- screenshot: draw offscreen and write a PNG ----------------------------------------------------------------------------------
bool write_png(const std::string& path, std::vector<uint8_t>& bgra, int w, int h) {
    CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef ctx = CGBitmapContextCreate(bgra.data(), size_t(w), size_t(h), 8, size_t(w) * 4, cs,
                                             kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little);
    CGImageRef img = ctx ? CGBitmapContextCreateImage(ctx) : nullptr;
    bool ok = false;
    if (img) {
        NSURL* url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:path.c_str()]];
        CGImageDestinationRef dst = CGImageDestinationCreateWithURL((__bridge CFURLRef)url, CFSTR("public.png"), 1, nullptr);
        if (dst) {
            CGImageDestinationAddImage(dst, img, nullptr);
            ok = CGImageDestinationFinalize(dst);
            CFRelease(dst);
        }
        CGImageRelease(img);
    }
    if (ctx) CGContextRelease(ctx);
    CGColorSpaceRelease(cs);
    return ok;
}

int run_screenshot() {
    @autoreleasepool {
        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        if (!device) {
            std::fprintf(stderr, "PodStudio: no Metal device is available here, so it can't draw a screenshot.\n");
            return 2;
        }
        id<MTLCommandQueue> queue = [device newCommandQueue];

        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        ImGui_ImplMetal_Init(device);
        theme::setup(g_opt.ui_scale, g_opt.retina);
        g_app = std::make_unique<ps::App>();
        g_app->init();
        apply_flags(*g_app);

        const int W = int(g_opt.width * g_opt.retina), H = int(g_opt.height * g_opt.retina);
        MTLTextureDescriptor* td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                      width:NSUInteger(W)
                                                                                     height:NSUInteger(H)
                                                                                  mipmapped:NO];
        td.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
        td.storageMode = MTLStorageModeShared;                              // readable from the CPU on Apple silicon
        id<MTLTexture> tex = [device newTextureWithDescriptor:td];
        MTLRenderPassDescriptor* rpd = [MTLRenderPassDescriptor renderPassDescriptor];
        rpd.colorAttachments[0].texture = tex;
        rpd.colorAttachments[0].loadAction = MTLLoadActionClear;
        rpd.colorAttachments[0].storeAction = MTLStoreActionStore;

        // About a second and a half of real time at 60 fps: the demo signal and the meters need it to settle, and so do animations.
        auto last = std::chrono::steady_clock::now();
        for (int frame = 0; frame < 90; frame++) {
            const auto now = std::chrono::steady_clock::now();
            const float dt = std::min(0.1f, std::chrono::duration<float>(now - last).count());
            last = now;
            io.DisplaySize = ImVec2(float(g_opt.width), float(g_opt.height));
            io.DisplayFramebufferScale = ImVec2(g_opt.retina, g_opt.retina);
            io.DeltaTime = std::max(dt, 1.0f / 240.0f);
            rpd.colorAttachments[0].clearColor = clear_color();
            ImGui_ImplMetal_NewFrame(rpd);
            ImGui::NewFrame();
            g_app->frame(dt, io.DisplaySize);
            ImGui::Render();
            id<MTLCommandBuffer> cb = [queue commandBuffer];
            id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:rpd];
            ImGui_ImplMetal_RenderDrawData(ImGui::GetDrawData(), cb, enc);
            [enc endEncoding];
            [cb commit];
            [cb waitUntilCompleted];
            std::this_thread::sleep_for(std::chrono::milliseconds(16));
        }

        std::vector<uint8_t> pixels(size_t(W) * size_t(H) * 4);
        [tex getBytes:pixels.data() bytesPerRow:size_t(W) * 4 fromRegion:MTLRegionMake2D(0, 0, NSUInteger(W), NSUInteger(H)) mipmapLevel:0];
        const bool ok = write_png(g_opt.screenshot, pixels, W, H);
        if (!ok) std::fprintf(stderr, "PodStudio: couldn't write %s\n", g_opt.screenshot.c_str());

        g_app.reset();                                                      // stops the audio and the worker threads
        ImGui_ImplMetal_Shutdown();
        ImGui::DestroyContext();
        return ok ? 0 : 3;
    }
}

}  // namespace

// ---- the app: one window, one Metal view ----------------------------------------------------------------------------------------
@interface PSController : NSObject <NSApplicationDelegate, NSWindowDelegate, MTKViewDelegate>
@property(nonatomic, strong) NSWindow* window;
@property(nonatomic, strong) MTKView* view;
@property(nonatomic, strong) id<MTLDevice> device;
@property(nonatomic, strong) id<MTLCommandQueue> queue;
@property(nonatomic) double last_time;
@property(nonatomic) CGFloat raster_scale;
@property(nonatomic) BOOL scale_changed;
@property(nonatomic) int last_dark;      // -1 = not set yet
@property(nonatomic) BOOL quitting;
@end

@implementation PSController

- (void)applicationDidFinishLaunching:(NSNotification*)note {
    self.device = MTLCreateSystemDefaultDevice();
    if (!self.device) {
        NSAlert* alert = [[NSAlert alloc] init];
        alert.messageText = @"PodStudio couldn't start Metal.";
        alert.informativeText = @"This Mac doesn't report a graphics device that PodStudio can draw with.";
        [alert runModal];
        [NSApp terminate:nil];
        return;
    }
    self.queue = [self.device newCommandQueue];
    self.last_dark = -1;

    // The window: 1240x800 points, but never more than 92% of the visible screen, centred, and not smaller than 1140x620.
    NSScreen* screen = NSScreen.mainScreen;
    const NSRect vis = screen.visibleFrame;
    const CGFloat w = std::min<CGFloat>(1240 * g_opt.ui_scale, vis.size.width * 0.92);
    const CGFloat h = std::min<CGFloat>(800 * g_opt.ui_scale, vis.size.height * 0.92);
    self.window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, w, h)
                                              styleMask:(NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                                                         NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable)
                                                backing:NSBackingStoreBuffered
                                                  defer:NO];
    self.window.title = @"PodStudio";
    self.window.contentMinSize = NSMakeSize(1140 * g_opt.ui_scale, 620 * g_opt.ui_scale);
    self.window.delegate = self;
    [self.window center];

    self.view = [[MTKView alloc] initWithFrame:NSMakeRect(0, 0, w, h) device:self.device];
    self.view.colorPixelFormat = MTLPixelFormatBGRA8Unorm;
    self.view.preferredFramesPerSecond = 60;
    self.view.delegate = self;
    self.window.contentView = self.view;

    // The same order as main_win32.cpp: ImGui and its backends, then the fonts, then the app, then the debug flags.
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    ImGui_ImplMetal_Init(self.device);
    ImGui_ImplOSX_Init(self.view);
    self.raster_scale = self.window.backingScaleFactor > 0 ? self.window.backingScaleFactor : 1.0;
    theme::setup(g_opt.ui_scale, float(self.raster_scale));
    g_app = std::make_unique<ps::App>();
    g_app->init();
    apply_flags(*g_app);

    [[NSNotificationCenter defaultCenter] addObserver:self selector:@selector(backingChanged:)
                                                 name:NSWindowDidChangeBackingPropertiesNotification object:self.window];
    [[NSNotificationCenter defaultCenter] addObserver:self selector:@selector(occlusionChanged:)
                                                 name:NSWindowDidChangeOcclusionStateNotification object:self.window];

    [self.window makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)sender { return YES; }

- (void)applicationWillTerminate:(NSNotification*)note {
    g_app.reset();                                                          // stops recording, audio and the worker threads
    if (ImGui::GetCurrentContext()) {
        ImGui_ImplMetal_Shutdown();
        ImGui_ImplOSX_Shutdown();
        ImGui::DestroyContext();
    }
}

// Moved to a screen with a different scale (or the scale changed): draw the fonts again at the new size, as main_win32.cpp does on a DPI change.
- (void)backingChanged:(NSNotification*)note {
    const CGFloat s = self.window.backingScaleFactor > 0 ? self.window.backingScaleFactor : 1.0;
    if (s != self.raster_scale) { self.raster_scale = s; self.scale_changed = YES; }
}

// Don't draw while the window is hidden or minimised.
- (void)occlusionChanged:(NSNotification*)note {
    self.view.paused = !(self.window.occlusionState & NSWindowOcclusionStateVisible);
}

- (void)mtkView:(MTKView*)view drawableSizeWillChange:(CGSize)size {}

- (void)drawInMTKView:(MTKView*)view {
    if (self.quitting || !g_app) return;
    if (self.scale_changed) {
        self.scale_changed = NO;
        ImGui_ImplMetal_DestroyDeviceObjects();                              // the font texture is rebuilt on the next frame
        theme::setup(g_opt.ui_scale, float(self.raster_scale));
    }
    ImGuiIO& io = ImGui::GetIO();
    const CGSize size = view.bounds.size;
    io.DisplaySize = ImVec2(float(size.width), float(size.height));
    io.DisplayFramebufferScale = ImVec2(float(self.raster_scale), float(self.raster_scale));

    const double now = CACurrentMediaTime();
    const float dt = self.last_time > 0 ? float(std::min(0.1, now - self.last_time)) : 1.0f / 60.0f;
    self.last_time = now;

    id<MTLCommandBuffer> cb = [self.queue commandBuffer];
    MTLRenderPassDescriptor* rpd = view.currentRenderPassDescriptor;
    if (!rpd) { [cb commit]; return; }

    rpd.colorAttachments[0].clearColor = clear_color();
    ImGui_ImplMetal_NewFrame(rpd);
    ImGui_ImplOSX_NewFrame(view);
    ImGui::NewFrame();
    g_app->frame(dt, io.DisplaySize);

    // Light and dark follow the theme, so the title bar matches (the Mac counterpart of the DWM calls on Windows).
    if (self.last_dark != (theme::dark ? 1 : 0)) {
        self.last_dark = theme::dark ? 1 : 0;
        self.window.appearance = [NSAppearance appearanceNamed:theme::dark ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua];
    }

    ImGui::Render();
    id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:rpd];
    ImGui_ImplMetal_RenderDrawData(ImGui::GetDrawData(), cb, enc);
    [enc endEncoding];
    [cb presentDrawable:view.currentDrawable];
    [cb commit];

    if (g_app->wants_quit()) { self.quitting = YES; [NSApp terminate:nil]; }
}

@end

// ---- menu and main ---------------------------------------------------------------------------------------------------------------
// Only an app menu and a window menu. An Edit menu would claim Cmd+C and Cmd+V before Dear ImGui sees them.
static void build_menu() {
    NSMenu* bar = [[NSMenu alloc] init];
    NSMenuItem* app_item = [[NSMenuItem alloc] init];
    [bar addItem:app_item];
    NSMenu* app_menu = [[NSMenu alloc] init];
    [app_menu addItemWithTitle:@"About PodStudio" action:@selector(orderFrontStandardAboutPanel:) keyEquivalent:@""];
    [app_menu addItem:[NSMenuItem separatorItem]];
    [app_menu addItemWithTitle:@"Hide PodStudio" action:@selector(hide:) keyEquivalent:@"h"];
    [app_menu addItem:[NSMenuItem separatorItem]];
    [app_menu addItemWithTitle:@"Quit PodStudio" action:@selector(terminate:) keyEquivalent:@"q"];
    app_item.submenu = app_menu;

    NSMenuItem* win_item = [[NSMenuItem alloc] init];
    [bar addItem:win_item];
    NSMenu* win_menu = [[NSMenu alloc] initWithTitle:@"Window"];
    [win_menu addItemWithTitle:@"Minimize" action:@selector(performMiniaturize:) keyEquivalent:@"m"];
    win_item.submenu = win_menu;
    [NSApp setWindowsMenu:win_menu];
    [NSApp setMainMenu:bar];
}

static PSController* g_controller = nil;                                     // NSApplication keeps its delegate weakly

int main(int argc, const char* argv[]) {
    @autoreleasepool {
        parse_args();
        if (!g_opt.screenshot.empty()) return run_screenshot();

        NSApplication* nsapp = [NSApplication sharedApplication];
        [nsapp setActivationPolicy:NSApplicationActivationPolicyRegular];
        g_controller = [[PSController alloc] init];
        nsapp.delegate = g_controller;
        build_menu();
        [nsapp run];
    }
    return 0;
}
