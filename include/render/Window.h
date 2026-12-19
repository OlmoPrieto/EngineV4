#pragma once

#include "render/Types.h"

#include <string>

#ifdef __APPLE__
#include <TargetConditionals.h>
#endif

#ifdef __ANDROID__
struct android_app;
#endif

namespace render
{
  bool WindowShouldClose();
  void PollEvents();
  void SetTargetFPS(unsigned int uFps);
  float GetFrameTime();
  double GetTime();
  int GetScreenWidth();
  int GetScreenHeight();
  SafeAreaInsets GetSafeAreaInsets();
  Vec2 GetMousePosition();
  int GetMouseX();
  int GetMouseY();
  bool IsKeyPressed(Key eKey);
  bool IsKeyDown(Key eKey);
  bool IsMouseButtonPressed(MouseButton eButton);
  bool IsMouseButtonDown(MouseButton eButton);
  bool IsMouseButtonReleased(MouseButton eButton);
  std::size_t GetTouchCount();
  TouchPoint GetTouch(std::size_t uIndex);
  int GetCharPressed();
  const char *GetClipboardText();
  bool IsWindowReady();
#ifdef __ANDROID__
  void SetAndroidApp(::android_app *pApp);
  ::android_app *GetAndroidApp();
#endif
#if defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE
  struct IOSTouchEvent
  {
    std::int64_t id = -1;
    Vec2 position{};
    TouchPhase phase = TouchPhase::Moved;
  };
  void SetIOSMetalView(void *pView);
  void *GetIOSMetalView();
  void PushIOSTouchEvent(std::int64_t iId, Vec2 v2Position, TouchPhase ePhase);
  bool PopIOSTouchEvent(IOSTouchEvent &oOutEvent);
#endif
} // namespace render
