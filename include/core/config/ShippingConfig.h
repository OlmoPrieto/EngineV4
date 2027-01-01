#pragma once

#include <cstdint>

// ============================================================================
// EngineV4 Compile-Time Feature & Shipping Configuration (F8-03b)
// ============================================================================
// In the CMake "shipping" preset, -DENGINE_SHIPPING_BUILD=1 is defined globally
// across PC, consoles, Meta Quest (XR), Android, and iOS toolchains.
//
// Invariants when ENGINE_SHIPPING_BUILD == 1:
// - Editor panels, gizmos, Dear ImGui, ImGuizmo, Play-In-Editor (PIE),
//   filesystem Hot-Reload watchers, DebugRenderer, and all source-format
//   asset importers/JSON loaders (ufbx, fastgltf, tinyobjloader, stb_image,
//   .mat/.psy/.scene/.prefab/.font/game.json source parsers) are compiled out.
// - Runtime boots exclusively from cooked binary containers inside .pak
//   archives mounted through vfs::CVirtualFileSystem.
// - Lightweight JSON persistence remains enabled EXCLUSIVELY for writable
//   per-user settings on disk (input::CUserSettingsStorage / user_settings.json).
// ============================================================================

#ifndef ENGINE_SHIPPING_BUILD
  #define ENGINE_SHIPPING_BUILD 0
#endif

#if ENGINE_SHIPPING_BUILD
  #ifndef ENGINE_ENABLE_EDITOR
    #define ENGINE_ENABLE_EDITOR 0
  #endif
  #ifndef ENGINE_ENABLE_IMGUI
    #define ENGINE_ENABLE_IMGUI 0
  #endif
  #ifndef ENGINE_ENABLE_PIE
    #define ENGINE_ENABLE_PIE 0
  #endif
  #ifndef ENGINE_ENABLE_HOT_RELOAD
    #define ENGINE_ENABLE_HOT_RELOAD 0
  #endif
  #ifndef ENGINE_ENABLE_DEBUG_RENDERER
    #define ENGINE_ENABLE_DEBUG_RENDERER 0
  #endif
  #ifndef ENGINE_ENABLE_SOURCE_ASSET_IMPORTERS
    #define ENGINE_ENABLE_SOURCE_ASSET_IMPORTERS 0
  #endif
  #ifndef ENGINE_ENABLE_PAK_ONLY_BOOT
    #define ENGINE_ENABLE_PAK_ONLY_BOOT 1
  #endif
#else
  #ifndef ENGINE_ENABLE_EDITOR
    #define ENGINE_ENABLE_EDITOR 1
  #endif
  #ifndef ENGINE_ENABLE_IMGUI
    #define ENGINE_ENABLE_IMGUI 1
  #endif
  #ifndef ENGINE_ENABLE_PIE
    #define ENGINE_ENABLE_PIE 1
  #endif
  #ifndef ENGINE_ENABLE_HOT_RELOAD
    #define ENGINE_ENABLE_HOT_RELOAD 1
  #endif
  #ifndef ENGINE_ENABLE_DEBUG_RENDERER
    #define ENGINE_ENABLE_DEBUG_RENDERER 1
  #endif
  #ifndef ENGINE_ENABLE_SOURCE_ASSET_IMPORTERS
    #define ENGINE_ENABLE_SOURCE_ASSET_IMPORTERS 1
  #endif
  #ifndef ENGINE_ENABLE_PAK_ONLY_BOOT
    #define ENGINE_ENABLE_PAK_ONLY_BOOT 0
  #endif
#endif

// Writable user_settings.json persistence (F7-01b) is ALWAYS retained, even in shipping builds.
#ifndef ENGINE_ENABLE_USER_SETTINGS_JSON
  #define ENGINE_ENABLE_USER_SETTINGS_JSON 1
#endif

namespace core::config
{

inline constexpr bool kIsShippingBuild = (ENGINE_SHIPPING_BUILD != 0);
inline constexpr bool kEnableEditor = (ENGINE_ENABLE_EDITOR != 0);
inline constexpr bool kEnableImGui = (ENGINE_ENABLE_IMGUI != 0);
inline constexpr bool kEnablePie = (ENGINE_ENABLE_PIE != 0);
inline constexpr bool kEnableHotReload = (ENGINE_ENABLE_HOT_RELOAD != 0);
inline constexpr bool kEnableDebugRenderer = (ENGINE_ENABLE_DEBUG_RENDERER != 0);
inline constexpr bool kEnableSourceAssetImporters = (ENGINE_ENABLE_SOURCE_ASSET_IMPORTERS != 0);
inline constexpr bool kEnablePakOnlyBoot = (ENGINE_ENABLE_PAK_ONLY_BOOT != 0);
inline constexpr bool kEnableUserSettingsJson = (ENGINE_ENABLE_USER_SETTINGS_JSON != 0);

static_assert(
    kEnableUserSettingsJson,
    "user_settings.json lightweight persistence must remain enabled in all build presets.");

static_assert(
    !kIsShippingBuild ||
        (!kEnableEditor && !kEnableImGui && !kEnablePie && !kEnableHotReload &&
         !kEnableDebugRenderer && !kEnableSourceAssetImporters),
    "ENGINE_SHIPPING_BUILD=1 forbids editor, ImGui, PIE, Hot-Reload, DebugRenderer, and source asset importers.");

} // namespace core::config
