#ifdef __APPLE__
#include <TargetConditionals.h>
#endif

#if !defined(__ANDROID__) && !(defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE)

#include "raylib/raylib.h"

#undef LIGHTGRAY
#undef GRAY
#undef DARKGRAY
#undef YELLOW
#undef GOLD
#undef RED
#undef GREEN
#undef BLUE
#undef PURPLE
#undef SKYBLUE
#undef WHITE
#undef BLACK
#undef BLANK

#include "render/RenderDevice.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <unordered_set>

namespace render
{
  namespace
  {
    ::Color ToRaylib(Color oColor)
    {
      return {oColor.r, oColor.g, oColor.b, oColor.a};
    }

    ::Rectangle ToRaylib(Rect oRect)
    {
      return {oRect.x, oRect.y, oRect.width, oRect.height};
    }

    ::Vector2 ToRaylib(Vec2 v2Value)
    {
      return {v2Value.x, v2Value.y};
    }

    class CRaylibDevice final : public IRenderDevice
    {
    public:
      ~CRaylibDevice() override
      {
        Shutdown();
      }

      bool Initialize(const WindowDesc &oWindowDesc) override
      {
        ::InitWindow(oWindowDesc.width, oWindowDesc.height, oWindowDesc.title);
        if (oWindowDesc.vsync)
          ::SetWindowState(FLAG_VSYNC_HINT);
        return ::IsWindowReady();
      }

      void Shutdown() override
      {
        for (auto &oPair : m_dctTextures)
        {
          if (m_setRenderTargetTextureIds.find(oPair.first) == m_setRenderTargetTextureIds.end())
            ::UnloadTexture(oPair.second);
        }
        m_dctTextures.clear();
        for (auto &oPair : m_dctTargets)
          ::UnloadRenderTexture(oPair.second);
        m_dctTargets.clear();
        m_setRenderTargetTextureIds.clear();
        m_bPolledInEndFrame = false;
        if (::IsWindowReady())
          ::CloseWindow();
      }

      bool BeginFrame(Color oClear) override
      {
        if (!::IsWindowReady() || ::WindowShouldClose())
          return false;
        ::BeginDrawing();
        ::ClearBackground(ToRaylib(oClear));
        return true;
      }

      void EndFrame() override
      {
        ::EndDrawing();
        m_bPolledInEndFrame = true;
      }

      void DrawTriangle() override
      {
        ::DrawTriangle({0.0f, 0.0f}, {100.0f, 0.0f}, {50.0f, 100.0f}, ToRaylib(render::WHITE));
      }

      bool WindowShouldClose() const override
      {
        return !::IsWindowReady() || ::WindowShouldClose();
      }

      void PollEvents() override
      {
        if (m_bPolledInEndFrame)
        {
          m_bPolledInEndFrame = false;
          return;
        }
        ::PollInputEvents();
      }

      void CloseWindow() override
      {
        ::CloseWindow();
      }

      void SetTargetFPS(unsigned int uFps) override
      {
        ::SetTargetFPS((int)uFps);
      }

      float GetFrameTime() const override
      {
        static constexpr float kMaxFrameTime = 0.1f;
        static constexpr float kResumeResetThreshold = 0.25f;
        const float fRawDelta = ::GetFrameTime();
        if (!std::isfinite(fRawDelta) || fRawDelta < 0.0f || fRawDelta > kResumeResetThreshold)
          return 1.0f / 60.0f;
        return std::min(fRawDelta, kMaxFrameTime);
      }

      double GetTime() const override
      {
        return ::GetTime();
      }

      int GetScreenWidth() const override
      {
        return ::GetScreenWidth();
      }

      int GetScreenHeight() const override
      {
        return ::GetScreenHeight();
      }

      Vec2 GetMousePosition() const override
      {
        ::Vector2 v2Pos = ::GetMousePosition();
        return {v2Pos.x, v2Pos.y};
      }

      bool IsKeyPressed(Key eKey) const override
      {
        return ::IsKeyPressed(ToKey(eKey));
      }

      bool IsKeyDown(Key eKey) const override
      {
        return ::IsKeyDown(ToKey(eKey));
      }

      bool IsMouseButtonPressed(MouseButton eButton) const override
      {
        return ::IsMouseButtonPressed(ToMouse(eButton));
      }

      bool IsMouseButtonDown(MouseButton eButton) const override
      {
        return ::IsMouseButtonDown(ToMouse(eButton));
      }

      bool IsMouseButtonReleased(MouseButton eButton) const override
      {
        return ::IsMouseButtonReleased(ToMouse(eButton));
      }

      int GetCharPressed() override
      {
        return ::GetCharPressed();
      }

      const char *GetClipboardText() const override
      {
        return ::GetClipboardText();
      }

      void SetClipboardText(const char *pText) override
      {
        ::SetClipboardText(pText ? pText : "");
      }

      void DrawRect(Rect oRect, Color oColor, float fRadius, float fBorder) override
      {
        const float fMinDim = oRect.width < oRect.height ? oRect.width : oRect.height;
        float fRoundness = (fRadius > 0.0f && fMinDim > 0.0f) ? (fRadius / (fMinDim * 0.5f)) : 0.0f;
        if (fRoundness > 1.0f)
          fRoundness = 1.0f;
        if (fBorder > 0.0f)
        {
          if (fRoundness > 0.0f)
            ::DrawRectangleRoundedLinesEx(ToRaylib(oRect), fRoundness, 8, fBorder, ToRaylib(oColor));
          else
            ::DrawRectangleLinesEx(ToRaylib(oRect), fBorder, ToRaylib(oColor));
          return;
        }
        if (fRoundness > 0.0f)
          ::DrawRectangleRounded(ToRaylib(oRect), fRoundness, 8, ToRaylib(oColor));
        else
          ::DrawRectangleRec(ToRaylib(oRect), ToRaylib(oColor));
      }

      void DrawLine(Vec2 v2From, Vec2 v2To, float fThickness, Color oColor) override
      {
        ::DrawLineEx(ToRaylib(v2From), ToRaylib(v2To), fThickness, ToRaylib(oColor));
      }

      void DrawTriangleFilled(Vec2 v2A, Vec2 v2B, Vec2 v2C, Color oColor) override
      {
        // Raylib's DrawTriangle culls clockwise triangles in Y-down screen space; enforce CCW winding.
        const float fCross = (v2B.x - v2A.x) * (v2C.y - v2A.y) - (v2B.y - v2A.y) * (v2C.x - v2A.x);
        if (fCross > 0.0f)
          std::swap(v2B, v2C);
        ::DrawTriangle(ToRaylib(v2A), ToRaylib(v2B), ToRaylib(v2C), ToRaylib(oColor));
      }

      void DrawTexture(Texture oTexture, Rect oSource, Rect oDestination, Color oTint) override
      {
        DrawTexturePro(oTexture, oSource, oDestination, {}, 0.0f, oTint);
      }

      void DrawTexturePro(Texture oTexture, Rect oSource, Rect oDestination, Vec2 v2Origin, float fRotation,
                          Color oTint) override
      {
        auto it = m_dctTextures.find(oTexture.id);
        if (it == m_dctTextures.end())
          return;
        ::DrawTexturePro(it->second, ToRaylib(oSource), ToRaylib(oDestination), ToRaylib(v2Origin), fRotation,
                         ToRaylib(oTint));
      }

      void DrawText(const char *pText, Vec2 v2Position, float fSize, Color oColor) override
      {
        ::DrawText(pText ? pText : "", (int)v2Position.x, (int)v2Position.y, (int)fSize, ToRaylib(oColor));
      }

      void DrawText(const char *pText, Vec2 v2Position, float fSize, float fSpacing, Color oColor) override
      {
        ::DrawTextEx(::GetFontDefault(), pText ? pText : "", ToRaylib(v2Position), fSize, fSpacing, ToRaylib(oColor));
      }

      Vec2 MeasureText(const char *pText, float fSize) const override
      {
        return MeasureText(pText, fSize, fSize / 10.0f);
      }

      Vec2 MeasureText(const char *pText, float fSize, float fSpacing) const override
      {
        ::Vector2 v2Measured = ::MeasureTextEx(::GetFontDefault(), pText ? pText : "", fSize, fSpacing);
        return {v2Measured.x, v2Measured.y};
      }

      Texture CreateTexture(const ImageData &oImage) override
      {
        if (oImage.width <= 0 || oImage.height <= 0 || oImage.rgba.empty())
          return {};
        ::Image oData{const_cast<std::uint8_t *>(oImage.rgba.data()), oImage.width, oImage.height, 1,
                      PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
        ::Texture2D oTexture = ::LoadTextureFromImage(oData);
        if (!oTexture.id)
          return {};
        const uint64_t uId = ++m_uNextId;
        m_dctTextures.emplace(uId, oTexture);
        return {uId, oTexture.width, oTexture.height};
      }

      RenderTexture CreateRenderTexture(int iWidth, int iHeight) override
      {
        ::RenderTexture2D oTarget = ::LoadRenderTexture(iWidth, iHeight);
        if (!oTarget.id)
          return {};
        const uint64_t uTargetId = ++m_uNextId;
        const uint64_t uTextureId = ++m_uNextId;
        m_dctTargets.emplace(uTargetId, oTarget);
        m_dctTextures.emplace(uTextureId, oTarget.texture);
        m_setRenderTargetTextureIds.insert(uTextureId);
        return {uTargetId, {uTextureId, oTarget.texture.width, oTarget.texture.height}};
      }

      void DestroyRenderTexture(RenderTexture oTarget) override
      {
        auto it = m_dctTargets.find(oTarget.id);
        if (it == m_dctTargets.end())
          return;
        ::UnloadRenderTexture(it->second);
        m_dctTargets.erase(it);
        m_dctTextures.erase(oTarget.texture.id);
        m_setRenderTargetTextureIds.erase(oTarget.texture.id);
      }

      void BeginRenderTexture(RenderTexture oTarget) override
      {
        auto it = m_dctTargets.find(oTarget.id);
        if (it != m_dctTargets.end())
          ::BeginTextureMode(it->second);
      }

      void EndRenderTexture() override
      {
        ::EndTextureMode();
      }

      void Clear(Color oColor) override
      {
        ::ClearBackground(ToRaylib(oColor));
      }

      void DestroyTexture(Texture oTexture) override
      {
        auto it = m_dctTextures.find(oTexture.id);
        if (it != m_dctTextures.end())
        {
          ::UnloadTexture(it->second);
          m_dctTextures.erase(it);
        }
      }

      void SetTextureFilter(Texture oTexture, Filter eFilter) override
      {
        auto it = m_dctTextures.find(oTexture.id);
        if (it != m_dctTextures.end())
          ::SetTextureFilter(it->second,
                             eFilter == Filter::Nearest ? ::TEXTURE_FILTER_POINT : ::TEXTURE_FILTER_BILINEAR);
      }

      void PushScissor(Rect oRect) override
      {
        ::BeginScissorMode((int)oRect.x, (int)oRect.y, (int)oRect.width, (int)oRect.height);
      }

      void PopScissor() override
      {
        ::EndScissorMode();
      }

      void SetBlendMode(BlendMode eMode) override
      {
        if (m_eBlendMode != BlendMode::Alpha)
          ::EndBlendMode();
        if (eMode != BlendMode::Opaque)
          ::BeginBlendMode(eMode == BlendMode::Additive ? BLEND_ADDITIVE : BLEND_ALPHA);
        m_eBlendMode = eMode;
      }

      void *NativeWindow() const override
      {
        return ::GetWindowHandle();
      }

    private:
      static int ToKey(Key eKey)
      {
        switch (eKey)
        {
        case Key::Escape:
          return ::KEY_ESCAPE;
        case Key::Left:
          return ::KEY_LEFT;
        case Key::Right:
          return ::KEY_RIGHT;
        case Key::Backspace:
          return ::KEY_BACKSPACE;
        case Key::Delete:
          return ::KEY_DELETE;
        case Key::LeftControl:
          return ::KEY_LEFT_CONTROL;
        case Key::RightControl:
          return ::KEY_RIGHT_CONTROL;
        case Key::V:
          return ::KEY_V;
        case Key::R:
          return ::KEY_R;
        case Key::P:
          return ::KEY_P;
        default:
          return ::KEY_NULL;
        }
      }

      static int ToMouse(MouseButton eButton)
      {
        switch (eButton)
        {
        case MouseButton::Left:
          return ::MOUSE_BUTTON_LEFT;
        case MouseButton::Right:
          return ::MOUSE_BUTTON_RIGHT;
        case MouseButton::Middle:
          return ::MOUSE_BUTTON_MIDDLE;
        default:
          return ::MOUSE_BUTTON_LEFT;
        }
      }

      uint64_t m_uNextId = 0;
      std::unordered_map<uint64_t, ::Texture2D> m_dctTextures;
      std::unordered_map<uint64_t, ::RenderTexture2D> m_dctTargets;
      std::unordered_set<uint64_t> m_setRenderTargetTextureIds;
      BlendMode m_eBlendMode = BlendMode::Alpha;
      bool m_bPolledInEndFrame = false;
    };
  } // namespace

  std::unique_ptr<IRenderDevice> CreateRaylibDevice()
  {
    return std::make_unique<CRaylibDevice>();
  }
} // namespace render

#else

#include "render/RenderDevice.h"

namespace render
{
  // Mobile targets use the native Vulkan (Android) and Metal (iOS) backends instead of raylib.
  std::unique_ptr<IRenderDevice> CreateRaylibDevice()
  {
    return nullptr;
  }
} // namespace render

#endif
