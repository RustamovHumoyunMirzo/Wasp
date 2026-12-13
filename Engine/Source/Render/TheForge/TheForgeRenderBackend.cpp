// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
//
// TheForge render backend: Direct3D 12 or Vulkan on Windows, Vulkan on Android,
// Metal on macOS / iOS (chosen at build time with WASP_THEFORGE_API; TheForge
// v1.63 compiles one API per binary, ADR 0009). On Apple this file is compiled
// as Objective-C++ (TheForge's headers hold Metal types there).
//
// This file and cmake/WaspTheForge.cmake are the only places in Wasp that know
// about TheForge. Each frame it walks the typed pools directly (TBA: a Camera's
// fields *are* the camera, a MeshObject's fields *are* the draw), so there is no
// component lookup:
//
//   cameras (active, all scenes) sorted by priority  ->  one pass each
//   meshes  (active, visible) grouped by (mesh, material, pipeline)
//                                                     ->  one instanced draw each
//   blended meshes: weighted blended order-independent transparency into two
//                   offscreen targets, then composited over the opaque image
//
// Per-instance data (clip transform, world transform, color, camera position)
// is written to a persistently mapped vertex stream. Each material gets a
// PerBatch set (constants + five maps); samplers have their own sets.
// Depth is reverse-Z (clear 0, GEQUAL); Camera::Projection() returns a regular
// 0..1 projection and the flip happens here, at the API boundary.
#include "TheForgeRenderBackend.h"
#include "TheForgeOSShim.h"
#include "../RenderResources.h"

#include "../../Platform/DynamicLibrary.h"
#include "../../Platform/Environment.h"
#include "../../Platform/PlatformContext.h"

#include <wasp/wasp_platform.h>

#include <Wasp3D/Core/Log.h>
#include <Wasp3D/Resources/ResourceManager.h>
#include <Wasp3D/Objects/BuiltinTypes.h>
#include <Wasp3D/Runtime/Engine.h>
#include <Wasp3D/Scene/Scene.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <numbers>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

// TheForge's IMemory.h bans malloc/new in files that include it directly unless
// they come "from a header"; Wasp code uses the standard allocators.
#define IMEMORY_FROM_HEADER
#include <Common_3/Graphics/GraphicsConfig.h>
#include <Common_3/Graphics/Interfaces/IGraphics.h>
#include <Common_3/Resources/ResourceLoader/Interfaces/IResourceLoader.h>
#include <Common_3/Utilities/Interfaces/IFileSystem.h>
#include <Common_3/Utilities/Interfaces/ILog.h>
#include <Common_3/Utilities/Log/Log.h>
#include <Common_3/Utilities/RingBuffer.h>
#include <Common_3/Graphics/FSL/defaults.h>
// The mesh pass's shader resource table. TheForge's Metal SRT macros declare
// "static const uint32_t f()", which clang flags in our file; the code is TheForge's.
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wignored-qualifiers"
#endif
#include "../../../Shaders/FSL/Wasp.srt.h"
#if defined(__clang__)
#pragma clang diagnostic pop
#endif
#define IMEMORY_FROM_HEADER
#include <Common_3/Utilities/Interfaces/IMemory.h>

namespace wasp {
namespace {

constexpr u32 kFramesInFlight = 2;

#if defined(WASP_THEFORGE_API_VULKAN)
constexpr const char* kBackendName = "TheForge (Vulkan)";
#elif defined(WASP_THEFORGE_API_METAL)
constexpr const char* kBackendName = "TheForge (Metal)";
#else
constexpr const char* kBackendName = "TheForge (Direct3D 12)";
#endif

// The surface type this build presents to (the host owns the window, ADR 0007).
#if defined(WASP_PLATFORM_WINDOWS)
constexpr WaspSurfaceType kSurfaceType = WASP_SURFACE_WIN32;
#define WASP_TF_SURFACE_TEXT "WASP_SURFACE_WIN32 (HWND)"
#elif defined(WASP_PLATFORM_ANDROID)
constexpr WaspSurfaceType kSurfaceType = WASP_SURFACE_ANDROID;
#define WASP_TF_SURFACE_TEXT "WASP_SURFACE_ANDROID (ANativeWindow*)"
#elif defined(WASP_PLATFORM_IOS)
constexpr WaspSurfaceType kSurfaceType = WASP_SURFACE_UIKIT;
#define WASP_TF_SURFACE_TEXT "WASP_SURFACE_UIKIT (UIView* backed by a CAMetalLayer)"
#elif defined(WASP_PLATFORM_MACOS)
constexpr WaspSurfaceType kSurfaceType = WASP_SURFACE_COCOA;
#define WASP_TF_SURFACE_TEXT "WASP_SURFACE_COCOA (NSView* backed by a CAMetalLayer)"
#elif defined(WASP_PLATFORM_LINUX)
// Linux presents to X11 (Xlib) or Wayland windows; both are compiled in.
constexpr WaspSurfaceType kSurfaceType = WASP_SURFACE_XLIB;
#define WASP_TF_SURFACE_TEXT "WASP_SURFACE_XLIB (Display* + Window) or WASP_SURFACE_WAYLAND (wl_display* + wl_surface*)"
#endif

bool SurfaceTypeSupported(const WaspRenderSurfaceDesc& desc) {
#if defined(WASP_PLATFORM_LINUX)
    if (desc.type == WASP_SURFACE_WAYLAND || desc.type == WASP_SURFACE_XLIB) return desc.window && desc.display;
#endif
    return desc.type == kSurfaceType && desc.window;
}
constexpr u32 kMaxInstancesPerFrame = 16384;
// Textures with a GPU copy at once. A TextureHandle index beyond this draws
// with the default map (logged once).
constexpr u32 kMaxTextures = 4096;
// Distinct materials (texture + sampler combinations) per device. When full,
// the cache is flushed (the GPU is idle then) and refilled.
constexpr u32 kMaxMaterialSets = 1024;

// TheForge reset requests that mean "the device is gone or changed": rebuild it.
// TheForge reports device loss and GPU mode switches only on Windows, GPU
// switches on Android, and no resets at all on Linux and Apple.
#if defined(_WINDOWS)
constexpr unsigned kRecreateDeviceResets = RESET_TYPE_DEVICE_LOST | RESET_TYPE_GRAPHIC_CARD_SWITCH | RESET_TYPE_GPU_MODE_SWITCH;
#elif defined(__ANDROID__)
constexpr unsigned kRecreateDeviceResets = RESET_TYPE_GRAPHIC_CARD_SWITCH;
#else
constexpr unsigned kRecreateDeviceResets = 0;
#endif

RenderTargetBarrier Transition(RenderTarget* target, ResourceState from, ResourceState to) {
    RenderTargetBarrier barrier = {};
    barrier.pRenderTarget = target;
    barrier.mCurrentState = from;
    barrier.mNewState = to;
    return barrier;
}

// Must match VSInput binding 1 in Engine/Shaders/FSL/Mesh.vert.fsl.
struct Instance {
    f32 mvp[16];   // clip-space transform, column-major
    f32 world[12]; // world 3x3 as three float4 columns; w: translation
    f32 color[4];
    f32 eye[4];    // camera world position
};
static_assert(sizeof(Instance) == 144);

// Must match MaterialData in Engine/Shaders/FSL/MeshData.h.fsl. One slot of
// kMaterialSlotSize bytes per material set (constant buffer alignment).
struct MaterialConstants {
    f32 factors0[4];     // metallic, roughness, normal scale, occlusion strength
    f32 factors1[4];     // emissive rgb, alpha cutoff (< 0: none)
    f32 uvMatrix[5][4];  // per map: 2x2 row-major
    f32 uvOffset[5][4];  // per map: offset u, v; UV set; unused
    friend bool operator==(const MaterialConstants&, const MaterialConstants&) = default;
};
static_assert(sizeof(MaterialConstants) == 192);
constexpr u32 kMaterialSlotSize = 256;

// GPU format of a texture format, linear or sRGB (formats without an sRGB variant are linear data).
TinyImageFormat GpuFormat(TextureFormat format, bool srgb) {
    switch (format) {
    case TextureFormat::RGBA8: return srgb ? TinyImageFormat_R8G8B8A8_SRGB : TinyImageFormat_R8G8B8A8_UNORM;
    case TextureFormat::BC1: return srgb ? TinyImageFormat_DXBC1_RGBA_SRGB : TinyImageFormat_DXBC1_RGBA_UNORM;
    case TextureFormat::BC3: return srgb ? TinyImageFormat_DXBC3_SRGB : TinyImageFormat_DXBC3_UNORM;
    case TextureFormat::BC4: return TinyImageFormat_DXBC4_UNORM;
    case TextureFormat::BC5: return TinyImageFormat_DXBC5_UNORM;
    case TextureFormat::BC7: return srgb ? TinyImageFormat_DXBC7_SRGB : TinyImageFormat_DXBC7_UNORM;
    case TextureFormat::ETC2_RGB: return srgb ? TinyImageFormat_ETC2_R8G8B8_SRGB : TinyImageFormat_ETC2_R8G8B8_UNORM;
    case TextureFormat::ETC2_RGBA: return srgb ? TinyImageFormat_ETC2_R8G8B8A8_SRGB : TinyImageFormat_ETC2_R8G8B8A8_UNORM;
    case TextureFormat::EAC_R11: return TinyImageFormat_ETC2_EAC_R11_UNORM;
    case TextureFormat::EAC_RG11: return TinyImageFormat_ETC2_EAC_R11G11_UNORM;
    case TextureFormat::ASTC_4x4: return srgb ? TinyImageFormat_ASTC_4x4_SRGB : TinyImageFormat_ASTC_4x4_UNORM;
    default: return TinyImageFormat_UNDEFINED;
    }
}

MaterialConstants MakeConstants(const MaterialAsset& m) {
    MaterialConstants c{};
    c.factors0[0] = m.metallic, c.factors0[1] = m.roughness, c.factors0[2] = m.normalScale, c.factors0[3] = m.occlusionStrength;
    c.factors1[0] = m.emissive.r, c.factors1[1] = m.emissive.g, c.factors1[2] = m.emissive.b;
    c.factors1[3] = m.alphaMode == AlphaMode::Mask ? m.alphaCutoff : -1.f;
    const TextureTransform* transforms[kMapCount] = {&m.baseTransform, &m.metallicRoughnessTransform, &m.normalTransform,
                                                     &m.occlusionTransform, &m.emissiveTransform};
    for (u32 i = 0; i < kMapCount; ++i) {
        const TextureTransform& t = *transforms[i];
        const f32 cs = std::cos(t.rotation), sn = std::sin(t.rotation);
        // uv' = offset + [cos sin; -sin cos] * (scale * uv)
        c.uvMatrix[i][0] = cs * t.scale[0], c.uvMatrix[i][1] = sn * t.scale[1];
        c.uvMatrix[i][2] = -sn * t.scale[0], c.uvMatrix[i][3] = cs * t.scale[1];
        c.uvOffset[i][0] = t.offset[0], c.uvOffset[i][1] = t.offset[1], c.uvOffset[i][2] = f32(t.uvSet), c.uvOffset[i][3] = 0.f;
    }
    return c;
}

// Pipelines: opaque (and alpha-masked) or blended (transparency targets), culled or double-sided.
enum PipelineKind : u32 { kOpaque, kOpaqueTwoSided, kBlend, kBlendTwoSided, kPipelineCount };

u32 SamplerKey(const SamplerSettings& s) {
    return u32(s.magFilter) | (u32(s.minFilter) << 1) | (u32(s.mipFilter) << 2) | (u32(s.wrapU) << 3) | (u32(s.wrapV) << 5);
}
constexpr u32 kSamplerKeys = 1u << 7;

// ---- math at the boundary -------------------------------------------------

bool Inverse(const Mat4& in, Mat4& out) {
    const f32* m = in.m;
    f32 inv[16];
    inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] + m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
    inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] - m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
    inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] + m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
    inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
    inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] - m[9] * m[3] * m[14] - m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
    inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] + m[8] * m[3] * m[14] + m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
    inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] - m[8] * m[3] * m[13] - m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
    inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] + m[8] * m[2] * m[13] + m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
    inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] + m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
    inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] - m[4] * m[3] * m[14] - m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
    inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] + m[4] * m[3] * m[13] + m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
    inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] - m[4] * m[2] * m[13] - m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
    inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] - m[5] * m[3] * m[10] - m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
    inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] + m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
    inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] - m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
    inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] + m[8] * m[1] * m[6] - m[8] * m[2] * m[5];
    const f32 det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
    if (std::fabs(det) < 1e-12f) return false;
    for (int i = 0; i < 16; ++i) out.m[i] = inv[i] / det;
    return true;
}

// z' = w - z: maps depth 0..1 to 1..0 (reverse-Z) for better precision.
Mat4 ReverseZ(Mat4 p) {
    for (int c = 0; c < 4; ++c) p.m[c * 4 + 2] = p.m[c * 4 + 3] - p.m[c * 4 + 2];
    return p;
}

// ---- TheForge process-wide state ------------------------------------------
// Memory, file system and log are process singletons in TheForge.

int g_forgeUsers = 0;

void ForwardLog(LogLevel level, const char* message) {
    std::string_view text(message ? message : "");
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.remove_suffix(1);
    LogMessage(level, "[TheForge] %.*s", int(text.size()), text.data());
}

bool AcquireForge(const char* appName) {
    if (g_forgeUsers > 0) {
        ++g_forgeUsers;
        return true;
    }
    if (!initMemAlloc(appName)) return false;

    FileSystemInitDesc fsDesc = {};
    fsDesc.pAppName = appName;
#if defined(WASP_PLATFORM_ANDROID)
    // Data comes from the APK's assets; PathStatement.txt there (from
    // Engine/Config/PathStatement.Android.txt) maps TheForge's directories.
    fsDesc.pPlatformData = platform::AndroidActivity();
    if (!fsDesc.pPlatformData) {
        WASP_LOG_ERROR("TheForge on Android needs the app's ANativeActivity: call wasp_android_set_activity before wasp_engine_create");
        exitMemAlloc();
        return false;
    }
#else
    fsDesc.mIsTool = true; // no PathStatement.txt: Wasp sets resource directories itself
#endif
    if (!initFileSystem(&fsDesc)) {
        exitMemAlloc();
        return false;
    }
#if !defined(WASP_PLATFORM_ANDROID)
    // Everything TheForge loads lives next to the Wasp3D binary (see WaspTheForge.cmake).
    const std::string dir = DynamicLibrary::ThisModuleDirectory();
#if defined(WASP_THEFORGE_API_VULKAN) && !defined(WASP_PLATFORM_LINUX)
    // TheForge enables the Khronos validation layer in debug builds; the build
    // copies it next to the binaries. (TheForge's app framework does the same.)
    // Linux uses the system's layer, so the loader's own search path stays.
    SetEnvironmentIfUnset("VK_LAYER_PATH", dir);
#endif
    // Every directory TheForge may open (gpu.data is read from RD_OTHER_FILES)
    // must have a path; asset directories get real roots with the M2 resource system.
    const std::string shaders = dir + "CompiledShaders/";
    for (int rd = 0; rd <= RD_OTHER_FILES; ++rd) {
        const auto directory = static_cast<ResourceDirectory>(rd);
        fsSetPathForResourceDir(pSystemFileIO, directory, directory == RD_SHADER_BINARIES ? shaders.c_str() : dir.c_str());
    }
#endif

    // TheForge always echoes its log to stdout and the debugger (v1.63 has no
    // switch), so only problems are forwarded to Wasp's log, where host log
    // callbacks (and later the editor console) see them.
    initLog(nullptr, static_cast<::LogLevel>(eINFO | eWARNING | eERROR));
    addLogCallback("wasp-error", eERROR, nullptr, [](void*, const char* m) { ForwardLog(LogLevel::Error, m); }, nullptr, nullptr);
    addLogCallback("wasp-warning", eWARNING, nullptr, [](void*, const char* m) { ForwardLog(LogLevel::Warning, m); }, nullptr, nullptr);
    ++g_forgeUsers;
    return true;
}

void ReleaseForge() {
    if (--g_forgeUsers > 0) return;
    exitLog();
    exitFileSystem();
    exitMemAlloc();
}

// ---- the backend ----------------------------------------------------------

class TheForgeRenderBackend final : public RenderBackend {
public:
    ~TheForgeRenderBackend() override { Shutdown(); }

    const char* Name() const override { return kBackendName; }
    const RenderStats& Stats() const override { return m_stats; }

    Result Initialize(Engine& engine) override {
        m_engine = &engine;
        if (!AcquireForge("Wasp")) return {ErrorCode::Internal, "TheForge memory/file system initialization failed"};
        m_forgeAcquired = true;
#if defined(WASP_DEBUG)
        // Debug-only test hook: WASP_SIMULATE_DEVICE_LOST_AT_FRAME=N makes frame N
        // go through device-lost recovery, which a real GPU rarely lets you test.
        const std::string simulate = GetEnvironment("WASP_SIMULATE_DEVICE_LOST_AT_FRAME");
        if (!simulate.empty()) m_simulateDeviceLostAt = std::strtoull(simulate.c_str(), nullptr, 10);
#endif
        return InitDevice();
    }

    void Shutdown() override {
        ShutdownDevice();
        if (m_forgeAcquired) ReleaseForge();
        m_forgeAcquired = false;
    }

    Result SetSurface(const WaspRenderSurfaceDesc* desc) override {
        if (!m_renderer) return {ErrorCode::Internal, "render backend is not initialized (or its device could not be recreated)"};
        waitQueueIdle(m_queue);
        RemoveSurfaceResources();
        m_hasSurface = false;
        if (!desc || desc->type == WASP_SURFACE_NONE) return Result::Ok();
        if (!SurfaceTypeSupported(*desc))
            return {ErrorCode::NotSupported, "this TheForge build presents to " WASP_TF_SURFACE_TEXT " surfaces only, with non-null handles"};

        m_window = {};
#if defined(WASP_PLATFORM_WINDOWS)
        m_window.type = WINDOW_HANDLE_TYPE_WIN32;
        m_window.window = static_cast<HWND>(desc->window);
#elif defined(WASP_PLATFORM_ANDROID)
        m_window.type = WINDOW_HANDLE_TYPE_ANDROID;
        m_window.window = static_cast<ANativeWindow*>(desc->window);
        m_window.activity = static_cast<ANativeActivity*>(platform::AndroidActivity());
        waspSetForgeAndroidWindow(m_window); // frame pacing (Swappy) needs the activity
#elif defined(WASP_PLATFORM_LINUX)
        if (desc->type == WASP_SURFACE_WAYLAND) {
            m_window.type = WINDOW_HANDLE_TYPE_WAYLAND;
            m_window.wl_display = static_cast<wl_display*>(desc->display);
            m_window.wl_surface = static_cast<wl_surface*>(desc->window);
        } else {
            m_window.type = WINDOW_HANDLE_TYPE_XLIB;
            m_window.display = static_cast<Display*>(desc->display);
            m_window.window = static_cast<Window>(reinterpret_cast<uintptr_t>(desc->window));
        }
#else
        m_window.window = desc->window; // NSView* / UIView*; TheForge uses its CAMetalLayer
#endif
        m_vsync = desc->vsync != 0;
        m_hasSurface = true;
        return ResizeSurface(desc->width, desc->height);
    }

    Result ResizeSurface(u32 width, u32 height) override {
        if (!m_hasSurface) return {ErrorCode::InvalidArgument, "no render surface attached"};
        if (width == m_width && height == m_height && m_swapChain) return Result::Ok();
        m_width = width;
        m_height = height;
        if (!m_renderer) return Result::Ok(); // device gone; size is kept for recovery
        waitQueueIdle(m_queue);
        RemoveSurfaceResources();
        if (width == 0 || height == 0) return Result::Ok(); // minimized: present nothing
        return AddSurfaceResources();
    }

    void RenderFrame(std::span<Scene* const> scenes) override {
        RenderStats stats;
        stats.frameIndex = m_stats.frameIndex + 1;

        // Recover first: CollectFrame uploads meshes into the device it finds.
        bool recreateDevice = (waspTakeForgeResetRequest() & kRecreateDeviceResets) != 0;
#if defined(WASP_DEBUG)
        if (m_simulateDeviceLostAt != 0 && stats.frameIndex == m_simulateDeviceLostAt) recreateDevice = true;
#endif
        if (recreateDevice) {
            if (Result r = RecoverDevice(); !r.IsOk()) WASP_LOG_ERROR("TheForge: renderer recovery failed: %s", r.Message());
            ++m_stats.deviceResets;
        }
        stats.deviceResets = m_stats.deviceResets;

        CollectFrame(scenes, stats);
        if (m_renderer && m_swapChain) Draw(stats);
        m_stats = stats;
    }

private:
    // ---- device lifetime: renderer, queue, engine resources -----------------
    // Separate from the process-wide TheForge state (AcquireForge) so a lost
    // device can be rebuilt in place (RecoverDevice).

    static u32 CountSupportedGpus() {
        RendererContextDesc contextDesc;
        std::memset(&contextDesc, 0, sizeof(contextDesc));
        RendererContext* context = nullptr;
        initRendererContext("Wasp", &contextDesc, &context);
        if (!context) return 0;
        const u32 count = context->mGpuCount;
        exitRendererContext(context);
        return count;
    }

    Result InitDevice() {
        RendererDesc settings;
        std::memset(&settings, 0, sizeof(settings));
        initGPUConfiguration(settings.pExtendedSettings);
        // TheForge ignores software/CPU devices (Mesa's lavapipe, SwiftShader) and
        // crashes in initRenderer when no adapter is left: count them first.
        if (CountSupportedGpus() == 0) {
            exitGPUConfiguration();
            return {ErrorCode::NotSupported,
                    "TheForge: no supported GPU (software Vulkan devices such as lavapipe or SwiftShader are not used)"};
        }
        initRenderer("Wasp", &settings, &m_renderer);
        if (!m_renderer) {
            exitGPUConfiguration();
            return {ErrorCode::NotSupported, "TheForge: no GPU/driver supports this graphics API"};
        }
        m_gpuConfigured = true;
        setupGPUConfigurationPlatformParameters(m_renderer, settings.pExtendedSettings);

        QueueDesc queueDesc = {};
        queueDesc.mType = QUEUE_TYPE_GRAPHICS;
        initQueue(m_renderer, &queueDesc, &m_queue);

        GpuCmdRingDesc ringDesc = {};
        ringDesc.pQueue = m_queue;
        ringDesc.mPoolCount = kFramesInFlight;
        ringDesc.mCmdPerPoolCount = 1;
        ringDesc.mAddSyncPrimitives = true;
        initGpuCmdRing(m_renderer, &ringDesc, &m_cmdRing);
        initSemaphore(m_renderer, &m_imageAcquired);

        initResourceLoaderInterface(m_renderer);
        RootSignatureDesc rootDesc = {};
        INIT_RS_DESC(rootDesc, "default.rootsig", "compute.rootsig");
        initRootSignature(m_renderer, &rootDesc);
        DescriptorSetDesc materialSetDesc = SRT_SET_DESC(WaspSrt, PerBatch, kMaxMaterialSets, 0);
        addDescriptorSet(m_renderer, &materialSetDesc, &m_materialSet);
        if (!m_materialSet) return {ErrorCode::Internal, "TheForge: material descriptor set creation failed"};
        DescriptorSetDesc samplerSetDesc = SRT_SET_DESC(WaspSrt, Persistent, kSamplerKeys, 0);
        addDescriptorSet(m_renderer, &samplerSetDesc, &m_samplerSet);
        if (!m_samplerSet) return {ErrorCode::Internal, "TheForge: sampler descriptor set creation failed"};

        ShaderLoadDesc shaderDesc = {};
        shaderDesc.mVert.pFileName = "wasp_mesh.vert";
        shaderDesc.mFrag.pFileName = "wasp_mesh.frag";
        addShader(m_renderer, &shaderDesc, &m_meshShader);
        shaderDesc.mFrag.pFileName = "wasp_mesh_oit.frag";
        addShader(m_renderer, &shaderDesc, &m_oitShader);
        shaderDesc.mVert.pFileName = "wasp_fullscreen.vert";
        shaderDesc.mFrag.pFileName = "wasp_oit_composite.frag";
        addShader(m_renderer, &shaderDesc, &m_compositeShader);
        if (!m_meshShader || !m_oitShader || !m_compositeShader)
            return {ErrorCode::NotFound, "TheForge: engine shaders not found (CompiledShaders/ next to Wasp3D)"};

        // Texture formats this GPU samples (both variants where sRGB exists):
        // loading transcodes Basis textures to these and decodes others.
        u32 textureFormats = 0;
        for (u32 f = 0; f < u32(TextureFormat::Ktx2Encoded); ++f) {
            const TinyImageFormat linear = GpuFormat(TextureFormat(f), false), srgb = GpuFormat(TextureFormat(f), true);
            if ((m_renderer->pGpu->mFormatCaps[linear] & FORMAT_CAP_READ) && (m_renderer->pGpu->mFormatCaps[srgb] & FORMAT_CAP_READ))
                textureFormats |= TextureFormatBit(TextureFormat(f));
        }
        m_engine->Resources().SetGpuTextureFormats(textureFormats);

        BufferLoadDesc constantsDesc = {};
        constantsDesc.mDesc.mDescriptors = DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        constantsDesc.mDesc.mMemoryUsage = RESOURCE_MEMORY_USAGE_CPU_TO_GPU;
        // No whole-buffer view: it would exceed the 64 KiB constant buffer limit; sets bind 256-byte ranges.
        constantsDesc.mDesc.mFlags = BUFFER_CREATION_FLAG_PERSISTENT_MAP_BIT | BUFFER_CREATION_FLAG_NO_DESCRIPTOR_VIEW_CREATION;
        constantsDesc.mDesc.mSize = u64(kMaxMaterialSets) * kMaterialSlotSize;
        constantsDesc.mDesc.pName = "WaspMaterialConstants";
        constantsDesc.ppBuffer = &m_materialConstants;
        addResource(&constantsDesc, nullptr);

        // Meshes upload on first use (UploadMesh), from the engine's ResourceManager.
        BufferLoadDesc instanceDesc = {};
        instanceDesc.mDesc.mDescriptors = DESCRIPTOR_TYPE_VERTEX_BUFFER;
        instanceDesc.mDesc.mMemoryUsage = RESOURCE_MEMORY_USAGE_CPU_TO_GPU;
        instanceDesc.mDesc.mFlags = BUFFER_CREATION_FLAG_PERSISTENT_MAP_BIT;
        instanceDesc.mDesc.mSize = u64(kMaxInstancesPerFrame) * sizeof(Instance);
        instanceDesc.mDesc.pName = "WaspInstances";
        for (Buffer*& buffer : m_instanceBuffers) {
            instanceDesc.ppBuffer = &buffer;
            addResource(&instanceDesc, nullptr);
        }
        waitForAllResourceLoads();

        WASP_LOG_INFO("render backend: %s, GPU '%s'", Name(), m_renderer->pGpu->mGpuVendorPreset.mGpuName);
        return Result::Ok();
    }

    void ShutdownDevice() {
        if (!m_renderer) {
            if (m_gpuConfigured) exitGPUConfiguration();
            m_gpuConfigured = false;
            return;
        }
        waitQueueIdle(m_queue);
        RemoveSurfaceResources();
        for (Buffer* buffer : m_instanceBuffers)
            if (buffer) removeResource(buffer);
        for (GpuMesh& mesh : m_meshes) ReleaseMesh(mesh);
        for (RetiredMesh& retired : m_retired) ReleaseMesh(retired.mesh);
        for (auto& variant : m_textures)
            for (GpuTexture& texture : variant)
                if (texture.texture) removeResource(texture.texture);
        for (Sampler*& sampler : m_samplers)
            if (sampler) removeSampler(m_renderer, sampler);
        m_samplers = {};
        if (m_materialSet) removeDescriptorSet(m_renderer, m_materialSet);
        if (m_samplerSet) removeDescriptorSet(m_renderer, m_samplerSet);
        m_samplerSet = nullptr;
        if (m_materialConstants) removeResource(m_materialConstants);
        m_materialConstants = nullptr;
        for (Shader** shader : {&m_meshShader, &m_oitShader, &m_compositeShader}) {
            if (*shader) removeShader(m_renderer, *shader);
            *shader = nullptr;
        }
        exitRootSignature(m_renderer);
        exitResourceLoaderInterface(m_renderer);
        exitSemaphore(m_renderer, m_imageAcquired);
        exitGpuCmdRing(m_renderer, &m_cmdRing);
        exitQueue(m_renderer, m_queue);
        exitRenderer(m_renderer);
        exitGPUConfiguration();
        m_renderer = nullptr;
        m_gpuConfigured = false;
        m_queue = nullptr;
        m_imageAcquired = nullptr;
        m_cmdRing = {};
        m_meshes.clear(); // re-uploaded on demand after device recovery
        m_retired.clear();
        for (auto& variant : m_textures) variant.clear();
        m_materialSet = nullptr;
        m_materialSetIndex.clear();
        m_materialSetCount = 0;
        m_instanceBuffers = {};
        m_frameIndex = 0;
    }

    // Tears the device down and creates it again, then the surface resources.
    // TheForge's own app framework does the same (Exit + Init) on device loss.
    Result RecoverDevice() {
        WASP_LOG_WARNING("TheForge: GPU device lost or reset requested; recreating the renderer");
        ShutdownDevice();
        if (Result r = InitDevice(); !r.IsOk()) return r;
        if (m_hasSurface && m_width > 0 && m_height > 0) return AddSurfaceResources();
        return Result::Ok();
    }

    // GPU copy of one ResourceManager mesh; slot index == MeshHandle::index.
    struct GpuMesh {
        Buffer* vertexBuffer = nullptr;
        Buffer* indexBuffer = nullptr;
        u32 indexCount = 0;
        MeshHandle handle;  // what was uploaded
        u32 revision = 0;   // ResourceManager revision uploaded
    };
    // Replaced or unloaded meshes wait until no frame in flight can use them.
    struct RetiredMesh {
        GpuMesh mesh;
        u64 safeAfterFrame = 0;
    };

    static void ReleaseMesh(GpuMesh& mesh) {
        if (mesh.vertexBuffer) removeResource(mesh.vertexBuffer);
        if (mesh.indexBuffer) removeResource(mesh.indexBuffer);
        mesh = {};
    }

    void Retire(GpuMesh& mesh) {
        if (mesh.vertexBuffer || mesh.indexBuffer) m_retired.push_back({mesh, m_stats.frameIndex + kFramesInFlight + 1});
        mesh = {};
    }

    void ReleaseRetired(u64 frame) {
        std::erase_if(m_retired, [&](RetiredMesh& r) {
            if (r.safeAfterFrame > frame) return false;
            ReleaseMesh(r.mesh);
            return true;
        });
    }

    // Returns the GPU slot for a live mesh, uploading it (again) if needed; -1 if unusable.
    i64 UploadMesh(MeshHandle handle, bool& uploaded) {
        const ResourceManager& resources = m_engine->Resources();
        const MeshAsset* asset = resources.Get(handle);
        if (!asset || asset->indices.empty() || !m_renderer) return -1;
        if (handle.index >= m_meshes.size()) m_meshes.resize(handle.index + 1);
        GpuMesh& gpu = m_meshes[handle.index];
        const u32 revision = resources.Revision(handle);
        if (gpu.handle == handle && gpu.revision == revision && gpu.vertexBuffer) return handle.index;
        Retire(gpu); // older revision, or a slot reused after an unload
        AddStaticBuffer(asset->vertices.data(), asset->vertices.size() * sizeof(MeshVertex), DESCRIPTOR_TYPE_VERTEX_BUFFER, &gpu.vertexBuffer);
        AddStaticBuffer(asset->indices.data(), asset->indices.size() * sizeof(u32), DESCRIPTOR_TYPE_INDEX_BUFFER, &gpu.indexBuffer);
        gpu.indexCount = u32(asset->indices.size());
        gpu.handle = handle;
        gpu.revision = revision;
        uploaded = true;
        return handle.index;
    }

    // GPU copy of one ResourceManager texture, per color space: color maps use
    // the texture's own (sRGB unless the file says otherwise), data maps
    // (normals, metallic-roughness, occlusion) are always read as linear.
    struct GpuTexture {
        Texture* texture = nullptr;
        TextureHandle handle;
        u32 revision = 0;
    };

    // Returns the GPU texture for a ready texture, uploading it if needed; null if unusable.
    Texture* UploadTexture(TextureHandle handle, bool colorMap, bool& uploaded) {
        const ResourceManager& resources = m_engine->Resources();
        const TextureAsset* asset = resources.Get(handle);
        if (!asset || asset->mips.empty() || !m_renderer) return nullptr;
        const TinyImageFormat format = GpuFormat(asset->format, colorMap && asset->srgb);
        if (format == TinyImageFormat_UNDEFINED || !(m_renderer->pGpu->mFormatCaps[format] & FORMAT_CAP_READ)) {
            // Only textures loaded before the renderer reported its formats can get here.
            if (!m_warnedTextureFormat)
                WASP_LOG_WARNING("TheForge backend: this GPU cannot sample %s textures; they use the default map", TextureFormatName(asset->format));
            m_warnedTextureFormat = true;
            return nullptr;
        }
        if (handle.index >= kMaxTextures) {
            if (!m_warnedTextureLimit) WASP_LOG_WARNING("TheForge backend: more than %u textures in use; extra ones use the default map", kMaxTextures);
            m_warnedTextureLimit = true;
            return nullptr;
        }
        const bool srgb = colorMap && asset->srgb;
        std::vector<GpuTexture>& variant = m_textures[srgb ? 1 : 0];
        if (handle.index >= variant.size()) variant.resize(handle.index + 1);
        GpuTexture& gpu = variant[handle.index];
        const u32 revision = resources.Revision(handle);
        if (gpu.handle == handle && gpu.revision == revision && gpu.texture) return gpu.texture;
        if (gpu.texture) {
            // Replaced (reload) or slot reused: material sets that point at it may
            // be in use by frames in flight. Rare (hot reload, unload), so wait
            // instead of keeping more sets, and rebuild the material sets.
            waitQueueIdle(m_queue);
            removeResource(gpu.texture);
            gpu = {};
            m_flushMaterialSets = true;
        }

        // TheForge 1.63 uploads textures below 4x4 incorrectly on D3D12 (a 1x1 white
        // sampled as black). Widen them by pixel replication; sampling is unchanged.
        const TextureAsset* source = asset;
        TextureAsset widened;
        if (asset->format == TextureFormat::RGBA8 && (asset->width < 4 || asset->height < 4)) {
            widened.width = std::max(4u, asset->width);
            widened.height = std::max(4u, asset->height);
            widened.srgb = srgb;
            std::vector<u8> pixels(usize(widened.width) * widened.height * 4);
            for (u32 y = 0; y < widened.height; ++y)
                for (u32 x = 0; x < widened.width; ++x) {
                    const u32 sx = x * asset->width / widened.width, sy = y * asset->height / widened.height;
                    std::memcpy(&pixels[(usize(y) * widened.width + x) * 4], &asset->mips[0][(usize(sy) * asset->width + sx) * 4], 4);
                }
            widened.mips.push_back(std::move(pixels));
            source = &widened;
        }

        TextureDesc desc = {};
        desc.mArraySize = 1;
        desc.mDepth = 1;
        desc.mDescriptors = DESCRIPTOR_TYPE_TEXTURE;
        desc.mFormat = format;
        desc.mWidth = source->width;
        desc.mHeight = source->height;
        desc.mMipLevels = u32(source->mips.size());
        desc.mSampleCount = SAMPLE_COUNT_1;
        desc.mStartState = RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        desc.pName = "WaspTexture";
        TextureLoadDesc load = {};
        load.pDesc = &desc;
        load.ppTexture = &gpu.texture;
        SyncToken token = {};
        addResource(&load, &token);
        waitForToken(&token);
        if (!gpu.texture) return nullptr;

        TextureUpdateDesc update = {};
        update.pTexture = gpu.texture;
        update.mMipLevels = u32(source->mips.size());
        update.mLayerCount = 1;
        update.mCurrentState = RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        beginUpdateResource(&update);
        for (u32 mip = 0; mip < source->mips.size(); ++mip) {
            const TextureSubresourceUpdate sub = update.getSubresourceUpdateDesc(mip, 0);
            const u8* src = source->mips[mip].data();
            // Rows of pixels, or of 4x4 blocks; the asset's are tightly packed.
            for (u32 row = 0; row < sub.mRowCount; ++row)
                std::memcpy(sub.pMappedData + usize(row) * sub.mDstRowStride, src + usize(row) * sub.mSrcRowStride, sub.mSrcRowStride);
        }
        endUpdateResource(&update);
        gpu.handle = handle;
        gpu.revision = revision;
        uploaded = true;
        return gpu.texture;
    }

    // The sampler set index for these settings, creating the sampler on first use; ~0u on failure.
    u32 SamplerFor(const SamplerSettings& settings) {
        const u32 key = SamplerKey(settings);
        Sampler*& sampler = m_samplers[key];
        if (sampler) return key;
        auto address = [](TextureWrap w) {
            return w == TextureWrap::Clamp ? ADDRESS_MODE_CLAMP_TO_EDGE : w == TextureWrap::Mirror ? ADDRESS_MODE_MIRROR : ADDRESS_MODE_REPEAT;
        };
        SamplerDesc desc = {};
        desc.mMinFilter = settings.minFilter == TextureFilter::Nearest ? FILTER_NEAREST : FILTER_LINEAR;
        desc.mMagFilter = settings.magFilter == TextureFilter::Nearest ? FILTER_NEAREST : FILTER_LINEAR;
        desc.mMipMapMode = settings.mipFilter == TextureFilter::Nearest ? MIPMAP_MODE_NEAREST : MIPMAP_MODE_LINEAR;
        desc.mAddressU = address(settings.wrapU);
        desc.mAddressV = address(settings.wrapV);
        desc.mAddressW = ADDRESS_MODE_REPEAT;
        const bool smooth = desc.mMinFilter == FILTER_LINEAR && desc.mMagFilter == FILTER_LINEAR && desc.mMipMapMode == MIPMAP_MODE_LINEAR;
        desc.mMaxAnisotropy = smooth ? 8.f : 0.f;
        desc.mCompareFunc = CMP_NEVER;
        bool uploaded = false;
        Texture* pad = UploadTexture(m_engine->Resources().Request<TextureAsset>("builtin:white"), true, uploaded);
        if (uploaded) waitForAllResourceLoads();
        if (!pad) return ~0u;
        addSampler(m_renderer, &desc, &sampler);
        if (!sampler) return ~0u;
        DescriptorData params[2] = {};
        params[0].mIndex = SRT_RES_IDX(WaspSrt, Persistent, gSamplerSetPad);
        params[0].ppTextures = &pad;
        params[1].mIndex = SRT_RES_IDX(WaspSrt, Persistent, gMaterialSampler);
        params[1].ppSamplers = &sampler;
        updateDescriptorSet(m_renderer, key, m_samplerSet, 2, params);
        return key;
    }

    // A material set's contents: five GPU textures and the constants (the sampler is bound separately).
    struct MaterialKey {
        Texture* maps[kMapCount] = {};
        MaterialConstants constants{};
        friend bool operator==(const MaterialKey&, const MaterialKey&) = default;
    };
    struct MaterialKeyHash {
        usize operator()(const MaterialKey& k) const {
            usize h = 1469598103934665603ull;
            for (Texture* t : k.maps) h = (h ^ std::hash<const void*>()(t)) * 1099511628211ull;
            const auto* bytes = reinterpret_cast<const u8*>(&k.constants);
            for (usize i = 0; i < sizeof(k.constants); ++i) h = (h ^ bytes[i]) * 1099511628211ull;
            return h;
        }
    };

    // The descriptor set index for a material, written on first use; ~0u when the cache is full this frame.
    u32 MaterialSetFor(const MaterialKey& key) {
        if (auto it = m_materialSetIndex.find(key); it != m_materialSetIndex.end()) return it->second;
        if (m_materialSetCount == kMaxMaterialSets) return ~0u;
        const u32 index = m_materialSetCount++;
        // A set's constants never change while the set is in use: a set is only
        // reassigned after a flush, which waits for the GPU.
        std::memcpy(static_cast<u8*>(m_materialConstants->pCpuMappedAddress) + usize(index) * kMaterialSlotSize, &key.constants,
                    sizeof(key.constants));
        DescriptorData params[kMapCount + 1] = {};
        static constexpr u32 kSlots[kMapCount] = {
            SRT_RES_IDX(WaspSrt, PerBatch, gBaseTexture), SRT_RES_IDX(WaspSrt, PerBatch, gMetallicRoughnessTexture),
            SRT_RES_IDX(WaspSrt, PerBatch, gNormalTexture), SRT_RES_IDX(WaspSrt, PerBatch, gOcclusionTexture),
            SRT_RES_IDX(WaspSrt, PerBatch, gEmissiveTexture)};
        Texture* maps[kMapCount];
        for (u32 i = 0; i < kMapCount; ++i) {
            maps[i] = key.maps[i];
            params[i].mIndex = kSlots[i] & 0xFFFu; // a 12-bit field; SRT indices are small
            params[i].ppTextures = &maps[i];
        }
        DescriptorDataRange range = {index * kMaterialSlotSize, kMaterialSlotSize, 0};
        params[kMapCount].mIndex = SRT_RES_IDX(WaspSrt, PerBatch, gMaterial);
        params[kMapCount].ppBuffers = &m_materialConstants;
        params[kMapCount].pRanges = &range;
        updateDescriptorSet(m_renderer, index, m_materialSet, kMapCount + 1, params);
        m_materialSetIndex.emplace(key, index);
        return index;
    }

    struct CameraView {
        Mat4 viewProj; // reverse-Z
        Color clearColor;
        i32 priority = 0;
        u32 order = 0; // creation order, keeps sorting stable across frames
        Vec3 eye;      // world position
    };

    struct Batch {
        u32 camera = 0;
        u32 mesh = 0;     // GPU mesh slot
        u32 material = 0; // material descriptor set index
        u32 pipeline = 0; // PipelineKind
        u32 sampler = 0;  // sampler set index
        u32 firstInstance = 0;
        u32 instanceCount = 0;
    };

    void AddStaticBuffer(const void* data, usize size, DescriptorType type, Buffer** out) {
        BufferLoadDesc desc = {};
        desc.mDesc.mDescriptors = type;
        desc.mDesc.mMemoryUsage = RESOURCE_MEMORY_USAGE_GPU_ONLY;
        desc.mDesc.mSize = size;
        desc.pData = data;
        desc.ppBuffer = out;
        addResource(&desc, nullptr);
    }

    Result AddSurfaceResources() {
        SwapChainDesc swapDesc = {};
        swapDesc.mWindowHandle = m_window;
        swapDesc.mPresentQueueCount = 1;
        swapDesc.ppPresentQueues = &m_queue;
        swapDesc.mWidth = m_width;
        swapDesc.mHeight = m_height;
        swapDesc.mImageCount = getRecommendedSwapchainImageCount(m_renderer, &m_window);
        swapDesc.mColorFormat = getSupportedSwapchainFormat(m_renderer, &swapDesc, COLOR_SPACE_SDR_SRGB);
        swapDesc.mColorSpace = COLOR_SPACE_SDR_SRGB;
        swapDesc.mEnableVsync = m_vsync;
        addSwapChain(m_renderer, &swapDesc, &m_swapChain);
        if (!m_swapChain) return {ErrorCode::Internal, "TheForge: swapchain creation failed"};

        RenderTargetDesc depthDesc = {};
        depthDesc.mArraySize = 1;
        depthDesc.mDepth = 1;
        depthDesc.mClearValue.depth = 0.f; // reverse-Z
        depthDesc.mFormat = TinyImageFormat_D32_SFLOAT;
        depthDesc.mStartState = RESOURCE_STATE_DEPTH_WRITE;
        depthDesc.mWidth = m_width;
        depthDesc.mHeight = m_height;
        depthDesc.mSampleCount = SAMPLE_COUNT_1;
        depthDesc.pName = "WaspDepth";
        addRenderTarget(m_renderer, &depthDesc, &m_depth);
        if (!m_depth) return {ErrorCode::Internal, "TheForge: depth buffer creation failed"};

        // Transparency targets: weighted color sum (premultiplied, alpha in w) and revealage.
        RenderTargetDesc oitDesc = {};
        oitDesc.mArraySize = 1;
        oitDesc.mDepth = 1;
        oitDesc.mWidth = m_width;
        oitDesc.mHeight = m_height;
        oitDesc.mSampleCount = SAMPLE_COUNT_1;
        oitDesc.mDescriptors = DESCRIPTOR_TYPE_TEXTURE;
        oitDesc.mStartState = RESOURCE_STATE_SHADER_RESOURCE;
        oitDesc.mFormat = TinyImageFormat_R16G16B16A16_SFLOAT;
        oitDesc.pName = "WaspOitAccum";
        addRenderTarget(m_renderer, &oitDesc, &m_oitAccum);
        oitDesc.mFormat = TinyImageFormat_R8_UNORM;
        oitDesc.mClearValue.r = 1.f;
        oitDesc.pName = "WaspOitReveal";
        addRenderTarget(m_renderer, &oitDesc, &m_oitReveal);
        if (!m_oitAccum || !m_oitReveal) return {ErrorCode::Internal, "TheForge: transparency target creation failed"};
        DescriptorSetDesc frameSetDesc = SRT_SET_DESC(WaspSrt, PerFrame, 1, 0);
        addDescriptorSet(m_renderer, &frameSetDesc, &m_oitSet);
        if (!m_oitSet) return {ErrorCode::Internal, "TheForge: transparency descriptor set creation failed"};
        DescriptorData oitParams[2] = {};
        oitParams[0].mIndex = SRT_RES_IDX(WaspSrt, PerFrame, gOitAccum);
        oitParams[0].ppTextures = &m_oitAccum->pTexture;
        oitParams[1].mIndex = SRT_RES_IDX(WaspSrt, PerFrame, gOitReveal);
        oitParams[1].ppTextures = &m_oitReveal->pTexture;
        updateDescriptorSet(m_renderer, 0, m_oitSet, 2, oitParams);

        return AddPipeline();
    }

    Result AddPipeline() {
        VertexLayout layout = {};
        layout.mBindingCount = 2;
        layout.mBindings[0] = {sizeof(MeshVertex), VERTEX_BINDING_RATE_VERTEX};
        layout.mBindings[1] = {sizeof(Instance), VERTEX_BINDING_RATE_INSTANCE};
        auto attrib = [&](ShaderSemantic semantic, TinyImageFormat format, u32 binding, u32 offset) {
            VertexAttrib& a = layout.mAttribs[layout.mAttribCount];
            a.mSemantic = semantic;
            a.mFormat = format;
            a.mBinding = binding;
            a.mLocation = layout.mAttribCount;
            a.mOffset = offset;
            ++layout.mAttribCount;
        };
        // Same order as VSInput in Mesh.vert.fsl.
        attrib(SEMANTIC_POSITION, TinyImageFormat_R32G32B32_SFLOAT, 0, offsetof(MeshVertex, position));
        attrib(SEMANTIC_NORMAL, TinyImageFormat_R32G32B32_SFLOAT, 0, offsetof(MeshVertex, normal));
        attrib(SEMANTIC_TANGENT, TinyImageFormat_R32G32B32A32_SFLOAT, 0, offsetof(MeshVertex, tangent));
        attrib(SEMANTIC_TEXCOORD8, TinyImageFormat_R32G32_SFLOAT, 0, offsetof(MeshVertex, uv));
        attrib(SEMANTIC_TEXCOORD9, TinyImageFormat_R32G32_SFLOAT, 0, offsetof(MeshVertex, uv1));
        for (u32 i = 0; i < 8; ++i) // TEXCOORD0..7: mvp (4), world (3), color (1)
            attrib(static_cast<ShaderSemantic>(SEMANTIC_TEXCOORD0 + i), TinyImageFormat_R32G32B32A32_SFLOAT, 1, i * 16);
        attrib(SEMANTIC_BITANGENT, TinyImageFormat_R32G32B32A32_SFLOAT, 1, offsetof(Instance, eye));

        for (u32 kind = 0; kind < kPipelineCount; ++kind) {
            const bool blend = kind == kBlend || kind == kBlendTwoSided;
            const bool twoSided = kind == kOpaqueTwoSided || kind == kBlendTwoSided;
            RasterizerStateDesc rasterizer = {};
            rasterizer.mCullMode = twoSided ? CULL_MODE_NONE : CULL_MODE_BACK;
            rasterizer.mFrontFace = FRONT_FACE_CCW;

            DepthStateDesc depthState = {};
            depthState.mDepthTest = true;
            depthState.mDepthWrite = !blend; // transparent surfaces do not hide each other
            depthState.mDepthFunc = CMP_GEQUAL;

            // Transparency: target 0 sums weighted color (ONE, ONE), target 1
            // multiplies revealage by (1 - alpha) (ZERO, ONE_MINUS_SRC_COLOR).
            BlendStateDesc blendState = {};
            blendState.mSrcFactors[0] = BC_ONE;
            blendState.mDstFactors[0] = BC_ONE;
            blendState.mSrcAlphaFactors[0] = BC_ONE;
            blendState.mDstAlphaFactors[0] = BC_ONE;
            blendState.mSrcFactors[1] = BC_ZERO;
            blendState.mDstFactors[1] = BC_ONE_MINUS_SRC_COLOR;
            blendState.mSrcAlphaFactors[1] = BC_ZERO;
            blendState.mDstAlphaFactors[1] = BC_ONE_MINUS_SRC_ALPHA;
            for (u32 t = 0; t < 2; ++t) {
                blendState.mBlendModes[t] = BM_ADD;
                blendState.mBlendAlphaModes[t] = BM_ADD;
                blendState.mColorWriteMasks[t] = COLOR_MASK_ALL;
            }
            blendState.mRenderTargetMask = BLEND_STATE_TARGET_0 | BLEND_STATE_TARGET_1;
            blendState.mIndependentBlend = true;

            TinyImageFormat oitFormats[2] = {m_oitAccum->mFormat, m_oitReveal->mFormat};
            PipelineDesc desc = {};
            desc.mType = PIPELINE_TYPE_GRAPHICS;
            desc.pName = blend ? "WaspMeshTransparent" : "WaspMesh";
            PIPELINE_LAYOUT_DESC(desc, SRT_LAYOUT_DESC(WaspSrt, Persistent), NULL, SRT_LAYOUT_DESC(WaspSrt, PerBatch), NULL);
            GraphicsPipelineDesc& gfx = desc.mGraphicsDesc;
            gfx.mPrimitiveTopo = PRIMITIVE_TOPO_TRI_LIST;
            gfx.mRenderTargetCount = blend ? 2 : 1;
            gfx.pColorFormats = blend ? oitFormats : &m_swapChain->ppRenderTargets[0]->mFormat;
            gfx.mSampleCount = SAMPLE_COUNT_1;
            gfx.mSampleQuality = 0;
            gfx.mDepthStencilFormat = m_depth->mFormat;
            gfx.pDepthState = &depthState;
            gfx.pRasterizerState = &rasterizer;
            gfx.pBlendState = blend ? &blendState : nullptr;
            gfx.pShaderProgram = blend ? m_oitShader : m_meshShader;
            gfx.pVertexLayout = &layout;
            addPipeline(m_renderer, &desc, &m_pipelines[kind]);
            if (!m_pipelines[kind]) return {ErrorCode::Internal, "TheForge: mesh pipeline creation failed"};
        }

        // Composite: average transparent color over the opaque image, weighted by coverage.
        BlendStateDesc over = {};
        over.mSrcFactors[0] = BC_SRC_ALPHA;
        over.mDstFactors[0] = BC_ONE_MINUS_SRC_ALPHA;
        over.mSrcAlphaFactors[0] = BC_ONE;
        over.mDstAlphaFactors[0] = BC_ONE_MINUS_SRC_ALPHA;
        over.mBlendModes[0] = BM_ADD;
        over.mBlendAlphaModes[0] = BM_ADD;
        over.mColorWriteMasks[0] = COLOR_MASK_ALL;
        over.mRenderTargetMask = BLEND_STATE_TARGET_0;
        RasterizerStateDesc noCull = {};
        noCull.mCullMode = CULL_MODE_NONE;
        DepthStateDesc noDepth = {};
        PipelineDesc desc = {};
        desc.mType = PIPELINE_TYPE_GRAPHICS;
        desc.pName = "WaspOitComposite";
        PIPELINE_LAYOUT_DESC(desc, NULL, SRT_LAYOUT_DESC(WaspSrt, PerFrame), NULL, NULL);
        GraphicsPipelineDesc& gfx = desc.mGraphicsDesc;
        gfx.mPrimitiveTopo = PRIMITIVE_TOPO_TRI_LIST;
        gfx.mRenderTargetCount = 1;
        gfx.pColorFormats = &m_swapChain->ppRenderTargets[0]->mFormat;
        gfx.mSampleCount = m_swapChain->ppRenderTargets[0]->mSampleCount;
        gfx.mSampleQuality = m_swapChain->ppRenderTargets[0]->mSampleQuality;
        gfx.mDepthStencilFormat = TinyImageFormat_UNDEFINED;
        gfx.pDepthState = &noDepth;
        gfx.pRasterizerState = &noCull;
        gfx.pBlendState = &over;
        gfx.pShaderProgram = m_compositeShader;
        gfx.pVertexLayout = nullptr;
        addPipeline(m_renderer, &desc, &m_compositePipeline);
        if (!m_compositePipeline) return {ErrorCode::Internal, "TheForge: composite pipeline creation failed"};
        return Result::Ok();
    }

    void RemoveSurfaceResources() {
        for (Pipeline*& pipeline : m_pipelines) {
            if (pipeline) removePipeline(m_renderer, pipeline);
            pipeline = nullptr;
        }
        if (m_compositePipeline) removePipeline(m_renderer, m_compositePipeline);
        if (m_oitSet) removeDescriptorSet(m_renderer, m_oitSet);
        if (m_oitAccum) removeRenderTarget(m_renderer, m_oitAccum);
        if (m_oitReveal) removeRenderTarget(m_renderer, m_oitReveal);
        m_compositePipeline = nullptr;
        m_oitSet = nullptr;
        m_oitAccum = m_oitReveal = nullptr;
        if (m_depth) removeRenderTarget(m_renderer, m_depth);
        if (m_swapChain) removeSwapChain(m_renderer, m_swapChain);
        m_depth = nullptr;
        m_swapChain = nullptr;
    }

    // Walks the typed pools once: cameras, meshes per GPU mesh slot, GUI counts.
    void CollectFrame(std::span<Scene* const> scenes, RenderStats& stats) {
        const TypeRegistry& types = m_engine->Types();
        const TypeInfo* cameraType = types.Find(Camera::kTypeName);
        const TypeInfo* meshType = types.Find(MeshObject::kTypeName);
        const f32 aspect = m_height ? f32(m_width) / f32(m_height) : 1.f;

        m_cameras.clear();
        for (Bucket& bucket : m_buckets) bucket.instances.clear();
        m_bucketCount = 0;
        m_bucketIndex.clear();
        ReleaseRetired(stats.frameIndex);
        ResourceManager& resources = m_engine->Resources();
        bool uploaded = false;
        for (Scene* scene : scenes) {
            scene->ForEachOfType(*cameraType, [&](ObjectId id, void*) {
                const ObjectRecord* record = scene->Record(id);
                if (!record->active) return;
                ++stats.cameras;
                const Camera camera(scene, id);
                Mat4 view;
                if (!Inverse(record->world, view)) return;
                m_cameras.push_back({ReverseZ(camera.Projection(aspect)) * view, camera.Native().clearColor, camera.Native().priority,
                                     u32(m_cameras.size()), Vec3{record->world.m[12], record->world.m[13], record->world.m[14]}});
            });
            scene->ForEachOfType(*meshType, [&](ObjectId id, void* data) {
                const ObjectRecord* record = scene->Record(id);
                const auto* mesh = static_cast<const MeshObjectData*>(data);
                if (!record->active || !mesh->visible) return;
                ++stats.visibleMeshes;
                // Loading or failed meshes draw nothing (failures were logged once).
                ResolvedMesh resolved;
                if (!ResolveMeshObject(resources, *mesh, resolved)) return;
                const i64 meshSlot = UploadMesh(resolved.mesh, uploaded);
                if (meshSlot < 0) return;
                MaterialKey key;
                key.constants = MakeConstants(resolved.params);
                for (u32 i = 0; i < kMapCount; ++i) {
                    key.maps[i] = UploadTexture(resolved.maps[i], IsColorMap(i), uploaded);
                    if (!key.maps[i]) // over the texture limit: the default map
                        key.maps[i] = UploadTexture(resources.Request<TextureAsset>(i == kMapNormal ? "builtin:normal" : "builtin:white"),
                                                    IsColorMap(i), uploaded);
                    if (!key.maps[i]) return;
                }
                const u32 sampler = SamplerFor(resolved.params.sampler);
                if (sampler == ~0u) return;
                const MaterialAsset& m = resolved.params;
                const u32 pipeline = (m.alphaMode == AlphaMode::Blend ? kBlend : kOpaque) + (m.doubleSided ? 1u : 0u);
                BucketFor(u32(meshSlot), key, pipeline, sampler).instances.push_back({record->world, resolved.color});
            });
            for (u32 i = 0; i < types.Count(); ++i) {
                const TypeInfo& type = *types.At(i);
                if (type.IsAbstract() || !HasCapabilities(type.Caps(), Capability::Gui)) continue;
                scene->ForEachOfType(type, [&](ObjectId, void*) { ++stats.guiElements; });
            }
        }
        // New uploads read CPU data the ResourceManager may replace on Reload: finish them now.
        if (uploaded) waitForAllResourceLoads();
        // Material sets: rebuilt after a texture was replaced (the GPU is idle
        // then), or when there would be more than fit (wait for the GPU first).
        if (m_flushMaterialSets || m_materialSetCount + m_bucketCount > kMaxMaterialSets) {
            if (!m_flushMaterialSets) waitQueueIdle(m_queue);
            m_materialSetIndex.clear();
            m_materialSetCount = 0;
            m_flushMaterialSets = false;
        }
        bool warned = false;
        for (u32 b = 0; b < m_bucketCount; ++b) {
            m_buckets[b].set = MaterialSetFor(m_buckets[b].key);
            if (m_buckets[b].set == ~0u && !warned) {
                WASP_LOG_WARNING("TheForge backend: more than %u materials in one frame; the rest are skipped", kMaxMaterialSets);
                warned = true;
            }
        }
        std::stable_sort(m_cameras.begin(), m_cameras.end(), [](const CameraView& a, const CameraView& b) {
            return a.priority != b.priority ? a.priority < b.priority : a.order < b.order;
        });
    }

    // Writes per-instance data for every (camera, mesh) pair into this
    // frame's instance stream and returns the draws, per camera: opaque
    // buckets first, then transparent ones (order-independent, so unsorted).
    void BuildBatches(Instance* out) {
        m_batches.clear();
        u32 written = 0;
        bool warned = false;
        for (u32 c = 0; c < m_cameras.size(); ++c) {
            for (int transparent = 0; transparent < 2; ++transparent) {
                for (u32 p = 0; p < m_bucketCount; ++p) {
                    const Bucket& bucket = m_buckets[p];
                    const bool blend = bucket.pipeline == kBlend || bucket.pipeline == kBlendTwoSided;
                    if (bucket.set == ~0u || blend != (transparent == 1)) continue;
                    Batch batch{c, bucket.mesh, bucket.set, bucket.pipeline, bucket.sampler, written, 0};
                    for (const MeshInstance& mesh : bucket.instances) {
                        if (written == kMaxInstancesPerFrame) {
                            if (!warned) WASP_LOG_WARNING("TheForge backend: more than %u mesh instances this frame; rest skipped", kMaxInstancesPerFrame);
                            warned = true;
                            break;
                        }
                        Instance& inst = out[written++];
                        const Mat4 mvp = m_cameras[c].viewProj * mesh.world;
                        std::memcpy(inst.mvp, mvp.m, sizeof(inst.mvp));
                        for (int col = 0; col < 3; ++col) {
                            for (int row = 0; row < 3; ++row) inst.world[col * 4 + row] = mesh.world.m[col * 4 + row];
                            inst.world[col * 4 + 3] = mesh.world.m[12 + col];
                        }
                        inst.color[0] = mesh.color.r, inst.color[1] = mesh.color.g, inst.color[2] = mesh.color.b, inst.color[3] = mesh.color.a;
                        const Vec3& eye = m_cameras[c].eye;
                        inst.eye[0] = eye.x, inst.eye[1] = eye.y, inst.eye[2] = eye.z, inst.eye[3] = 1.f;
                        ++batch.instanceCount;
                    }
                    if (batch.instanceCount) m_batches.push_back(batch);
                }
            }
        }
    }

    void DrawBatch(Cmd* cmd, const Batch& b, Buffer* instances, u32& boundPipeline, u32& boundMaterial, u32& boundSampler, RenderStats& stats) {
        if (b.pipeline != boundPipeline) {
            cmdBindPipeline(cmd, m_pipelines[b.pipeline]);
            boundPipeline = b.pipeline;
            boundMaterial = boundSampler = ~0u; // rebind the sets with the new pipeline
        }
        if (b.sampler != boundSampler) {
            cmdBindDescriptorSet(cmd, b.sampler, m_samplerSet);
            boundSampler = b.sampler;
        }
        if (b.material != boundMaterial) {
            cmdBindDescriptorSet(cmd, b.material, m_materialSet);
            boundMaterial = b.material;
        }
        const GpuMesh& mesh = m_meshes[b.mesh];
        Buffer* streams[2] = {mesh.vertexBuffer, instances};
        const u32 strides[2] = {sizeof(MeshVertex), sizeof(Instance)};
        const u64 offsets[2] = {0, u64(b.firstInstance) * sizeof(Instance)};
        cmdBindVertexBuffer(cmd, 2, streams, strides, offsets);
        cmdBindIndexBuffer(cmd, mesh.indexBuffer, INDEX_TYPE_UINT32, 0);
        cmdDrawIndexedInstanced(cmd, mesh.indexCount, 0, b.instanceCount, 0, 0);
        ++stats.drawCalls;
    }

    void Draw(RenderStats& stats) {
        u32 imageIndex = ~0u;
        acquireNextImage(m_renderer, m_swapChain, m_imageAcquired, nullptr, &imageIndex);
        if (imageIndex == ~0u) return; // surface lost or out of date; the host will resize

        RenderTarget* target = m_swapChain->ppRenderTargets[imageIndex];
        GpuCmdRingElement elem = getNextGpuCmdRingElement(&m_cmdRing, true, 1);
        FenceStatus fenceStatus;
        getFenceStatus(m_renderer, elem.pFence, &fenceStatus);
        if (fenceStatus == FENCE_STATUS_INCOMPLETE) waitForFences(m_renderer, 1, &elem.pFence);

        // The fence above guarantees the GPU is done with this frame's instance stream.
        Buffer* instances = m_instanceBuffers[m_frameIndex];
        BuildBatches(static_cast<Instance*>(instances->pCpuMappedAddress));

        resetCmdPool(m_renderer, elem.pCmdPool);
        Cmd* cmd = elem.pCmds[0];
        beginCmd(cmd);

        RenderTargetBarrier barrier = Transition(target, RESOURCE_STATE_PRESENT, RESOURCE_STATE_RENDER_TARGET);
        cmdResourceBarrier(cmd, 0, nullptr, 0, nullptr, 1, &barrier);

        // One pass per camera (priority order). The first clears color; every pass clears depth.
        const u32 passes = std::max<u32>(1, u32(m_cameras.size()));
        usize batch = 0;
        for (u32 pass = 0; pass < passes; ++pass) {
            const Color clear = m_cameras.empty() ? Color{0.f, 0.f, 0.f, 1.f} : m_cameras[pass].clearColor;
            BindRenderTargetsDesc bind = {};
            bind.mRenderTargetCount = 1;
            bind.mRenderTargets[0].pRenderTarget = target;
            bind.mRenderTargets[0].mLoadAction = pass == 0 ? LOAD_ACTION_CLEAR : LOAD_ACTION_LOAD;
            bind.mRenderTargets[0].mOverrideClearValue = 1;
            bind.mRenderTargets[0].mClearValue.r = clear.r;
            bind.mRenderTargets[0].mClearValue.g = clear.g;
            bind.mRenderTargets[0].mClearValue.b = clear.b;
            bind.mRenderTargets[0].mClearValue.a = clear.a;
            bind.mDepthStencil.pDepthStencil = m_depth;
            bind.mDepthStencil.mLoadAction = LOAD_ACTION_CLEAR;
            cmdBindRenderTargets(cmd, &bind);
            cmdSetViewport(cmd, 0.f, 0.f, f32(target->mWidth), f32(target->mHeight), 0.f, 1.f);
            cmdSetScissor(cmd, 0, 0, target->mWidth, target->mHeight);

            u32 boundPipeline = ~0u, boundMaterial = ~0u, boundSampler = ~0u;
            auto isBlend = [&](usize i) { return m_batches[i].pipeline == kBlend || m_batches[i].pipeline == kBlendTwoSided; };
            for (; batch < m_batches.size() && m_batches[batch].camera == pass && !isBlend(batch); ++batch)
                DrawBatch(cmd, m_batches[batch], instances, boundPipeline, boundMaterial, boundSampler, stats);
            cmdBindRenderTargets(cmd, nullptr);
            if (batch == m_batches.size() || m_batches[batch].camera != pass) continue;

            // Transparent surfaces: accumulate into the OIT targets, depth-tested against the opaque depth.
            RenderTargetBarrier toTarget[2] = {Transition(m_oitAccum, RESOURCE_STATE_SHADER_RESOURCE, RESOURCE_STATE_RENDER_TARGET),
                                               Transition(m_oitReveal, RESOURCE_STATE_SHADER_RESOURCE, RESOURCE_STATE_RENDER_TARGET)};
            cmdResourceBarrier(cmd, 0, nullptr, 0, nullptr, 2, toTarget);
            BindRenderTargetsDesc oit = {};
            oit.mRenderTargetCount = 2;
            oit.mRenderTargets[0].pRenderTarget = m_oitAccum;
            oit.mRenderTargets[0].mLoadAction = LOAD_ACTION_CLEAR;
            oit.mRenderTargets[0].mOverrideClearValue = 1;
            oit.mRenderTargets[1].pRenderTarget = m_oitReveal;
            oit.mRenderTargets[1].mLoadAction = LOAD_ACTION_CLEAR;
            oit.mRenderTargets[1].mOverrideClearValue = 1;
            oit.mRenderTargets[1].mClearValue.r = 1.f;
            oit.mDepthStencil.pDepthStencil = m_depth;
            oit.mDepthStencil.mLoadAction = LOAD_ACTION_LOAD;
            cmdBindRenderTargets(cmd, &oit);
            cmdSetViewport(cmd, 0.f, 0.f, f32(target->mWidth), f32(target->mHeight), 0.f, 1.f);
            cmdSetScissor(cmd, 0, 0, target->mWidth, target->mHeight);
            boundPipeline = boundMaterial = boundSampler = ~0u;
            for (; batch < m_batches.size() && m_batches[batch].camera == pass; ++batch)
                DrawBatch(cmd, m_batches[batch], instances, boundPipeline, boundMaterial, boundSampler, stats);
            cmdBindRenderTargets(cmd, nullptr);
            RenderTargetBarrier toRead[2] = {Transition(m_oitAccum, RESOURCE_STATE_RENDER_TARGET, RESOURCE_STATE_SHADER_RESOURCE),
                                             Transition(m_oitReveal, RESOURCE_STATE_RENDER_TARGET, RESOURCE_STATE_SHADER_RESOURCE)};
            cmdResourceBarrier(cmd, 0, nullptr, 0, nullptr, 2, toRead);

            // Composite over the opaque image.
            BindRenderTargetsDesc over = {};
            over.mRenderTargetCount = 1;
            over.mRenderTargets[0].pRenderTarget = target;
            over.mRenderTargets[0].mLoadAction = LOAD_ACTION_LOAD;
            cmdBindRenderTargets(cmd, &over);
            cmdSetViewport(cmd, 0.f, 0.f, f32(target->mWidth), f32(target->mHeight), 0.f, 1.f);
            cmdSetScissor(cmd, 0, 0, target->mWidth, target->mHeight);
            cmdBindPipeline(cmd, m_compositePipeline);
            cmdBindDescriptorSet(cmd, 0, m_oitSet);
            cmdDraw(cmd, 3, 0);
            ++stats.drawCalls;
            cmdBindRenderTargets(cmd, nullptr);
        }

        barrier = Transition(target, RESOURCE_STATE_RENDER_TARGET, RESOURCE_STATE_PRESENT);
        cmdResourceBarrier(cmd, 0, nullptr, 0, nullptr, 1, &barrier);
        endCmd(cmd);

        FlushResourceUpdateDesc flush = {};
        flushResourceUpdates(&flush);
        Semaphore* waits[2] = {flush.pOutSubmittedSemaphore, m_imageAcquired};

        QueueSubmitDesc submit = {};
        submit.mCmdCount = 1;
        submit.ppCmds = &cmd;
        submit.mWaitSemaphoreCount = 2;
        submit.ppWaitSemaphores = waits;
        submit.mSignalSemaphoreCount = 1;
        submit.ppSignalSemaphores = &elem.pSemaphore;
        submit.pSignalFence = elem.pFence;
        queueSubmit(m_queue, &submit);

        QueuePresentDesc present = {};
        present.mIndex = static_cast<u8>(imageIndex);
        present.mWaitSemaphoreCount = 1;
        present.ppWaitSemaphores = &elem.pSemaphore;
        present.pSwapChain = m_swapChain;
        present.mSubmitDone = true;
        queuePresent(m_queue, &present);

        stats.presented = true;
        m_frameIndex = (m_frameIndex + 1) % kFramesInFlight;
    }

    struct MeshInstance {
        Mat4 world;
        Color color;
    };

    Engine* m_engine = nullptr;
    bool m_forgeAcquired = false;
    u64 m_simulateDeviceLostAt = 0; // debug builds only, see Initialize
    bool m_gpuConfigured = false;
    Renderer* m_renderer = nullptr;
    Queue* m_queue = nullptr;
    GpuCmdRing m_cmdRing = {};
    Semaphore* m_imageAcquired = nullptr;
    Shader* m_meshShader = nullptr;
    Shader* m_oitShader = nullptr;       // mesh vertex + transparency fragment
    Shader* m_compositeShader = nullptr; // fullscreen + OIT resolve
    Buffer* m_materialConstants = nullptr; // kMaxMaterialSets slots, persistently mapped
    std::vector<GpuMesh> m_meshes;       // indexed by MeshHandle::index
    std::vector<RetiredMesh> m_retired;
    std::array<std::vector<GpuTexture>, 2> m_textures; // [linear, sRGB], indexed by TextureHandle::index
    bool m_warnedTextureLimit = false;
    bool m_warnedTextureFormat = false;
    std::array<Sampler*, kSamplerKeys> m_samplers{};
    DescriptorSet* m_materialSet = nullptr; // kMaxMaterialSets PerBatch sets
    DescriptorSet* m_samplerSet = nullptr;  // kSamplerKeys Persistent sets, one sampler each
    std::unordered_map<MaterialKey, u32, MaterialKeyHash> m_materialSetIndex;
    u32 m_materialSetCount = 0;
    bool m_flushMaterialSets = false;
    std::array<Buffer*, kFramesInFlight> m_instanceBuffers{};
    u32 m_frameIndex = 0;

    // surface
    WindowHandle m_window = {};
    bool m_hasSurface = false;
    bool m_vsync = true;
    u32 m_width = 0;
    u32 m_height = 0;
    SwapChain* m_swapChain = nullptr;
    RenderTarget* m_depth = nullptr;
    RenderTarget* m_oitAccum = nullptr;
    RenderTarget* m_oitReveal = nullptr;
    DescriptorSet* m_oitSet = nullptr; // PerFrame: the two OIT targets
    Pipeline* m_compositePipeline = nullptr;
    std::array<Pipeline*, kPipelineCount> m_pipelines{};

    // per-frame scratch, kept to avoid reallocations
    std::vector<CameraView> m_cameras;
    // (mesh, material, pipeline) buckets for this frame; vectors keep their capacity across frames.
    struct Bucket {
        u32 mesh = 0;
        MaterialKey key;
        u32 pipeline = 0;
        u32 sampler = 0;
        u32 set = 0; // material descriptor set, assigned after collection
        std::vector<MeshInstance> instances;
    };
    struct BucketKey {
        u32 mesh;
        u32 pipeline;
        u32 sampler;
        MaterialKey material;
        friend bool operator==(const BucketKey&, const BucketKey&) = default;
    };
    struct BucketKeyHash {
        usize operator()(const BucketKey& k) const { return MaterialKeyHash()(k.material) ^ (usize(k.mesh) << 11) ^ (usize(k.sampler) << 2) ^ usize(k.pipeline); }
    };
    Bucket& BucketFor(u32 mesh, const MaterialKey& material, u32 pipeline, u32 sampler) {
        auto [it, added] = m_bucketIndex.emplace(BucketKey{mesh, pipeline, sampler, material}, m_bucketCount);
        if (added) {
            if (m_bucketCount == m_buckets.size()) m_buckets.emplace_back();
            Bucket& b = m_buckets[m_bucketCount];
            b.mesh = mesh;
            b.key = material;
            b.pipeline = pipeline;
            b.sampler = sampler;
            b.set = 0;
            ++m_bucketCount;
        }
        return m_buckets[it->second];
    }
    std::vector<Bucket> m_buckets;
    u32 m_bucketCount = 0;
    std::unordered_map<BucketKey, u32, BucketKeyHash> m_bucketIndex;
    std::vector<Batch> m_batches;

    RenderStats m_stats;
};

} // namespace

std::unique_ptr<RenderBackend> CreateTheForgeBackend() { return std::make_unique<TheForgeRenderBackend>(); }

} // namespace wasp
