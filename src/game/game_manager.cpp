#include "game/game_manager.h"

#include <cassert>
#include <filesystem>
#include <fstream>

#include "game/game.h"
#include "game/game_scene.h"
#include "game/inventory_scene.h"
#include "game/potions_scene.h"

// ------------------------

CGameManager::CGameManager()
{
  // POTION_0
  m_vctPotionsRecipes[(uint8)EPotion::POTION_0].push_back(1); // Red    triangle
  m_vctPotionsRecipes[(uint8)EPotion::POTION_0].push_back(1); // Red    triangle
  m_vctPotionsRecipes[(uint8)EPotion::POTION_0].push_back(1); // Red    triangle
  m_vctPotionsRecipes[(uint8)EPotion::POTION_0].push_back(5); // Green  triangle
  m_vctPotionsRecipes[(uint8)EPotion::POTION_0].push_back(6); // Green  square

  // POTION_1
  m_vctPotionsRecipes[(uint8)EPotion::POTION_1].push_back(1);   // Red    triangle
  m_vctPotionsRecipes[(uint8)EPotion::POTION_1].push_back(5);   // Green  triangle
  m_vctPotionsRecipes[(uint8)EPotion::POTION_1].push_back(9);   // Blue   triangle
  m_vctPotionsRecipes[(uint8)EPotion::POTION_1].push_back(2);   // Red    square
  m_vctPotionsRecipes[(uint8)EPotion::POTION_1].push_back(10);  // Blue   square
}

// ------------------------

CGameManager::~CGameManager()
{
  
}

// ------------------------

void CGameManager::Init()
{
  InitWindow((int)sm_uVirtualWindowWidth, (int)sm_uVirtualWindowHeight, "alchemistra");
  if (!IsWindowReady())
    return;
  SetTargetFPS(60);

  m_oRenderTarget = LoadRenderTexture(CGameManager::sm_uWindowWidth, CGameManager::sm_uWindowHeight);
  SetTextureFilter(m_oRenderTarget.texture, TEXTURE_FILTER_POINT);

  m_spTriangle  = std::make_shared<Texture2D>(LoadTexture("assets/triangle.png"));
  m_spSquare    = std::make_shared<Texture2D>(LoadTexture("assets/square.png"));
  m_spPentagon  = std::make_shared<Texture2D>(LoadTexture("assets/pentagon.png"));
  m_spCircle    = std::make_shared<Texture2D>(LoadTexture("assets/circle.png"));

  m_spPotion    = std::make_shared<Texture2D>(LoadTexture("assets/potion.png"));

  m_aoScenes[0] = new CGameScene();
  m_aoScenes[0]->Init("Game");

  m_aoScenes[1] = new CInventoryScene();
  m_aoScenes[1]->Init("Inventory");

  m_aoScenes[2] = new CPotionsScene();
  m_aoScenes[2]->Init("Potions");

  m_uCurrentScene = 0;

  m_auInventory[0]  = 10;
  m_auInventory[1]  = 5;
  m_auInventory[2]  = 3;
  m_auInventory[3]  = 0;
  m_auInventory[4]  = 8;
  m_auInventory[5]  = 5;
  m_auInventory[6]  = 7;
  m_auInventory[7]  = 1;
  m_auInventory[8]  = 9;
  m_auInventory[9]  = 3;
  m_auInventory[10] = 3;
  m_auInventory[11] = 1;
}

// ------------------------

void CGameManager::Destroy()
{
  if (m_aoScenes[0] != nullptr)
  {
    delete m_aoScenes[0];
    m_aoScenes[0] = nullptr;
  }
  if (m_aoScenes[1] != nullptr)
  {
    delete m_aoScenes[1];
    m_aoScenes[1] = nullptr;
  }
  if (m_aoScenes[2] != nullptr)
  {
    delete m_aoScenes[2];
    m_aoScenes[2] = nullptr;
  }
  if (IsWindowReady())
  {
    UnloadRenderTexture(m_oRenderTarget);
    if (m_spTriangle)
      UnloadTexture(*m_spTriangle);
    if (m_spSquare)
      UnloadTexture(*m_spSquare);
    if (m_spPentagon)
      UnloadTexture(*m_spPentagon);
    if (m_spCircle)
      UnloadTexture(*m_spCircle);
    if (m_spPotion)
      UnloadTexture(*m_spPotion);
    m_spTriangle.reset();
    m_spSquare.reset();
    m_spPentagon.reset();
    m_spCircle.reset();
    m_spPotion.reset();
  }
}

// ------------------------

void CGameManager::Loop()
{
  const float fDt = GetFrameTime();
  m_oInputManager.Update(fDt, GetViewportRect(), (float)sm_uWindowWidth, (float)sm_uWindowHeight);

  m_bWantClose = m_oInputManager.IsActionPressed(EInputAction::BACK_OR_PAUSE);
  
  const bool bCanChangeScene = m_aoScenes[m_uCurrentScene]->CanBeChanged();

  if (bCanChangeScene && m_oInputManager.IsActionPressed(EInputAction::SCENE_NEXT))
  {
    m_uCurrentScene = (m_uCurrentScene + 1) % (uint8)EScenes::COUNT;
  }
  if (bCanChangeScene && m_oInputManager.IsActionPressed(EInputAction::SCENE_PREV))
  {
    m_uCurrentScene = std::abs((int32)(m_uCurrentScene + (uint8)EScenes::COUNT) - 1) % (uint8)EScenes::COUNT;
  }

  m_aoScenes[m_uCurrentScene]->Update(fDt);

  Draw();
}

// ------------------------

void CGameManager::Draw()
{
  BeginTextureMode(m_oRenderTarget);
  ClearBackground(BLACK);
  // ----
  m_aoScenes[m_uCurrentScene]->Draw();
  // ----
  EndTextureMode();

  // --------------

  if (!BeginDrawing())
    return;
  ClearBackground(BLACK);

  // Raylib render textures use a bottom-up OpenGL origin, whereas Vulkan/Metal are top-down.
  const bool bFlipRenderTarget = render::GetSelectedBackend() == render::Backend::Raylib;
  Rectangle oSourceRect = { 0.0f, 0.0f, (float)m_oRenderTarget.texture.width,
                            bFlipRenderTarget ? -(float)m_oRenderTarget.texture.height
                                              : (float)m_oRenderTarget.texture.height };

  // Letterbox inside the safe area while preserving the virtual 384x682 aspect ratio.
  const Rectangle oDestRect = GetViewportRect();

  // Draw virtual canvas centered inside the letterboxed viewport.
  DrawTexturePro(m_oRenderTarget.texture, oSourceRect, oDestRect, Vector2{ 0.0f, 0.0f }, 0.0f, WHITE);

  // --------------
  EndDrawing();
}

// ------------------------

std::shared_ptr<Texture2D> CGameManager::GetTextureByElement(uint8 _uType)
{
  switch (_uType)
  {
    case 1:
    case 5:
    case 9:
    case 13:
    {
      return m_spTriangle;
    }
    case 2:
    case 6:
    case 10:
    case 14:
    {
      return m_spSquare;
    }
    case 3:
    case 7:
    case 11:
    case 15:
    {
      return m_spPentagon;
    }
    case 4:
    case 8:
    case 12:
    case 16:
    {
      return m_spCircle;
    }
    default:
    {

    }
  }

  return nullptr;
}

// ------------------------

Color CGameManager::GetColorByElement(uint8 _uType)
{
  switch (_uType)
  {
    case 1:
    case 2:
    case 3:
    case 4:
    {
      return RED;
    }
    case 5:
    case 6:
    case 7:
    case 8:
    {
      return GREEN;
    }
    case 9:
    case 10:
    case 11:
    case 12:
    {
      return BLUE;
    }
    case 13:
    case 14:
    case 15:
    case 16:
    {
      return YELLOW;
    }
    default:
    {

    }
  }

  return PURPLE;
}

// ------------------------

Color CGameManager::GetPotionColor(uint8 _uType)
{
  switch (_uType)
  {
    case 0:
    {
      return LIGHTGRAY;
    }
    case 1:
    {
      return GOLD;
    }
    default:
    {

    }
  }

  return PURPLE;
}

// ------------------------
// ------------------------
// ------------------------
