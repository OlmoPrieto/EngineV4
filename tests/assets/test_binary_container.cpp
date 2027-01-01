#include "assets/AssetCodecRegistry.h"
#include "assets/BinaryContainer.h"
#include "assets/BinaryStream.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

namespace
{

struct alignas(16) SAlignedTestRecord
{
  float m_fX = 0.0f;
  float m_fY = 0.0f;
  float m_fZ = 0.0f;
  uint32_t m_uTag = 0u;
};

static_assert(sizeof(SAlignedTestRecord) == 16u);
static_assert(alignof(SAlignedTestRecord) == 16u);
static_assert(std::is_trivially_copyable_v<SAlignedTestRecord>);

// Custom fictional game asset registered via CAssetCodecRegistry without touching BinaryContainer.h.
struct SFakeGameQuestAsset
{
  uint32_t m_uQuestId = 0u;
  std::string m_sTitle{};
  core::math::Vec3 m_v3Waypoint{};
  std::vector<SAlignedTestRecord> m_vctRewards{};
  uint32_t m_uOptionalBonus = 0u;
};

inline constexpr assets::BinaryAssetTypeId kFakeQuestBinaryType =
    assets::HashBinaryAssetTypeId("Game.FakeQuestAsset");

class CFakeQuestCodec final : public assets::TBinaryAssetCodec<SFakeGameQuestAsset>
{
public:
  explicit CFakeQuestCodec(
      uint32_t _uMinSchema = 1u,
      uint32_t _uCurrentSchema = 2u,
      assets::EPlatformTag _ePlatform = assets::EPlatformTag::Generic,
      bool _bWriteUnknownExtraChunk = false)
      : TBinaryAssetCodec<SFakeGameQuestAsset>(
            BuildDesc(_uMinSchema, _uCurrentSchema, _ePlatform))
      , m_bWriteUnknownExtraChunk(_bWriteUnknownExtraChunk)
  {
  }

  [[nodiscard]] bool EncodePayload(
      const SFakeGameQuestAsset& _roAsset,
      assets::CBinaryWriter& _rWriter,
      std::string* _pOutError = nullptr) const override
  {
    if (!_rWriter.BeginChunk("META", 16u, 1u) ||
        !_rWriter.WriteU32(_roAsset.m_uQuestId) ||
        !_rWriter.WriteString(_roAsset.m_sTitle) ||
        !_rWriter.WriteVec3(_roAsset.m_v3Waypoint) ||
        !_rWriter.EndChunk())
    {
      if (_pOutError != nullptr)
      {
        *_pOutError = "Failed writing META chunk.";
      }
      return false;
    }

    if (m_bWriteUnknownExtraChunk)
    {
      if (!_rWriter.BeginChunk("FUTR", 16u, 7u) ||
          !_rWriter.WriteU64(0xDEADBEEFCAFEBABEull) ||
          !_rWriter.WriteString("future-optional-metadata") ||
          !_rWriter.EndChunk())
      {
        if (_pOutError != nullptr)
        {
          *_pOutError = "Failed writing FUTR chunk.";
        }
        return false;
      }
    }

    if (!_rWriter.BeginChunk("REWD", 16u, 1u) ||
        !_rWriter.WriteU32(static_cast<uint32_t>(_roAsset.m_vctRewards.size())) ||
        !_rWriter.WritePodArray(
            _roAsset.m_vctRewards.data(),
            static_cast<uint32_t>(_roAsset.m_vctRewards.size()),
            16u) ||
        !_rWriter.EndChunk())
    {
      if (_pOutError != nullptr)
      {
        *_pOutError = "Failed writing REWD chunk.";
      }
      return false;
    }

    if (_roAsset.m_uOptionalBonus != 0u)
    {
      if (!_rWriter.BeginChunk("BONS", 16u, 1u) ||
          !_rWriter.WriteU32(_roAsset.m_uOptionalBonus) ||
          !_rWriter.EndChunk())
      {
        return false;
      }
    }

    return true;
  }

  [[nodiscard]] bool DecodePayload(
      assets::CBinaryReader& _rReader,
      const assets::AssetBinaryHeader& _roHeader,
      SFakeGameQuestAsset& _rOutAsset,
      std::string* _pOutError = nullptr) const override
  {
    (void)_roHeader;

    assets::CBinaryReader oMetaReader{};
    if (!_rReader.OpenChunkReader("META", oMetaReader))
    {
      if (_pOutError != nullptr)
      {
        *_pOutError = "Missing META chunk.";
      }
      return false;
    }

    if (!oMetaReader.ReadU32(_rOutAsset.m_uQuestId) ||
        !oMetaReader.ReadString(_rOutAsset.m_sTitle) ||
        !oMetaReader.ReadVec3(_rOutAsset.m_v3Waypoint))
    {
      return false;
    }

    assets::CBinaryReader oRewardReader{};
    if (!_rReader.OpenChunkReader("REWD", oRewardReader))
    {
      if (_pOutError != nullptr)
      {
        *_pOutError = "Missing REWD chunk.";
      }
      return false;
    }

    uint32_t uCount = 0u;
    if (!oRewardReader.ReadU32(uCount))
    {
      return false;
    }

    const SAlignedTestRecord* pZeroCopyRewards = nullptr;
    if (!oRewardReader.ReadAlignedSpan<SAlignedTestRecord>(uCount, pZeroCopyRewards, 16u))
    {
      return false;
    }

    _rOutAsset.m_vctRewards.assign(pZeroCopyRewards, pZeroCopyRewards + uCount);

    _rOutAsset.m_uOptionalBonus = 0u;
    assets::CBinaryReader oBonusReader{};
    if (_rReader.OpenChunkReader("BONS", oBonusReader))
    {
      if (!oBonusReader.ReadU32(_rOutAsset.m_uOptionalBonus))
      {
        return false;
      }
    }

    return true;
  }

private:
  static assets::SBinaryCodecDesc BuildDesc(
      uint32_t _uMinSchema,
      uint32_t _uCurrentSchema,
      assets::EPlatformTag _ePlatform)
  {
    assets::SBinaryCodecDesc oDesc{};
    oDesc.m_uBinaryTypeId = kFakeQuestBinaryType;
    oDesc.m_uMinSchemaVersion = _uMinSchema;
    oDesc.m_uCurrentSchemaVersion = _uCurrentSchema;
    oDesc.m_uRequiredAlignment = 16u;
    oDesc.m_ePlatformTag = _ePlatform;
    oDesc.m_uMaxChunks = 6u;
    oDesc.m_sTypeName = "FakeGameQuestAsset";
    oDesc.m_sBinaryExtension = ".questb";
    return oDesc;
  }

  bool m_bWriteUnknownExtraChunk = false;
};

} // namespace

TEST_CASE("F8_01a: Binary container layout, platform tags and XXHash64 vectors", "[F8_01a][assets]")
{
  REQUIRE(sizeof(assets::AssetBinaryHeader) == 64u);
  REQUIRE(alignof(assets::AssetBinaryHeader) == 16u);
  REQUIRE(sizeof(assets::AssetBinaryChunkEntry) == 32u);
  REQUIRE(alignof(assets::AssetBinaryChunkEntry) == 8u);

  // Official XXHash64 reference vectors (seed 0).
  REQUIRE(assets::ComputeXXHash64("", 0u, 0ull) == 0xEF46DB3751D8E999ull);

  // Incremental vs one-shot XXHash64 consistency across stripe boundaries (> 32 bytes).
  std::vector<uint8_t> vctData(257u);
  for (size_t uIdx = 0u; uIdx < vctData.size(); ++uIdx)
  {
    vctData[uIdx] = static_cast<uint8_t>((uIdx * 131u + 17u) & 0xFFu);
  }
  const uint64_t uOneShot = assets::ComputeXXHash64(vctData.data(), vctData.size(), 0x12345678ull);

  assets::CXXHash64 oStreamHash(0x12345678ull);
  oStreamHash.Update(vctData.data(), 7u);
  oStreamHash.Update(vctData.data() + 7u, 25u);
  oStreamHash.Update(vctData.data() + 32u, 100u);
  oStreamHash.Update(vctData.data() + 132u, vctData.size() - 132u);
  REQUIRE(oStreamHash.Digest() == uOneShot);

  // PlatformTag string round-trip & compatibility rules.
  assets::EPlatformTag eParsed = assets::EPlatformTag::Generic;
  REQUIRE(assets::TryParsePlatformTag("pc-vulkan", eParsed));
  REQUIRE(eParsed == assets::EPlatformTag::PC_Vulkan);
  REQUIRE(assets::PlatformTagToString(eParsed) == "pc-vulkan");

  REQUIRE(assets::TryParsePlatformTag("IOS_METAL", eParsed));
  REQUIRE(eParsed == assets::EPlatformTag::iOS_Metal);

  REQUIRE(assets::TryParsePlatformTag("quest-vulkan", eParsed));
  REQUIRE(eParsed == assets::EPlatformTag::Quest_Vulkan);

  REQUIRE(assets::TryParsePlatformTag("console-profile3", eParsed));
  REQUIRE(eParsed == assets::EPlatformTag::Console_Profile3);

  REQUIRE_FALSE(assets::TryParsePlatformTag("nonexistent-target", eParsed));

  REQUIRE(assets::IsPlatformTagCompatible(
      assets::EPlatformTag::Generic,
      assets::EPlatformTag::iOS_Metal));
  REQUIRE(assets::IsPlatformTagCompatible(
      assets::EPlatformTag::PC_Vulkan,
      assets::EPlatformTag::PC_Vulkan));
  REQUIRE_FALSE(assets::IsPlatformTagCompatible(
      assets::EPlatformTag::PC_Vulkan,
      assets::EPlatformTag::iOS_Metal));
}

TEST_CASE("F8_01a: CAlignedByteBuffer alignment, reuse without reallocation and move", "[F8_01a][assets]")
{
  assets::CAlignedByteBuffer oBuf{};
  REQUIRE_FALSE(oBuf.Reserve(128u, 0u));
  REQUIRE_FALSE(oBuf.Reserve(128u, 24u));

  REQUIRE(oBuf.Reserve(512u, 64u));
  REQUIRE(oBuf.IsAlignedTo(64u));
  REQUIRE(oBuf.Capacity() >= 512u);

  const uint8_t* pOriginalPtr = oBuf.Data();
  REQUIRE(oBuf.Resize(256u, 64u, true));
  REQUIRE(oBuf.Data() == pOriginalPtr); // Zero reallocation when capacity & alignment suffice.
  REQUIRE(oBuf.Size() == 256u);
  for (size_t uIdx = 0u; uIdx < oBuf.Size(); ++uIdx)
  {
    REQUIRE(oBuf.Data()[uIdx] == 0u);
  }

  // Upgrade alignment to 4096 bytes.
  oBuf.Data()[0] = 0xABu;
  REQUIRE(oBuf.Reserve(256u, 4096u));
  REQUIRE(oBuf.IsAlignedTo(4096u));
  REQUIRE(oBuf.Data()[0] == 0xABu);

  // Move semantics transfer ownership cleanly.
  const uint8_t* pMovedPtr = oBuf.Data();
  assets::CAlignedByteBuffer oMoved(std::move(oBuf));
  REQUIRE(oBuf.Data() == nullptr);
  REQUIRE(oBuf.Size() == 0u);
  REQUIRE(oMoved.Data() == pMovedPtr);
  REQUIRE(oMoved.Size() == 256u);
  REQUIRE(oMoved.IsAlignedTo(4096u));
}

TEST_CASE("F8_01a: Zero-copy aligned read, scratch buffer reuse and deterministic padding", "[F8_01a][assets]")
{
  std::vector<uint8_t> vctScratch{};
  vctScratch.reserve(4096u);
  const uint8_t* pInitialScratchPtr = vctScratch.data();

  assets::CBinaryWriter oWriter(vctScratch);
  const std::vector<SAlignedTestRecord> vctRecords = {
      {1.0f, 2.0f, 3.0f, 10u},
      {4.0f, 5.0f, 6.0f, 20u},
      {7.0f, 8.0f, 9.0f, 30u},
  };

  auto WriteSampleContainer = [&](assets::CBinaryWriter& _rW) -> bool
  {
    if (!_rW.BeginContainer(
            assets::kBinaryTypeMesh,
            1u,
            assets::EPlatformTag::Generic,
            64u,
            2u,
            0x0102030405060708ull))
    {
      return false;
    }

    if (!_rW.BeginChunk("META", 16u, 1u) ||
        !_rW.WriteString("zero-copy-mesh") ||
        !_rW.WriteVec3(core::math::Vec3(1.5f, -2.5f, 3.25f)) ||
        !_rW.WriteQuat(core::math::Quat::Identity()) ||
        !_rW.EndChunk())
    {
      return false;
    }

    if (!_rW.BeginChunk("DATA", 64u, 2u) ||
        !_rW.WriteU8(0x7Fu) || // Force unaligned offset before aligned POD array
        !_rW.WritePodArray(vctRecords.data(), static_cast<uint32_t>(vctRecords.size()), 16u) ||
        !_rW.EndChunk())
    {
      return false;
    }

    return _rW.FinalizeContainer();
  };

  REQUIRE(WriteSampleContainer(oWriter));
  REQUIRE(vctScratch.data() == pInitialScratchPtr); // No heap reallocation on reserved scratch buffer.

  // Second write into the exact same writer + scratch buffer must produce identical bytes (deterministic padding).
  const std::vector<uint8_t> vctFirstBytes = vctScratch;
  REQUIRE(WriteSampleContainer(oWriter));
  REQUIRE(vctScratch.data() == pInitialScratchPtr);
  REQUIRE(vctScratch == vctFirstBytes);

  // Copy into 64-byte aligned buffer and validate zero-copy reads.
  assets::CAlignedByteBuffer oAligned{};
  REQUIRE(oAligned.Resize(vctScratch.size(), 64u, false));
  std::memcpy(oAligned.Data(), vctScratch.data(), vctScratch.size());

  assets::CBinaryReader oReader(oAligned);
  assets::AssetBinaryHeader oHeader{};
  REQUIRE(oReader.OpenContainer(oHeader, true, true));
  REQUIRE(oHeader.m_uAssetTypeId == assets::kBinaryTypeMesh);
  REQUIRE(oHeader.m_uAlignment == 64u);
  REQUIRE((oHeader.m_uPayloadOffset % 64u) == 0u);
  REQUIRE(oHeader.m_uSourceAssetId == 0x0102030405060708ull);
  REQUIRE(oReader.GetChunkCount() == 2u);

  // Zero-copy string view inside META chunk.
  assets::CBinaryReader oMetaReader{};
  uint32_t uMetaVer = 0u;
  REQUIRE(oReader.OpenChunkReader("META", oMetaReader, &uMetaVer));
  REQUIRE(uMetaVer == 1u);

  std::string_view svName{};
  core::math::Vec3 v3Pos{};
  core::math::Quat qRot{};
  REQUIRE(oMetaReader.ReadStringView(svName));
  REQUIRE(svName == "zero-copy-mesh");
  REQUIRE(reinterpret_cast<const uint8_t*>(svName.data()) >= oAligned.Data());
  REQUIRE(reinterpret_cast<const uint8_t*>(svName.data()) < oAligned.Data() + oAligned.Size());
  REQUIRE(oMetaReader.ReadVec3(v3Pos));
  REQUIRE(v3Pos.m_fX == 1.5f);
  REQUIRE(oMetaReader.ReadQuat(qRot));
  REQUIRE(qRot.m_fW == 1.0f);

  // Overrun protection: reading 1 extra byte past META chunk must fail cleanly with UnexpectedEof.
  uint8_t uExtra = 0u;
  REQUIRE_FALSE(oMetaReader.ReadU8(uExtra));
  REQUIRE(oMetaReader.GetError() == assets::EBinaryError::UnexpectedEof);

  // Zero-copy aligned span inside DATA chunk.
  assets::CBinaryReader oDataReader{};
  uint32_t uDataVer = 0u;
  REQUIRE(oReader.OpenChunkReader("DATA", oDataReader, &uDataVer));
  REQUIRE(uDataVer == 2u);

  uint8_t uMarker = 0u;
  REQUIRE(oDataReader.ReadU8(uMarker));
  REQUIRE(uMarker == 0x7Fu);

  const SAlignedTestRecord* pRecords = nullptr;
  REQUIRE(oDataReader.ReadAlignedSpan<SAlignedTestRecord>(3u, pRecords, 16u));
  REQUIRE(pRecords != nullptr);
  REQUIRE((reinterpret_cast<uintptr_t>(pRecords) % 16u) == 0u);
  REQUIRE(reinterpret_cast<const uint8_t*>(pRecords) >= oAligned.Data());
  REQUIRE(reinterpret_cast<const uint8_t*>(pRecords) < oAligned.Data() + oAligned.Size());
  REQUIRE(pRecords[0].m_uTag == 10u);
  REQUIRE(pRecords[1].m_fY == 5.0f);
  REQUIRE(pRecords[2].m_uTag == 30u);
}

TEST_CASE("F8_01a: Corruption detection via XXHash64 and header validation failures", "[F8_01a][assets]")
{
  assets::CBinaryWriter oWriter{};
  REQUIRE(oWriter.BeginContainer(assets::kBinaryTypeMaterial, 1u, assets::EPlatformTag::Generic, 16u, 1u));
  REQUIRE(oWriter.BeginChunk("META", 16u, 1u));
  REQUIRE(oWriter.WriteU32(0x11223344u));
  REQUIRE(oWriter.WriteF32(0.75f));
  REQUIRE(oWriter.EndChunk());
  REQUIRE(oWriter.FinalizeContainer());

  const std::vector<uint8_t> vctValid = oWriter.Buffer();

  // 1. Single-bit flip in payload triggers ChecksumMismatch.
  {
    std::vector<uint8_t> vctCorrupt = vctValid;
    vctCorrupt.back() ^= 0x01u;
    assets::CBinaryReader oReader(vctCorrupt);
    assets::AssetBinaryHeader oHdr{};
    REQUIRE_FALSE(oReader.OpenContainer(oHdr, true, false));
    REQUIRE(oReader.GetError() == assets::EBinaryError::ChecksumMismatch);
  }

  // 2. Single-bit flip in chunk table triggers ChecksumMismatch.
  {
    std::vector<uint8_t> vctCorrupt = vctValid;
    vctCorrupt[sizeof(assets::AssetBinaryHeader)] ^= 0x02u;
    assets::CBinaryReader oReader(vctCorrupt);
    assets::AssetBinaryHeader oHdr{};
    REQUIRE_FALSE(oReader.OpenContainer(oHdr, true, false));
    REQUIRE(oReader.GetError() == assets::EBinaryError::ChecksumMismatch);
  }

  // 3. Invalid Magic triggers InvalidMagic.
  {
    std::vector<uint8_t> vctBadMagic = vctValid;
    vctBadMagic[0] = 'X';
    assets::CBinaryReader oReader(vctBadMagic);
    assets::AssetBinaryHeader oHdr{};
    REQUIRE_FALSE(oReader.OpenContainer(oHdr, true, false));
    REQUIRE(oReader.GetError() == assets::EBinaryError::InvalidMagic);
  }

  // 4. Unsupported container version triggers UnsupportedContainerVersion.
  {
    std::vector<uint8_t> vctBadVer = vctValid;
    assets::AssetBinaryHeader oHdr{};
    std::memcpy(&oHdr, vctBadVer.data(), sizeof(oHdr));
    oHdr.m_uContainerVersion = 99u;
    std::memcpy(vctBadVer.data(), &oHdr, sizeof(oHdr));

    assets::CBinaryReader oReader(vctBadVer);
    assets::AssetBinaryHeader oOutHdr{};
    REQUIRE_FALSE(oReader.OpenContainer(oOutHdr, true, false));
    REQUIRE(oReader.GetError() == assets::EBinaryError::UnsupportedContainerVersion);
  }

  // 5. Truncated buffer triggers BufferTooSmall.
  {
    assets::CBinaryReader oReader(vctValid.data(), vctValid.size() - 1u);
    assets::AssetBinaryHeader oOutHdr{};
    REQUIRE_FALSE(oReader.OpenContainer(oOutHdr, true, false));
    REQUIRE(oReader.GetError() == assets::EBinaryError::BufferTooSmall);
  }

  // 6. Deliberately misaligned base pointer with _bRequireAlignedBasePointer=true triggers AlignmentFault.
  {
    std::vector<uint8_t> vctOffset(vctValid.size() + 1u, 0u);
    std::memcpy(vctOffset.data() + 1u, vctValid.data(), vctValid.size());
    assets::CBinaryReader oReader(vctOffset.data() + 1u, vctValid.size());
    assets::AssetBinaryHeader oOutHdr{};
    REQUIRE_FALSE(oReader.OpenContainer(oOutHdr, true, true));
    REQUIRE(oReader.GetError() == assets::EBinaryError::AlignmentFault);
  }
}

TEST_CASE("F8_01a: CAssetCodecRegistry custom asset, unknown chunk skipping and schema rejection", "[F8_01a][assets]")
{
  assets::CAssetCodecRegistry oWriterRegistry{};
  // Writer uses schema v2 and writes an extra unknown "FUTR" chunk.
  REQUIRE(oWriterRegistry.RegisterCodec(
      std::make_unique<CFakeQuestCodec>(1u, 2u, assets::EPlatformTag::Generic, true)));
  // Duplicate registration must be rejected.
  REQUIRE_FALSE(oWriterRegistry.RegisterCodec(
      std::make_unique<CFakeQuestCodec>(1u, 2u, assets::EPlatformTag::Generic, false)));
  REQUIRE(oWriterRegistry.RegisteredCodecCount() == 1u);
  REQUIRE(oWriterRegistry.FindCodecByExtension(".questb") != nullptr);
  REQUIRE(oWriterRegistry.FindCodecByExtension("QUESTB") != nullptr);

  SFakeGameQuestAsset oSrcAsset{};
  oSrcAsset.m_uQuestId = 42u;
  oSrcAsset.m_sTitle = "Retrieve the Binary Orb";
  oSrcAsset.m_v3Waypoint = core::math::Vec3(10.0f, 20.0f, -5.0f);
  oSrcAsset.m_vctRewards = {
      {1.0f, 0.0f, 0.0f, 100u},
      {0.0f, 1.0f, 0.0f, 200u},
  };
  oSrcAsset.m_uOptionalBonus = 777u;

  assets::CBinaryWriter oWriter{};
  assets::EBinaryError eErr = assets::EBinaryError::None;
  std::string sErr{};
  REQUIRE(oWriterRegistry.Encode(
      kFakeQuestBinaryType,
      oSrcAsset,
      oWriter,
      assets::EPlatformTag::Generic,
      0xABCD1234ull,
      &eErr,
      &sErr));
  REQUIRE(eErr == assets::EBinaryError::None);

  // Copy into aligned buffer for zero-copy decode.
  assets::CAlignedByteBuffer oAlignedBuf{};
  REQUIRE(oAlignedBuf.Resize(oWriter.Size(), 64u, false));
  std::memcpy(oAlignedBuf.Data(), oWriter.Data(), oWriter.Size());

  // Reader with compatible schema window [1..2] cleanly skips unknown "FUTR" chunk.
  {
    assets::CAssetCodecRegistry oReaderRegistry{};
    REQUIRE(oReaderRegistry.RegisterCodec(
        std::make_unique<CFakeQuestCodec>(1u, 2u, assets::EPlatformTag::Generic, false)));

    SFakeGameQuestAsset oDecoded{};
    assets::AssetBinaryHeader oOutHdr{};
    REQUIRE(oReaderRegistry.Decode(
        oAlignedBuf,
        kFakeQuestBinaryType,
        oDecoded,
        assets::EPlatformTag::PC_Vulkan,
        true,
        true,
        &oOutHdr,
        &eErr,
        &sErr));
    REQUIRE(eErr == assets::EBinaryError::None);
    REQUIRE(oOutHdr.m_uChunkCount == 4u); // META, FUTR, REWD, BONS
    REQUIRE(oDecoded.m_uQuestId == oSrcAsset.m_uQuestId);
    REQUIRE(oDecoded.m_sTitle == oSrcAsset.m_sTitle);
    REQUIRE(oDecoded.m_v3Waypoint.m_fZ == -5.0f);
    REQUIRE(oDecoded.m_vctRewards.size() == 2u);
    REQUIRE(oDecoded.m_vctRewards[1].m_uTag == 200u);
    REQUIRE(oDecoded.m_uOptionalBonus == 777u);
  }

  // Reader that only supports schema v1 rejects v2 cleanly with UnsupportedSchemaVersion.
  {
    assets::CAssetCodecRegistry oOlderRegistry{};
    REQUIRE(oOlderRegistry.RegisterCodec(
        std::make_unique<CFakeQuestCodec>(1u, 1u, assets::EPlatformTag::Generic, false)));

    SFakeGameQuestAsset oDecoded{};
    REQUIRE_FALSE(oOlderRegistry.Decode(
        oAlignedBuf,
        kFakeQuestBinaryType,
        oDecoded,
        assets::EPlatformTag::Generic,
        true,
        true,
        nullptr,
        &eErr,
        &sErr));
    REQUIRE(eErr == assets::EBinaryError::UnsupportedSchemaVersion);
  }

  // Reader that requires minimum schema v3 rejects v2 cleanly with UnsupportedSchemaVersion.
  {
    assets::CAssetCodecRegistry oNewerRegistry{};
    REQUIRE(oNewerRegistry.RegisterCodec(
        std::make_unique<CFakeQuestCodec>(3u, 4u, assets::EPlatformTag::Generic, false)));

    SFakeGameQuestAsset oDecoded{};
    REQUIRE_FALSE(oNewerRegistry.Decode(
        oAlignedBuf,
        kFakeQuestBinaryType,
        oDecoded,
        assets::EPlatformTag::Generic,
        true,
        true,
        nullptr,
        &eErr,
        &sErr));
    REQUIRE(eErr == assets::EBinaryError::UnsupportedSchemaVersion);
  }

  // Platform-specific asset encoded for iOS_Metal is rejected on PC_Vulkan with PlatformMismatch.
  {
    assets::CBinaryWriter oIosWriter{};
    REQUIRE(oWriterRegistry.Encode(
        kFakeQuestBinaryType,
        oSrcAsset,
        oIosWriter,
        assets::EPlatformTag::iOS_Metal));

    assets::CAlignedByteBuffer oIosBuf{};
    REQUIRE(oIosBuf.Resize(oIosWriter.Size(), 64u, false));
    std::memcpy(oIosBuf.Data(), oIosWriter.Data(), oIosWriter.Size());

    SFakeGameQuestAsset oDecoded{};
    REQUIRE_FALSE(oWriterRegistry.Decode(
        oIosBuf,
        kFakeQuestBinaryType,
        oDecoded,
        assets::EPlatformTag::PC_Vulkan,
        true,
        true,
        nullptr,
        &eErr,
        &sErr));
    REQUIRE(eErr == assets::EBinaryError::PlatformMismatch);
  }

  // ReadAssetContextAlignedBytes reads container from disk into 64-byte aligned buffer.
  {
    const std::filesystem::path oTempPath =
        std::filesystem::temp_directory_path() / "enginev4_f8_01a_test.questb";
    {
      std::ofstream oOut(oTempPath, std::ios::binary | std::ios::trunc);
      REQUIRE(oOut.is_open());
      oOut.write(
          reinterpret_cast<const char*>(oWriter.Data()),
          static_cast<std::streamsize>(oWriter.Size()));
    }

    const std::string sPathStr = oTempPath.string();
    assets::AssetLoadContext oCtx{};
    oCtx.m_sVirtualPath = "quests/test.questb";
    oCtx.m_sResolvedPath = sPathStr;
    oCtx.m_sExtension = ".questb";

    assets::CAlignedByteBuffer oDiskBuf{};
    std::string sReadErr{};
    REQUIRE(assets::ReadAssetContextAlignedBytes(oCtx, oDiskBuf, 64u, &sReadErr));
    REQUIRE(oDiskBuf.IsAlignedTo(64u));
    REQUIRE(oDiskBuf.Size() == oWriter.Size());

    SFakeGameQuestAsset oDiskDecoded{};
    REQUIRE(oWriterRegistry.Decode(oDiskBuf, kFakeQuestBinaryType, oDiskDecoded));
    REQUIRE(oDiskDecoded.m_uQuestId == 42u);

    std::error_code oEc{};
    std::filesystem::remove(oTempPath, oEc);
  }

  // Unregister cleans up codec and extension lookup.
  REQUIRE(oWriterRegistry.UnregisterCodec(kFakeQuestBinaryType, assets::EPlatformTag::Generic));
  REQUIRE(oWriterRegistry.RegisteredCodecCount() == 0u);
  REQUIRE(oWriterRegistry.FindCodecByExtension(".questb") == nullptr);
}
