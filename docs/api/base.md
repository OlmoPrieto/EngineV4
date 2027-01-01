# API del módulo `base` (Auto-generado)

> **NO editar a mano.** Regenerar con `python scripts/generate_api_index.py`.

## `include/base/maths.h`
- `struct CVector2D`
  - `constexpr CVector2D();`
  - `constexpr CVector2D(const float _x, const float _y);`
  - `CVector2D& operator=(const CVector2D& _v2Other);`
  - `CVector2D operator+(const CVector2D& _v2Other) const;`
  - `CVector2D operator-(const CVector2D& _v2Other) const;`
  - `CVector2D& operator+=(const CVector2D& _v2Other);`
  - `CVector2D operator*(const CVector2D& _v2Other) const;`
  - `CVector2D& operator*=(const CVector2D& _v2Other);`
  - `CVector2D operator+(const float _fValue) const;`
  - `CVector2D operator*(const float _fValue) const;`
  - `static const CVector2D v2ZERO;`
  - `float x = 0.0f;`
  - `float y = 0.0f;`
- `inline const CVector2D CVector2D::v2ZERO = CVector2D(0.0f, 0.0f);`
- `inline CVector2D operator*(const float _fValue, const CVector2D& _v2Vector);`
- `inline float Clamp(const float _fValue, const float _fInferior, const float _fSuperior);`
- `inline float Remap(const float _fValue, const float _fMinOriginal, const float _fMaxOriginal, const float _fMinNew, const float _fMaxNew);`
- `inline void InitializeRandom(uint32_t _uSeed = 0u);`
- `inline std::mt19937& GetRandomEngine();`
- `inline float GetRandom(float _fMin, float _fMax);`
- `inline float Lerp(float _fA, float _fB, float _fD);`
- `inline CVector2D Lerp(CVector2D _v2A, CVector2D _v2B, float _fD);`
- `inline CVector2D HermiteInterpolation(const CVector2D& _v2PosA, const CVector2D& _v2VelA, const CVector2D& _v2PosB, const CVector2D& _v2VelB, float _fAlpha, float _fDt);`

## `include/base/network_serialization.h`
- `struct SNetStream`
  - `byte* m_pData = nullptr;`
  - `uint32 m_uSize = 0u;`
  - `uint32 m_uOffset = 0u;`
  - `bool m_bError = false;`
- `inline void InitNetStream(SNetStream* _pStream, byte* _pData, uint32 _uSize);`
- `inline bool WriteUint8(SNetStream* _pStream, uint8 _uValue);`
- `inline bool WriteUint16(SNetStream* _pStream, uint16 _uValue);`
- `inline bool WriteUint32(SNetStream* _pStream, uint32 _uValue);`
- `inline bool WriteFloat32(SNetStream* _pStream, float _fValue);`
- `inline bool WriteUint64(SNetStream* _pStream, uint64 _uValue);`
- `inline bool ReadUint8(SNetStream* _pStream, uint8* _pValue);`
- `inline bool ReadUint16(SNetStream* _pStream, uint16* _pValue);`
- `inline bool ReadUint32(SNetStream* _pStream, uint32* _pValue);`
- `inline bool ReadFloat32(SNetStream* _pStream, float* _pValue);`
- `inline bool ReadUint64(SNetStream* _pStream, uint64* _pValue);`
