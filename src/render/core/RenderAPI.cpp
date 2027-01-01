#include "render/RenderAPI.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <limits>

namespace render
{
  namespace
  {
    // Tracks facade lifecycle separately from device ownership and prevents nested frame submission.
    bool s_bInitialized = false;
    bool s_bFrameOpen = false;
    Backend s_eSelectedBackend = Backend::Vulkan;
#ifdef __ANDROID__
    ::android_app *s_pAndroidApp = nullptr;
#endif
#if defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE
    void *s_pIOSMetalView = nullptr;
    std::deque<IOSTouchEvent> s_dqIOSTouchQueue;
#endif
  }

  void SelectBackend(Backend eBackend)
  {
    s_eSelectedBackend = eBackend;
  }

  Backend GetSelectedBackend()
  {
    return s_eSelectedBackend;
  }

  bool InitializeSelected(const WindowDesc &oWindowDesc)
  {
    return Initialize(oWindowDesc, s_eSelectedBackend);
  }

  bool Initialize(const WindowDesc &oWindowDesc, Backend eBackend)
  {
    if (s_bInitialized)
      Shutdown();
    std::unique_ptr<IRenderDevice> spDevice;
    switch (eBackend)
    {
    case Backend::Raylib:
      spDevice = CreateRaylibDevice();
      break;
    case Backend::Vulkan:
      spDevice = CreateVulkanDevice();
      break;
    case Backend::Metal:
      spDevice = CreateMetalDevice();
      break;
    case Backend::Headless:
      spDevice = CreateHeadlessDevice();
      break;
    default:
      return false;
    }
    if (!spDevice || !spDevice->Initialize(oWindowDesc))
      return false;
    SetDevice(std::move(spDevice));
    s_bInitialized = true;
    s_bFrameOpen = false;
    return true;
  }

  void WaitIdle()
  {
    if (s_bInitialized)
      Device().WaitIdle();
  }

  void Shutdown()
  {
    if (s_bInitialized)
    {
      Device().WaitIdle();
      Device().Shutdown();
    }
    SetDevice(nullptr);
    s_bInitialized = false;
    s_bFrameOpen = false;
  }

  bool BeginDrawing(Color oClear)
  {
    if (!s_bInitialized || s_bFrameOpen)
      return false;
    s_bFrameOpen = Device().BeginFrame(oClear);
    return s_bFrameOpen;
  }

  Texture LoadTexture(const std::string &sPath)
  {
    ImageData oImage = LoadImage(sPath);
    if (oImage.width <= 0 || oImage.height <= 0)
      return {};
    Texture oTexture = Device().CreateTexture(oImage);
    return oTexture;
  }
  Texture CreateTexture(const ImageData &oImage)
  {
    return Device().CreateTexture(oImage);
  }
  Texture LoadTextureFromImage(const ImageData &oImage)
  {
    return CreateTexture(oImage);
  }
  ImageData GenImageColor(int iWidth, int iHeight, Color oColor)
  {
    ImageData oImage;
    if (iWidth <= 0 || iHeight <= 0)
      return oImage;
    const std::size_t uWidth = (std::size_t)iWidth;
    const std::size_t uHeight = (std::size_t)iHeight;
    if (uWidth > std::numeric_limits<std::size_t>::max() / 4 / uHeight)
      return oImage;
    oImage.width = iWidth;
    oImage.height = iHeight;
    oImage.rgba.resize(uWidth * uHeight * 4);
    for (size_t i = 0; i < oImage.rgba.size(); i += 4)
    {
      oImage.rgba[i] = oColor.r;
      oImage.rgba[i + 1] = oColor.g;
      oImage.rgba[i + 2] = oColor.b;
      oImage.rgba[i + 3] = oColor.a;
    }
    return oImage;
  }
  void DestroyTexture(Texture &oTexture)
  {
    if (oTexture)
      Device().DestroyTexture(oTexture);
    oTexture = {};
  }
  void UnloadTexture(Texture &oTexture)
  {
    DestroyTexture(oTexture);
  }
  RenderTexture LoadRenderTexture(int iWidth, int iHeight)
  {
    return Device().CreateRenderTexture(iWidth, iHeight);
  }
  void UnloadRenderTexture(RenderTexture &oTarget)
  {
    if (oTarget)
      Device().DestroyRenderTexture(oTarget);
    oTarget = {};
  }
  void BeginTextureMode(RenderTexture oTarget)
  {
    Device().BeginRenderTexture(oTarget);
  }
  void EndTextureMode()
  {
    Device().EndRenderTexture();
  }
  void ClearBackground(Color oColor)
  {
    Device().Clear(oColor);
  }
  void SetTextureFilter(Texture oTexture, Filter eFilter)
  {
    Device().SetTextureFilter(oTexture, eFilter);
  }
  void SetBlendMode(BlendMode eMode)
  {
    Device().SetBlendMode(eMode);
  }
  Shader LoadShader(const std::string &sVertexSpirv, const std::string &sFragmentSpirv)
  {
    return Device().LoadShader(sVertexSpirv, sFragmentSpirv);
  }
  void UseShader(Shader oShader)
  {
    Device().UseShader(oShader);
  }
  void SetUniform(Shader oShader, const char *pName, float fValue)
  {
    Device().SetUniform(oShader, pName, fValue);
  }
  void SetUniform(Shader oShader, const char *pName, const float *afValues, std::uint32_t uCount)
  {
    Device().SetUniform(oShader, pName, afValues, uCount);
  }
  void DestroyShader(Shader &oShader)
  {
    if (oShader)
      Device().DestroyShader(oShader);
    oShader = {};
  }
  void SetClipboardText(const char *pText)
  {
    Device().SetClipboardText(pText);
  }

  void EndDrawing()
  {
    if (!s_bInitialized || !s_bFrameOpen)
      return;
    Device().EndFrame();
    s_bFrameOpen = false;
  }
  bool WindowShouldClose()
  {
    return !s_bInitialized || Device().WindowShouldClose();
  }
  void PollEvents()
  {
    if (s_bInitialized)
      Device().PollEvents();
  }
  void SetTargetFPS(unsigned int uFps)
  {
    if (s_bInitialized)
      Device().SetTargetFPS(uFps);
  }
  float GetFrameTime()
  {
    return s_bInitialized ? Device().GetFrameTime() : 0.0f;
  }
  double GetTime()
  {
    return s_bInitialized ? Device().GetTime() : 0.0;
  }
  int GetScreenWidth()
  {
    return s_bInitialized ? Device().GetScreenWidth() : 0;
  }
  int GetScreenHeight()
  {
    return s_bInitialized ? Device().GetScreenHeight() : 0;
  }
  SafeAreaInsets GetSafeAreaInsets()
  {
    return s_bInitialized ? Device().GetSafeAreaInsets() : SafeAreaInsets{};
  }
  Vec2 GetMousePosition()
  {
    return s_bInitialized ? Device().GetMousePosition() : Vec2{};
  }
  int GetMouseX()
  {
    return (int)GetMousePosition().x;
  }
  int GetMouseY()
  {
    return (int)GetMousePosition().y;
  }
  bool IsKeyPressed(Key eKey)
  {
    return s_bInitialized && Device().IsKeyPressed(eKey);
  }
  bool IsKeyDown(Key eKey)
  {
    return s_bInitialized && Device().IsKeyDown(eKey);
  }
  bool IsMouseButtonPressed(MouseButton eButton)
  {
    return s_bInitialized && Device().IsMouseButtonPressed(eButton);
  }
  bool IsMouseButtonDown(MouseButton eButton)
  {
    return s_bInitialized && Device().IsMouseButtonDown(eButton);
  }
  bool IsMouseButtonReleased(MouseButton eButton)
  {
    return s_bInitialized && Device().IsMouseButtonReleased(eButton);
  }
  std::size_t GetTouchCount()
  {
    return s_bInitialized ? Device().GetTouchCount() : 0;
  }
  TouchPoint GetTouch(std::size_t uIndex)
  {
    return s_bInitialized ? Device().GetTouch(uIndex) : TouchPoint{};
  }
  int GetCharPressed()
  {
    return s_bInitialized ? Device().GetCharPressed() : 0;
  }
  const char *GetClipboardText()
  {
    return s_bInitialized ? Device().GetClipboardText() : "";
  }
  bool IsWindowReady()
  {
    return s_bInitialized;
  }

  void DrawLineDashed(Vec2 v2From, Vec2 v2To, float fThickness, float fDashLength, float fGapLength, Color oColor)
  {
    if (!s_bInitialized || fThickness <= 0.0f || fDashLength <= 0.0f)
      return;
    const float fDx = v2To.x - v2From.x;
    const float fDy = v2To.y - v2From.y;
    const float fLength = std::sqrt(fDx * fDx + fDy * fDy);
    if (fLength <= 0.001f)
      return;
    if (fGapLength <= 0.0f)
    {
      Device().DrawLine(v2From, v2To, fThickness, oColor);
      return;
    }
    const float fDirX = fDx / fLength;
    const float fDirY = fDy / fLength;
    const float fStep = fDashLength + fGapLength;
    for (float fDist = 0.0f; fDist < fLength; fDist += fStep)
    {
      const float fEnd = std::min(fDist + fDashLength, fLength);
      Device().DrawLine({v2From.x + fDirX * fDist, v2From.y + fDirY * fDist},
                        {v2From.x + fDirX * fEnd, v2From.y + fDirY * fEnd}, fThickness, oColor);
    }
  }

  void DrawPolyline(const Vec2 *av2Points, std::size_t uCount, float fThickness, Color oColor, bool bClosed)
  {
    if (!s_bInitialized || !av2Points || uCount < 2 || fThickness <= 0.0f)
      return;
    for (std::size_t uIndex = 0; uIndex + 1 < uCount; ++uIndex)
      Device().DrawLine(av2Points[uIndex], av2Points[uIndex + 1], fThickness, oColor);
    if (bClosed && uCount > 2)
      Device().DrawLine(av2Points[uCount - 1], av2Points[0], fThickness, oColor);
  }

  void DrawTriangleLines(Vec2 v2A, Vec2 v2B, Vec2 v2C, Color oColor, float fThickness)
  {
    if (!s_bInitialized || fThickness <= 0.0f)
      return;
    Device().DrawLine(v2A, v2B, fThickness, oColor);
    Device().DrawLine(v2B, v2C, fThickness, oColor);
    Device().DrawLine(v2C, v2A, fThickness, oColor);
  }

  void DrawCircle(Vec2 v2Center, float fRadius, Color oColor, int iSegments)
  {
    DrawEllipse(v2Center, fRadius, fRadius, oColor, iSegments);
  }

  void DrawCircleLines(Vec2 v2Center, float fRadius, float fThickness, Color oColor, int iSegments)
  {
    DrawEllipseLines(v2Center, fRadius, fRadius, fThickness, oColor, iSegments);
  }

  void DrawRing(Vec2 v2Center, float fInnerRadius, float fOuterRadius, float fStartAngleDeg, float fEndAngleDeg,
                int iSegments, Color oColor)
  {
    if (!s_bInitialized || fOuterRadius <= 0.0f)
      return;
    const float fInner = std::max(0.0f, fInnerRadius);
    if (fInner >= fOuterRadius)
      return;
    const float fSweepDeg = fEndAngleDeg - fStartAngleDeg;
    if (std::abs(fSweepDeg) <= 0.0001f)
      return;
    const int iCount = std::clamp(iSegments, 3, 256);
    constexpr float kDegToRad = 0.017453292519943295f;
    const float fStartRad = fStartAngleDeg * kDegToRad;
    const float fStepRad = (fSweepDeg * kDegToRad) / (float)iCount;

    float fPrevCos = std::cos(fStartRad);
    float fPrevSin = std::sin(fStartRad);
    for (int iIndex = 1; iIndex <= iCount; ++iIndex)
    {
      const float fAngle = fStartRad + fStepRad * (float)iIndex;
      const float fCos = std::cos(fAngle);
      const float fSin = std::sin(fAngle);
      const Vec2 v2Outer0{v2Center.x + fPrevCos * fOuterRadius, v2Center.y + fPrevSin * fOuterRadius};
      const Vec2 v2Outer1{v2Center.x + fCos * fOuterRadius, v2Center.y + fSin * fOuterRadius};
      if (fInner <= 0.001f)
      {
        Device().DrawTriangleFilled(v2Center, v2Outer0, v2Outer1, oColor);
      }
      else
      {
        const Vec2 v2Inner0{v2Center.x + fPrevCos * fInner, v2Center.y + fPrevSin * fInner};
        const Vec2 v2Inner1{v2Center.x + fCos * fInner, v2Center.y + fSin * fInner};
        Device().DrawTriangleFilled(v2Outer0, v2Outer1, v2Inner1, oColor);
        Device().DrawTriangleFilled(v2Outer0, v2Inner1, v2Inner0, oColor);
      }
      fPrevCos = fCos;
      fPrevSin = fSin;
    }
  }

  void DrawEllipse(Vec2 v2Center, float fRadiusX, float fRadiusY, Color oColor, int iSegments)
  {
    if (!s_bInitialized || fRadiusX <= 0.0f || fRadiusY <= 0.0f)
      return;
    const int iCount = std::clamp(iSegments, 3, 256);
    constexpr float kTwoPi = 6.2831853071795864769f;
    const float fStep = kTwoPi / (float)iCount;
    Vec2 v2Prev{v2Center.x + fRadiusX, v2Center.y};
    for (int iIndex = 1; iIndex <= iCount; ++iIndex)
    {
      const float fAngle = (iIndex == iCount) ? 0.0f : fStep * (float)iIndex;
      const Vec2 v2Curr{v2Center.x + std::cos(fAngle) * fRadiusX, v2Center.y + std::sin(fAngle) * fRadiusY};
      Device().DrawTriangleFilled(v2Center, v2Prev, v2Curr, oColor);
      v2Prev = v2Curr;
    }
  }

  void DrawEllipseLines(Vec2 v2Center, float fRadiusX, float fRadiusY, float fThickness, Color oColor, int iSegments)
  {
    if (!s_bInitialized || fRadiusX <= 0.0f || fRadiusY <= 0.0f || fThickness <= 0.0f)
      return;
    const float fHalf = fThickness * 0.5f;
    const float fOuterX = fRadiusX + fHalf;
    const float fOuterY = fRadiusY + fHalf;
    const float fInnerX = std::max(0.0f, fRadiusX - fHalf);
    const float fInnerY = std::max(0.0f, fRadiusY - fHalf);
    if (fInnerX <= 0.001f || fInnerY <= 0.001f)
    {
      DrawEllipse(v2Center, fOuterX, fOuterY, oColor, iSegments);
      return;
    }
    const int iCount = std::clamp(iSegments, 3, 256);
    constexpr float kTwoPi = 6.2831853071795864769f;
    const float fStep = kTwoPi / (float)iCount;
    Vec2 v2PrevOuter{v2Center.x + fOuterX, v2Center.y};
    Vec2 v2PrevInner{v2Center.x + fInnerX, v2Center.y};
    for (int iIndex = 1; iIndex <= iCount; ++iIndex)
    {
      const float fAngle = (iIndex == iCount) ? 0.0f : fStep * (float)iIndex;
      const float fCos = std::cos(fAngle);
      const float fSin = std::sin(fAngle);
      const Vec2 v2CurrOuter{v2Center.x + fCos * fOuterX, v2Center.y + fSin * fOuterY};
      const Vec2 v2CurrInner{v2Center.x + fCos * fInnerX, v2Center.y + fSin * fInnerY};
      Device().DrawTriangleFilled(v2PrevOuter, v2CurrOuter, v2CurrInner, oColor);
      Device().DrawTriangleFilled(v2PrevOuter, v2CurrInner, v2PrevInner, oColor);
      v2PrevOuter = v2CurrOuter;
      v2PrevInner = v2CurrInner;
    }
  }

  void DrawPoly(Vec2 v2Center, int iSides, float fRadius, float fRotationDeg, Color oColor)
  {
    if (!s_bInitialized || iSides < 3 || fRadius <= 0.0f)
      return;
    constexpr float kDegToRad = 0.017453292519943295f;
    constexpr float kTwoPi = 6.2831853071795864769f;
    const float fStartRad = fRotationDeg * kDegToRad;
    const float fStep = kTwoPi / (float)iSides;
    Vec2 v2Prev{v2Center.x + std::cos(fStartRad) * fRadius, v2Center.y + std::sin(fStartRad) * fRadius};
    for (int iIndex = 1; iIndex <= iSides; ++iIndex)
    {
      const float fAngle = fStartRad + ((iIndex == iSides) ? 0.0f : fStep * (float)iIndex);
      const Vec2 v2Curr{v2Center.x + std::cos(fAngle) * fRadius, v2Center.y + std::sin(fAngle) * fRadius};
      Device().DrawTriangleFilled(v2Center, v2Prev, v2Curr, oColor);
      v2Prev = v2Curr;
    }
  }

  void DrawPolyLinesEx(Vec2 v2Center, int iSides, float fRadius, float fRotationDeg, float fThickness, Color oColor)
  {
    if (!s_bInitialized || iSides < 3 || fRadius <= 0.0f || fThickness <= 0.0f)
      return;
    constexpr float kDegToRad = 0.017453292519943295f;
    constexpr float kTwoPi = 6.2831853071795864769f;
    const float fStartRad = fRotationDeg * kDegToRad;
    const float fStep = kTwoPi / (float)iSides;
    Vec2 v2Prev{v2Center.x + std::cos(fStartRad) * fRadius, v2Center.y + std::sin(fStartRad) * fRadius};
    for (int iIndex = 1; iIndex <= iSides; ++iIndex)
    {
      const float fAngle = fStartRad + ((iIndex == iSides) ? 0.0f : fStep * (float)iIndex);
      const Vec2 v2Curr{v2Center.x + std::cos(fAngle) * fRadius, v2Center.y + std::sin(fAngle) * fRadius};
      Device().DrawLine(v2Prev, v2Curr, fThickness, oColor);
      v2Prev = v2Curr;
    }
  }
#ifdef __ANDROID__
  void SetAndroidApp(::android_app *pApp)
  {
    s_pAndroidApp = pApp;
  }
  ::android_app *GetAndroidApp()
  {
    return s_pAndroidApp;
  }
#endif
#if defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE
  void SetIOSMetalView(void *pView)
  {
    s_pIOSMetalView = pView;
    if (!pView)
      s_dqIOSTouchQueue.clear();
  }
  void *GetIOSMetalView()
  {
    return s_pIOSMetalView;
  }
  void PushIOSTouchEvent(std::int64_t iId, Vec2 v2Position, TouchPhase ePhase)
  {
    static constexpr std::size_t kMaxPendingTouchEvents = 256;
    if (s_dqIOSTouchQueue.size() >= kMaxPendingTouchEvents)
      s_dqIOSTouchQueue.pop_front();
    s_dqIOSTouchQueue.push_back({iId, v2Position, ePhase});
  }
  bool PopIOSTouchEvent(IOSTouchEvent &oOutEvent)
  {
    if (s_dqIOSTouchQueue.empty())
      return false;
    oOutEvent = s_dqIOSTouchQueue.front();
    s_dqIOSTouchQueue.pop_front();
    return true;
  }
#endif
} // namespace render
