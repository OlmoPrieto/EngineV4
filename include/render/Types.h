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

  struct Texture
  {
    std::uint64_t id = 0;
    int width = 0;
    int height = 0;
    std::uint32_t bindlessIndex = kInvalidBindlessIndex;
    std::uint32_t mipLevels = 1;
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
  enum class BlendMode : std::uint8_t
  {
    Alpha,
    Additive,
    Opaque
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
