#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace game
{

inline constexpr uint32_t kGameManifestSchemaVersion = 1u;
inline constexpr std::string_view kDefaultGameManifestFileName = "game.json";

// Deterministic 64-bit FNV-1a hash for logical scene IDs (e.g. "boot_scene", "level_01").
[[nodiscard]] constexpr uint64_t HashSceneId(std::string_view _svSceneId) noexcept
{
  if (_svSceneId.empty())
  {
    return 0ull;
  }

  uint64_t uHash = 0xcbf29ce484222325ull;
  for (char cCh : _svSceneId)
  {
    uHash ^= static_cast<uint64_t>(static_cast<unsigned char>(cCh));
    uHash *= 0x100000001b3ull;
  }
  return (uHash == 0ull) ? 1ull : uHash;
}

// Single scene entry in game.json's scene catalog.
struct SGameSceneCatalogEntry
{
  std::string m_sSceneId{};
  uint64_t m_uSceneIdHash = 0ull;
  // Format-neutral or .scene virtual path; CSceneManager resolves cooked .sceneb (F8-01b) transparently.
  std::string m_sVirtualPath{};
  std::string m_sDisplayName{};
  std::vector<std::string> m_vctPreloadAssets{};
};

// Startup window, timing, VSync, and extensible graphics preset block in game.json.
struct SGameWindowManifest
{
  std::string m_sTitle = "EngineV4 Game";
  uint32_t m_uWidth = 1280u;
  uint32_t m_uHeight = 720u;
  uint32_t m_uTargetFps = 60u;
  float m_fFixedTimestepSeconds = 1.0f / 60.0f;
  bool m_bVsync = true;
  bool m_bResizable = true;
  bool m_bFullscreen = false;
  // Extensible hook for future platform/quality presets ("Low", "Medium", "High", "Mobile", "XR").
  std::string m_sGraphicsPreset = "Medium";
};

// Root application manifest (game.json, F7-05a, ready for F8-01b cooked game.bin).
struct SGameManifest
{
  uint32_t m_uSchemaVersion = kGameManifestSchemaVersion;
  std::string m_sGameId = "template_game";
  std::string m_sGameTitle = "Template Game";
  std::string m_sGameVersion = "0.1.0";
  uint32_t m_uSaveDataVersion = 1u;

  std::string m_sBootSceneId = "boot_scene";
  std::string m_sDefaultBindingsPath = "config/default_bindings.json";
  std::string m_sDefaultUiFontPath{};
  std::string m_sEngineAssetsRoot = "assets";
  std::string m_sGameAssetsRoot = "game_assets";

  SGameWindowManifest m_oWindow{};
  std::vector<SGameSceneCatalogEntry> m_vctScenes{};

  void Reset() noexcept;
  [[nodiscard]] bool IsValid(std::string* _pOutError = nullptr) const;

  [[nodiscard]] const SGameSceneCatalogEntry* FindScene(std::string_view _svSceneId) const noexcept;
  [[nodiscard]] const SGameSceneCatalogEntry* FindSceneByHash(uint64_t _uSceneIdHash) const noexcept;
};

// Exception-free JSON loader and serializer for game.json (nlohmann::json kept strictly private in .cpp).
class CGameManifestLoader
{
public:
  [[nodiscard]] static bool LoadFromFile(
      std::string_view _svFilePath,
      SGameManifest& _rOutManifest,
      std::string* _pOutError = nullptr);

  [[nodiscard]] static bool LoadFromJsonString(
      std::string_view _svJsonText,
      SGameManifest& _rOutManifest,
      std::string* _pOutError = nullptr);

  [[nodiscard]] static bool SerializeToJsonString(
      const SGameManifest& _roManifest,
      std::string& _rsOutJsonText,
      bool _bPrettyPrint = true,
      std::string* _pOutError = nullptr);

  [[nodiscard]] static bool SaveToFile(
      std::string_view _svFilePath,
      const SGameManifest& _roManifest,
      bool _bPrettyPrint = true,
      std::string* _pOutError = nullptr);
};

} // namespace game
