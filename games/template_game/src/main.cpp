#include "TemplateGameApp.h"

#include "assets/AssetManager.h"
#include "audio/AudioEcsSystem.h"
#include "audio/MiniaudioBackend.h"
#include "ecs/CommandBuffer.h"
#include "ecs/Registry.h"
#include "editor/EditorContext.h"
#include "game/IGameApp.h"
#include "input/InputSystem.h"
#include "input/UserSettingsStorage.h"
#include "physics/PhysicsWorld.h"
#include "psy/ParticleSystemComponent.h"
#include "scene/SceneComponents.h"
#include "ui/UiLayout.h"
#include "ui/UiNavigation.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <string_view>

int main(int _iArgc, char** _ppArgv)
{
#ifdef TEMPLATE_GAME_ROOT_DIR
  std::string sProjectRoot = TEMPLATE_GAME_ROOT_DIR;
#else
  std::string sProjectRoot = ".";
#endif
  uint32_t uFrameBudget = 12u;
  bool bUseNullAudio = true;

  for (int iIdx = 1; iIdx < _iArgc; ++iIdx)
  {
    const std::string_view svArg(_ppArgv[iIdx]);
    if (svArg == "--project-root" && (iIdx + 1) < _iArgc)
    {
      sProjectRoot = _ppArgv[++iIdx];
    }
    else if (svArg == "--frames" && (iIdx + 1) < _iArgc)
    {
      const long lParsed = std::strtol(_ppArgv[++iIdx], nullptr, 10);
      if (lParsed > 0)
      {
        uFrameBudget = static_cast<uint32_t>(lParsed);
      }
    }
    else if (svArg == "--real-audio")
    {
      bUseNullAudio = false;
    }
  }

  ecs::CRegistry oRegistry;
  scene::RegisterSceneComponents(oRegistry);
  editor::RegisterEditorComponents(oRegistry);
  psy::RegisterPsyComponents(oRegistry);

  ecs::CCommandBuffer oCommandBuffer;
  assets::CAssetManager oAssetManager;
  physics::CPhysicsWorld oPhysicsWorld;
  input::CInputSystem oInputSystem;
  if (!oInputSystem.Initialize())
  {
    std::fprintf(stderr, "[template_game] Failed to initialize CInputSystem.\n");
    return 1;
  }

  input::CUserSettingsStorage oUserSettings;
  audio::CMiniaudioBackend oAudioBackend;
  audio::SMiniaudioBackendConfig oAudioCfg{};
  oAudioCfg.m_bUseNullDevice = bUseNullAudio;
  oAudioCfg.m_bFallbackToNullDeviceOnFailure = true;
  oAudioCfg.m_pAssetManager = &oAssetManager;
  if (!oAudioBackend.Initialize(oAudioCfg))
  {
    std::fprintf(stderr, "[template_game] Failed to initialize CMiniaudioBackend.\n");
    return 1;
  }

  audio::CAudioEcsSystem oAudioEcs;
  (void)oAudioEcs.Initialize(&oAudioBackend, &oAssetManager);

  ui::CUiLayoutContext oUiLayout;
  ui::CUiNavigator oUiNavigator;

  game::CGameAppHost oHost;
  oHost.SetGameApp(template_game::CreateTemplateGameApp());

  game::SGameAppHostConfig oHostCfg{};
  oHostCfg.m_sManifestPath = "game.json";
  oHostCfg.m_sProjectRootDirectory = sProjectRoot;
  oHostCfg.m_bAutoLoadBootScene = true;
  oHostCfg.m_bAutoSaveUserSettingsOnSuspendAndShutdown = false;

  game::SGameRuntimeContext oServices{};
  oServices.m_pRegistry = &oRegistry;
  oServices.m_pMainCommandBuffer = &oCommandBuffer;
  oServices.m_pAssetManager = &oAssetManager;
  oServices.m_pPhysicsWorld = &oPhysicsWorld;
  oServices.m_pInputSystem = &oInputSystem;
  oServices.m_pUserSettings = &oUserSettings;
  oServices.m_pAudioBackend = &oAudioBackend;
  oServices.m_pAudioEcsSystem = &oAudioEcs;
  oServices.m_pUiLayout = &oUiLayout;
  oServices.m_pUiNavigator = &oUiNavigator;

  std::string sError;
  if (!oHost.InitializeStandalone(oHostCfg, oServices, &sError))
  {
    std::fprintf(stderr, "[template_game] Boot failed: %s\n", sError.c_str());
    oAudioEcs.Shutdown();
    oAudioBackend.Shutdown();
    return 1;
  }

  const float fFixedDt = 1.0f / 60.0f;
  for (uint32_t uFrame = 0u; uFrame < uFrameBudget; ++uFrame)
  {
    oHost.TickStandaloneFrame(fFixedDt);
    oAudioBackend.Update(fFixedDt);
  }

  oHost.ShutdownStandalone();
  oAudioEcs.Shutdown();
  oAudioBackend.Shutdown();
  return 0;
}
