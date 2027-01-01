# API del módulo `game` (Auto-generado)

> **NO editar a mano.** Regenerar con `python scripts/generate_api_index.py`.

## `include/game/game.h`
- `class CGame`
  - `static constexpr uint32 sm_uElementPixelSize = 32u;`
  - `static constexpr uint32 sm_uMaxHorizontalElements = 8u;`
  - `static constexpr uint32 sm_uMaxVerticalElements = 7u;`
  - `static constexpr uint32 sm_uBackgroundWidth = sm_uElementPixelSize * sm_uMaxHorizontalElements;`
  - `static constexpr uint32 sm_uBackgroundHeight = sm_uElementPixelSize * sm_uMaxVerticalElements + sm_uElementPixelSize * 5u;`
  - `static constexpr uint32 sm_uBackgroundXPos = (384u - sm_uBackgroundWidth) / 2;`
  - `static constexpr uint32 sm_uBackgroundYPos = sm_uElementPixelSize * 3u;`
  - `static constexpr uint32 sm_uPendingElementHeight = sm_uBackgroundYPos - sm_uElementPixelSize;`
  - `static constexpr uint32 sm_uNumGroupsElements = 3u;`
  - `static constexpr uint32 sm_uNumElementsPerTier = 4u;`
  - `static constexpr uint8 sm_uNumElements = sm_uNumGroupsElements * sm_uNumElementsPerTier;`
  - `static constexpr uint8 sm_uSaveDataVersion = 0u;`
  - `static constexpr const char* sm_sBackupsPath = "saves/backups/";`
  - `static constexpr uint8 sm_uMaxBackups = 4u;`
  - `CGame();`
  - `~CGame();`
  - `CGame(const CGame&) = delete;`
  - `void operator=(const CGame&) = delete;`
  - `void Init();`
  - `void Update(float _fDt);`
  - `void Draw();`
  - `void Start();`
  - `void End();`
  - `bool CheckAndMerge();`
  - `// ... (+3 miembros públicos más)`

## `include/game/game_manager.h`
- `class CGameManager`
  - `static constexpr uint32 sm_uWindowWidth = 384;`
  - `static constexpr uint32 sm_uWindowHeight = 682u;`
  - `static constexpr uint32 sm_uRenderFactor = 2u;`
  - `static constexpr uint32 sm_uVirtualWindowWidth = sm_uWindowWidth * sm_uRenderFactor;`
  - `static constexpr uint32 sm_uVirtualWindowHeight = sm_uWindowHeight * sm_uRenderFactor;`
  - `enum class EScenes : uint8 { ... };`
  - `enum class EPotion : uint8 { ... };`
  - `static CGameManager& GetInstance();`
  - `bool WantClose() const;`
  - `void Init();`
  - `void Destroy();`
  - `void Loop();`
  - `void Draw();`
  - `Rectangle GetViewportRect() const;`
  - `CInputManager& GetInputManager();`
  - `const CInputManager& GetInputManager() const;`
  - `const SPointerState& GetPointer() const;`
  - `CVector2D GetMousePos() const;`
  - `CVector2D GetMousePosSnappedToBackground(int32 _iSnappedTo = 32u);`
  - `std::shared_ptr<Texture2D> GetTextureByElement(uint8 _uType);`
  - `Color GetColorByElement(uint8 _uType);`
  - `const uint32* GetInventory() const;`
  - `const std::vector<uint8>* GetPotionsRecipes() const;`
  - `std::pair<EPotion, uint8>* GetPotions();`
  - `// ... (+2 miembros públicos más)`

## `include/game/game_scene.h`
- `class CGameScene : public CScene`
  - `CGameScene();`
  - `~CGameScene();`
  - `void Init(const std::string& _sName) override;`
  - `void Update(float _fDt) override;`
  - `void Draw() override;`
  - `bool CanBeChanged() const override;`

## `include/game/inventory_scene.h`
- `class CInventoryScene : public CScene`
  - `CInventoryScene();`
  - `~CInventoryScene();`
  - `void Init(const std::string& _sName) override;`
  - `void Update(float _fDt) override;`
  - `void Draw() override;`
  - `bool CanBeChanged() const override;`

## `include/game/network_protocol.h`
- `enum class EMsgType : uint8`
  - `CONNECT_REQUEST, CONNECT_ACCEPT, DISCONNECT, START_GAME, PAUSE_REQUEST, PAUSE_GAME, PAUSE_END, END_REQUEST, GAME_ENDED, START_GAME_COUNTDOWN, ... (+3)`
- `enum class EMsgPriority : uint8`
  - `HIGH, LOW, COUNT`
- `inline const uint32 GetMsgPayload(EMsgType _eMsgType);`
- `constexpr static uint32 s_uPongDxProtocol = 0x50445850;`
- `constexpr static uint8 s_uVersion = 1u;`
- `struct SPacketHeader`
  - `uint32 m_uProtocolId = s_uPongDxProtocol;`
  - `uint8 m_uVersion = s_uVersion;`
  - `EMsgType m_uMsgType = EMsgType::COUNT;`
  - `uint16 m_uPacketSize = 0u;`
  - `uint8 m_uPacketId = 0xff;`
  - `uint8 m_uFlags = 0u;`
- `static constexpr inline const uint32 _GetPacketHeaderSize();`
- `static constexpr inline const uint32 _GetPacketHeaderPadding();`
- `inline const uint32 GetPacketHeaderSize();`
- `inline bool ReadHeader(SNetStream* _pStream, SPacketHeader* _pHeader);`
- `inline bool WriteHeader(SNetStream* _pStream, EMsgType _eMsgType);`

## `include/game/potions_scene.h`
- `class CPotionsScene : public CScene`
  - `static constexpr uint32 sm_uMaxIngredients = 32u;`
  - `CPotionsScene();`
  - `~CPotionsScene();`
  - `void Init(const std::string& _sName) override;`
  - `void Update(float _fDt) override;`
  - `void Draw() override;`
  - `bool CanBeChanged() const override;`
  - `uint8 CheckIngredientsForPotion();`

## `include/game/scene.h`
- `class CScene`
  - `CScene();`
  - `virtual ~CScene();`
  - `void virtual Init(const std::string& _sName);`
  - `void virtual Update(float _fDt) = 0;`
  - `void virtual Draw() = 0;`
  - `bool virtual CanBeChanged() const = 0;`
