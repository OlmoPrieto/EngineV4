#pragma once

#include "assets/AssetLoader.h"
#include "assets/AssetTypes.h"
#include "assets/BinaryContainer.h"
#include "assets/BinaryStream.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace assets
{

// Metadata describing a registered binary codec and its supported schema window (F8-01a).
struct SBinaryCodecDesc
{
  BinaryAssetTypeId m_uBinaryTypeId = kInvalidBinaryAssetTypeId;
  AssetTypeId m_uRuntimeTypeId = kInvalidAssetTypeId;
  uint32_t m_uMinSchemaVersion = 1u;
  uint32_t m_uCurrentSchemaVersion = 1u;
  uint32_t m_uRequiredAlignment = kDefaultBinaryPayloadAlignment;
  EPlatformTag m_ePlatformTag = EPlatformTag::Generic;
  uint16_t m_uMaxChunks = 8u;
  uint16_t m_uContainerFlags = 0u;
  std::string m_sTypeName{};
  std::string m_sBinaryExtension{};
};

// RTTI-free, exception-free base contract for binary asset codecs registered in CAssetCodecRegistry.
// Allows engine modules, platform cooker plugins, and custom game asset types to plug into the
// standard binary container pipeline without modifying BinaryContainer.h.
class IBinaryAssetCodec
{
public:
  virtual ~IBinaryAssetCodec() noexcept = default;

  IBinaryAssetCodec(const IBinaryAssetCodec&) = delete;
  IBinaryAssetCodec& operator=(const IBinaryAssetCodec&) = delete;

  [[nodiscard]] virtual const SBinaryCodecDesc& GetCodecDesc() const noexcept = 0;

  // Writes only the codec-specific chunks/payload into an already-opened CBinaryWriter container.
  [[nodiscard]] virtual bool EncodeRawPayload(
      const void* _pAssetInstance,
      CBinaryWriter& _rWriter,
      std::string* _pOutError = nullptr) const = 0;

  // Decodes the codec-specific chunks/payload from an already-validated CBinaryReader container.
  [[nodiscard]] virtual bool DecodeRawPayload(
      CBinaryReader& _rReader,
      const AssetBinaryHeader& _roHeader,
      void* _pOutAssetInstance,
      std::string* _pOutError = nullptr) const = 0;

protected:
  IBinaryAssetCodec() noexcept = default;
  IBinaryAssetCodec(IBinaryAssetCodec&&) noexcept = default;
  IBinaryAssetCodec& operator=(IBinaryAssetCodec&&) noexcept = default;
};

// Typed RTTI-free adapter implementing type-safe payload encoding/decoding over IBinaryAssetCodec.
template <typename TAsset>
class TBinaryAssetCodec : public IBinaryAssetCodec
{
public:
  using AssetValueType = TAsset;

  explicit TBinaryAssetCodec(SBinaryCodecDesc _oDesc)
      : m_oDesc(std::move(_oDesc))
  {
    m_oDesc.m_uRuntimeTypeId = AssetType<TAsset>::Id();
  }

  ~TBinaryAssetCodec() noexcept override = default;

  [[nodiscard]] const SBinaryCodecDesc& GetCodecDesc() const noexcept final
  {
    return m_oDesc;
  }

  [[nodiscard]] virtual bool EncodePayload(
      const TAsset& _roAsset,
      CBinaryWriter& _rWriter,
      std::string* _pOutError = nullptr) const = 0;

  [[nodiscard]] virtual bool DecodePayload(
      CBinaryReader& _rReader,
      const AssetBinaryHeader& _roHeader,
      TAsset& _rOutAsset,
      std::string* _pOutError = nullptr) const = 0;

  [[nodiscard]] bool EncodeRawPayload(
      const void* _pAssetInstance,
      CBinaryWriter& _rWriter,
      std::string* _pOutError = nullptr) const final
  {
    if (_pAssetInstance == nullptr)
    {
      if (_pOutError != nullptr)
      {
        *_pOutError = "EncodeRawPayload received null asset pointer.";
      }
      return false;
    }
    return EncodePayload(*static_cast<const TAsset*>(_pAssetInstance), _rWriter, _pOutError);
  }

  [[nodiscard]] bool DecodeRawPayload(
      CBinaryReader& _rReader,
      const AssetBinaryHeader& _roHeader,
      void* _pOutAssetInstance,
      std::string* _pOutError = nullptr) const final
  {
    if (_pOutAssetInstance == nullptr)
    {
      if (_pOutError != nullptr)
      {
        *_pOutError = "DecodeRawPayload received null destination asset pointer.";
      }
      return false;
    }
    return DecodePayload(_rReader, _roHeader, *static_cast<TAsset*>(_pOutAssetInstance), _pOutError);
  }

  // Framing helper: writes full AssetBinaryHeader + payload + XXHash64 into _rWriter.
  [[nodiscard]] bool EncodeContainer(
      const TAsset& _roAsset,
      CBinaryWriter& _rWriter,
      EPlatformTag _eTargetPlatform,
      AssetID _uSourceAssetId = kInvalidAssetID,
      std::string* _pOutError = nullptr) const
  {
    if (!_rWriter.BeginContainer(
            m_oDesc.m_uBinaryTypeId,
            m_oDesc.m_uCurrentSchemaVersion,
            _eTargetPlatform,
            m_oDesc.m_uRequiredAlignment,
            m_oDesc.m_uMaxChunks,
            _uSourceAssetId,
            m_oDesc.m_uContainerFlags))
    {
      if (_pOutError != nullptr)
      {
        *_pOutError = std::string("Failed to begin binary container: ") +
                      std::string(BinaryErrorToString(_rWriter.GetError()));
      }
      return false;
    }

    if (!EncodePayload(_roAsset, _rWriter, _pOutError))
    {
      return false;
    }

    if (!_rWriter.FinalizeContainer())
    {
      if (_pOutError != nullptr)
      {
        *_pOutError = std::string("Failed to finalize binary container: ") +
                      std::string(BinaryErrorToString(_rWriter.GetError()));
      }
      return false;
    }

    return true;
  }

  [[nodiscard]] bool EncodeContainer(
      const TAsset& _roAsset,
      CBinaryWriter& _rWriter,
      AssetID _uSourceAssetId = kInvalidAssetID,
      std::string* _pOutError = nullptr) const
  {
    return EncodeContainer(_roAsset, _rWriter, m_oDesc.m_ePlatformTag, _uSourceAssetId, _pOutError);
  }

private:
  SBinaryCodecDesc m_oDesc{};
};

// ============================================================================
// CAssetCodecRegistry — Extensible Binary Asset Codec & Schema Validator
// ============================================================================
// Validates Magic, ContainerVersion, BinaryAssetTypeId, SchemaVersion compatibility
// [m_uMinSchemaVersion .. m_uCurrentSchemaVersion], EPlatformTag compatibility,
// buffer alignment, and XXHash64 checksum before dispatching payload decoding.
class CAssetCodecRegistry
{
public:
  CAssetCodecRegistry() noexcept = default;
  ~CAssetCodecRegistry() noexcept = default;

  CAssetCodecRegistry(const CAssetCodecRegistry&) = delete;
  CAssetCodecRegistry& operator=(const CAssetCodecRegistry&) = delete;

  CAssetCodecRegistry(CAssetCodecRegistry&&) noexcept = default;
  CAssetCodecRegistry& operator=(CAssetCodecRegistry&&) noexcept = default;

  // Global default registry instance (standalone instances may also be created in isolated tests).
  [[nodiscard]] static CAssetCodecRegistry& GetGlobal() noexcept;

  // Registers a binary asset codec. Fails and returns false if _pCodec is null, has an invalid
  // BinaryAssetTypeId, invalid alignment, or duplicates an existing (BinaryAssetTypeId, EPlatformTag) key.
  [[nodiscard]] bool RegisterCodec(std::unique_ptr<IBinaryAssetCodec> _pCodec);

  bool UnregisterCodec(
      BinaryAssetTypeId _uBinaryTypeId,
      EPlatformTag _ePlatformTag = EPlatformTag::Generic) noexcept;

  void Clear() noexcept;

  [[nodiscard]] uint32_t RegisteredCodecCount() const noexcept
  {
    return static_cast<uint32_t>(m_vctOwnedCodecs.size());
  }

  // Finds a codec matching (_uBinaryTypeId, _eRuntimePlatform), falling back automatically to
  // (_uBinaryTypeId, EPlatformTag::Generic) when no platform-specialized codec is registered.
  [[nodiscard]] const IBinaryAssetCodec* FindCodec(
      BinaryAssetTypeId _uBinaryTypeId,
      EPlatformTag _eRuntimePlatform = EPlatformTag::Generic) const noexcept;

  [[nodiscard]] const IBinaryAssetCodec* FindCodecByExtension(
      std::string_view _svBinaryExtension,
      EPlatformTag _eRuntimePlatform = EPlatformTag::Generic) const noexcept;

  // Validates an already-opened AssetBinaryHeader against registered codec constraints.
  [[nodiscard]] EBinaryError ValidateHeaderForCodec(
      const AssetBinaryHeader& _roHeader,
      const IBinaryAssetCodec& _roCodec,
      EPlatformTag _eRuntimePlatform = EPlatformTag::Generic) const noexcept;

  // Type-erased container encoding/decoding entry points.
  [[nodiscard]] bool EncodeRaw(
      BinaryAssetTypeId _uBinaryTypeId,
      const void* _pAssetInstance,
      AssetTypeId _uRuntimeTypeId,
      CBinaryWriter& _rWriter,
      EPlatformTag _eTargetPlatform = EPlatformTag::Generic,
      AssetID _uSourceAssetId = kInvalidAssetID,
      EBinaryError* _peOutError = nullptr,
      std::string* _pOutError = nullptr) const;

  [[nodiscard]] bool DecodeRaw(
      const uint8_t* _pData,
      size_t _uSizeBytes,
      BinaryAssetTypeId _uExpectedBinaryTypeId,
      AssetTypeId _uExpectedRuntimeTypeId,
      void* _pOutAssetInstance,
      EPlatformTag _eRuntimePlatform = EPlatformTag::Generic,
      bool _bVerifyChecksum = true,
      bool _bRequireAlignedBuffer = false,
      AssetBinaryHeader* _pOutHeader = nullptr,
      EBinaryError* _peOutError = nullptr,
      std::string* _pOutError = nullptr) const;

  // Typed container encoding into a reusable CBinaryWriter (zero extra allocations when reserved).
  template <typename TAsset>
  [[nodiscard]] bool Encode(
      BinaryAssetTypeId _uBinaryTypeId,
      const TAsset& _roAsset,
      CBinaryWriter& _rWriter,
      EPlatformTag _eTargetPlatform = EPlatformTag::Generic,
      AssetID _uSourceAssetId = kInvalidAssetID,
      EBinaryError* _peOutError = nullptr,
      std::string* _pOutError = nullptr) const
  {
    return EncodeRaw(
        _uBinaryTypeId,
        &_roAsset,
        AssetType<TAsset>::Id(),
        _rWriter,
        _eTargetPlatform,
        _uSourceAssetId,
        _peOutError,
        _pOutError);
  }

  // Typed container decoding with full header, schema, platform, alignment, and XXHash64 validation.
  template <typename TAsset>
  [[nodiscard]] bool Decode(
      const uint8_t* _pData,
      size_t _uSizeBytes,
      BinaryAssetTypeId _uExpectedBinaryTypeId,
      TAsset& _rOutAsset,
      EPlatformTag _eRuntimePlatform = EPlatformTag::Generic,
      bool _bVerifyChecksum = true,
      bool _bRequireAlignedBuffer = false,
      AssetBinaryHeader* _pOutHeader = nullptr,
      EBinaryError* _peOutError = nullptr,
      std::string* _pOutError = nullptr) const
  {
    return DecodeRaw(
        _pData,
        _uSizeBytes,
        _uExpectedBinaryTypeId,
        AssetType<TAsset>::Id(),
        &_rOutAsset,
        _eRuntimePlatform,
        _bVerifyChecksum,
        _bRequireAlignedBuffer,
        _pOutHeader,
        _peOutError,
        _pOutError);
  }

  template <typename TAsset>
  [[nodiscard]] bool Decode(
      const CAlignedByteBuffer& _roBuffer,
      BinaryAssetTypeId _uExpectedBinaryTypeId,
      TAsset& _rOutAsset,
      EPlatformTag _eRuntimePlatform = EPlatformTag::Generic,
      bool _bVerifyChecksum = true,
      bool _bRequireAlignedBuffer = true,
      AssetBinaryHeader* _pOutHeader = nullptr,
      EBinaryError* _peOutError = nullptr,
      std::string* _pOutError = nullptr) const
  {
    return Decode<TAsset>(
        _roBuffer.Data(),
        _roBuffer.Size(),
        _uExpectedBinaryTypeId,
        _rOutAsset,
        _eRuntimePlatform,
        _bVerifyChecksum,
        _bRequireAlignedBuffer,
        _pOutHeader,
        _peOutError,
        _pOutError);
  }

private:
  [[nodiscard]] static constexpr uint64_t MakeCodecKey(
      BinaryAssetTypeId _uTypeId,
      EPlatformTag _ePlatform) noexcept
  {
    return (static_cast<uint64_t>(_uTypeId) << 16u) |
           static_cast<uint64_t>(static_cast<uint16_t>(_ePlatform));
  }

  std::vector<std::unique_ptr<IBinaryAssetCodec>> m_vctOwnedCodecs{};
  std::unordered_map<uint64_t, IBinaryAssetCodec*> m_dctCodecsByKey{};
  std::unordered_map<std::string, BinaryAssetTypeId> m_dctTypeByExtension{};
};

// Reads raw container bytes for _roContext into _rOutAlignedBuffer with alignment >= _uAlignment.
// Transparently queries _roContext.m_pVirtualFileSystem first when mounted (F8-03a .pak / mobile VFS)
// and falls back to reading _roContext.m_sResolvedPath from disk.
[[nodiscard]] bool ReadAssetContextAlignedBytes(
    const AssetLoadContext& _roContext,
    CAlignedByteBuffer& _rOutAlignedBuffer,
    size_t _uAlignment = kSimdBinaryPayloadAlignment,
    std::string* _pOutError = nullptr);

} // namespace assets
