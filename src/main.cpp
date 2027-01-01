#include "game/game_manager.h"
#include "render/AnimationDemo.h"
#include "render/CubeOrbitDemo.h"
#include "render/ImGuiPass.h"
#include "render/MaterialMeshDemo.h"
#include "render/PbrSphereDemo.h"
#include "render/PsyParticleDemo.h"
#include "render/RenderAPI.h"
#include "render/RenderDevice.h"

#ifdef __APPLE__
#include <TargetConditionals.h>
#endif

#if defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE
#define ENGINEV4_IOS 1
#ifndef ENGINEV4_IOS_ANIMATION_DEMO
#define ENGINEV4_IOS_ANIMATION_DEMO 1
#endif
#ifndef ENGINEV4_IOS_PBR_DEMO
#define ENGINEV4_IOS_PBR_DEMO 0
#endif
#include "IOSPlatform.h"
#include <cstdio>
#include <cstring>
#else
#define ENGINEV4_IOS 0
#endif

#ifdef __ANDROID__
#include <android_native_app_glue.h>
#elif !ENGINEV4_IOS
#include <cstring>
#include <filesystem>
#include <iostream>
#include <string>
#endif

namespace
{
#if !defined(__ANDROID__) && !ENGINEV4_IOS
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

#if ENGINEV4_IOS
#if ENGINEV4_IOS_ANIMATION_DEMO
  render::CAnimationDemo s_oIOSAnimationDemo;
  bool s_bIOSRunAnimationDemo = true;

  bool InitIOSGame()
  {
    if (!s_bIOSRunAnimationDemo)
    {
      render::SelectBackend(render::Backend::Metal);
      CGameManager &oGameManager = CGameManager::GetInstance();
      oGameManager.Init();
      return IsWindowReady();
    }

    render::WindowDesc oWindowDesc{};
    oWindowDesc.width = 1280;
    oWindowDesc.height = 720;
    oWindowDesc.title = "EngineV4 - Procedural Skeletal Animation & Skinning (F5-01 / F5-02)";
    oWindowDesc.resizable = true;
    oWindowDesc.validation = false;
    oWindowDesc.vsync = true;

    if (!render::Initialize(oWindowDesc, render::Backend::Metal))
      return false;

    render::IRenderDevice &oDevice = render::Device();
    oDevice.SetTargetFPS(60);

    std::string sInitError;
    if (!s_oIOSAnimationDemo.Initialize(oDevice, render::Backend::Metal, &sInitError))
    {
      std::fprintf(stderr, "[AnimationDemo] Failed to initialize CAnimationDemo: %s\n", sInitError.c_str());
      render::Shutdown();
      return false;
    }
    return true;
  }

  bool StepIOSGame()
  {
    if (!s_bIOSRunAnimationDemo)
    {
      CGameManager &oGameManager = CGameManager::GetInstance();
      if (oGameManager.WantClose() || WindowShouldClose())
        return false;
      render::PollEvents();
      oGameManager.Loop();
      return true;
    }

    render::IRenderDevice &oDevice = render::Device();
    if (oDevice.WindowShouldClose())
      return false;
    oDevice.PollEvents();
    if (oDevice.BeginFrame(render::Color{16, 20, 28, 255}))
    {
      s_oIOSAnimationDemo.RenderFrame(oDevice, oDevice.GetFrameTime(), nullptr);
      oDevice.EndFrame();
    }
    return true;
  }

  void ShutdownIOSGame()
  {
    if (!s_bIOSRunAnimationDemo)
    {
      render::WaitIdle();
      CGameManager &oGameManager = CGameManager::GetInstance();
      oGameManager.Destroy();
      render::Shutdown();
      return;
    }

    render::WaitIdle();
    if (s_oIOSAnimationDemo.IsInitialized())
      s_oIOSAnimationDemo.Shutdown(render::Device());
    render::Shutdown();
  }
#elif ENGINEV4_IOS_PBR_DEMO
  render::CPbrSphereDemo s_oIOSPbrDemo;

  bool InitIOSGame()
  {
    render::WindowDesc oWindowDesc{};
    oWindowDesc.width = 1280;
    oWindowDesc.height = 720;
    oWindowDesc.title = "EngineV4 - PBR Metallic-Roughness Spheres (F3-01)";
    oWindowDesc.resizable = true;
    oWindowDesc.validation = false;
    oWindowDesc.vsync = true;

    if (!render::Initialize(oWindowDesc, render::Backend::Metal))
      return false;

    render::IRenderDevice &oDevice = render::Device();
    oDevice.SetTargetFPS(60);

    std::string sInitError;
    if (!s_oIOSPbrDemo.Initialize(oDevice, render::Backend::Metal, "assets", &sInitError))
    {
      std::fprintf(stderr, "[PbrDemo] Failed to initialize CPbrSphereDemo: %s\n", sInitError.c_str());
      render::Shutdown();
      return false;
    }
    return true;
  }

  bool StepIOSGame()
  {
    render::IRenderDevice &oDevice = render::Device();
    if (oDevice.WindowShouldClose())
      return false;
    oDevice.PollEvents();
    if (oDevice.BeginFrame(render::Color{16, 20, 28, 255}))
    {
      s_oIOSPbrDemo.RenderFrame(oDevice, oDevice.GetFrameTime(), nullptr);
      oDevice.EndFrame();
    }
    return true;
  }

  void ShutdownIOSGame()
  {
    render::WaitIdle();
    if (s_oIOSPbrDemo.IsInitialized())
      s_oIOSPbrDemo.Shutdown(render::Device());
    render::Shutdown();
  }
#else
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
    render::WaitIdle();
    CGameManager &oGameManager = CGameManager::GetInstance();
    oGameManager.Destroy();
    render::Shutdown();
  }
#endif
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
    render::WaitIdle();
    oGameManager.Destroy();
    render::Shutdown();
    return 0;
  }
  int RunCubeOrbitDemo(render::Backend eBackend, bool bEnableImGui = false, bool bEnablePhysicsDebug = false)
  {
#ifndef __ANDROID__
    SetProjectWorkingDirectory();
#endif
    render::WindowDesc oWindowDesc{};
    oWindowDesc.width = 1280;
    oWindowDesc.height = 720;
    oWindowDesc.title = bEnableImGui ? "EngineV4 - Editor (Viewport + Hierarchy + Inspector + Physics Debug)"
                                     : "EngineV4 - RenderGraph 3D Cube Demo (F0-05)";
    oWindowDesc.resizable = true;
    oWindowDesc.validation = true;
    oWindowDesc.vsync = true;

    if (!render::Initialize(oWindowDesc, eBackend))
      return 1;

    render::IRenderDevice &oDevice = render::Device();
    oDevice.SetTargetFPS(60);

    render::CCubeOrbitDemo oDemo;
    if (!oDemo.Initialize(oDevice, eBackend))
    {
#if !defined(__ANDROID__) && !ENGINEV4_IOS
      std::cerr << "[Demo] Failed to initialize CCubeOrbitDemo.\n";
#endif
      render::Shutdown();
      return 1;
    }

    if (bEnablePhysicsDebug || bEnableImGui)
    {
      oDemo.SetPhysicsDebugEnabled(true);
      oDemo.GetCamera().SetTarget(core::math::Vec3(1.5f, 0.7f, 0.0f));
      oDemo.GetCamera().SetDistance(12.5f);
      oDemo.GetCamera().SetAngles(0.35f, 0.35f);
      oDemo.GetCamera().SetAutoOrbitEnabled(false);
    }

    render::CImGuiPass oImGuiPass;
    if (bEnableImGui)
    {
      render::SImGuiPassConfig oImGuiConfig{};
      oImGuiConfig.m_bEnableDocking = true;
      oImGuiConfig.m_bShowDemoWindow = false;
      if (!oImGuiPass.Initialize(oDevice, oImGuiConfig))
      {
#if !defined(__ANDROID__) && !ENGINEV4_IOS
        std::cerr << "[Demo] Failed to initialize CImGuiPass.\n";
#endif
        oDemo.Shutdown(oDevice);
        render::Shutdown();
        return 1;
      }
    }

    while (!oDevice.WindowShouldClose() && !oDevice.IsKeyPressed(render::Key::Escape))
    {
      oDevice.PollEvents();
      if (oDevice.BeginFrame(render::Color{24, 28, 38, 255}))
      {
        oDemo.RenderFrame(oDevice, oDevice.GetFrameTime(), bEnableImGui ? &oImGuiPass : nullptr);
        oDevice.EndFrame();
      }
    }

    oDevice.WaitIdle();
    if (bEnableImGui)
      oImGuiPass.Shutdown(oDevice);
    oDemo.Shutdown(oDevice);
    render::Shutdown();
    return 0;
  }
  int RunMaterialMeshDemo(render::Backend eBackend, const char *pMeshPath, const char *pMaterialPath,
                          bool bEnableImGui = false)
  {
#ifndef __ANDROID__
    SetProjectWorkingDirectory();
#endif
    render::WindowDesc oWindowDesc{};
    oWindowDesc.width = 1280;
    oWindowDesc.height = 720;
    oWindowDesc.title = bEnableImGui ? "EngineV4 - RenderGraph 3D + Dear ImGui Demo (F2-01)"
                                     : "EngineV4 - Custom Material & Bindless Mesh Demo (F1-05b)";
    oWindowDesc.resizable = true;
    oWindowDesc.validation = true;
    oWindowDesc.vsync = true;

    if (!render::Initialize(oWindowDesc, eBackend))
      return 1;

    render::IRenderDevice &oDevice = render::Device();
    oDevice.SetTargetFPS(60);

    render::CMaterialMeshDemo oDemo;
    std::string sInitError;
    if (!oDemo.Initialize(oDevice, eBackend, "assets", pMeshPath, pMaterialPath, &sInitError))
    {
#if !defined(__ANDROID__) && !ENGINEV4_IOS
      std::cerr << "[Demo] Failed to initialize CMaterialMeshDemo (" << pMeshPath << ", " << pMaterialPath << "): "
                << sInitError << '\n';
#endif
      render::Shutdown();
      return 1;
    }

    render::CImGuiPass oImGuiPass;
    if (bEnableImGui)
    {
      render::SImGuiPassConfig oImGuiConfig{};
      oImGuiConfig.m_bEnableDocking = true;
      oImGuiConfig.m_bShowDemoWindow = false;
      if (!oImGuiPass.Initialize(oDevice, oImGuiConfig))
      {
        oDemo.Shutdown(oDevice);
        render::Shutdown();
        return 1;
      }
    }

    while (!oDevice.WindowShouldClose() && !oDevice.IsKeyPressed(render::Key::Escape))
    {
      oDevice.PollEvents();
      if (oDevice.BeginFrame(render::Color{20, 24, 32, 255}))
      {
        oDemo.RenderFrame(oDevice, oDevice.GetFrameTime(), bEnableImGui ? &oImGuiPass : nullptr);
        oDevice.EndFrame();
      }
    }

    oDevice.WaitIdle();
    if (bEnableImGui)
      oImGuiPass.Shutdown(oDevice);
    oDemo.Shutdown(oDevice);
    render::Shutdown();
    return 0;
  }
  int RunPbrSphereDemo(render::Backend eBackend, bool bEnableImGui = false)
  {
#ifndef __ANDROID__
    SetProjectWorkingDirectory();
#endif
    render::WindowDesc oWindowDesc{};
    oWindowDesc.width = 1280;
    oWindowDesc.height = 720;
    oWindowDesc.title = "EngineV4 - PBR Metallic-Roughness Spheres (F3-01)";
    oWindowDesc.resizable = true;
    oWindowDesc.validation = true;
    oWindowDesc.vsync = true;

    if (!render::Initialize(oWindowDesc, eBackend))
      return 1;

    render::IRenderDevice &oDevice = render::Device();
    oDevice.SetTargetFPS(60);

    render::CPbrSphereDemo oDemo;
    std::string sInitError;
    if (!oDemo.Initialize(oDevice, eBackend, "assets", &sInitError))
    {
#if !defined(__ANDROID__) && !ENGINEV4_IOS
      std::cerr << "[Demo] Failed to initialize CPbrSphereDemo: " << sInitError << '\n';
#endif
      render::Shutdown();
      return 1;
    }

    render::CImGuiPass oImGuiPass;
    if (bEnableImGui)
    {
      render::SImGuiPassConfig oImGuiConfig{};
      oImGuiConfig.m_bEnableDocking = true;
      oImGuiConfig.m_bShowDemoWindow = false;
      if (!oImGuiPass.Initialize(oDevice, oImGuiConfig))
      {
        oDemo.Shutdown(oDevice);
        render::Shutdown();
        return 1;
      }
    }

    while (!oDevice.WindowShouldClose() && !oDevice.IsKeyPressed(render::Key::Escape))
    {
      oDevice.PollEvents();
      if (oDevice.BeginFrame(render::Color{16, 20, 28, 255}))
      {
        oDemo.RenderFrame(oDevice, oDevice.GetFrameTime(), bEnableImGui ? &oImGuiPass : nullptr);
        oDevice.EndFrame();
      }
    }

    oDevice.WaitIdle();
    if (bEnableImGui)
      oImGuiPass.Shutdown(oDevice);
    oDemo.Shutdown(oDevice);
    render::Shutdown();
    return 0;
  }

  int RunAnimationDemo(render::Backend eBackend, bool bEnableImGui = false)
  {
#ifndef __ANDROID__
    SetProjectWorkingDirectory();
#endif
    render::WindowDesc oWindowDesc{};
    oWindowDesc.width = 1280;
    oWindowDesc.height = 720;
    oWindowDesc.title = "EngineV4 - Procedural Skeletal Animation & Skinning (F5-01 / F5-02)";
    oWindowDesc.resizable = true;
    oWindowDesc.validation = true;
    oWindowDesc.vsync = true;

    if (!render::Initialize(oWindowDesc, eBackend))
      return 1;

    render::IRenderDevice &oDevice = render::Device();
    oDevice.SetTargetFPS(60);

    render::CAnimationDemo oDemo;
    std::string sInitError;
    if (!oDemo.Initialize(oDevice, eBackend, &sInitError))
    {
#if !defined(__ANDROID__) && !ENGINEV4_IOS
      std::cerr << "[Demo] Failed to initialize CAnimationDemo: " << sInitError << '\n';
#endif
      render::Shutdown();
      return 1;
    }

    render::CImGuiPass oImGuiPass;
    if (bEnableImGui)
    {
      render::SImGuiPassConfig oImGuiConfig{};
      oImGuiConfig.m_bEnableDocking = true;
      oImGuiConfig.m_bShowDemoWindow = false;
      if (!oImGuiPass.Initialize(oDevice, oImGuiConfig))
      {
        oDemo.Shutdown(oDevice);
        render::Shutdown();
        return 1;
      }
    }

    while (!oDevice.WindowShouldClose() && !oDevice.IsKeyPressed(render::Key::Escape))
    {
      oDevice.PollEvents();
      if (oDevice.BeginFrame(render::Color{16, 20, 28, 255}))
      {
        oDemo.RenderFrame(oDevice, oDevice.GetFrameTime(), bEnableImGui ? &oImGuiPass : nullptr);
        oDevice.EndFrame();
      }
    }

    oDevice.WaitIdle();
    if (bEnableImGui)
      oImGuiPass.Shutdown(oDevice);
    oDemo.Shutdown(oDevice);
    render::Shutdown();
    return 0;
  }

  int RunPsyParticleDemo(render::Backend eBackend, bool bEnableImGui = true)
  {
#ifndef __ANDROID__
    SetProjectWorkingDirectory();
#endif
    render::WindowDesc oWindowDesc{};
    oWindowDesc.width = 1280;
    oWindowDesc.height = 720;
    oWindowDesc.title = "EngineV4 - PSY Particle System Demo (F6)";
    oWindowDesc.resizable = true;
    oWindowDesc.validation = true;
    oWindowDesc.vsync = true;

    if (!render::Initialize(oWindowDesc, eBackend))
      return 1;

    render::IRenderDevice &oDevice = render::Device();
    oDevice.SetTargetFPS(60);

    render::CPsyParticleDemo oDemo;
    std::string sInitError;
    if (!oDemo.Initialize(oDevice, eBackend, "assets", &sInitError))
    {
#if !defined(__ANDROID__) && !ENGINEV4_IOS
      std::cerr << "[Demo] Failed to initialize CPsyParticleDemo: " << sInitError << '\n';
#endif
      render::Shutdown();
      return 1;
    }

    render::CImGuiPass oImGuiPass;
    if (bEnableImGui)
    {
      render::SImGuiPassConfig oImGuiConfig{};
      oImGuiConfig.m_bEnableDocking = true;
      oImGuiConfig.m_bShowDemoWindow = false;
      if (!oImGuiPass.Initialize(oDevice, oImGuiConfig))
      {
#if !defined(__ANDROID__) && !ENGINEV4_IOS
        std::cerr << "[Demo] Failed to initialize CImGuiPass for CPsyParticleDemo.\n";
#endif
        oDemo.Shutdown(oDevice);
        render::Shutdown();
        return 1;
      }
    }

    while (!oDevice.WindowShouldClose() && !oDevice.IsKeyPressed(render::Key::Escape))
    {
      oDevice.PollEvents();
      if (oDevice.BeginFrame(render::Color{14, 17, 24, 255}))
      {
        oDemo.RenderFrame(oDevice, oDevice.GetFrameTime(), bEnableImGui ? &oImGuiPass : nullptr);
        oDevice.EndFrame();
      }
    }

    oDevice.WaitIdle();
    if (bEnableImGui)
      oImGuiPass.Shutdown(oDevice);
    oDemo.Shutdown(oDevice);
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
#elif ENGINEV4_IOS
int main(int argc, char **argv)
{
#if ENGINEV4_IOS_ANIMATION_DEMO
  for (int i = 1; i < argc; ++i)
  {
    if (std::strcmp(argv[i], "--demo-animations") == 0)
      s_bIOSRunAnimationDemo = true;
    else if (std::strcmp(argv[i], "--demo-game") == 0)
      s_bIOSRunAnimationDemo = false;
  }
#endif
  return enginev4::ios::RunIOSApplication(argc, argv, &InitIOSGame, &StepIOSGame, &ShutdownIOSGame);
}
#else
int main(int argc, char **argv)
{
  render::Backend eBackend = render::Backend::Raylib;
  bool bBackendExplicit = false;
  bool bCubeDemo = false;
  bool bMaterialDemo = false;
  bool bPbrDemo = false;
  bool bAnimationDemo = false;
  bool bPsyDemo = false;
  bool bImGuiDemo = false;
  bool bPhysicsDebugDemo = false;
  const char *pDemoMesh = "meshes/cube.obj";
  const char *pDemoMaterial = "materials/default.mat";
  for (int i = 1; i < argc; ++i)
  {
    if (std::strcmp(argv[i], "--play-vulkan") == 0)
    {
      eBackend = render::Backend::Vulkan;
      bBackendExplicit = true;
    }
    else if (std::strcmp(argv[i], "--play-metal") == 0)
    {
      eBackend = render::Backend::Metal;
      bBackendExplicit = true;
    }
    else if (std::strcmp(argv[i], "--play-raylib") == 0)
    {
      eBackend = render::Backend::Raylib;
      bBackendExplicit = true;
    }
    else if (std::strcmp(argv[i], "--demo-cube") == 0)
    {
      bCubeDemo = true;
    }
    else if (std::strcmp(argv[i], "--demo-imgui") == 0)
    {
      bCubeDemo = true;
      bImGuiDemo = true;
    }
    else if (std::strcmp(argv[i], "--demo-physics") == 0)
    {
      bCubeDemo = true;
      bImGuiDemo = true;
      bPhysicsDebugDemo = true;
    }
    else if (std::strcmp(argv[i], "--imgui") == 0)
    {
      bImGuiDemo = true;
    }
    else if (std::strcmp(argv[i], "--demo-pbr") == 0)
    {
      bPbrDemo = true;
    }
    else if (std::strcmp(argv[i], "--demo-animations") == 0)
    {
      bAnimationDemo = true;
    }
    else if (std::strcmp(argv[i], "--demo-psy") == 0)
    {
      bPsyDemo = true;
      bImGuiDemo = true;
    }
    else if (std::strcmp(argv[i], "--demo-material") == 0)
    {
      bMaterialDemo = true;
      if (i + 2 < argc && argv[i + 1][0] != '-' && argv[i + 2][0] != '-')
      {
        pDemoMesh = argv[i + 1];
        pDemoMaterial = argv[i + 2];
        i += 2;
      }
    }
  }
  if (bCubeDemo || bMaterialDemo || bPbrDemo || bAnimationDemo || bPsyDemo)
  {
    if (!bBackendExplicit)
    {
#ifdef __APPLE__
      eBackend = render::Backend::Metal;
#else
      eBackend = render::Backend::Vulkan;
#endif
    }
    if (bPsyDemo)
      return RunPsyParticleDemo(eBackend, bImGuiDemo);
    if (bAnimationDemo)
      return RunAnimationDemo(eBackend, bImGuiDemo);
    if (bPbrDemo)
      return RunPbrSphereDemo(eBackend, bImGuiDemo);
    return bMaterialDemo ? RunMaterialMeshDemo(eBackend, pDemoMesh, pDemoMaterial, bImGuiDemo)
                         : RunCubeOrbitDemo(eBackend, bImGuiDemo, bPhysicsDebugDemo);
  }
  render::SelectBackend(eBackend);
  return RunGame();
}
#endif
