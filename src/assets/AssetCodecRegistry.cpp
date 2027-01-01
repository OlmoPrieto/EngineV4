#include "assets/AssetCodecRegistry.h"

#if defined(ENGINE_HAS_VFS_IMPL) && ENGINE_HAS_VFS_IMPL
#include "vfs/VirtualFileSystem.h"
#endif

#include <algorithm>
#include <fstream>
#include <string>

namespace assets
{
namespace
{

void ReportCodecError(
    EBinaryError _eError,
    std::string_view _svMessage,
    EBinaryError* _peOutError,
    std::string* _pOutError)
{
  if (_peOutError != nullptr)
  {
    *_peOutError = _eError;
  }
  if (_pOutError != nullptr && _pOutError->empty())
  {
    *_pOutError = std::string(_svMessage);
  }
}

} // namespace

// ============================================================================
// CAssetCodecRegistry
// ============================================================================

CAssetCodecRegistry& CAssetCodecRegistry::GetGlobal() noexcept
{
  static CAssetCodecRegistry s_oGlobalRegistry;
  return s_oGlobalRegistry;
}

bool CAssetCodecRegistry::RegisterCodec(std::unique_ptr<IBinaryAssetCodec> _pCodec)
{
  if (_pCodec == nullptr)
  {
    return false;
  }

  const SBinaryCodecDesc& roDesc = _pCodec->GetCodecDesc();
  if (roDesc.m_uBinaryTypeId == kInvalidBinaryAssetTypeId)
  {
    return false;
  }

  if (roDesc.m_uMinSchemaVersion == 0u ||
      roDesc.m_uCurrentSchemaVersion < roDesc.m_uMinSchemaVersion)
  {
    return false;
  }

  if (!IsPowerOfTwoAlignment(roDesc.m_uRequiredAlignment))
  {
    return false;
  }

  if (roDesc.m_uMaxChunks > kMaxBinaryChunksPerContainer)
  {
    return false;
  }

  const uint64_t uKey = MakeCodecKey(roDesc.m_uBinaryTypeId, roDesc.m_ePlatformTag);
  if (m_dctCodecsByKey.find(uKey) != m_dctCodecsByKey.end())
  {
    return false;
  }

  std::string sNormalizedExt{};
  if (!roDesc.m_sBinaryExtension.empty())
  {
    sNormalizedExt = NormalizeAssetExtension(roDesc.m_sBinaryExtension);
    if (!sNormalizedExt.empty())
    {
      const auto itExt = m_dctTypeByExtension.find(sNormalizedExt);
      if (itExt != m_dctTypeByExtension.end() && itExt->second != roDesc.m_uBinaryTypeId)
      {
        return false;
      }
    }
  }

  IBinaryAssetCodec* pRawCodec = _pCodec.get();
  m_vctOwnedCodecs.push_back(std::move(_pCodec));
  m_dctCodecsByKey.emplace(uKey, pRawCodec);

  if (!sNormalizedExt.empty())
  {
    m_dctTypeByExtension.emplace(std::move(sNormalizedExt), roDesc.m_uBinaryTypeId);
  }

  return true;
}

bool CAssetCodecRegistry::UnregisterCodec(
    BinaryAssetTypeId _uBinaryTypeId,
    EPlatformTag _ePlatformTag) noexcept
{
  const uint64_t uKey = MakeCodecKey(_uBinaryTypeId, _ePlatformTag);
  const auto itKey = m_dctCodecsByKey.find(uKey);
  if (itKey == m_dctCodecsByKey.end())
  {
    return false;
  }

  IBinaryAssetCodec* pTarget = itKey->second;
  m_dctCodecsByKey.erase(itKey);

  const auto itOwned = std::find_if(
      m_vctOwnedCodecs.begin(),
      m_vctOwnedCodecs.end(),
      [pTarget](const std::unique_ptr<IBinaryAssetCodec>& _rpItem) noexcept
      {
        return _rpItem.get() == pTarget;
      });
  if (itOwned != m_vctOwnedCodecs.end())
  {
    m_vctOwnedCodecs.erase(itOwned);
  }

  bool bTypeStillRegistered = false;
  for (const auto& roCodecPtr : m_vctOwnedCodecs)
  {
    if (roCodecPtr != nullptr && roCodecPtr->GetCodecDesc().m_uBinaryTypeId == _uBinaryTypeId)
    {
      bTypeStillRegistered = true;
      break;
    }
  }

  if (!bTypeStillRegistered)
  {
    for (auto itExt = m_dctTypeByExtension.begin(); itExt != m_dctTypeByExtension.end(); )
    {
      if (itExt->second == _uBinaryTypeId)
      {
        itExt = m_dctTypeByExtension.erase(itExt);
      }
      else
      {
        ++itExt;
      }
    }
  }

  return true;
}

void CAssetCodecRegistry::Clear() noexcept
{
  m_dctCodecsByKey.clear();
  m_dctTypeByExtension.clear();
  m_vctOwnedCodecs.clear();
}

const IBinaryAssetCodec* CAssetCodecRegistry::FindCodec(
    BinaryAssetTypeId _uBinaryTypeId,
    EPlatformTag _eRuntimePlatform) const noexcept
{
  if (_uBinaryTypeId == kInvalidBinaryAssetTypeId)
  {
    return nullptr;
  }

  const auto itExact = m_dctCodecsByKey.find(MakeCodecKey(_uBinaryTypeId, _eRuntimePlatform));
  if (itExact != m_dctCodecsByKey.end())
  {
    return itExact->second;
  }

  if (_eRuntimePlatform != EPlatformTag::Generic)
  {
    const auto itGeneric =
        m_dctCodecsByKey.find(MakeCodecKey(_uBinaryTypeId, EPlatformTag::Generic));
    if (itGeneric != m_dctCodecsByKey.end())
    {
      return itGeneric->second;
    }
  }

  return nullptr;
}

const IBinaryAssetCodec* CAssetCodecRegistry::FindCodecByExtension(
    std::string_view _svBinaryExtension,
    EPlatformTag _eRuntimePlatform) const noexcept
{
  if (_svBinaryExtension.empty())
  {
    return nullptr;
  }

  const std::string sNormalizedExt = NormalizeAssetExtension(_svBinaryExtension);
  if (sNormalizedExt.empty())
  {
    return nullptr;
  }

  const auto itExt = m_dctTypeByExtension.find(sNormalizedExt);
  if (itExt == m_dctTypeByExtension.end())
  {
    return nullptr;
  }

  return FindCodec(itExt->second, _eRuntimePlatform);
}

EBinaryError CAssetCodecRegistry::ValidateHeaderForCodec(
    const AssetBinaryHeader& _roHeader,
    const IBinaryAssetCodec& _roCodec,
    EPlatformTag _eRuntimePlatform) const noexcept
{
  const SBinaryCodecDesc& roDesc = _roCodec.GetCodecDesc();

  if (_roHeader.m_uMagic != kAssetBinaryMagic)
  {
    return EBinaryError::InvalidMagic;
  }

  if (_roHeader.m_uContainerVersion != kAssetBinaryContainerVersion)
  {
    return EBinaryError::UnsupportedContainerVersion;
  }

  if (_roHeader.m_uAssetTypeId != roDesc.m_uBinaryTypeId)
  {
    return EBinaryError::AssetTypeMismatch;
  }

  if (_roHeader.m_uSchemaVersion < roDesc.m_uMinSchemaVersion ||
      _roHeader.m_uSchemaVersion > roDesc.m_uCurrentSchemaVersion)
  {
    return EBinaryError::UnsupportedSchemaVersion;
  }

  if (!IsPlatformTagCompatible(_roHeader.m_ePlatformTag, _eRuntimePlatform))
  {
    return EBinaryError::PlatformMismatch;
  }

  if (!IsPowerOfTwoAlignment(_roHeader.m_uAlignment) ||
      _roHeader.m_uAlignment < roDesc.m_uRequiredAlignment)
  {
    return EBinaryError::AlignmentFault;
  }

  return EBinaryError::None;
}

bool CAssetCodecRegistry::EncodeRaw(
    BinaryAssetTypeId _uBinaryTypeId,
    const void* _pAssetInstance,
    AssetTypeId _uRuntimeTypeId,
    CBinaryWriter& _rWriter,
    EPlatformTag _eTargetPlatform,
    AssetID _uSourceAssetId,
    EBinaryError* _peOutError,
    std::string* _pOutError) const
{
  if (_peOutError != nullptr)
  {
    *_peOutError = EBinaryError::None;
  }

  if (_pAssetInstance == nullptr)
  {
    ReportCodecError(
        EBinaryError::NullBuffer,
        "EncodeRaw received null asset pointer.",
        _peOutError,
        _pOutError);
    return false;
  }

  const IBinaryAssetCodec* pCodec = FindCodec(_uBinaryTypeId, _eTargetPlatform);
  if (pCodec == nullptr)
  {
    ReportCodecError(
        EBinaryError::CodecNotRegistered,
        "No binary codec registered for requested asset type.",
        _peOutError,
        _pOutError);
    return false;
  }

  const SBinaryCodecDesc& roDesc = pCodec->GetCodecDesc();
  if (_uRuntimeTypeId != kInvalidAssetTypeId &&
      roDesc.m_uRuntimeTypeId != kInvalidAssetTypeId &&
      roDesc.m_uRuntimeTypeId != _uRuntimeTypeId)
  {
    ReportCodecError(
        EBinaryError::AssetTypeMismatch,
        "Runtime AssetTypeId does not match registered binary codec.",
        _peOutError,
        _pOutError);
    return false;
  }

  if (!_rWriter.BeginContainer(
          roDesc.m_uBinaryTypeId,
          roDesc.m_uCurrentSchemaVersion,
          _eTargetPlatform,
          roDesc.m_uRequiredAlignment,
          roDesc.m_uMaxChunks,
          _uSourceAssetId,
          roDesc.m_uContainerFlags))
  {
    ReportCodecError(
        _rWriter.GetError(),
        BinaryErrorToString(_rWriter.GetError()),
        _peOutError,
        _pOutError);
    return false;
  }

  if (!pCodec->EncodeRawPayload(_pAssetInstance, _rWriter, _pOutError))
  {
    const EBinaryError eErr =
        _rWriter.HasError() ? _rWriter.GetError() : EBinaryError::MalformedPayload;
    ReportCodecError(eErr, BinaryErrorToString(eErr), _peOutError, _pOutError);
    return false;
  }

  if (!_rWriter.FinalizeContainer())
  {
    ReportCodecError(
        _rWriter.GetError(),
        BinaryErrorToString(_rWriter.GetError()),
        _peOutError,
        _pOutError);
    return false;
  }

  return true;
}

bool CAssetCodecRegistry::DecodeRaw(
    const uint8_t* _pData,
    size_t _uSizeBytes,
    BinaryAssetTypeId _uExpectedBinaryTypeId,
    AssetTypeId _uExpectedRuntimeTypeId,
    void* _pOutAssetInstance,
    EPlatformTag _eRuntimePlatform,
    bool _bVerifyChecksum,
    bool _bRequireAlignedBuffer,
    AssetBinaryHeader* _pOutHeader,
    EBinaryError* _peOutError,
    std::string* _pOutError) const
{
  if (_peOutError != nullptr)
  {
    *_peOutError = EBinaryError::None;
  }

  if (_pData == nullptr || _pOutAssetInstance == nullptr)
  {
    ReportCodecError(
        EBinaryError::NullBuffer,
        "DecodeRaw received null input buffer or destination pointer.",
        _peOutError,
        _pOutError);
    return false;
  }

  CBinaryReader oReader(_pData, _uSizeBytes);
  AssetBinaryHeader oHeader{};
  if (!oReader.OpenContainer(oHeader, _bVerifyChecksum, _bRequireAlignedBuffer))
  {
    ReportCodecError(
        oReader.GetError(),
        BinaryErrorToString(oReader.GetError()),
        _peOutError,
        _pOutError);
    return false;
  }

  if (_pOutHeader != nullptr)
  {
    *_pOutHeader = oHeader;
  }

  if (_uExpectedBinaryTypeId != kInvalidBinaryAssetTypeId &&
      oHeader.m_uAssetTypeId != _uExpectedBinaryTypeId)
  {
    ReportCodecError(
        EBinaryError::AssetTypeMismatch,
        "Binary container AssetTypeId does not match expected type.",
        _peOutError,
        _pOutError);
    return false;
  }

  const BinaryAssetTypeId uLookupTypeId =
      (_uExpectedBinaryTypeId != kInvalidBinaryAssetTypeId)
          ? _uExpectedBinaryTypeId
          : oHeader.m_uAssetTypeId;

  const IBinaryAssetCodec* pCodec = FindCodec(uLookupTypeId, _eRuntimePlatform);
  if (pCodec == nullptr)
  {
    ReportCodecError(
        EBinaryError::CodecNotRegistered,
        "No binary codec registered for container asset type.",
        _peOutError,
        _pOutError);
    return false;
  }

  const SBinaryCodecDesc& roDesc = pCodec->GetCodecDesc();
  if (_uExpectedRuntimeTypeId != kInvalidAssetTypeId &&
      roDesc.m_uRuntimeTypeId != kInvalidAssetTypeId &&
      roDesc.m_uRuntimeTypeId != _uExpectedRuntimeTypeId)
  {
    ReportCodecError(
        EBinaryError::AssetTypeMismatch,
        "Destination runtime AssetTypeId does not match registered binary codec.",
        _peOutError,
        _pOutError);
    return false;
  }

  const EBinaryError eHeaderErr = ValidateHeaderForCodec(oHeader, *pCodec, _eRuntimePlatform);
  if (eHeaderErr != EBinaryError::None)
  {
    ReportCodecError(
        eHeaderErr,
        BinaryErrorToString(eHeaderErr),
        _peOutError,
        _pOutError);
    return false;
  }

  if (_bRequireAlignedBuffer && roDesc.m_uRequiredAlignment > 1u)
  {
    const uintptr_t uBaseAddr = reinterpret_cast<uintptr_t>(_pData);
    if ((uBaseAddr & (static_cast<uintptr_t>(roDesc.m_uRequiredAlignment) - 1u)) != 0u)
    {
      ReportCodecError(
          EBinaryError::AlignmentFault,
          "Input buffer base pointer does not satisfy codec alignment requirement.",
          _peOutError,
          _pOutError);
      return false;
    }
  }

  if (!pCodec->DecodeRawPayload(oReader, oHeader, _pOutAssetInstance, _pOutError))
  {
    const EBinaryError eErr =
        oReader.HasError() ? oReader.GetError() : EBinaryError::MalformedPayload;
    ReportCodecError(eErr, BinaryErrorToString(eErr), _peOutError, _pOutError);
    return false;
  }

  return true;
}

// ============================================================================
// ReadAssetContextAlignedBytes
// ============================================================================

bool ReadAssetContextAlignedBytes(
    const AssetLoadContext& _roContext,
    CAlignedByteBuffer& _rOutAlignedBuffer,
    size_t _uAlignment,
    std::string* _pOutError)
{
  if (!IsPowerOfTwoAlignment(_uAlignment))
  {
    if (_pOutError != nullptr)
    {
      *_pOutError = "Invalid non-power-of-two alignment requested for asset buffer.";
    }
    return false;
  }

#if defined(ENGINE_HAS_VFS_IMPL) && ENGINE_HAS_VFS_IMPL
  if (_roContext.m_pVirtualFileSystem != nullptr && !_roContext.m_sVirtualPath.empty())
  {
    if (_roContext.m_pVirtualFileSystem->ReadAlignedBytes(
            _roContext.m_sVirtualPath,
            _rOutAlignedBuffer,
            _uAlignment,
            _pOutError))
    {
      return true;
    }
  }
#endif

  const std::string_view svDiskPath =
      !_roContext.m_sResolvedPath.empty() ? _roContext.m_sResolvedPath : _roContext.m_sVirtualPath;
  if (svDiskPath.empty())
  {
    if (_pOutError != nullptr)
    {
      *_pOutError = "AssetLoadContext has no resolved or virtual path to read.";
    }
    return false;
  }

  std::ifstream oFile(std::string(svDiskPath), std::ios::binary | std::ios::ate);
  if (!oFile.is_open())
  {
    if (_pOutError != nullptr)
    {
      *_pOutError = "Failed to open binary asset file: " + std::string(svDiskPath);
    }
    return false;
  }

  const std::streampos iEndPos = oFile.tellg();
  if (iEndPos < 0)
  {
    if (_pOutError != nullptr)
    {
      *_pOutError = "Failed to determine file size for: " + std::string(svDiskPath);
    }
    return false;
  }

  const size_t uFileSize = static_cast<size_t>(iEndPos);
  if (!_rOutAlignedBuffer.Resize(uFileSize, _uAlignment, false))
  {
    if (_pOutError != nullptr)
    {
      *_pOutError = "Failed to allocate aligned buffer for: " + std::string(svDiskPath);
    }
    return false;
  }

  if (uFileSize == 0u)
  {
    return true;
  }

  oFile.seekg(0, std::ios::beg);
  oFile.read(reinterpret_cast<char*>(_rOutAlignedBuffer.Data()), static_cast<std::streamsize>(uFileSize));
  if (!oFile || static_cast<size_t>(oFile.gcount()) != uFileSize)
  {
    if (_pOutError != nullptr)
    {
      *_pOutError = "Failed to read all bytes from: " + std::string(svDiskPath);
    }
    return false;
  }

  return true;
}

} // namespace assets
