#pragma once

#include "render/RenderDevice.h"
#include "render/Shader.h"
#include "render/Texture.h"
#include "render/Window.h"

#include <cstring>
#include <string>

namespace render
{
  // Selects and initializes the process-wide backend; Initialize replaces any previously active device.
  bool Initialize(const WindowDesc &oWindowDesc, Backend eBackend = Backend::Vulkan);
  void SelectBackend(Backend eBackend);
  Backend GetSelectedBackend();
  bool InitializeSelected(const WindowDesc &oWindowDesc);
  inline void InitWindow(int iWidth, int iHeight, const char *pTitle)
  {
    WindowDesc oDesc{iWidth, iHeight, pTitle, true, false, true};
    InitializeSelected(oDesc);
  }
  void WaitIdle();
  void Shutdown();
  inline void CloseWindow()
  {
    Shutdown();
  }
  Texture LoadTexture(const std::string &sPath);
  Texture CreateTexture(const ImageData &oImage);
  ImageData GenImageColor(int iWidth, int iHeight, Color oColor);
  Texture LoadTextureFromImage(const ImageData &oImage);
  void DestroyTexture(Texture &oTexture);
  void UnloadTexture(Texture &oTexture);
  inline void UnloadImage(ImageData &oImage)
  {
    oImage = {};
  }
  RenderTexture LoadRenderTexture(int iWidth, int iHeight);
  void UnloadRenderTexture(RenderTexture &oTarget);
  void BeginTextureMode(RenderTexture oTarget);
  void EndTextureMode();
  void ClearBackground(Color oColor);
  void SetTextureFilter(Texture oTexture, Filter eFilter);
  void SetBlendMode(BlendMode eMode);
  Shader LoadShader(const std::string &sVertexSpirv, const std::string &sFragmentSpirv);
  void UseShader(Shader oShader);
  void SetUniform(Shader oShader, const char *pName, float fValue);
  void SetUniform(Shader oShader, const char *pName, const float *afValues, std::uint32_t uCount);
  void DestroyShader(Shader &oShader);
  void SetClipboardText(const char *pText);

  void EndDrawing();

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

  // Opens a frame only when the backend acquired a drawable target; pair success with EndDrawing.
  bool BeginDrawing(Color oClear = Black);
  inline void Clear(Color oColor)
  {
    Device().Clear(oColor);
  }
  inline void DrawTriangle()
  {
    Device().DrawTriangle();
  }
  inline void DrawRectangle(Rect oRect, Color oColor)
  {
    Device().DrawRect(oRect, oColor);
  }
  inline void DrawRectangleRec(Rect oRect, Color oColor)
  {
    Device().DrawRect(oRect, oColor);
  }
  inline void DrawRectangle(int iX, int iY, int iWidth, int iHeight, Color oColor)
  {
    Device().DrawRect({(float)iX, (float)iY, (float)iWidth, (float)iHeight}, oColor);
  }
  inline void DrawRectangleLines(Rect oRect, float fThickness, Color oColor)
  {
    Device().DrawRect(oRect, oColor, 0.0f, fThickness);
  }
  inline void DrawRectangleLines(int iX, int iY, int iWidth, int iHeight, Color oColor)
  {
    Device().DrawRect({(float)iX, (float)iY, (float)iWidth, (float)iHeight}, oColor, 0.0f, 1.0f);
  }
  inline void DrawRectangleLinesEx(Rect oRect, float fThickness, Color oColor)
  {
    Device().DrawRect(oRect, oColor, 0.0f, fThickness);
  }
  inline void DrawRoundedRectangle(Rect oRect, float fRadius, Color oColor)
  {
    Device().DrawRect(oRect, oColor, fRadius * (oRect.width < oRect.height ? oRect.width : oRect.height) * 0.5f);
  }
  inline void DrawRoundedRectangleLines(Rect oRect, float fRadius, float fBorder, Color oColor)
  {
    Device().DrawRect(oRect, oColor, fRadius * (oRect.width < oRect.height ? oRect.width : oRect.height) * 0.5f,
                      fBorder);
  }
  inline void DrawRectangleRounded(Rect oRect, float fRadius, int, Color oColor)
  {
    DrawRoundedRectangle(oRect, fRadius, oColor);
  }
  inline void DrawRectangleRoundedLinesEx(Rect oRect, float fRadius, int, float fBorder, Color oColor)
  {
    DrawRoundedRectangleLines(oRect, fRadius, fBorder, oColor);
  }
  inline void DrawLine(Vec2 v2From, Vec2 v2To, float fThickness, Color oColor)
  {
    Device().DrawLine(v2From, v2To, fThickness, oColor);
  }
  inline void DrawLine(float fX1, float fY1, float fX2, float fY2, Color oColor)
  {
    Device().DrawLine({fX1, fY1}, {fX2, fY2}, 1.0f, oColor);
  }
  inline void DrawLineEx(Vec2 v2From, Vec2 v2To, float fThickness, Color oColor)
  {
    Device().DrawLine(v2From, v2To, fThickness, oColor);
  }
  void DrawLineDashed(Vec2 v2From, Vec2 v2To, float fThickness, float fDashLength, float fGapLength, Color oColor);
  void DrawPolyline(const Vec2 *av2Points, std::size_t uCount, float fThickness, Color oColor, bool bClosed = false);
  inline void DrawLineStrip(const Vec2 *av2Points, int iPointCount, Color oColor)
  {
    if (iPointCount > 1)
      DrawPolyline(av2Points, (std::size_t)iPointCount, 1.0f, oColor, false);
  }
  inline void DrawTriangle(Vec2 v2A, Vec2 v2B, Vec2 v2C, Color oColor)
  {
    Device().DrawTriangleFilled(v2A, v2B, v2C, oColor);
  }
  void DrawTriangleLines(Vec2 v2A, Vec2 v2B, Vec2 v2C, Color oColor, float fThickness = 1.0f);
  void DrawCircle(Vec2 v2Center, float fRadius, Color oColor, int iSegments = 36);
  inline void DrawCircle(int iCenterX, int iCenterY, float fRadius, Color oColor)
  {
    DrawCircle({(float)iCenterX, (float)iCenterY}, fRadius, oColor);
  }
  inline void DrawCircleV(Vec2 v2Center, float fRadius, Color oColor)
  {
    DrawCircle(v2Center, fRadius, oColor);
  }
  void DrawCircleLines(Vec2 v2Center, float fRadius, float fThickness, Color oColor, int iSegments = 36);
  inline void DrawCircleLines(int iCenterX, int iCenterY, float fRadius, Color oColor)
  {
    DrawCircleLines({(float)iCenterX, (float)iCenterY}, fRadius, 1.0f, oColor);
  }
  void DrawRing(Vec2 v2Center, float fInnerRadius, float fOuterRadius, float fStartAngleDeg, float fEndAngleDeg,
                int iSegments, Color oColor);
  void DrawEllipse(Vec2 v2Center, float fRadiusX, float fRadiusY, Color oColor, int iSegments = 36);
  void DrawEllipseLines(Vec2 v2Center, float fRadiusX, float fRadiusY, float fThickness, Color oColor,
                        int iSegments = 36);
  void DrawPoly(Vec2 v2Center, int iSides, float fRadius, float fRotationDeg, Color oColor);
  void DrawPolyLinesEx(Vec2 v2Center, int iSides, float fRadius, float fRotationDeg, float fThickness, Color oColor);
  inline void DrawPolyLines(Vec2 v2Center, int iSides, float fRadius, float fRotationDeg, Color oColor)
  {
    DrawPolyLinesEx(v2Center, iSides, fRadius, fRotationDeg, 1.0f, oColor);
  }
  inline void DrawTexture(Texture oTexture, Rect oDestination, Color oTint = White)
  {
    Device().DrawTexture(oTexture, {0.0f, 0.0f, (float)oTexture.width, (float)oTexture.height}, oDestination, oTint);
  }
  inline void DrawTexture(Texture oTexture, float fX, float fY, Color oTint)
  {
    DrawTexture(oTexture, {fX, fY, (float)oTexture.width, (float)oTexture.height}, oTint);
  }
  inline void DrawTextureEx(Texture oTexture, Vec2 v2Position, float fRotation, float fScale, Color oTint = White)
  {
    const Rect oDestination{v2Position.x, v2Position.y, (float)oTexture.width * fScale,
                            (float)oTexture.height * fScale};
    Device().DrawTexturePro(oTexture, {0.0f, 0.0f, (float)oTexture.width, (float)oTexture.height}, oDestination, {},
                            fRotation, oTint);
  }
  inline void DrawTexturePro(Texture oTexture, Rect oSource, Rect oDestination, Color oTint = White)
  {
    Device().DrawTexture(oTexture, oSource, oDestination, oTint);
  }
  inline void DrawTexturePro(Texture oTexture, Rect oSource, Rect oDestination, Vec2 v2Origin, float fRotation,
                             Color oTint = White)
  {
    Device().DrawTexturePro(oTexture, oSource, oDestination, v2Origin, fRotation, oTint);
  }
  inline void DrawText(const char *pText, float fX, float fY, float fSize, Color oColor)
  {
    Device().DrawText(pText, {fX, fY}, fSize, oColor);
  }
  inline void DrawTextEx(Font, const char *pText, Vec2 v2Position, float fSize, float fSpacing, Color oColor)
  {
    Device().DrawText(pText, v2Position, fSize, fSpacing, oColor);
  }
  inline void BeginScissorMode(int iX, int iY, int iWidth, int iHeight)
  {
    Device().PushScissor({(float)iX, (float)iY, (float)iWidth, (float)iHeight});
  }
  inline void EndScissorMode()
  {
    Device().PopScissor();
  }
  inline bool CheckCollisionPointRec(Vec2 v2Point, Rect oRect)
  {
    return v2Point.x >= oRect.x && v2Point.x <= oRect.x + oRect.width && v2Point.y >= oRect.y &&
           v2Point.y <= oRect.y + oRect.height;
  }
  inline Font GetFontDefault()
  {
    return {};
  }
  inline Vec2 MeasureTextEx(Font, const char *pText, float fSize, float fSpacing)
  {
    return Device().MeasureText(pText, fSize, fSpacing);
  }
  inline int MeasureText(const char *pText, int iSize)
  {
    return (int)Device().MeasureText(pText, (float)iSize).x;
  }
} // namespace render
