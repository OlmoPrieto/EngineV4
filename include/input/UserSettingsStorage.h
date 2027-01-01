#pragma once

#include "input/InputSystem.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace input
{

inline constexpr uint32_t kUserSettingsRootSchemaVersion = 1u;
inline constexpr uint32_t kInputBindingsSectionVersion = 1u;
inline constexpr std::string_view kDefaultUserSettingsFileName = "user_settings.json";
inline constexpr std::string_view kInputSettingsSectionName = "input";

// Target platform tags for persistent user-writable storage resolution (PC, Android, iOS, Quest, Consoles).
enum class EUserStoragePlatform : uint8_t
{
  HostDefault = 0u,
  PC,
  Android,
  iOS,
  MetaQuest,
  Console
};

// Optional platform bridge supplying writable persistent data directories on sandboxed targets
// (e.g. Android internalDataPath, iOS NSApplicationSupportDirectory, Quest app storage, Console save mount).
class IPlatformUserPathProvider
{
public:
  virtual ~IPlatformUserPathProvider() noexcept = default;

  [[nodiscard]] virtual EUserStoragePlatform GetPlatform() const noexcept = 0;

  // Returns the writable per-user base directory for _svAppId (without trailing filename).
  [[nodiscard]] virtual std::string ResolveWritableUserDirectory(std::string_view _svAppId) const = 0;
};

// Versioned section entry preserved inside user_settings.json.
// Storing each section's raw JSON payload text keeps nlohmann::json strictly private to the .cpp
// while guaranteeing lossless non-destructive preservation of foreign sections (e.g. "graphics", "audio")
// even in shipping builds (F8-03b).
struct SUserSettingsSection
{
  std::string m_sName;
  uint32_t m_uVersion = 1u;
  std::string m_sRawJsonObject = "{}";
};

// Persistent User Profile & Hot-Rebinding Storage (F7-01b).
//
// Invariants:
// - Non-Destructive Section Merge: Updating or resetting the "input" section NEVER overwrites,
//   reorders destructively, or drops sibling sections (such as "graphics", "audio", or game-specific settings).
// - Exception-Free & Shipping-Compatible: Uses lightweight non-throwing JSON parsing internally;
//   survives F8-03b shipping builds where asset importers are compiled out.
class CUserSettingsStorage
{
public:
  CUserSettingsStorage() = default;
  ~CUserSettingsStorage() noexcept = default;

  CUserSettingsStorage(const CUserSettingsStorage&) = default;
  CUserSettingsStorage& operator=(const CUserSettingsStorage&) = default;

  CUserSettingsStorage(CUserSettingsStorage&&) noexcept = default;
  CUserSettingsStorage& operator=(CUserSettingsStorage&&) noexcept = default;

  // Configures application identifier (e.g. "template_game") and optional platform path provider / override dir.
  void SetApplicationId(std::string_view _svAppId);
  [[nodiscard]] std::string_view GetApplicationId() const noexcept
  {
    return m_sAppId;
  }

  void SetPathProvider(const IPlatformUserPathProvider* _pProvider) noexcept
  {
    m_pPathProvider = _pProvider;
  }

  void SetOverrideDirectory(std::string_view _svDirectoryPath);
  [[nodiscard]] std::string_view GetOverrideDirectory() const noexcept
  {
    return m_sOverrideDirectory;
  }

  // Resolves the full filesystem path to user_settings.json for the active platform / override directory.
  [[nodiscard]] std::string ResolveSettingsFilePath(
      std::string_view _svFileName = kDefaultUserSettingsFileName) const;

  // Loads all versioned sections from disk or in-memory JSON string (non-destructively merging when _bMergeIntoCurrent == true).
  [[nodiscard]] bool LoadFromFile(
      std::string_view _svExplicitFilePath = {},
      bool _bMergeIntoCurrent = false,
      std::string* _pOutError = nullptr);

  [[nodiscard]] bool LoadFromJsonString(
      std::string_view _svJsonText,
      bool _bMergeIntoCurrent = false,
      std::string* _pOutError = nullptr);

  // Serializes all stored sections back to user_settings.json (creating parent directories if needed).
  [[nodiscard]] bool SaveToFile(
      std::string_view _svExplicitFilePath = {},
      bool _bPrettyPrint = true,
      std::string* _pOutError = nullptr) const;

  [[nodiscard]] bool SerializeToJsonString(
      std::string& _rsOutJsonText,
      bool _bPrettyPrint = true,
      std::string* _pOutError = nullptr) const;

  void ClearAllSections() noexcept;

  // Generic versioned section accessors for non-destructive coexistence across subsystems.
  [[nodiscard]] bool HasSection(std::string_view _svSectionName) const noexcept;
  [[nodiscard]] const SUserSettingsSection* FindSection(std::string_view _svSectionName) const noexcept;
  [[nodiscard]] uint32_t GetSectionCount() const noexcept
  {
    return static_cast<uint32_t>(m_vctSections.size());
  }

  [[nodiscard]] bool SetSectionRawJson(
      std::string_view _svSectionName,
      uint32_t _uSectionVersion,
      std::string_view _svRawJsonObject,
      std::string* _pOutError = nullptr);

  bool RemoveSection(std::string_view _svSectionName) noexcept;

  // "input" section integration with CInputSystem (bindings, deadzones, sensitivity, axis inversion).
  [[nodiscard]] bool CaptureInputBindings(
      const CInputSystem& _roInputSystem,
      std::string* _pOutError = nullptr);

  [[nodiscard]] bool ApplyInputBindings(
      CInputSystem& _rInputSystem,
      std::string* _pOutError = nullptr) const;

  // Restores _rInputSystem to its factory default bindings and optionally removes/resets ONLY the "input"
  // section in CUserSettingsStorage, preserving all unrelated sections in user_settings.json.
  void RestoreFactoryInputBindings(
      CInputSystem& _rInputSystem,
      bool _bClearStoredInputSection = true);

  // Standalone JSON serialization helpers for game default_bindings.json files (F7-01b / F7-05a).
  [[nodiscard]] static bool SerializeInputBindingsToJson(
      const CInputSystem& _roInputSystem,
      std::string& _rsOutJsonText,
      bool _bPrettyPrint = true,
      std::string* _pOutError = nullptr);

  [[nodiscard]] static bool DeserializeInputBindingsFromJson(
      std::string_view _svJsonText,
      CInputSystem& _rInputSystem,
      bool _bCaptureAsFactoryDefault = false,
      std::string* _pOutError = nullptr);

  [[nodiscard]] static bool SaveInputBindingsToFile(
      std::string_view _svFilePath,
      const CInputSystem& _roInputSystem,
      bool _bPrettyPrint = true,
      std::string* _pOutError = nullptr);

  [[nodiscard]] static bool LoadInputBindingsFromFile(
      std::string_view _svFilePath,
      CInputSystem& _rInputSystem,
      bool _bCaptureAsFactoryDefault = false,
      std::string* _pOutError = nullptr);

private:
  std::string m_sAppId = "EngineV4";
  std::string m_sOverrideDirectory{};
  const IPlatformUserPathProvider* m_pPathProvider = nullptr;
  uint32_t m_uRootSchemaVersion = kUserSettingsRootSchemaVersion;
  std::vector<SUserSettingsSection> m_vctSections{};
};

} // namespace input
