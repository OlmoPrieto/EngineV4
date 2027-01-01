#pragma once

#include "assets/AssetCodecRegistry.h"
#include "assets/AssetManager.h"
#include "assets/BinaryContainer.h"
#include "assets/codecs/SceneMaterialPsyCodecs.h"
#include "core/config/ShippingConfig.h"
#include "game/GameManifest.h"
#include "game/IGameApp.h"
#include "game/SceneManager.h"
#include "input/InputSystem.h"
#include "input/UserSettingsStorage.h"
#include "vfs/MiniaudioVfsBridge.h"
#include "vfs/VirtualFileSystem.h"

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>

// ============================================================================
// F8-03b — Shipping Build Runtime Bootstrapper (.pak-Only Production Boot)
// ============================================================================
// Wires a complete production game runtime (`template_game` or any `IGameApp`)
// booting strictly from cooked `.pak` archives with ZERO source importers,
// ZERO editor/ImGui/PIE/DebugRenderer dependencies, and preserving ONLY
// writable `user_settings.json` persistence on the user's device storage.
// ============================================================================

namespace game
{

struct SShippingBootConfig
{
  // Primary platform .pak path (relative to bundle/AAssetManager or OS filesystem path).
  std::string m_sPakFilePath{};
  std::string m_sOptionalPatchPakFilePath{};

  // Platform mount handles for mobile/XR/console hosts.
  assets::EPlatformTag m_eActivePlatform = assets::EPlatformTag::PC_Vulkan;
  void* m_pAndroidAAssetManager = nullptr; // Non-null on Android & Meta Quest APK/OBB boot
  std::string m_sAndroidObbDirectory{};
  std::string m_sIosBundleResourceDir{};   // Optional explicit override on iOS/macOS

  // Cooked manifest path inside the mounted .pak archive.
  std::string m_sCookedManifestVirtualPath =
      std::string(assets::kDefaultCookedGameManifestFileName); // "game.bin"

  // Writable user directory override (used by headless tests; empty uses platform default).
  std::string m_sUserSettingsOverrideDirectory{};

  // Streaming audio threshold for CAudioBinaryLoader over VFS.
  size_t m_uAudioStreamThresholdBytes = audio::kDefaultAudioStreamThresholdBytes;
};

// Self-contained shipping runtime environment owning the VFS, binary codec registry,
// ma_vfs audio streaming bridge, and cooked .sceneb loader hook.
class CShippingRuntimeEnvironment
{
public:
  CShippingRuntimeEnvironment() = default;
  ~CShippingRuntimeEnvironment() noexcept = default;

  CShippingRuntimeEnvironment(const CShippingRuntimeEnvironment&) = delete;
  CShippingRuntimeEnvironment& operator=(const CShippingRuntimeEnvironment&) = delete;

  // 1. Mounts the target platform .pak (from filesystem, iOS bundle, or Android/Quest AAssetManager)
  //    and registers ONLY binary codecs & loaders into _rAssetManager (enabling PreferCookedAssets).
  [[nodiscard]] bool InitializePakAndBinaryLoaders(
      const SShippingBootConfig& _roConfig,
      assets::CAssetManager& _rAssetManager,
      std::string* _pOutError = nullptr);

  // 2. Loads cooked `game.bin` and `.inputb` factory bindings from the mounted .pak,
  //    then applies non-destructive user overrides from writable `user_settings.json` on disk,
  //    and binds `CSceneBinaryLoaderHook` into _rHost.GetSceneManager().
  [[nodiscard]] bool BootGameHostFromPak(
      const SShippingBootConfig& _roConfig,
      CGameAppHost& _rHost,
      const SGameRuntimeContext& _roExternalServices,
      std::string* _pOutError = nullptr);

  void Shutdown() noexcept;

  [[nodiscard]] vfs::CVirtualFileSystem& GetVfs() noexcept
  {
    return m_oVfs;
  }

  [[nodiscard]] const vfs::CVirtualFileSystem& GetVfs() const noexcept
  {
    return m_oVfs;
  }

  [[nodiscard]] assets::CAssetCodecRegistry& GetCodecRegistry() noexcept
  {
    return m_oCodecRegistry;
  }

  [[nodiscard]] const assets::CAssetCodecRegistry& GetCodecRegistry() const noexcept
  {
    return m_oCodecRegistry;
  }

  [[nodiscard]] const vfs::CVfsAudioStreamResolver& GetAudioStreamResolver() const noexcept
  {
    return m_oAudioStreamResolver;
  }

  [[nodiscard]] vfs::CMiniaudioVfsAdapter& GetMiniaudioVfsAdapter() noexcept
  {
    return m_oMiniaudioVfsAdapter;
  }

  [[nodiscard]] const assets::CSceneBinaryLoaderHook& GetSceneBinaryHook() const noexcept
  {
    return m_oSceneBinaryHook;
  }

private:
  vfs::CVirtualFileSystem m_oVfs{};
  assets::CAssetCodecRegistry m_oCodecRegistry{};
  vfs::CVfsAudioStreamResolver m_oAudioStreamResolver{};
  vfs::CMiniaudioVfsAdapter m_oMiniaudioVfsAdapter{};
  assets::CSceneBinaryLoaderHook m_oSceneBinaryHook{};
  bool m_bInitialized = false;
};

} // namespace game
