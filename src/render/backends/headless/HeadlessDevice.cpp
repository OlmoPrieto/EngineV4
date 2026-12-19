#include "render/RenderDevice.h"

namespace render
{
  namespace
  {
    // Null-rendering device for non-visual execution; draw and input operations intentionally do nothing.
    class CHeadlessDevice final : public IRenderDevice
    {
    public:
      bool Initialize(const WindowDesc &) override
      {
        m_bReady = true;
        return true;
      }
      void Shutdown() override
      {
        m_bReady = false;
      }
      bool BeginFrame(Color) override
      {
        return m_bReady;
      }
      void EndFrame() override
      {
      }
      void DrawTriangle() override
      {
      }
      bool WindowShouldClose() const override
      {
        return !m_bReady;
      }
      void PollEvents() override
      {
      }
      void DrawRect(Rect, Color, float, float) override
      {
      }
      void DrawLine(Vec2, Vec2, float, Color) override
      {
      }
      void DrawTriangleFilled(Vec2, Vec2, Vec2, Color) override
      {
      }
      void DrawTexture(Texture, Rect, Rect, Color) override
      {
      }
      void DrawText(const char *, Vec2, float, Color) override
      {
      }
      Vec2 MeasureText(const char *pText, float fSize) const override
      {
        std::size_t uCount = 0;
        if (pText)
          while (*pText++)
            ++uCount;
        return {uCount * fSize * 0.6f, fSize};
      }
      Texture CreateTexture(const ImageData &oImage) override
      {
        return {++m_uNextId, oImage.width, oImage.height};
      }
      void DestroyTexture(Texture) override
      {
      }
      void PushScissor(Rect) override
      {
      }
      void PopScissor() override
      {
      }
      void SetBlendMode(BlendMode) override
      {
      }
      void *NativeWindow() const override
      {
        return nullptr;
      }

    private:
      std::uint64_t m_uNextId = 0;
      bool m_bReady = false;
    };
  } // namespace

  std::unique_ptr<IRenderDevice> CreateHeadlessDevice()
  {
    return std::make_unique<CHeadlessDevice>();
  }
} // namespace render
