#include "game/game_manager.h"
#include "render/RenderAPI.h"

#ifdef __APPLE__
#include <TargetConditionals.h>
#endif

#if defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE
#define ALCHEMISTRA_IOS 1
#include "IOSPlatform.h"
#else
#define ALCHEMISTRA_IOS 0
#endif

#ifdef __ANDROID__
#include <android_native_app_glue.h>
#elif !ALCHEMISTRA_IOS
#include <cstring>
#include <filesystem>
#endif

namespace
{
#if !defined(__ANDROID__) && !ALCHEMISTRA_IOS
  void SetProjectWorkingDirectory()
  {
    std::filesystem::path oProjectRoot = std::filesystem::current_path();
    while (oProjectRoot.filename() == "Debug" || oProjectRoot.filename() == "Release" ||
           oProjectRoot.filename() == "build" || oProjectRoot.filename() == "win" || oProjectRoot.filename() == "mac" ||
           oProjectRoot.filename() == "bin" || oProjectRoot.filename() == "x64" || oProjectRoot.filename() == "x86")
      oProjectRoot = oProjectRoot.parent_path();
    std::filesystem::current_path(oProjectRoot);
  }
#endif

#if ALCHEMISTRA_IOS
  bool InitIOSGame()
  {
    render::SelectBackend(render::Backend::Metal);
    CGameManager &oGameManager = CGameManager::GetInstance();
    oGameManager.Init();
    return IsWindowReady();
  }

  bool StepIOSGame()
  {
    CGameManager &oGameManager = CGameManager::GetInstance();
    if (oGameManager.WantClose() || WindowShouldClose())
      return false;
    render::PollEvents();
    oGameManager.Loop();
    return true;
  }

  void ShutdownIOSGame()
  {
    CGameManager &oGameManager = CGameManager::GetInstance();
    oGameManager.Destroy();
    render::Shutdown();
  }
#else
  int RunGame()
  {
#ifndef __ANDROID__
    SetProjectWorkingDirectory();
#endif
    CGameManager &oGameManager = CGameManager::GetInstance();
    oGameManager.Init();
    if (!IsWindowReady())
      return 1;
    while (!oGameManager.WantClose() && !WindowShouldClose())
    {
      render::PollEvents();
      oGameManager.Loop();
    }
    oGameManager.Destroy();
    render::Shutdown();
    return 0;
  }
#endif
}

#ifdef __ANDROID__
extern "C" void android_main(struct android_app *pApp)
{
  render::SetAndroidApp(pApp);
  render::SelectBackend(render::Backend::Vulkan);
  RunGame();
  render::SetAndroidApp(nullptr);
}
#elif ALCHEMISTRA_IOS
int main(int argc, char **argv)
{
  return alchemistra::ios::RunIOSApplication(argc, argv, &InitIOSGame, &StepIOSGame, &ShutdownIOSGame);
}
#else
int main(int argc, char **argv)
{
  render::Backend eBackend = render::Backend::Raylib;
  if (argc > 1)
  {
    if (std::strcmp(argv[1], "--play-vulkan") == 0)
      eBackend = render::Backend::Vulkan;
    else if (std::strcmp(argv[1], "--play-metal") == 0)
      eBackend = render::Backend::Metal;
    else if (std::strcmp(argv[1], "--play-raylib") == 0)
      eBackend = render::Backend::Raylib;
  }
  render::SelectBackend(eBackend);
  return RunGame();
}
#endif
