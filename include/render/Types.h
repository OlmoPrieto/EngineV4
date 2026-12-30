#pragma once

#include <cstddef>
#include <cstdint>

namespace render
{
  struct Color
  {
    std::uint8_t r = 255;
    std::uint8_t g = 255;
    std::uint8_t b = 255;
    std::uint8_t a = 255;
  };

  struct Vec2
  {
    float x = 0.0f;
    float y = 0.0f;
  };

  struct Rect
  {
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
  };

  struct SafeAreaInsets
  {
    float left = 0.0f;
    float top = 0.0f;
    float right = 0.0f;
    float bottom = 0.0f;
  };

  inline constexpr std::size_t kMaxTouches = 8;

  enum class TouchPhase : std::uint8_t
  {
    Began,
    Moved,
    Ended,
    Cancelled
  };

  struct TouchPoint
  {
    std::int64_t id = -1;
    Vec2 position{};
    bool active = false;
    bool pressed = false;
    bool released = false;
  };

  inline constexpr std::uint32_t kInvalidBindlessIndex = 0xFFFFFFFFu;

  enum class ETextureFormat : std::uint8_t
  {
    RGBA8Unorm,
    RGBA8Srgb,
    D32Float,
    BC7Unorm,       // PC block-compressed 4x4 (16 bytes/block)
    BC7Srgb,        // PC block-compressed 4x4 sRGB (16 bytes/block)
    ASTC_4x4_Unorm, // Mobile block-compressed 4x4 (16 bytes/block)
    ASTC_4x4_Srgb,  // Mobile block-compressed 4x4 sRGB (16 bytes/block)
    ASTC_6x6_Unorm, // Mobile block-compressed 6x6 (16 bytes/block)
    ASTC_6x6_Srgb,  // Mobile block-compressed 6x6 sRGB (16 bytes/block)
    ASTC_8x8_Unorm, // Mobile block-compressed 8x8 (16 bytes/block)
    ASTC_8x8_Srgb   // Mobile block-compressed 8x8 sRGB (16 bytes/block)
  };

  [[nodiscard]] constexpr bool IsBC7TextureFormat(ETextureFormat eFormat) noexcept
  {
    return eFormat == ETextureFormat::BC7Unorm || eFormat == ETextureFormat::BC7Srgb;
  }

  [[nodiscard]] constexpr bool IsAstcTextureFormat(ETextureFormat eFormat) noexcept
  {
    return eFormat == ETextureFormat::ASTC_4x4_Unorm || eFormat == ETextureFormat::ASTC_4x4_Srgb ||
           eFormat == ETextureFormat::ASTC_6x6_Unorm || eFormat == ETextureFormat::ASTC_6x6_Srgb ||
           eFormat == ETextureFormat::ASTC_8x8_Unorm || eFormat == ETextureFormat::ASTC_8x8_Srgb;
  }

  [[nodiscard]] constexpr bool IsCompressedTextureFormat(ETextureFormat eFormat) noexcept
  {
    return IsBC7TextureFormat(eFormat) || IsAstcTextureFormat(eFormat);
  }

  [[nodiscard]] constexpr bool IsSrgbTextureFormat(ETextureFormat eFormat) noexcept
  {
    return eFormat == ETextureFormat::RGBA8Srgb || eFormat == ETextureFormat::BC7Srgb ||
           eFormat == ETextureFormat::ASTC_4x4_Srgb || eFormat == ETextureFormat::ASTC_6x6_Srgb ||
           eFormat == ETextureFormat::ASTC_8x8_Srgb;
  }

  [[nodiscard]] constexpr std::uint32_t GetTextureBlockWidth(ETextureFormat eFormat) noexcept
  {
    switch (eFormat)
    {
    case ETextureFormat::RGBA8Unorm:
    case ETextureFormat::RGBA8Srgb:
    case ETextureFormat::D32Float:
      return 1u;
    case ETextureFormat::BC7Unorm:
    case ETextureFormat::BC7Srgb:
    case ETextureFormat::ASTC_4x4_Unorm:
    case ETextureFormat::ASTC_4x4_Srgb:
      return 4u;
    case ETextureFormat::ASTC_6x6_Unorm:
    case ETextureFormat::ASTC_6x6_Srgb:
      return 6u;
    case ETextureFormat::ASTC_8x8_Unorm:
    case ETextureFormat::ASTC_8x8_Srgb:
      return 8u;
    }
    return 0u;
  }

  [[nodiscard]] constexpr std::uint32_t GetTextureBlockHeight(ETextureFormat eFormat) noexcept
  {
    return GetTextureBlockWidth(eFormat);
  }

  [[nodiscard]] constexpr std::uint32_t GetTextureBlockBytes(ETextureFormat eFormat) noexcept
  {
    switch (eFormat)
    {
    case ETextureFormat::RGBA8Unorm:
    case ETextureFormat::RGBA8Srgb:
    case ETextureFormat::D32Float:
      return 4u;
    case ETextureFormat::BC7Unorm:
    case ETextureFormat::BC7Srgb:
    case ETextureFormat::ASTC_4x4_Unorm:
    case ETextureFormat::ASTC_4x4_Srgb:
    case ETextureFormat::ASTC_6x6_Unorm:
    case ETextureFormat::ASTC_6x6_Srgb:
    case ETextureFormat::ASTC_8x8_Unorm:
    case ETextureFormat::ASTC_8x8_Srgb:
      return 16u;
    }
    return 0u;
  }

  [[nodiscard]] constexpr std::size_t CalculateTextureMipRowPitch(ETextureFormat eFormat,
                                                                  std::uint32_t uWidth) noexcept
  {
    const std::uint32_t uBlockW = GetTextureBlockWidth(eFormat);
    const std::uint32_t uBlockBytes = GetTextureBlockBytes(eFormat);
    if (uWidth == 0u || uBlockW == 0u || uBlockBytes == 0u)
      return 0u;
    const std::size_t uBlocksX =
        (static_cast<std::size_t>(uWidth) + static_cast<std::size_t>(uBlockW) - 1u) /
        static_cast<std::size_t>(uBlockW);
    if (uBlocksX > (static_cast<std::size_t>(-1) / static_cast<std::size_t>(uBlockBytes)))
      return 0u;
    return uBlocksX * static_cast<std::size_t>(uBlockBytes);
  }

  [[nodiscard]] constexpr std::size_t CalculateTextureMipByteSize(ETextureFormat eFormat,
                                                                  std::uint32_t uWidth,
                                                                  std::uint32_t uHeight) noexcept
  {
    const std::uint32_t uBlockH = GetTextureBlockHeight(eFormat);
    if (uHeight == 0u || uBlockH == 0u)
      return 0u;
    const std::size_t uRowPitch = CalculateTextureMipRowPitch(eFormat, uWidth);
    if (uRowPitch == 0u)
      return 0u;
    const std::size_t uBlocksY =
        (static_cast<std::size_t>(uHeight) + static_cast<std::size_t>(uBlockH) - 1u) /
        static_cast<std::size_t>(uBlockH);
    if (uBlocksY > (static_cast<std::size_t>(-1) / uRowPitch))
      return 0u;
    return uRowPitch * uBlocksY;
  }

  struct Texture
  {
    std::uint64_t id = 0;
    int width = 0;
    int height = 0;
    std::uint32_t bindlessIndex = kInvalidBindlessIndex;
    std::uint32_t mipLevels = 1;
    ETextureFormat format = ETextureFormat::RGBA8Unorm;
    explicit operator bool() const
    {
      return id != 0;
    }
  };

  struct RenderTexture
  {
    std::uint64_t id = 0;
    Texture texture{};
    explicit operator bool() const
    {
      return id != 0 && (bool)texture;
    }
  };

  struct Font
  {
    float baseSize = 10.0f;
  };

  using Vector2 = Vec2;
  using Rectangle = Rect;

  struct WindowDesc
  {
    int width = 800;
    int height = 600;
    const char *title = "EngineV4";
    bool resizable = true;
    bool validation = false;
    bool vsync = true;
  };

  enum class Backend : std::uint8_t
  {
    Vulkan,
    Raylib,
    Metal,
    Headless
  };
  // Blend modes supported by the RHI.
  // Keep Alpha(0), Additive(1), Opaque(2) indices stable for the 2D batcher pipeline table;
  // PremultipliedAlpha(3) is supported by 3D PipelineDesc3D (e.g. F6-03a particle pass:
  // srcRGB = One, dstRGB = OneMinusSrcAlpha, srcA = One, dstA = OneMinusSrcAlpha).
  enum class BlendMode : std::uint8_t
  {
    Alpha,
    Additive,
    Opaque,
    PremultipliedAlpha
  };
  enum class Filter : std::uint8_t
  {
    Nearest,
    Linear
  };
  enum class Key : std::uint8_t
  {
    Escape,
    Left,
    Right,
    Backspace,
    Delete,
    LeftControl,
    RightControl,
    V,
    R,
    P,
    Count
  };
  enum class MouseButton : std::uint8_t
  {
    Left,
    Right,
    Middle,
    Count
  };

  inline constexpr Color LightGray{200, 200, 200, 255};
  inline constexpr Color Gray{130, 130, 130, 255};
  inline constexpr Color DarkGray{80, 80, 80, 255};
  inline constexpr Color Yellow{253, 249, 0, 255};
  inline constexpr Color Gold{255, 203, 0, 255};
  inline constexpr Color Red{230, 41, 55, 255};
  inline constexpr Color Green{0, 228, 48, 255};
  inline constexpr Color Blue{0, 121, 241, 255};
  inline constexpr Color Purple{200, 122, 255, 255};
  inline constexpr Color Transparent{0, 0, 0, 0};

  inline constexpr Key KEY_ESCAPE = Key::Escape;
  inline constexpr Key KEY_LEFT = Key::Left;
  inline constexpr Key KEY_RIGHT = Key::Right;
  inline constexpr Key KEY_LEFT_CONTROL = Key::LeftControl;
  inline constexpr Key KEY_RIGHT_CONTROL = Key::RightControl;
  inline constexpr Key KEY_BACKSPACE = Key::Backspace;
  inline constexpr Key KEY_DELETE = Key::Delete;
  inline constexpr Key KEY_V = Key::V;
  inline constexpr Key KEY_R = Key::R;
  inline constexpr Key KEY_P = Key::P;
  inline constexpr MouseButton MOUSE_BUTTON_LEFT = MouseButton::Left;
  inline constexpr MouseButton MOUSE_BUTTON_RIGHT = MouseButton::Right;
  inline constexpr MouseButton MOUSE_BUTTON_MIDDLE = MouseButton::Middle;
  inline constexpr Filter TEXTURE_FILTER_POINT = Filter::Nearest;
  inline constexpr Filter TEXTURE_FILTER_BILINEAR = Filter::Linear;

  inline constexpr Color White{255, 255, 255, 255};
  inline constexpr Color Black{0, 0, 0, 255};
  inline constexpr Color SkyBlue{102, 191, 255, 255};
  inline constexpr Color WHITE = White;
  inline constexpr Color BLACK = Black;
  inline constexpr Color LIGHTGRAY = LightGray;
  inline constexpr Color GRAY = Gray;
  inline constexpr Color DARKGRAY = DarkGray;
  inline constexpr Color YELLOW = Yellow;
  inline constexpr Color GOLD = Gold;
  inline constexpr Color RED = Red;
  inline constexpr Color GREEN = Green;
  inline constexpr Color BLUE = Blue;
  inline constexpr Color PURPLE = Purple;
  inline constexpr Color SKYBLUE = SkyBlue;
  inline constexpr Color BLANK = Transparent;
} // namespace render
