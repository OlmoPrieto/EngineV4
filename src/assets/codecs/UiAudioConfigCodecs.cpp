#include "assets/codecs/UiAudioConfigCodecs.h"

#include "assets/TextureAsset.h"

#if defined(ENGINE_HAS_VFS_IMPL) && ENGINE_HAS_VFS_IMPL
#include "vfs/VirtualFileSystem.h"
#endif

#include <algorithm>
#include <cstring>
#include <fstream>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace assets
{
namespace
{

inline constexpr uint32_t kMaxFontGlyphs = 1u << 20u;
inline constexpr uint32_t kMaxFontKerningPairs = 1u << 22u;
inline constexpr uint32_t kMaxManifestScenes = 65536u;
inline constexpr uint32_t kMaxManifestPreloadAssets = 65536u;
inline constexpr uint32_t kMaxInputActions = 65536u;
inline constexpr uint32_t kMaxInputContexts = 4096u;
inline constexpr uint32_t kMaxInputBindingsPerContext = 65536u;
inline constexpr size_t kAudioPrefixInspectBytes = 512u;

void SetCodecError(std::string* _pOutError, std::string_view _svMessage)
{
  if (_pOutError != nullptr && _pOutError->empty())
  {
    *_pOutError = std::string(_svMessage);
  }
}

[[nodiscard]] const CAssetCodecRegistry& ResolveRegistry(
    const CAssetCodecRegistry* _pCodecRegistry) noexcept
{
  return (_pCodecRegistry != nullptr) ? *_pCodecRegistry : CAssetCodecRegistry::GetGlobal();
}

[[nodiscard]] bool ReadDiskFileAlignedBytes(
    std::string_view _svDiskPath,
    CAlignedByteBuffer& _rOutBuffer,
    size_t _uAlignment,
    std::string* _pOutError)
{
  if (_svDiskPath.empty())
  {
    SetCodecError(_pOutError, "Empty path provided to binary file reader.");
    return false;
  }

  std::ifstream oFile(std::string(_svDiskPath), std::ios::binary | std::ios::ate);
  if (!oFile.is_open())
  {
    SetCodecError(_pOutError, "Failed to open binary file: " + std::string(_svDiskPath));
    return false;
  }

  const std::streampos iEndPos = oFile.tellg();
  if (iEndPos < 0)
  {
    SetCodecError(_pOutError, "Failed to query binary file size.");
    return false;
  }

  const size_t uFileSize = static_cast<size_t>(iEndPos);
  if (!_rOutBuffer.Resize(uFileSize, _uAlignment, false))
  {
    SetCodecError(_pOutError, "Failed to allocate aligned buffer for binary file.");
    return false;
  }

  if (uFileSize == 0u)
  {
    return true;
  }

  oFile.seekg(0, std::ios::beg);
  oFile.read(
      reinterpret_cast<char*>(_rOutBuffer.Data()),
      static_cast<std::streamsize>(uFileSize));
  if (!oFile || static_cast<size_t>(oFile.gcount()) != uFileSize)
  {
    SetCodecError(_pOutError, "Failed to read all bytes from binary file.");
    return false;
  }

  return true;
}

[[nodiscard]] bool ReadVfsOrDiskAlignedBytes(
    std::string_view _svVirtualOrDiskPath,
    const vfs::CVirtualFileSystem* _pVfs,
    CAlignedByteBuffer& _rOutBuffer,
    size_t _uAlignment,
    std::string* _pOutError)
{
#if defined(ENGINE_HAS_VFS_IMPL) && ENGINE_HAS_VFS_IMPL
  if (_pVfs != nullptr && !_svVirtualOrDiskPath.empty())
  {
    if (_pVfs->ReadAlignedBytes(_svVirtualOrDiskPath, _rOutBuffer, _uAlignment, _pOutError))
    {
      return true;
    }
  }
#else
  (void)_pVfs;
#endif
  return ReadDiskFileAlignedBytes(_svVirtualOrDiskPath, _rOutBuffer, _uAlignment, _pOutError);
}

template <typename TAsset, typename TCodec>
[[nodiscard]] bool DecodeWithRegistryOrFallback(
    const uint8_t* _pData,
    size_t _uSizeBytes,
    BinaryAssetTypeId _uExpectedBinaryTypeId,
    TAsset& _rOutAsset,
    const CAssetCodecRegistry* _pCodecRegistry,
    bool _bRequireAlignedBuffer,
    std::string* _pOutError)
{
  const CAssetCodecRegistry& roRegistry = ResolveRegistry(_pCodecRegistry);
  if (roRegistry.FindCodec(_uExpectedBinaryTypeId, EPlatformTag::Generic) != nullptr)
  {
    EBinaryError eErr = EBinaryError::None;
    return roRegistry.Decode<TAsset>(
        _pData,
        _uSizeBytes,
        _uExpectedBinaryTypeId,
        _rOutAsset,
        EPlatformTag::Generic,
        true,
        _bRequireAlignedBuffer,
        nullptr,
        &eErr,
        _pOutError);
  }

  if (_pData == nullptr)
  {
    SetCodecError(_pOutError, "Null input buffer.");
    return false;
  }

  CBinaryReader oReader(_pData, _uSizeBytes);
  AssetBinaryHeader oHeader{};
  if (!oReader.OpenContainer(oHeader, true, _bRequireAlignedBuffer))
  {
    SetCodecError(_pOutError, BinaryErrorToString(oReader.GetError()));
    return false;
  }

  const TCodec oFallbackCodec{};
  const SBinaryCodecDesc& roDesc = oFallbackCodec.GetCodecDesc();
  if (oHeader.m_uAssetTypeId != roDesc.m_uBinaryTypeId)
  {
    SetCodecError(_pOutError, BinaryErrorToString(EBinaryError::AssetTypeMismatch));
    return false;
  }
  if (oHeader.m_uSchemaVersion < roDesc.m_uMinSchemaVersion ||
      oHeader.m_uSchemaVersion > roDesc.m_uCurrentSchemaVersion)
  {
    SetCodecError(_pOutError, BinaryErrorToString(EBinaryError::UnsupportedSchemaVersion));
    return false;
  }
  if (!IsPlatformTagCompatible(oHeader.m_ePlatformTag, EPlatformTag::Generic))
  {
    SetCodecError(_pOutError, BinaryErrorToString(EBinaryError::PlatformMismatch));
    return false;
  }
  if (!IsPowerOfTwoAlignment(oHeader.m_uAlignment) ||
      oHeader.m_uAlignment < roDesc.m_uRequiredAlignment)
  {
    SetCodecError(_pOutError, BinaryErrorToString(EBinaryError::AlignmentFault));
    return false;
  }

  return oFallbackCodec.DecodePayload(oReader, oHeader, _rOutAsset, _pOutError);
}

[[nodiscard]] bool WriteAudioMetaChunkFields(
    const SAudioBinaryMeta& _roMeta,
    CBinaryWriter& _rWriter)
{
  return _rWriter.WriteU8(static_cast<uint8_t>(_roMeta.m_eFormat)) &&
         _rWriter.WriteBool(_roMeta.m_bPreferStreaming) &&
         _rWriter.WriteU16(0u) &&
         _rWriter.WriteU32(_roMeta.m_uSampleRate) &&
         _rWriter.WriteU32(_roMeta.m_uChannels) &&
         _rWriter.WriteU64(_roMeta.m_uTotalPcmFrames) &&
         _rWriter.WriteF32(_roMeta.m_fDurationSeconds) &&
         _rWriter.WriteU32(0u) &&
         _rWriter.WriteU64(_roMeta.m_uDataByteSize);
}

[[nodiscard]] bool ReadAudioMetaChunkFields(
    CBinaryReader& _rReader,
    SAudioBinaryMeta& _rOutMeta) noexcept
{
  uint8_t uFormat = 0u;
  uint16_t uReserved = 0u;
  uint32_t uPad = 0u;
  if (!_rReader.ReadU8(uFormat) ||
      !_rReader.ReadBool(_rOutMeta.m_bPreferStreaming) ||
      !_rReader.ReadU16(uReserved) ||
      !_rReader.ReadU32(_rOutMeta.m_uSampleRate) ||
      !_rReader.ReadU32(_rOutMeta.m_uChannels) ||
      !_rReader.ReadU64(_rOutMeta.m_uTotalPcmFrames) ||
      !_rReader.ReadF32(_rOutMeta.m_fDurationSeconds) ||
      !_rReader.ReadU32(uPad) ||
      !_rReader.ReadU64(_rOutMeta.m_uDataByteSize))
  {
    return false;
  }

  if (uFormat == static_cast<uint8_t>(audio::EAudioClipFormat::Unknown) ||
      uFormat > static_cast<uint8_t>(audio::EAudioClipFormat::ProceduralPcmF32))
  {
    return false;
  }

  _rOutMeta.m_eFormat = static_cast<audio::EAudioClipFormat>(uFormat);
  _rOutMeta.m_uReserved = uReserved;
  _rOutMeta.m_uPad = uPad;
  return true;
}

// Sub-range view over an underlying IAudioDataSource (used for zero-copy streaming of .audiob DATA chunk).
class CSubRangeAudioDataSource final : public audio::IAudioDataSource
{
public:
  CSubRangeAudioDataSource(
      std::unique_ptr<audio::IAudioDataSource> _pInner,
      uint64_t _uBaseOffset,
      uint64_t _uSubSize) noexcept
      : m_pInner(std::move(_pInner))
      , m_uBaseOffset(_uBaseOffset)
      , m_uSubSize(_uSubSize)
      , m_uCursor(0ull)
  {
    if (m_pInner != nullptr)
    {
      (void)m_pInner->Seek(static_cast<int64_t>(m_uBaseOffset), audio::EAudioSeekOrigin::Begin);
    }
  }

  ~CSubRangeAudioDataSource() noexcept override = default;

  [[nodiscard]] bool Read(
      void* _pDst,
      size_t _uBytesToRead,
      size_t& _ruOutBytesRead) noexcept override
  {
    _ruOutBytesRead = 0u;
    if (m_pInner == nullptr)
    {
      return false;
    }
    if (_uBytesToRead == 0u || m_uCursor >= m_uSubSize)
    {
      return true;
    }
    if (_pDst == nullptr)
    {
      return false;
    }

    const uint64_t uRemaining = m_uSubSize - m_uCursor;
    const size_t uClamped = static_cast<size_t>(
        std::min<uint64_t>(static_cast<uint64_t>(_uBytesToRead), uRemaining));
    if (!m_pInner->Read(_pDst, uClamped, _ruOutBytesRead))
    {
      return false;
    }

    m_uCursor += static_cast<uint64_t>(_ruOutBytesRead);
    return true;
  }

  [[nodiscard]] bool Seek(
      int64_t _iByteOffset,
      audio::EAudioSeekOrigin _eOrigin) noexcept override
  {
    if (m_pInner == nullptr)
    {
      return false;
    }

    int64_t iTarget = 0;
    switch (_eOrigin)
    {
      case audio::EAudioSeekOrigin::Begin:
        iTarget = _iByteOffset;
        break;
      case audio::EAudioSeekOrigin::Current:
        iTarget = static_cast<int64_t>(m_uCursor) + _iByteOffset;
        break;
      case audio::EAudioSeekOrigin::End:
        iTarget = static_cast<int64_t>(m_uSubSize) + _iByteOffset;
        break;
      default:
        return false;
    }

    if (iTarget < 0 || static_cast<uint64_t>(iTarget) > m_uSubSize)
    {
      return false;
    }

    const uint64_t uAbsOffset = m_uBaseOffset + static_cast<uint64_t>(iTarget);
    if (!m_pInner->Seek(static_cast<int64_t>(uAbsOffset), audio::EAudioSeekOrigin::Begin))
    {
      return false;
    }

    m_uCursor = static_cast<uint64_t>(iTarget);
    return true;
  }

  [[nodiscard]] bool Tell(uint64_t& _ruOutCursor) const noexcept override
  {
    if (m_pInner == nullptr)
    {
      return false;
    }
    _ruOutCursor = m_uCursor;
    return true;
  }

  [[nodiscard]] bool GetSize(uint64_t& _ruOutTotalBytes) const noexcept override
  {
    if (m_pInner == nullptr)
    {
      return false;
    }
    _ruOutTotalBytes = m_uSubSize;
    return true;
  }

  [[nodiscard]] std::unique_ptr<audio::IAudioDataSource> Clone() const noexcept override
  {
    if (m_pInner == nullptr)
    {
      return nullptr;
    }
    std::unique_ptr<audio::IAudioDataSource> pClonedInner = m_pInner->Clone();
    if (pClonedInner == nullptr)
    {
      return nullptr;
    }
    return std::unique_ptr<audio::IAudioDataSource>(
        new (std::nothrow) CSubRangeAudioDataSource(
            std::move(pClonedInner),
            m_uBaseOffset,
            m_uSubSize));
  }

private:
  std::unique_ptr<audio::IAudioDataSource> m_pInner{};
  uint64_t m_uBaseOffset = 0ull;
  uint64_t m_uSubSize = 0ull;
  uint64_t m_uCursor = 0ull;
};

// Bounded disk-file slice data source for streaming .audiob DATA chunks without a custom resolver.
class CFileSliceAudioDataSource final : public audio::IAudioDataSource
{
public:
  CFileSliceAudioDataSource(
      std::string _sDiskPath,
      uint64_t _uBaseOffset,
      uint64_t _uSubSize) noexcept
      : m_sDiskPath(std::move(_sDiskPath))
      , m_uBaseOffset(_uBaseOffset)
      , m_uSubSize(_uSubSize)
      , m_uCursor(0ull)
  {
    m_oFile.open(m_sDiskPath, std::ios::binary);
    if (m_oFile.is_open())
    {
      m_oFile.seekg(static_cast<std::streamoff>(m_uBaseOffset), std::ios::beg);
    }
  }

  ~CFileSliceAudioDataSource() noexcept override = default;

  [[nodiscard]] bool IsOpen() const noexcept
  {
    return m_oFile.is_open();
  }

  [[nodiscard]] bool Read(
      void* _pDst,
      size_t _uBytesToRead,
      size_t& _ruOutBytesRead) noexcept override
  {
    _ruOutBytesRead = 0u;
    if (!m_oFile.is_open())
    {
      return false;
    }
    if (_uBytesToRead == 0u || m_uCursor >= m_uSubSize)
    {
      return true;
    }
    if (_pDst == nullptr)
    {
      return false;
    }

    const uint64_t uRemaining = m_uSubSize - m_uCursor;
    const size_t uClamped = static_cast<size_t>(
        std::min<uint64_t>(static_cast<uint64_t>(_uBytesToRead), uRemaining));
    m_oFile.clear();
    m_oFile.seekg(static_cast<std::streamoff>(m_uBaseOffset + m_uCursor), std::ios::beg);
    m_oFile.read(static_cast<char*>(_pDst), static_cast<std::streamsize>(uClamped));
    const std::streamsize iRead = m_oFile.gcount();
    if (iRead < 0)
    {
      return false;
    }
    _ruOutBytesRead = static_cast<size_t>(iRead);
    m_uCursor += static_cast<uint64_t>(_ruOutBytesRead);
    return true;
  }

  [[nodiscard]] bool Seek(
      int64_t _iByteOffset,
      audio::EAudioSeekOrigin _eOrigin) noexcept override
  {
    if (!m_oFile.is_open())
    {
      return false;
    }

    int64_t iTarget = 0;
    switch (_eOrigin)
    {
      case audio::EAudioSeekOrigin::Begin:
        iTarget = _iByteOffset;
        break;
      case audio::EAudioSeekOrigin::Current:
        iTarget = static_cast<int64_t>(m_uCursor) + _iByteOffset;
        break;
      case audio::EAudioSeekOrigin::End:
        iTarget = static_cast<int64_t>(m_uSubSize) + _iByteOffset;
        break;
      default:
        return false;
    }

    if (iTarget < 0 || static_cast<uint64_t>(iTarget) > m_uSubSize)
    {
      return false;
    }

    m_uCursor = static_cast<uint64_t>(iTarget);
    m_oFile.clear();
    m_oFile.seekg(static_cast<std::streamoff>(m_uBaseOffset + m_uCursor), std::ios::beg);
    return !m_oFile.fail();
  }

  [[nodiscard]] bool Tell(uint64_t& _ruOutCursor) const noexcept override
  {
    if (!m_oFile.is_open())
    {
      return false;
    }
    _ruOutCursor = m_uCursor;
    return true;
  }

  [[nodiscard]] bool GetSize(uint64_t& _ruOutTotalBytes) const noexcept override
  {
    if (!m_oFile.is_open())
    {
      return false;
    }
    _ruOutTotalBytes = m_uSubSize;
    return true;
  }

  [[nodiscard]] std::unique_ptr<audio::IAudioDataSource> Clone() const noexcept override
  {
    auto pClone = std::unique_ptr<CFileSliceAudioDataSource>(
        new (std::nothrow) CFileSliceAudioDataSource(m_sDiskPath, m_uBaseOffset, m_uSubSize));
    if (pClone == nullptr || !pClone->IsOpen())
    {
      return nullptr;
    }
    return pClone;
  }

private:
  std::string m_sDiskPath{};
  std::ifstream m_oFile{};
  uint64_t m_uBaseOffset = 0ull;
  uint64_t m_uSubSize = 0ull;
  uint64_t m_uCursor = 0ull;
};

[[nodiscard]] SBinaryCodecDesc MakeFontCodecDesc()
{
  SBinaryCodecDesc oDesc{};
  oDesc.m_uBinaryTypeId = kBinaryTypeUiFont;
  oDesc.m_uMinSchemaVersion = 1u;
  oDesc.m_uCurrentSchemaVersion = kUiFontBinarySchemaVersion;
  oDesc.m_uRequiredAlignment = kDefaultBinaryPayloadAlignment;
  oDesc.m_ePlatformTag = EPlatformTag::Generic;
  oDesc.m_uMaxChunks = 4u;
  oDesc.m_uContainerFlags = 0u;
  oDesc.m_sTypeName = "UiFontAsset";
  oDesc.m_sBinaryExtension = std::string(kExtFontBin);
  return oDesc;
}

[[nodiscard]] SBinaryCodecDesc MakeAudioCodecDesc()
{
  SBinaryCodecDesc oDesc{};
  oDesc.m_uBinaryTypeId = kBinaryTypeAudio;
  oDesc.m_uMinSchemaVersion = 1u;
  oDesc.m_uCurrentSchemaVersion = kAudioBinarySchemaVersion;
  oDesc.m_uRequiredAlignment = kDefaultBinaryPayloadAlignment;
  oDesc.m_ePlatformTag = EPlatformTag::Generic;
  oDesc.m_uMaxChunks = 2u;
  oDesc.m_uContainerFlags = 0u;
  oDesc.m_sTypeName = "AudioClipAsset";
  oDesc.m_sBinaryExtension = std::string(kExtAudioBin);
  return oDesc;
}

[[nodiscard]] SBinaryCodecDesc MakeGameManifestCodecDesc()
{
  SBinaryCodecDesc oDesc{};
  oDesc.m_uBinaryTypeId = kBinaryTypeGameManifest;
  oDesc.m_uMinSchemaVersion = 1u;
  oDesc.m_uCurrentSchemaVersion = kGameManifestBinarySchemaVersion;
  oDesc.m_uRequiredAlignment = kDefaultBinaryPayloadAlignment;
  oDesc.m_ePlatformTag = EPlatformTag::Generic;
  oDesc.m_uMaxChunks = 2u;
  oDesc.m_uContainerFlags = 0u;
  oDesc.m_sTypeName = "GameManifest";
  oDesc.m_sBinaryExtension = ".bin";
  return oDesc;
}

[[nodiscard]] SBinaryCodecDesc MakeInputBindingsCodecDesc()
{
  SBinaryCodecDesc oDesc{};
  oDesc.m_uBinaryTypeId = kBinaryTypeInputBindings;
  oDesc.m_uMinSchemaVersion = 1u;
  oDesc.m_uCurrentSchemaVersion = kInputBindingsBinarySchemaVersion;
  oDesc.m_uRequiredAlignment = kDefaultBinaryPayloadAlignment;
  oDesc.m_ePlatformTag = EPlatformTag::Generic;
  oDesc.m_uMaxChunks = 3u;
  oDesc.m_uContainerFlags = 0u;
  oDesc.m_sTypeName = "InputBindingsBinaryAsset";
  oDesc.m_sBinaryExtension = std::string(kExtInputBin);
  return oDesc;
}

} // namespace

// ============================================================================
// CUiFontBinaryCodec & CUiFontBinaryLoader (.fontb)
// ============================================================================

CUiFontBinaryCodec::CUiFontBinaryCodec()
    : TBinaryAssetCodec<ui::CUiFontAsset>(MakeFontCodecDesc())
{
}

bool CUiFontBinaryCodec::EncodePayload(
    const ui::CUiFontAsset& _roFont,
    CBinaryWriter& _rWriter,
    std::string* _pOutError) const
{
  if (_roFont.m_vctGlyphs.size() > static_cast<size_t>(kMaxFontGlyphs))
  {
    SetCodecError(_pOutError, "Font glyph count exceeds binary codec limit.");
    return false;
  }
  if (_roFont.m_vctKerningPairs.size() > static_cast<size_t>(kMaxFontKerningPairs))
  {
    SetCodecError(_pOutError, "Font kerning pair count exceeds binary codec limit.");
    return false;
  }

  const std::string sNormalizedAtlasPath =
      _roFont.m_sAtlasTexturePath.empty()
          ? std::string{}
          : NormalizeAssetPath(_roFont.m_sAtlasTexturePath);
  const AssetID uAtlasAssetId =
      (_roFont.m_uAtlasTextureAssetId != kInvalidAssetID)
          ? _roFont.m_uAtlasTextureAssetId
          : (sNormalizedAtlasPath.empty() ? kInvalidAssetID
                                          : HashNormalizedAssetPath(sNormalizedAtlasPath));

  // Chunk "META": font metrics & atlas reference.
  if (!_rWriter.BeginChunk(kChunkFontMeta, kDefaultBinaryPayloadAlignment, 1u) ||
      !_rWriter.WriteU32(_roFont.m_uSchemaVersion) ||
      !_rWriter.WriteString(_roFont.m_sFontName) ||
      !_rWriter.WriteString(sNormalizedAtlasPath) ||
      !_rWriter.WriteU64(uAtlasAssetId) ||
      !_rWriter.WriteU8(static_cast<uint8_t>(_roFont.m_eAtlasKind)) ||
      !_rWriter.WriteU8(0u) ||
      !_rWriter.WriteU16(0u) ||
      !_rWriter.WriteU32(_roFont.m_uAtlasWidth) ||
      !_rWriter.WriteU32(_roFont.m_uAtlasHeight) ||
      !_rWriter.WriteF32(_roFont.m_fEmSizePx) ||
      !_rWriter.WriteF32(_roFont.m_fDistanceRangePx) ||
      !_rWriter.WriteF32(_roFont.m_fLineHeightEm) ||
      !_rWriter.WriteF32(_roFont.m_fAscenderEm) ||
      !_rWriter.WriteF32(_roFont.m_fDescenderEm) ||
      !_rWriter.WriteU32(_roFont.m_uFallbackCodepoint) ||
      !_rWriter.WriteU32(static_cast<uint32_t>(_roFont.m_vctGlyphs.size())) ||
      !_rWriter.WriteU32(static_cast<uint32_t>(_roFont.m_vctKerningPairs.size())) ||
      !_rWriter.EndChunk())
  {
    SetCodecError(_pOutError, "Failed to write .fontb META chunk.");
    return false;
  }

  // Canonicalize glyph ordering by codepoint for bit-deterministic binary output.
  std::vector<uint32_t> vctGlyphOrder(_roFont.m_vctGlyphs.size());
  for (size_t uIdx = 0u; uIdx < vctGlyphOrder.size(); ++uIdx)
  {
    vctGlyphOrder[uIdx] = static_cast<uint32_t>(uIdx);
  }
  std::sort(
      vctGlyphOrder.begin(),
      vctGlyphOrder.end(),
      [&_roFont](uint32_t _uA, uint32_t _uB) noexcept
      {
        return _roFont.m_vctGlyphs[_uA].m_uCodepoint < _roFont.m_vctGlyphs[_uB].m_uCodepoint;
      });

  // Chunk "GLYF": sorted Unicode glyph metrics.
  if (!_rWriter.BeginChunk(kChunkFontGlyphs, kDefaultBinaryPayloadAlignment, 1u) ||
      !_rWriter.WriteU32(static_cast<uint32_t>(vctGlyphOrder.size())))
  {
    SetCodecError(_pOutError, "Failed to begin .fontb GLYF chunk.");
    return false;
  }

  for (uint32_t uIdx : vctGlyphOrder)
  {
    const ui::SUiGlyphMetrics& roGlyph = _roFont.m_vctGlyphs[uIdx];
    if (!_rWriter.WriteU32(roGlyph.m_uCodepoint) ||
        !_rWriter.WriteF32(roGlyph.m_fAdvanceEm) ||
        !_rWriter.WriteF32(roGlyph.m_fPlaneLeftEm) ||
        !_rWriter.WriteF32(roGlyph.m_fPlaneTopEm) ||
        !_rWriter.WriteF32(roGlyph.m_fPlaneRightEm) ||
        !_rWriter.WriteF32(roGlyph.m_fPlaneBottomEm) ||
        !_rWriter.WriteF32(roGlyph.m_fAtlasU0) ||
        !_rWriter.WriteF32(roGlyph.m_fAtlasV0) ||
        !_rWriter.WriteF32(roGlyph.m_fAtlasU1) ||
        !_rWriter.WriteF32(roGlyph.m_fAtlasV1) ||
        !_rWriter.WriteBool(roGlyph.m_bHasQuad))
    {
      SetCodecError(_pOutError, "Failed to write glyph record in .fontb GLYF chunk.");
      return false;
    }
  }

  if (!_rWriter.EndChunk())
  {
    SetCodecError(_pOutError, "Failed to end .fontb GLYF chunk.");
    return false;
  }

  // Canonicalize kerning ordering by packed 64-bit key.
  std::vector<uint32_t> vctKerningOrder(_roFont.m_vctKerningPairs.size());
  for (size_t uIdx = 0u; uIdx < vctKerningOrder.size(); ++uIdx)
  {
    vctKerningOrder[uIdx] = static_cast<uint32_t>(uIdx);
  }
  std::sort(
      vctKerningOrder.begin(),
      vctKerningOrder.end(),
      [&_roFont](uint32_t _uA, uint32_t _uB) noexcept
      {
        return _roFont.m_vctKerningPairs[_uA].PackedKey() <
               _roFont.m_vctKerningPairs[_uB].PackedKey();
      });

  // Chunk "KERN": sorted kerning pair adjustments.
  if (!_rWriter.BeginChunk(kChunkFontKerning, kDefaultBinaryPayloadAlignment, 1u) ||
      !_rWriter.WriteU32(static_cast<uint32_t>(vctKerningOrder.size())))
  {
    SetCodecError(_pOutError, "Failed to begin .fontb KERN chunk.");
    return false;
  }

  for (uint32_t uIdx : vctKerningOrder)
  {
    const ui::SUiKerningPair& roPair = _roFont.m_vctKerningPairs[uIdx];
    if (!_rWriter.WriteU32(roPair.m_uLeftCodepoint) ||
        !_rWriter.WriteU32(roPair.m_uRightCodepoint) ||
        !_rWriter.WriteF32(roPair.m_fAdvanceDeltaEm))
    {
      SetCodecError(_pOutError, "Failed to write kerning record in .fontb KERN chunk.");
      return false;
    }
  }

  if (!_rWriter.EndChunk())
  {
    SetCodecError(_pOutError, "Failed to end .fontb KERN chunk.");
    return false;
  }

  return true;
}

bool CUiFontBinaryCodec::DecodePayload(
    CBinaryReader& _rReader,
    const AssetBinaryHeader& _roHeader,
    ui::CUiFontAsset& _rOutFont,
    std::string* _pOutError) const
{
  (void)_roHeader;
  _rOutFont.Clear();

  CBinaryReader oMetaReader;
  if (!_rReader.OpenChunkReader(kChunkFontMeta, oMetaReader))
  {
    SetCodecError(_pOutError, "Missing .fontb META chunk.");
    return false;
  }

  uint8_t uAtlasKind = 0u;
  uint8_t uPad8 = 0u;
  uint16_t uPad16 = 0u;
  uint32_t uMetaGlyphCount = 0u;
  uint32_t uMetaKerningCount = 0u;

  if (!oMetaReader.ReadU32(_rOutFont.m_uSchemaVersion) ||
      !oMetaReader.ReadString(_rOutFont.m_sFontName) ||
      !oMetaReader.ReadString(_rOutFont.m_sAtlasTexturePath) ||
      !oMetaReader.ReadU64(_rOutFont.m_uAtlasTextureAssetId) ||
      !oMetaReader.ReadU8(uAtlasKind) ||
      !oMetaReader.ReadU8(uPad8) ||
      !oMetaReader.ReadU16(uPad16) ||
      !oMetaReader.ReadU32(_rOutFont.m_uAtlasWidth) ||
      !oMetaReader.ReadU32(_rOutFont.m_uAtlasHeight) ||
      !oMetaReader.ReadF32(_rOutFont.m_fEmSizePx) ||
      !oMetaReader.ReadF32(_rOutFont.m_fDistanceRangePx) ||
      !oMetaReader.ReadF32(_rOutFont.m_fLineHeightEm) ||
      !oMetaReader.ReadF32(_rOutFont.m_fAscenderEm) ||
      !oMetaReader.ReadF32(_rOutFont.m_fDescenderEm) ||
      !oMetaReader.ReadU32(_rOutFont.m_uFallbackCodepoint) ||
      !oMetaReader.ReadU32(uMetaGlyphCount) ||
      !oMetaReader.ReadU32(uMetaKerningCount))
  {
    SetCodecError(_pOutError, "Failed to read .fontb META chunk.");
    return false;
  }

  if (uAtlasKind > static_cast<uint8_t>(ui::EUiFontAtlasKind::Msdf))
  {
    SetCodecError(_pOutError, "Invalid EUiFontAtlasKind in .fontb META chunk.");
    return false;
  }
  _rOutFont.m_eAtlasKind = static_cast<ui::EUiFontAtlasKind>(uAtlasKind);

  if (uMetaGlyphCount > kMaxFontGlyphs || uMetaKerningCount > kMaxFontKerningPairs)
  {
    SetCodecError(_pOutError, "Font glyph or kerning count exceeds safety bounds.");
    return false;
  }

  CBinaryReader oGlyphReader;
  if (!_rReader.OpenChunkReader(kChunkFontGlyphs, oGlyphReader))
  {
    SetCodecError(_pOutError, "Missing .fontb GLYF chunk.");
    return false;
  }

  uint32_t uGlyphCount = 0u;
  if (!oGlyphReader.ReadU32(uGlyphCount) || uGlyphCount > kMaxFontGlyphs)
  {
    SetCodecError(_pOutError, "Invalid glyph count in .fontb GLYF chunk.");
    return false;
  }

  _rOutFont.m_vctGlyphs.resize(uGlyphCount);
  for (uint32_t uIdx = 0u; uIdx < uGlyphCount; ++uIdx)
  {
    ui::SUiGlyphMetrics& rGlyph = _rOutFont.m_vctGlyphs[uIdx];
    if (!oGlyphReader.ReadU32(rGlyph.m_uCodepoint) ||
        !oGlyphReader.ReadF32(rGlyph.m_fAdvanceEm) ||
        !oGlyphReader.ReadF32(rGlyph.m_fPlaneLeftEm) ||
        !oGlyphReader.ReadF32(rGlyph.m_fPlaneTopEm) ||
        !oGlyphReader.ReadF32(rGlyph.m_fPlaneRightEm) ||
        !oGlyphReader.ReadF32(rGlyph.m_fPlaneBottomEm) ||
        !oGlyphReader.ReadF32(rGlyph.m_fAtlasU0) ||
        !oGlyphReader.ReadF32(rGlyph.m_fAtlasV0) ||
        !oGlyphReader.ReadF32(rGlyph.m_fAtlasU1) ||
        !oGlyphReader.ReadF32(rGlyph.m_fAtlasV1) ||
        !oGlyphReader.ReadBool(rGlyph.m_bHasQuad))
    {
      SetCodecError(_pOutError, "Truncated glyph entry in .fontb GLYF chunk.");
      return false;
    }
  }

  if (_rReader.HasChunk(kChunkFontKerning))
  {
    CBinaryReader oKerningReader;
    if (!_rReader.OpenChunkReader(kChunkFontKerning, oKerningReader))
    {
      SetCodecError(_pOutError, "Failed to open .fontb KERN chunk.");
      return false;
    }

    uint32_t uKerningCount = 0u;
    if (!oKerningReader.ReadU32(uKerningCount) || uKerningCount > kMaxFontKerningPairs)
    {
      SetCodecError(_pOutError, "Invalid kerning count in .fontb KERN chunk.");
      return false;
    }

    _rOutFont.m_vctKerningPairs.resize(uKerningCount);
    for (uint32_t uIdx = 0u; uIdx < uKerningCount; ++uIdx)
    {
      ui::SUiKerningPair& rPair = _rOutFont.m_vctKerningPairs[uIdx];
      if (!oKerningReader.ReadU32(rPair.m_uLeftCodepoint) ||
          !oKerningReader.ReadU32(rPair.m_uRightCodepoint) ||
          !oKerningReader.ReadF32(rPair.m_fAdvanceDeltaEm))
      {
        SetCodecError(_pOutError, "Truncated kerning entry in .fontb KERN chunk.");
        return false;
      }
    }
  }

  // Rebuild O(1) ASCII fast lookup table and guarantee sorted vectors.
  _rOutFont.FinalizeLookupTables();
  return true;
}

CUiFontBinaryLoader::CUiFontBinaryLoader(const CAssetCodecRegistry* _pCodecRegistry) noexcept
    : m_pCodecRegistry(_pCodecRegistry)
{
}

bool CUiFontBinaryLoader::Load(const AssetLoadContext& _roContext, ui::CUiFontAsset& _rOutFont)
{
  CAlignedByteBuffer oAlignedBuffer;
  std::string sError;
  if (!ReadAssetContextAlignedBytes(
          _roContext,
          oAlignedBuffer,
          kDefaultBinaryPayloadAlignment,
          &sError))
  {
    return false;
  }

  return DecodeWithRegistryOrFallback<ui::CUiFontAsset, CUiFontBinaryCodec>(
      oAlignedBuffer.Data(),
      oAlignedBuffer.Size(),
      kBinaryTypeUiFont,
      _rOutFont,
      m_pCodecRegistry,
      true,
      &sError);
}

bool CUiFontBinaryLoader::FinalizeUpload(
    const AssetLoadContext& _roContext,
    ui::CUiFontAsset& _rFont)
{
  if (_roContext.m_pAssetManager != nullptr && !_rFont.m_sAtlasTexturePath.empty())
  {
    if (!_rFont.m_hAtlasTexture.IsValid())
    {
      const scene::TextureHandle hAtlas =
          _roContext.m_pAssetManager->Load<TextureAsset>(_rFont.m_sAtlasTexturePath);
      if (hAtlas.IsValid())
      {
        _rFont.m_hAtlasTexture = hAtlas;
      }
    }

    if (_rFont.m_hAtlasTexture.IsValid())
    {
      if (const TextureAsset* pTex =
              _roContext.m_pAssetManager->Get<TextureAsset>(_rFont.m_hAtlasTexture))
      {
        _rFont.m_uAtlasBindlessIndex = pTex->m_uBindlessIndex;
        if (_rFont.m_uAtlasWidth == 0u)
        {
          _rFont.m_uAtlasWidth = pTex->m_uWidth;
        }
        if (_rFont.m_uAtlasHeight == 0u)
        {
          _rFont.m_uAtlasHeight = pTex->m_uHeight;
        }
      }
    }
  }
  return true;
}

void CUiFontBinaryLoader::Unload(ui::CUiFontAsset& _rFont) noexcept
{
  _rFont.Clear();
}

// ============================================================================
// CAudioBinaryCodec & CAudioBinaryLoader (.audiob)
// ============================================================================

CAudioBinaryCodec::CAudioBinaryCodec()
    : TBinaryAssetCodec<audio::AudioClipAsset>(MakeAudioCodecDesc())
{
}

bool CAudioBinaryCodec::EncodePayload(
    const audio::AudioClipAsset& _roClip,
    CBinaryWriter& _rWriter,
    std::string* _pOutError) const
{
  if (_roClip.m_eFormat == audio::EAudioClipFormat::Unknown)
  {
    SetCodecError(_pOutError, "Cannot encode AudioClipAsset with Unknown format.");
    return false;
  }

  const uint8_t* pDataPtr = nullptr;
  uint64_t uDataSize = 0ull;
  std::vector<uint8_t> vctTempStreamBytes;

  if (!_roClip.m_vctResidentBytes.empty())
  {
    pDataPtr = _roClip.m_vctResidentBytes.data();
    uDataSize = static_cast<uint64_t>(_roClip.m_vctResidentBytes.size());
  }
  else if (_roClip.m_pStreamPrototype != nullptr)
  {
    std::unique_ptr<audio::IAudioDataSource> pClone = _roClip.m_pStreamPrototype->Clone();
    if (pClone == nullptr)
    {
      SetCodecError(_pOutError, "Failed to clone streaming audio prototype during encode.");
      return false;
    }

    uint64_t uStreamSize = 0ull;
    if (!pClone->GetSize(uStreamSize))
    {
      SetCodecError(_pOutError, "Failed to query audio stream size during encode.");
      return false;
    }

    if (uStreamSize > 0ull)
    {
      vctTempStreamBytes.resize(static_cast<size_t>(uStreamSize));
      size_t uTotalRead = 0u;
      while (uTotalRead < vctTempStreamBytes.size())
      {
        size_t uChunkRead = 0u;
        if (!pClone->Read(
                vctTempStreamBytes.data() + uTotalRead,
                vctTempStreamBytes.size() - uTotalRead,
                uChunkRead))
        {
          SetCodecError(_pOutError, "Failed to read audio stream bytes during encode.");
          return false;
        }
        if (uChunkRead == 0u)
        {
          break;
        }
        uTotalRead += uChunkRead;
      }
      vctTempStreamBytes.resize(uTotalRead);
      pDataPtr = vctTempStreamBytes.data();
      uDataSize = static_cast<uint64_t>(vctTempStreamBytes.size());
    }
  }
  else if (!_roClip.m_sResolvedPath.empty())
  {
    std::ifstream oFile(_roClip.m_sResolvedPath, std::ios::binary | std::ios::ate);
    if (oFile.is_open())
    {
      const std::streampos iEnd = oFile.tellg();
      if (iEnd > 0)
      {
        vctTempStreamBytes.resize(static_cast<size_t>(iEnd));
        oFile.seekg(0, std::ios::beg);
        oFile.read(
            reinterpret_cast<char*>(vctTempStreamBytes.data()),
            static_cast<std::streamsize>(vctTempStreamBytes.size()));
        if (oFile && static_cast<size_t>(oFile.gcount()) == vctTempStreamBytes.size())
        {
          pDataPtr = vctTempStreamBytes.data();
          uDataSize = static_cast<uint64_t>(vctTempStreamBytes.size());
        }
      }
    }
  }

  SAudioBinaryMeta oMeta{};
  oMeta.m_eFormat = _roClip.m_eFormat;
  oMeta.m_bPreferStreaming = _roClip.m_bPreferStreaming;
  oMeta.m_uSampleRate = _roClip.m_uSampleRate;
  oMeta.m_uChannels = _roClip.m_uChannels;
  oMeta.m_uTotalPcmFrames = _roClip.m_uTotalPcmFrames;
  oMeta.m_fDurationSeconds = _roClip.m_fDurationSeconds;
  oMeta.m_uDataByteSize = uDataSize;

  if (!_rWriter.BeginChunk(kChunkAudioMeta, kDefaultBinaryPayloadAlignment, 1u) ||
      !WriteAudioMetaChunkFields(oMeta, _rWriter) ||
      !_rWriter.EndChunk())
  {
    SetCodecError(_pOutError, "Failed to write .audiob META chunk.");
    return false;
  }

  if (!_rWriter.BeginChunk(kChunkAudioData, kDefaultBinaryPayloadAlignment, 1u))
  {
    SetCodecError(_pOutError, "Failed to begin .audiob DATA chunk.");
    return false;
  }

  if (uDataSize > 0ull && pDataPtr != nullptr)
  {
    if (!_rWriter.WriteBytes(pDataPtr, static_cast<size_t>(uDataSize)))
    {
      SetCodecError(_pOutError, "Failed to write .audiob DATA payload.");
      return false;
    }
  }

  if (!_rWriter.EndChunk())
  {
    SetCodecError(_pOutError, "Failed to end .audiob DATA chunk.");
    return false;
  }

  return true;
}

bool CAudioBinaryCodec::DecodePayload(
    CBinaryReader& _rReader,
    const AssetBinaryHeader& _roHeader,
    audio::AudioClipAsset& _rOutClip,
    std::string* _pOutError) const
{
  (void)_roHeader;
  _rOutClip.Clear();

  CBinaryReader oMetaReader;
  if (!_rReader.OpenChunkReader(kChunkAudioMeta, oMetaReader))
  {
    SetCodecError(_pOutError, "Missing .audiob META chunk.");
    return false;
  }

  SAudioBinaryMeta oMeta{};
  if (!ReadAudioMetaChunkFields(oMetaReader, oMeta))
  {
    SetCodecError(_pOutError, "Malformed .audiob META chunk.");
    return false;
  }

  CBinaryReader oDataReader;
  if (!_rReader.OpenChunkReader(kChunkAudioData, oDataReader))
  {
    SetCodecError(_pOutError, "Missing .audiob DATA chunk.");
    return false;
  }

  if (oMeta.m_uDataByteSize > static_cast<uint64_t>(oDataReader.RemainingBytes()))
  {
    SetCodecError(_pOutError, ".audiob DATA chunk smaller than declared byte size.");
    return false;
  }

  _rOutClip.m_eFormat = oMeta.m_eFormat;
  _rOutClip.m_bPreferStreaming = oMeta.m_bPreferStreaming;
  _rOutClip.m_uSampleRate = oMeta.m_uSampleRate;
  _rOutClip.m_uChannels = oMeta.m_uChannels;
  _rOutClip.m_uTotalPcmFrames = oMeta.m_uTotalPcmFrames;
  _rOutClip.m_fDurationSeconds = oMeta.m_fDurationSeconds;

  if (oMeta.m_uDataByteSize > 0ull)
  {
    _rOutClip.m_vctResidentBytes.resize(static_cast<size_t>(oMeta.m_uDataByteSize));
    if (!oDataReader.ReadBytes(
            _rOutClip.m_vctResidentBytes.data(),
            _rOutClip.m_vctResidentBytes.size()))
    {
      SetCodecError(_pOutError, "Failed to read .audiob DATA bytes.");
      return false;
    }
  }

  return true;
}

bool CAudioBinaryCodec::InspectAudioDataRange(
    const uint8_t* _pPrefixBytes,
    size_t _uAvailablePrefixBytes,
    SAudioBinaryMeta& _rOutMeta,
    uint64_t& _ruOutAbsoluteDataOffset,
    uint64_t& _ruOutDataSize,
    std::string* _pOutError) noexcept
{
  _rOutMeta = SAudioBinaryMeta{};
  _ruOutAbsoluteDataOffset = 0ull;
  _ruOutDataSize = 0ull;

  if (_pPrefixBytes == nullptr || _uAvailablePrefixBytes < sizeof(AssetBinaryHeader))
  {
    SetCodecError(_pOutError, "Prefix buffer too small for AssetBinaryHeader.");
    return false;
  }

  AssetBinaryHeader oHeader{};
  std::memcpy(&oHeader, _pPrefixBytes, sizeof(AssetBinaryHeader));

  if (oHeader.m_uMagic != kAssetBinaryMagic)
  {
    SetCodecError(_pOutError, BinaryErrorToString(EBinaryError::InvalidMagic));
    return false;
  }
  if (oHeader.m_uContainerVersion != kAssetBinaryContainerVersion)
  {
    SetCodecError(_pOutError, BinaryErrorToString(EBinaryError::UnsupportedContainerVersion));
    return false;
  }
  if (oHeader.m_uAssetTypeId != kBinaryTypeAudio)
  {
    SetCodecError(_pOutError, BinaryErrorToString(EBinaryError::AssetTypeMismatch));
    return false;
  }
  if (oHeader.m_uSchemaVersion == 0u || oHeader.m_uSchemaVersion > kAudioBinarySchemaVersion)
  {
    SetCodecError(_pOutError, BinaryErrorToString(EBinaryError::UnsupportedSchemaVersion));
    return false;
  }
  if (!IsPowerOfTwoAlignment(oHeader.m_uAlignment) ||
      !oHeader.HasChunkTable() ||
      oHeader.m_uChunkCount < 2u ||
      oHeader.m_uChunkCount > kMaxBinaryChunksPerContainer)
  {
    SetCodecError(_pOutError, BinaryErrorToString(EBinaryError::InvalidChunkTable));
    return false;
  }

  const uint64_t uChunkTableBytes =
      static_cast<uint64_t>(oHeader.m_uChunkCount) * sizeof(AssetBinaryChunkEntry);
  if (oHeader.m_uChunkTableOffset < sizeof(AssetBinaryHeader) ||
      oHeader.m_uChunkTableOffset > static_cast<uint64_t>(_uAvailablePrefixBytes) ||
      uChunkTableBytes > static_cast<uint64_t>(_uAvailablePrefixBytes) - oHeader.m_uChunkTableOffset)
  {
    SetCodecError(_pOutError, "Prefix buffer does not contain full .audiob chunk table.");
    return false;
  }

  bool bFoundMeta = false;
  bool bFoundData = false;
  AssetBinaryChunkEntry oMetaEntry{};
  AssetBinaryChunkEntry oDataEntry{};

  for (uint16_t uIdx = 0u; uIdx < oHeader.m_uChunkCount; ++uIdx)
  {
    AssetBinaryChunkEntry oEntry{};
    const size_t uEntryOff = static_cast<size_t>(
        oHeader.m_uChunkTableOffset + static_cast<uint64_t>(uIdx) * sizeof(AssetBinaryChunkEntry));
    std::memcpy(&oEntry, _pPrefixBytes + uEntryOff, sizeof(AssetBinaryChunkEntry));

    if (oEntry.MatchesName(kChunkAudioMeta))
    {
      oMetaEntry = oEntry;
      bFoundMeta = true;
    }
    else if (oEntry.MatchesName(kChunkAudioData))
    {
      oDataEntry = oEntry;
      bFoundData = true;
    }
  }

  if (!bFoundMeta || !bFoundData)
  {
    SetCodecError(_pOutError, "Missing META or DATA chunk in .audiob container.");
    return false;
  }

  if (oMetaEntry.m_uOffset > oHeader.m_uPayloadSize ||
      oMetaEntry.m_uSize > oHeader.m_uPayloadSize - oMetaEntry.m_uOffset ||
      oDataEntry.m_uOffset > oHeader.m_uPayloadSize ||
      oDataEntry.m_uSize > oHeader.m_uPayloadSize - oDataEntry.m_uOffset)
  {
    SetCodecError(_pOutError, "Chunk offsets out of payload range in .audiob container.");
    return false;
  }

  const uint64_t uMetaAbsOffset = oHeader.m_uPayloadOffset + oMetaEntry.m_uOffset;
  if (uMetaAbsOffset > static_cast<uint64_t>(_uAvailablePrefixBytes) ||
      oMetaEntry.m_uSize > static_cast<uint64_t>(_uAvailablePrefixBytes) - uMetaAbsOffset)
  {
    SetCodecError(_pOutError, "Prefix buffer does not contain complete .audiob META chunk.");
    return false;
  }

  CBinaryReader oMetaReader(
      _pPrefixBytes + static_cast<size_t>(uMetaAbsOffset),
      static_cast<size_t>(oMetaEntry.m_uSize));
  if (!ReadAudioMetaChunkFields(oMetaReader, _rOutMeta))
  {
    SetCodecError(_pOutError, "Malformed .audiob META chunk during prefix inspection.");
    return false;
  }

  if (_rOutMeta.m_uDataByteSize > oDataEntry.m_uSize)
  {
    SetCodecError(_pOutError, ".audiob META data size exceeds DATA chunk size.");
    return false;
  }

  _ruOutAbsoluteDataOffset = oHeader.m_uPayloadOffset + oDataEntry.m_uOffset;
  _ruOutDataSize = _rOutMeta.m_uDataByteSize;
  return true;
}

CAudioBinaryLoader::CAudioBinaryLoader(
    size_t _uStreamThresholdBytes,
    const audio::IAudioStreamResolver* _pStreamResolver,
    const CAssetCodecRegistry* _pCodecRegistry) noexcept
    : m_uStreamThresholdBytes(_uStreamThresholdBytes)
    , m_pStreamResolver(_pStreamResolver)
    , m_pCodecRegistry(_pCodecRegistry)
{
}

bool CAudioBinaryLoader::Load(
    const AssetLoadContext& _roContext,
    audio::AudioClipAsset& _rOutClip)
{
  _rOutClip.Clear();

  // Attempt lightweight prefix inspection first so large streaming tracks never load DATA into RAM.
  std::unique_ptr<audio::IAudioDataSource> pResolverStream{};
  if (m_pStreamResolver != nullptr)
  {
    pResolverStream =
        m_pStreamResolver->OpenAudioStream(_roContext.m_sVirtualPath, _roContext.m_sResolvedPath);
  }

  const std::string_view svDiskPath =
      !_roContext.m_sResolvedPath.empty() ? _roContext.m_sResolvedPath : _roContext.m_sVirtualPath;

  uint8_t auPrefix[kAudioPrefixInspectBytes]{};
  size_t uPrefixRead = 0u;

  if (pResolverStream != nullptr)
  {
    (void)pResolverStream->Read(auPrefix, sizeof(auPrefix), uPrefixRead);
  }
  else if (!svDiskPath.empty())
  {
    std::ifstream oPrefixFile(std::string(svDiskPath), std::ios::binary);
    if (oPrefixFile.is_open())
    {
      oPrefixFile.read(reinterpret_cast<char*>(auPrefix), static_cast<std::streamsize>(sizeof(auPrefix)));
      const std::streamsize iCount = oPrefixFile.gcount();
      if (iCount > 0)
      {
        uPrefixRead = static_cast<size_t>(iCount);
      }
    }
  }

  SAudioBinaryMeta oMeta{};
  uint64_t uAbsDataOffset = 0ull;
  uint64_t uDataSize = 0ull;
  if (uPrefixRead >= sizeof(AssetBinaryHeader) &&
      CAudioBinaryCodec::InspectAudioDataRange(
          auPrefix,
          uPrefixRead,
          oMeta,
          uAbsDataOffset,
          uDataSize))
  {
    const bool bShouldStream =
        oMeta.m_bPreferStreaming ||
        (uDataSize > static_cast<uint64_t>(m_uStreamThresholdBytes));

    if (bShouldStream)
    {
      std::unique_ptr<audio::IAudioDataSource> pSlicedStream{};
      if (pResolverStream != nullptr)
      {
        pSlicedStream = std::make_unique<CSubRangeAudioDataSource>(
            std::move(pResolverStream),
            uAbsDataOffset,
            uDataSize);
      }
      else if (!svDiskPath.empty())
      {
        auto pFileSlice = std::make_unique<CFileSliceAudioDataSource>(
            std::string(svDiskPath),
            uAbsDataOffset,
            uDataSize);
        if (pFileSlice->IsOpen())
        {
          pSlicedStream = std::move(pFileSlice);
        }
      }

      if (pSlicedStream != nullptr)
      {
        _rOutClip.m_sVirtualPath = std::string(_roContext.m_sVirtualPath);
        _rOutClip.m_sResolvedPath = std::string(_roContext.m_sResolvedPath);
        _rOutClip.m_eFormat = oMeta.m_eFormat;
        _rOutClip.m_uSampleRate = oMeta.m_uSampleRate;
        _rOutClip.m_uChannels = oMeta.m_uChannels;
        _rOutClip.m_uTotalPcmFrames = oMeta.m_uTotalPcmFrames;
        _rOutClip.m_fDurationSeconds = oMeta.m_fDurationSeconds;
        _rOutClip.m_bPreferStreaming = true;
        _rOutClip.m_pStreamPrototype = std::move(pSlicedStream);
        return true;
      }
    }
  }

  // Resident load path: read complete .audiob container into aligned memory and verify XXHash64.
  CAlignedByteBuffer oAlignedBuffer;
  std::string sError;
  if (pResolverStream != nullptr)
  {
    uint64_t uTotalSize = 0ull;
    if (!pResolverStream->GetSize(uTotalSize) ||
        !pResolverStream->Seek(0, audio::EAudioSeekOrigin::Begin) ||
        !oAlignedBuffer.Resize(static_cast<size_t>(uTotalSize), kDefaultBinaryPayloadAlignment, false))
    {
      return false;
    }

    size_t uTotalRead = 0u;
    while (uTotalRead < oAlignedBuffer.Size())
    {
      size_t uChunk = 0u;
      if (!pResolverStream->Read(
              oAlignedBuffer.Data() + uTotalRead,
              oAlignedBuffer.Size() - uTotalRead,
              uChunk))
      {
        return false;
      }
      if (uChunk == 0u)
      {
        break;
      }
      uTotalRead += uChunk;
    }
    if (uTotalRead != oAlignedBuffer.Size())
    {
      return false;
    }
  }
  else
  {
    if (!ReadAssetContextAlignedBytes(
            _roContext,
            oAlignedBuffer,
            kDefaultBinaryPayloadAlignment,
            &sError))
    {
      return false;
    }
  }

  if (!DecodeWithRegistryOrFallback<audio::AudioClipAsset, CAudioBinaryCodec>(
          oAlignedBuffer.Data(),
          oAlignedBuffer.Size(),
          kBinaryTypeAudio,
          _rOutClip,
          m_pCodecRegistry,
          true,
          &sError))
  {
    return false;
  }

  _rOutClip.m_sVirtualPath = std::string(_roContext.m_sVirtualPath);
  _rOutClip.m_sResolvedPath = std::string(_roContext.m_sResolvedPath);
  return true;
}

void CAudioBinaryLoader::Unload(audio::AudioClipAsset& _rClip) noexcept
{
  _rClip.Clear();
}

// ============================================================================
// CGameManifestBinaryCodec (game.bin)
// ============================================================================

CGameManifestBinaryCodec::CGameManifestBinaryCodec()
    : TBinaryAssetCodec<game::SGameManifest>(MakeGameManifestCodecDesc())
{
}

bool CGameManifestBinaryCodec::EncodePayload(
    const game::SGameManifest& _roManifest,
    CBinaryWriter& _rWriter,
    std::string* _pOutError) const
{
  if (_roManifest.m_vctScenes.size() > static_cast<size_t>(kMaxManifestScenes))
  {
    SetCodecError(_pOutError, "Game manifest scene count exceeds binary codec limit.");
    return false;
  }

  // Chunk "META": root manifest fields + SGameWindowManifest.
  if (!_rWriter.BeginChunk(kChunkManifestMeta, kDefaultBinaryPayloadAlignment, 1u) ||
      !_rWriter.WriteU32(_roManifest.m_uSchemaVersion) ||
      !_rWriter.WriteString(_roManifest.m_sGameId) ||
      !_rWriter.WriteString(_roManifest.m_sGameTitle) ||
      !_rWriter.WriteString(_roManifest.m_sGameVersion) ||
      !_rWriter.WriteU32(_roManifest.m_uSaveDataVersion) ||
      !_rWriter.WriteString(_roManifest.m_sBootSceneId) ||
      !_rWriter.WriteString(_roManifest.m_sDefaultBindingsPath) ||
      !_rWriter.WriteString(_roManifest.m_sDefaultUiFontPath) ||
      !_rWriter.WriteString(_roManifest.m_sEngineAssetsRoot) ||
      !_rWriter.WriteString(_roManifest.m_sGameAssetsRoot) ||
      !_rWriter.WriteString(_roManifest.m_oWindow.m_sTitle) ||
      !_rWriter.WriteU32(_roManifest.m_oWindow.m_uWidth) ||
      !_rWriter.WriteU32(_roManifest.m_oWindow.m_uHeight) ||
      !_rWriter.WriteU32(_roManifest.m_oWindow.m_uTargetFps) ||
      !_rWriter.WriteF32(_roManifest.m_oWindow.m_fFixedTimestepSeconds) ||
      !_rWriter.WriteBool(_roManifest.m_oWindow.m_bVsync) ||
      !_rWriter.WriteBool(_roManifest.m_oWindow.m_bResizable) ||
      !_rWriter.WriteBool(_roManifest.m_oWindow.m_bFullscreen) ||
      !_rWriter.WriteString(_roManifest.m_oWindow.m_sGraphicsPreset) ||
      !_rWriter.EndChunk())
  {
    SetCodecError(_pOutError, "Failed to write game.bin META chunk.");
    return false;
  }

  // Chunk "SCNS": scene catalog entries + preload asset lists.
  if (!_rWriter.BeginChunk(kChunkManifestScns, kDefaultBinaryPayloadAlignment, 1u) ||
      !_rWriter.WriteU32(static_cast<uint32_t>(_roManifest.m_vctScenes.size())))
  {
    SetCodecError(_pOutError, "Failed to begin game.bin SCNS chunk.");
    return false;
  }

  for (const game::SGameSceneCatalogEntry& roScene : _roManifest.m_vctScenes)
  {
    if (roScene.m_vctPreloadAssets.size() > static_cast<size_t>(kMaxManifestPreloadAssets))
    {
      SetCodecError(_pOutError, "Scene preload asset count exceeds binary codec limit.");
      return false;
    }

    const uint64_t uSceneHash =
        (roScene.m_uSceneIdHash != 0ull)
            ? roScene.m_uSceneIdHash
            : game::HashSceneId(roScene.m_sSceneId);

    if (!_rWriter.WriteString(roScene.m_sSceneId) ||
        !_rWriter.WriteU64(uSceneHash) ||
        !_rWriter.WriteString(roScene.m_sVirtualPath) ||
        !_rWriter.WriteString(roScene.m_sDisplayName) ||
        !_rWriter.WriteU32(static_cast<uint32_t>(roScene.m_vctPreloadAssets.size())))
    {
      SetCodecError(_pOutError, "Failed to write scene entry in game.bin SCNS chunk.");
      return false;
    }

    for (const std::string& rsAssetPath : roScene.m_vctPreloadAssets)
    {
      if (!_rWriter.WriteString(rsAssetPath))
      {
        SetCodecError(_pOutError, "Failed to write preload asset path in game.bin SCNS chunk.");
        return false;
      }
    }
  }

  if (!_rWriter.EndChunk())
  {
    SetCodecError(_pOutError, "Failed to end game.bin SCNS chunk.");
    return false;
  }

  return true;
}

bool CGameManifestBinaryCodec::DecodePayload(
    CBinaryReader& _rReader,
    const AssetBinaryHeader& _roHeader,
    game::SGameManifest& _rOutManifest,
    std::string* _pOutError) const
{
  (void)_roHeader;
  _rOutManifest.Reset();

  CBinaryReader oMetaReader;
  if (!_rReader.OpenChunkReader(kChunkManifestMeta, oMetaReader))
  {
    SetCodecError(_pOutError, "Missing game.bin META chunk.");
    return false;
  }

  if (!oMetaReader.ReadU32(_rOutManifest.m_uSchemaVersion) ||
      !oMetaReader.ReadString(_rOutManifest.m_sGameId) ||
      !oMetaReader.ReadString(_rOutManifest.m_sGameTitle) ||
      !oMetaReader.ReadString(_rOutManifest.m_sGameVersion) ||
      !oMetaReader.ReadU32(_rOutManifest.m_uSaveDataVersion) ||
      !oMetaReader.ReadString(_rOutManifest.m_sBootSceneId) ||
      !oMetaReader.ReadString(_rOutManifest.m_sDefaultBindingsPath) ||
      !oMetaReader.ReadString(_rOutManifest.m_sDefaultUiFontPath) ||
      !oMetaReader.ReadString(_rOutManifest.m_sEngineAssetsRoot) ||
      !oMetaReader.ReadString(_rOutManifest.m_sGameAssetsRoot) ||
      !oMetaReader.ReadString(_rOutManifest.m_oWindow.m_sTitle) ||
      !oMetaReader.ReadU32(_rOutManifest.m_oWindow.m_uWidth) ||
      !oMetaReader.ReadU32(_rOutManifest.m_oWindow.m_uHeight) ||
      !oMetaReader.ReadU32(_rOutManifest.m_oWindow.m_uTargetFps) ||
      !oMetaReader.ReadF32(_rOutManifest.m_oWindow.m_fFixedTimestepSeconds) ||
      !oMetaReader.ReadBool(_rOutManifest.m_oWindow.m_bVsync) ||
      !oMetaReader.ReadBool(_rOutManifest.m_oWindow.m_bResizable) ||
      !oMetaReader.ReadBool(_rOutManifest.m_oWindow.m_bFullscreen) ||
      !oMetaReader.ReadString(_rOutManifest.m_oWindow.m_sGraphicsPreset))
  {
    SetCodecError(_pOutError, "Failed to read game.bin META chunk.");
    return false;
  }

  CBinaryReader oScenesReader;
  if (!_rReader.OpenChunkReader(kChunkManifestScns, oScenesReader))
  {
    SetCodecError(_pOutError, "Missing game.bin SCNS chunk.");
    return false;
  }

  uint32_t uSceneCount = 0u;
  if (!oScenesReader.ReadU32(uSceneCount) || uSceneCount > kMaxManifestScenes)
  {
    SetCodecError(_pOutError, "Invalid scene count in game.bin SCNS chunk.");
    return false;
  }

  _rOutManifest.m_vctScenes.resize(uSceneCount);
  for (uint32_t uIdx = 0u; uIdx < uSceneCount; ++uIdx)
  {
    game::SGameSceneCatalogEntry& rScene = _rOutManifest.m_vctScenes[uIdx];
    uint32_t uPreloadCount = 0u;
    if (!oScenesReader.ReadString(rScene.m_sSceneId) ||
        !oScenesReader.ReadU64(rScene.m_uSceneIdHash) ||
        !oScenesReader.ReadString(rScene.m_sVirtualPath) ||
        !oScenesReader.ReadString(rScene.m_sDisplayName) ||
        !oScenesReader.ReadU32(uPreloadCount) ||
        uPreloadCount > kMaxManifestPreloadAssets)
    {
      SetCodecError(_pOutError, "Malformed scene entry in game.bin SCNS chunk.");
      return false;
    }

    if (rScene.m_uSceneIdHash == 0ull && !rScene.m_sSceneId.empty())
    {
      rScene.m_uSceneIdHash = game::HashSceneId(rScene.m_sSceneId);
    }

    rScene.m_vctPreloadAssets.resize(uPreloadCount);
    for (uint32_t uPreloadIdx = 0u; uPreloadIdx < uPreloadCount; ++uPreloadIdx)
    {
      if (!oScenesReader.ReadString(rScene.m_vctPreloadAssets[uPreloadIdx]))
      {
        SetCodecError(_pOutError, "Truncated preload asset path in game.bin SCNS chunk.");
        return false;
      }
    }
  }

  return true;
}

bool CGameManifestBinaryCodec::SaveToBuffer(
    const game::SGameManifest& _roManifest,
    CBinaryWriter& _rWriter,
    const CAssetCodecRegistry* _pCodecRegistry,
    std::string* _pOutError)
{
  const CAssetCodecRegistry& roRegistry = ResolveRegistry(_pCodecRegistry);
  if (roRegistry.FindCodec(kBinaryTypeGameManifest, EPlatformTag::Generic) != nullptr)
  {
    EBinaryError eErr = EBinaryError::None;
    return roRegistry.Encode<game::SGameManifest>(
        kBinaryTypeGameManifest,
        _roManifest,
        _rWriter,
        EPlatformTag::Generic,
        kInvalidAssetID,
        &eErr,
        _pOutError);
  }

  const CGameManifestBinaryCodec oCodec{};
  return oCodec.EncodeContainer(
      _roManifest,
      _rWriter,
      EPlatformTag::Generic,
      kInvalidAssetID,
      _pOutError);
}

bool CGameManifestBinaryCodec::LoadFromBuffer(
    const uint8_t* _pData,
    size_t _uSizeBytes,
    game::SGameManifest& _rOutManifest,
    const CAssetCodecRegistry* _pCodecRegistry,
    std::string* _pOutError)
{
  return DecodeWithRegistryOrFallback<game::SGameManifest, CGameManifestBinaryCodec>(
      _pData,
      _uSizeBytes,
      kBinaryTypeGameManifest,
      _rOutManifest,
      _pCodecRegistry,
      false,
      _pOutError);
}

bool CGameManifestBinaryCodec::LoadFromVfsOrFile(
    std::string_view _svVirtualOrDiskPath,
    const vfs::CVirtualFileSystem* _pVfs,
    game::SGameManifest& _rOutManifest,
    const CAssetCodecRegistry* _pCodecRegistry,
    std::string* _pOutError)
{
  CAlignedByteBuffer oBuffer;
  if (!ReadVfsOrDiskAlignedBytes(
          _svVirtualOrDiskPath,
          _pVfs,
          oBuffer,
          kDefaultBinaryPayloadAlignment,
          _pOutError))
  {
    return false;
  }

  return LoadFromBuffer(
      oBuffer.Data(),
      oBuffer.Size(),
      _rOutManifest,
      _pCodecRegistry,
      _pOutError);
}

// ============================================================================
// CInputBindingsBinaryCodec (.inputb)
// ============================================================================

CInputBindingsBinaryCodec::CInputBindingsBinaryCodec()
    : TBinaryAssetCodec<SInputBindingsBinaryAsset>(MakeInputBindingsCodecDesc())
{
}

bool CInputBindingsBinaryCodec::EncodePayload(
    const SInputBindingsBinaryAsset& _roBindingsAsset,
    CBinaryWriter& _rWriter,
    std::string* _pOutError) const
{
  if (_roBindingsAsset.m_vctActions.size() > static_cast<size_t>(kMaxInputActions) ||
      _roBindingsAsset.m_vctContexts.size() > static_cast<size_t>(kMaxInputContexts))
  {
    SetCodecError(_pOutError, "Input actions or contexts count exceeds binary codec limit.");
    return false;
  }

  // Chunk "ACTN": registered logical actions.
  if (!_rWriter.BeginChunk(kChunkInputActions, kDefaultBinaryPayloadAlignment, 1u) ||
      !_rWriter.WriteU32(_roBindingsAsset.m_uSchemaVersion) ||
      !_rWriter.WriteU32(static_cast<uint32_t>(_roBindingsAsset.m_vctActions.size())))
  {
    SetCodecError(_pOutError, "Failed to begin .inputb ACTN chunk.");
    return false;
  }

  for (const input::SActionDesc& roAction : _roBindingsAsset.m_vctActions)
  {
    const input::ActionId uActionId =
        (roAction.m_uActionId != input::kInvalidActionId)
            ? roAction.m_uActionId
            : input::HashActionName(roAction.m_sName);
    if (!_rWriter.WriteString(roAction.m_sName) ||
        !_rWriter.WriteU64(uActionId) ||
        !_rWriter.WriteU8(static_cast<uint8_t>(roAction.m_eValueType)))
    {
      SetCodecError(_pOutError, "Failed to write action entry in .inputb ACTN chunk.");
      return false;
    }
  }

  if (!_rWriter.EndChunk())
  {
    SetCodecError(_pOutError, "Failed to end .inputb ACTN chunk.");
    return false;
  }

  // Chunk "CTXS": registered input contexts.
  if (!_rWriter.BeginChunk(kChunkInputCtxs, kDefaultBinaryPayloadAlignment, 1u) ||
      !_rWriter.WriteU32(static_cast<uint32_t>(_roBindingsAsset.m_vctContexts.size())))
  {
    SetCodecError(_pOutError, "Failed to begin .inputb CTXS chunk.");
    return false;
  }

  for (const SInputContextBindingSet& roCtxSet : _roBindingsAsset.m_vctContexts)
  {
    const input::ContextId uCtxId =
        (roCtxSet.m_oContextDesc.m_uContextId != input::kInvalidContextId)
            ? roCtxSet.m_oContextDesc.m_uContextId
            : input::HashContextName(roCtxSet.m_oContextDesc.m_sName);
    if (!_rWriter.WriteString(roCtxSet.m_oContextDesc.m_sName) ||
        !_rWriter.WriteU64(uCtxId) ||
        !_rWriter.WriteI32(roCtxSet.m_oContextDesc.m_iPriority) ||
        !_rWriter.WriteBool(roCtxSet.m_oContextDesc.m_bBlocksLowerContexts))
    {
      SetCodecError(_pOutError, "Failed to write context entry in .inputb CTXS chunk.");
      return false;
    }
  }

  if (!_rWriter.EndChunk())
  {
    SetCodecError(_pOutError, "Failed to end .inputb CTXS chunk.");
    return false;
  }

  // Chunk "BIND": physical-to-logical bindings grouped by context.
  if (!_rWriter.BeginChunk(kChunkInputBinds, kDefaultBinaryPayloadAlignment, 1u) ||
      !_rWriter.WriteU32(static_cast<uint32_t>(_roBindingsAsset.m_vctContexts.size())))
  {
    SetCodecError(_pOutError, "Failed to begin .inputb BIND chunk.");
    return false;
  }

  for (const SInputContextBindingSet& roCtxSet : _roBindingsAsset.m_vctContexts)
  {
    if (roCtxSet.m_vctBindings.size() > static_cast<size_t>(kMaxInputBindingsPerContext))
    {
      SetCodecError(_pOutError, "Bindings per context exceed binary codec limit.");
      return false;
    }

    const input::ContextId uCtxId =
        (roCtxSet.m_oContextDesc.m_uContextId != input::kInvalidContextId)
            ? roCtxSet.m_oContextDesc.m_uContextId
            : input::HashContextName(roCtxSet.m_oContextDesc.m_sName);

    if (!_rWriter.WriteU64(uCtxId) ||
        !_rWriter.WriteU32(static_cast<uint32_t>(roCtxSet.m_vctBindings.size())))
    {
      SetCodecError(_pOutError, "Failed to write context header in .inputb BIND chunk.");
      return false;
    }

    for (const input::SActionBinding& roBind : roCtxSet.m_vctBindings)
    {
      if (!_rWriter.WriteU64(roBind.m_uActionId) ||
          !_rWriter.WriteU8(static_cast<uint8_t>(roBind.m_eSourceKind)) ||
          !_rWriter.WriteU8(roBind.m_uGamepadIndex) ||
          !_rWriter.WriteU8(static_cast<uint8_t>(roBind.m_eMouseButton)) ||
          !_rWriter.WriteU8(static_cast<uint8_t>(roBind.m_eMouseAxis)) ||
          !_rWriter.WriteU8(static_cast<uint8_t>(roBind.m_eGamepadButton)) ||
          !_rWriter.WriteU8(static_cast<uint8_t>(roBind.m_eAxisX)) ||
          !_rWriter.WriteU8(static_cast<uint8_t>(roBind.m_eAxisY)) ||
          !_rWriter.WriteU8(static_cast<uint8_t>(roBind.m_ePoseSlot)))
      {
        SetCodecError(_pOutError, "Failed to write binding header in .inputb BIND chunk.");
        return false;
      }

      for (uint32_t uKeyIdx = 0u; uKeyIdx < input::kMaxCompositeKeys; ++uKeyIdx)
      {
        if (!_rWriter.WriteU16(static_cast<uint16_t>(roBind.m_aeKeys[uKeyIdx])))
        {
          SetCodecError(_pOutError, "Failed to write composite key in .inputb BIND chunk.");
          return false;
        }
      }

      if (!_rWriter.WriteF32(roBind.m_oProcessor.m_fDeadzoneMin) ||
          !_rWriter.WriteF32(roBind.m_oProcessor.m_fDeadzoneMax) ||
          !_rWriter.WriteF32(roBind.m_oProcessor.m_fSensitivityX) ||
          !_rWriter.WriteF32(roBind.m_oProcessor.m_fSensitivityY) ||
          !_rWriter.WriteU8(static_cast<uint8_t>(roBind.m_oProcessor.m_eDeadzoneMode)) ||
          !_rWriter.WriteBool(roBind.m_oProcessor.m_bInvertX) ||
          !_rWriter.WriteBool(roBind.m_oProcessor.m_bInvertY) ||
          !_rWriter.WriteF32(roBind.m_fDigitalPressThreshold) ||
          !_rWriter.WriteBool(roBind.m_bConsumeInput))
      {
        SetCodecError(_pOutError, "Failed to write binding processor in .inputb BIND chunk.");
        return false;
      }
    }
  }

  if (!_rWriter.EndChunk())
  {
    SetCodecError(_pOutError, "Failed to end .inputb BIND chunk.");
    return false;
  }

  return true;
}

bool CInputBindingsBinaryCodec::DecodePayload(
    CBinaryReader& _rReader,
    const AssetBinaryHeader& _roHeader,
    SInputBindingsBinaryAsset& _rOutBindingsAsset,
    std::string* _pOutError) const
{
  (void)_roHeader;
  _rOutBindingsAsset.Clear();

  // Chunk "ACTN".
  CBinaryReader oActionReader;
  if (!_rReader.OpenChunkReader(kChunkInputActions, oActionReader))
  {
    SetCodecError(_pOutError, "Missing .inputb ACTN chunk.");
    return false;
  }

  uint32_t uActionCount = 0u;
  if (!oActionReader.ReadU32(_rOutBindingsAsset.m_uSchemaVersion) ||
      !oActionReader.ReadU32(uActionCount) ||
      uActionCount > kMaxInputActions)
  {
    SetCodecError(_pOutError, "Invalid header in .inputb ACTN chunk.");
    return false;
  }

  _rOutBindingsAsset.m_vctActions.resize(uActionCount);
  for (uint32_t uIdx = 0u; uIdx < uActionCount; ++uIdx)
  {
    input::SActionDesc& rAction = _rOutBindingsAsset.m_vctActions[uIdx];
    uint8_t uValueType = 0u;
    if (!oActionReader.ReadString(rAction.m_sName) ||
        !oActionReader.ReadU64(rAction.m_uActionId) ||
        !oActionReader.ReadU8(uValueType) ||
        uValueType > static_cast<uint8_t>(input::EActionValueType::Pose6DoF))
    {
      SetCodecError(_pOutError, "Malformed action entry in .inputb ACTN chunk.");
      return false;
    }

    if (rAction.m_uActionId == input::kInvalidActionId && !rAction.m_sName.empty())
    {
      rAction.m_uActionId = input::HashActionName(rAction.m_sName);
    }
    rAction.m_eValueType = static_cast<input::EActionValueType>(uValueType);
  }

  // Chunk "CTXS".
  CBinaryReader oCtxReader;
  if (!_rReader.OpenChunkReader(kChunkInputCtxs, oCtxReader))
  {
    SetCodecError(_pOutError, "Missing .inputb CTXS chunk.");
    return false;
  }

  uint32_t uContextCount = 0u;
  if (!oCtxReader.ReadU32(uContextCount) || uContextCount > kMaxInputContexts)
  {
    SetCodecError(_pOutError, "Invalid context count in .inputb CTXS chunk.");
    return false;
  }

  _rOutBindingsAsset.m_vctContexts.resize(uContextCount);
  for (uint32_t uIdx = 0u; uIdx < uContextCount; ++uIdx)
  {
    input::SInputContextDesc& rDesc = _rOutBindingsAsset.m_vctContexts[uIdx].m_oContextDesc;
    if (!oCtxReader.ReadString(rDesc.m_sName) ||
        !oCtxReader.ReadU64(rDesc.m_uContextId) ||
        !oCtxReader.ReadI32(rDesc.m_iPriority) ||
        !oCtxReader.ReadBool(rDesc.m_bBlocksLowerContexts))
    {
      SetCodecError(_pOutError, "Malformed context entry in .inputb CTXS chunk.");
      return false;
    }

    if (rDesc.m_uContextId == input::kInvalidContextId && !rDesc.m_sName.empty())
    {
      rDesc.m_uContextId = input::HashContextName(rDesc.m_sName);
    }
  }

  // Chunk "BIND".
  CBinaryReader oBindReader;
  if (!_rReader.OpenChunkReader(kChunkInputBinds, oBindReader))
  {
    SetCodecError(_pOutError, "Missing .inputb BIND chunk.");
    return false;
  }

  uint32_t uBindGroupCount = 0u;
  if (!oBindReader.ReadU32(uBindGroupCount) || uBindGroupCount > kMaxInputContexts)
  {
    SetCodecError(_pOutError, "Invalid context binding group count in .inputb BIND chunk.");
    return false;
  }

  for (uint32_t uGroupIdx = 0u; uGroupIdx < uBindGroupCount; ++uGroupIdx)
  {
    input::ContextId uCtxId = input::kInvalidContextId;
    uint32_t uBindCount = 0u;
    if (!oBindReader.ReadU64(uCtxId) ||
        !oBindReader.ReadU32(uBindCount) ||
        uBindCount > kMaxInputBindingsPerContext)
    {
      SetCodecError(_pOutError, "Malformed context binding group header in .inputb BIND chunk.");
      return false;
    }

    SInputContextBindingSet* pTargetCtx = nullptr;
    for (SInputContextBindingSet& rCtxSet : _rOutBindingsAsset.m_vctContexts)
    {
      if (rCtxSet.m_oContextDesc.m_uContextId == uCtxId)
      {
        pTargetCtx = &rCtxSet;
        break;
      }
    }

    std::vector<input::SActionBinding> vctParsedBindings(uBindCount);
    for (uint32_t uBindIdx = 0u; uBindIdx < uBindCount; ++uBindIdx)
    {
      input::SActionBinding& rBind = vctParsedBindings[uBindIdx];
      uint8_t uSourceKind = 0u;
      uint8_t uMouseButton = 0u;
      uint8_t uMouseAxis = 0u;
      uint8_t uGamepadButton = 0u;
      uint8_t uAxisX = 0u;
      uint8_t uAxisY = 0u;
      uint8_t uPoseSlot = 0u;
      uint8_t uDeadzoneMode = 0u;

      if (!oBindReader.ReadU64(rBind.m_uActionId) ||
          !oBindReader.ReadU8(uSourceKind) ||
          !oBindReader.ReadU8(rBind.m_uGamepadIndex) ||
          !oBindReader.ReadU8(uMouseButton) ||
          !oBindReader.ReadU8(uMouseAxis) ||
          !oBindReader.ReadU8(uGamepadButton) ||
          !oBindReader.ReadU8(uAxisX) ||
          !oBindReader.ReadU8(uAxisY) ||
          !oBindReader.ReadU8(uPoseSlot))
      {
        SetCodecError(_pOutError, "Truncated binding header in .inputb BIND chunk.");
        return false;
      }

      if (uSourceKind > static_cast<uint8_t>(input::EBindingSourceKind::XrPose6DoF) ||
          uMouseButton >= static_cast<uint8_t>(input::EMouseButton::Count) ||
          uMouseAxis >= static_cast<uint8_t>(input::EMouseAxis::Count) ||
          uGamepadButton >= static_cast<uint8_t>(input::EGamepadButton::Count) ||
          uAxisX >= static_cast<uint8_t>(input::EGamepadAxis::Count) ||
          uAxisY >= static_cast<uint8_t>(input::EGamepadAxis::Count) ||
          uPoseSlot >= static_cast<uint8_t>(input::EXrPoseSlot::Count))
      {
        SetCodecError(_pOutError, "Out-of-range enum value in .inputb BIND chunk.");
        return false;
      }

      rBind.m_eSourceKind = static_cast<input::EBindingSourceKind>(uSourceKind);
      rBind.m_eMouseButton = static_cast<input::EMouseButton>(uMouseButton);
      rBind.m_eMouseAxis = static_cast<input::EMouseAxis>(uMouseAxis);
      rBind.m_eGamepadButton = static_cast<input::EGamepadButton>(uGamepadButton);
      rBind.m_eAxisX = static_cast<input::EGamepadAxis>(uAxisX);
      rBind.m_eAxisY = static_cast<input::EGamepadAxis>(uAxisY);
      rBind.m_ePoseSlot = static_cast<input::EXrPoseSlot>(uPoseSlot);

      for (uint32_t uKeyIdx = 0u; uKeyIdx < input::kMaxCompositeKeys; ++uKeyIdx)
      {
        uint16_t uKeyCode = 0u;
        if (!oBindReader.ReadU16(uKeyCode) ||
            uKeyCode >= static_cast<uint16_t>(input::EKeyCode::Count))
        {
          SetCodecError(_pOutError, "Invalid EKeyCode in .inputb BIND chunk.");
          return false;
        }
        rBind.m_aeKeys[uKeyIdx] = static_cast<input::EKeyCode>(uKeyCode);
      }

      if (!oBindReader.ReadF32(rBind.m_oProcessor.m_fDeadzoneMin) ||
          !oBindReader.ReadF32(rBind.m_oProcessor.m_fDeadzoneMax) ||
          !oBindReader.ReadF32(rBind.m_oProcessor.m_fSensitivityX) ||
          !oBindReader.ReadF32(rBind.m_oProcessor.m_fSensitivityY) ||
          !oBindReader.ReadU8(uDeadzoneMode) ||
          !oBindReader.ReadBool(rBind.m_oProcessor.m_bInvertX) ||
          !oBindReader.ReadBool(rBind.m_oProcessor.m_bInvertY) ||
          !oBindReader.ReadF32(rBind.m_fDigitalPressThreshold) ||
          !oBindReader.ReadBool(rBind.m_bConsumeInput) ||
          uDeadzoneMode > static_cast<uint8_t>(input::EDeadzoneMode::AxialScaled))
      {
        SetCodecError(_pOutError, "Malformed binding processor in .inputb BIND chunk.");
        return false;
      }

      rBind.m_oProcessor.m_eDeadzoneMode = static_cast<input::EDeadzoneMode>(uDeadzoneMode);
    }

    if (pTargetCtx != nullptr)
    {
      pTargetCtx->m_vctBindings = std::move(vctParsedBindings);
    }
  }

  return true;
}

void CInputBindingsBinaryCodec::CaptureFromInputSystem(
    const input::CInputSystem& _roInputSystem,
    SInputBindingsBinaryAsset& _rOutBindingsAsset)
{
  _rOutBindingsAsset.Clear();
  _rOutBindingsAsset.m_vctActions = _roInputSystem.GetRegisteredActions();

  const std::vector<input::SInputContextDesc>& rvctContexts =
      _roInputSystem.GetRegisteredContexts();
  _rOutBindingsAsset.m_vctContexts.reserve(rvctContexts.size());
  for (const input::SInputContextDesc& roCtx : rvctContexts)
  {
    SInputContextBindingSet oSet{};
    oSet.m_oContextDesc = roCtx;
    if (const std::vector<input::SActionBinding>* pBindings =
            _roInputSystem.GetContextBindings(roCtx.m_uContextId))
    {
      oSet.m_vctBindings = *pBindings;
    }
    _rOutBindingsAsset.m_vctContexts.push_back(std::move(oSet));
  }
}

bool CInputBindingsBinaryCodec::ApplyToInputSystem(
    const SInputBindingsBinaryAsset& _roBindingsAsset,
    input::CInputSystem& _rInputSystem,
    bool _bCaptureAsFactoryDefault)
{
  for (const input::SActionDesc& roAction : _roBindingsAsset.m_vctActions)
  {
    const input::ActionId uActionId =
        (roAction.m_uActionId != input::kInvalidActionId)
            ? roAction.m_uActionId
            : input::HashActionName(roAction.m_sName);
    if (_rInputSystem.FindActionDesc(uActionId) == nullptr)
    {
      if (!_rInputSystem.RegisterAction(roAction))
      {
        return false;
      }
    }
  }

  for (const SInputContextBindingSet& roCtxSet : _roBindingsAsset.m_vctContexts)
  {
    const input::ContextId uCtxId =
        (roCtxSet.m_oContextDesc.m_uContextId != input::kInvalidContextId)
            ? roCtxSet.m_oContextDesc.m_uContextId
            : input::HashContextName(roCtxSet.m_oContextDesc.m_sName);
    if (_rInputSystem.FindContextDesc(uCtxId) == nullptr)
    {
      if (!_rInputSystem.RegisterContext(roCtxSet.m_oContextDesc))
      {
        return false;
      }
    }

    _rInputSystem.ClearContextBindings(uCtxId);
    for (const input::SActionBinding& roBind : roCtxSet.m_vctBindings)
    {
      if (!_rInputSystem.AddBinding(uCtxId, roBind))
      {
        return false;
      }
    }
  }

  if (_bCaptureAsFactoryDefault)
  {
    _rInputSystem.CaptureCurrentBindingsAsFactoryDefault();
  }

  return true;
}

bool CInputBindingsBinaryCodec::LoadFromVfsOrFile(
    std::string_view _svVirtualOrDiskPath,
    const vfs::CVirtualFileSystem* _pVfs,
    SInputBindingsBinaryAsset& _rOutBindingsAsset,
    const CAssetCodecRegistry* _pCodecRegistry,
    std::string* _pOutError)
{
  CAlignedByteBuffer oBuffer;
  if (!ReadVfsOrDiskAlignedBytes(
          _svVirtualOrDiskPath,
          _pVfs,
          oBuffer,
          kDefaultBinaryPayloadAlignment,
          _pOutError))
  {
    return false;
  }

  return DecodeWithRegistryOrFallback<SInputBindingsBinaryAsset, CInputBindingsBinaryCodec>(
      oBuffer.Data(),
      oBuffer.Size(),
      kBinaryTypeInputBindings,
      _rOutBindingsAsset,
      _pCodecRegistry,
      true,
      _pOutError);
}

// ============================================================================
// Group C Registration Helpers
// ============================================================================

bool RegisterUiAudioConfigBinaryCodecs(CAssetCodecRegistry& _rCodecRegistry)
{
  bool bOk = true;

  if (_rCodecRegistry.FindCodec(kBinaryTypeUiFont, EPlatformTag::Generic) == nullptr)
  {
    bOk = _rCodecRegistry.RegisterCodec(std::make_unique<CUiFontBinaryCodec>()) && bOk;
  }
  if (_rCodecRegistry.FindCodec(kBinaryTypeAudio, EPlatformTag::Generic) == nullptr)
  {
    bOk = _rCodecRegistry.RegisterCodec(std::make_unique<CAudioBinaryCodec>()) && bOk;
  }
  if (_rCodecRegistry.FindCodec(kBinaryTypeGameManifest, EPlatformTag::Generic) == nullptr)
  {
    bOk = _rCodecRegistry.RegisterCodec(std::make_unique<CGameManifestBinaryCodec>()) && bOk;
  }
  if (_rCodecRegistry.FindCodec(kBinaryTypeInputBindings, EPlatformTag::Generic) == nullptr)
  {
    bOk = _rCodecRegistry.RegisterCodec(std::make_unique<CInputBindingsBinaryCodec>()) && bOk;
  }

  return bOk;
}

bool RegisterUiAudioConfigBinaryLoaders(
    CAssetManager& _rAssetManager,
    const audio::IAudioStreamResolver* _pStreamResolver,
    size_t _uStreamThresholdBytes,
    const CAssetCodecRegistry* _pCodecRegistry)
{
  const bool bFontOk = _rAssetManager.RegisterLoader<ui::CUiFontAsset>(
      kExtFontBin,
      std::make_unique<CUiFontBinaryLoader>(_pCodecRegistry));

  const bool bAudioOk = _rAssetManager.RegisterLoader<audio::AudioClipAsset>(
      kExtAudioBin,
      std::make_unique<CAudioBinaryLoader>(
          _uStreamThresholdBytes,
          _pStreamResolver,
          _pCodecRegistry));

  return bFontOk && bAudioOk;
}

} // namespace assets
