#include "psy/ChannelStore.h"

#include <cstring>
#include <new>

namespace psy
{

namespace
{

inline constexpr std::string_view kPrefixSystem = "System.";
inline constexpr std::string_view kPrefixSet = "Set.";
inline constexpr std::string_view kPrefixParticle = "Particle.";
inline constexpr std::string_view kAliasRibbonId = "Particle.ribbonId";

[[nodiscard]] constexpr uint64_t HashNameFnv1a(std::string_view _svName) noexcept
{
  uint64_t uHash = 14695981039346656037ULL;
  for (char cCh : _svName)
  {
    uHash ^= static_cast<uint64_t>(static_cast<unsigned char>(cCh));
    uHash *= 1099511628211ULL;
  }
  return uHash;
}

void WriteSlotScalar(
    uint8_t* _pBuffer,
    const SActiveChannelSlot& _roSlot,
    uint32_t _uIndex,
    uint32_t _uBits) noexcept
{
  switch (_roSlot.m_eScalarType)
  {
    case EChannelScalarType::Float32:
    {
      float* pDst = reinterpret_cast<float*>(_pBuffer + _roSlot.m_uByteOffset);
      pDst[_uIndex] = detail::BitCast<float>(_uBits);
      break;
    }
    case EChannelScalarType::UInt32:
    {
      uint32_t* pDst = reinterpret_cast<uint32_t*>(_pBuffer + _roSlot.m_uByteOffset);
      pDst[_uIndex] = _uBits;
      break;
    }
    case EChannelScalarType::Int32:
    {
      int32_t* pDst = reinterpret_cast<int32_t*>(_pBuffer + _roSlot.m_uByteOffset);
      pDst[_uIndex] = detail::BitCast<int32_t>(_uBits);
      break;
    }
  }
}

void FillSlotSpan(
    uint8_t* _pBuffer,
    const SActiveChannelSlot& _roSlot,
    uint32_t _uOffset,
    uint32_t _uCount,
    uint32_t _uBits) noexcept
{
  switch (_roSlot.m_eScalarType)
  {
    case EChannelScalarType::Float32:
    {
      float* pDst = reinterpret_cast<float*>(_pBuffer + _roSlot.m_uByteOffset) + _uOffset;
      const float fValue = detail::BitCast<float>(_uBits);
      for (uint32_t uIdx = 0u; uIdx < _uCount; ++uIdx)
      {
        pDst[uIdx] = fValue;
      }
      break;
    }
    case EChannelScalarType::UInt32:
    {
      uint32_t* pDst = reinterpret_cast<uint32_t*>(_pBuffer + _roSlot.m_uByteOffset) + _uOffset;
      for (uint32_t uIdx = 0u; uIdx < _uCount; ++uIdx)
      {
        pDst[uIdx] = _uBits;
      }
      break;
    }
    case EChannelScalarType::Int32:
    {
      int32_t* pDst = reinterpret_cast<int32_t*>(_pBuffer + _roSlot.m_uByteOffset) + _uOffset;
      const int32_t iValue = detail::BitCast<int32_t>(_uBits);
      for (uint32_t uIdx = 0u; uIdx < _uCount; ++uIdx)
      {
        pDst[uIdx] = iValue;
      }
      break;
    }
  }
}

void CopySlotScalar(
    uint8_t* _pBuffer,
    const SActiveChannelSlot& _roSlot,
    uint32_t _uDstIndex,
    uint32_t _uSrcIndex) noexcept
{
  switch (_roSlot.m_eScalarType)
  {
    case EChannelScalarType::Float32:
    {
      float* pData = reinterpret_cast<float*>(_pBuffer + _roSlot.m_uByteOffset);
      pData[_uDstIndex] = pData[_uSrcIndex];
      break;
    }
    case EChannelScalarType::UInt32:
    {
      uint32_t* pData = reinterpret_cast<uint32_t*>(_pBuffer + _roSlot.m_uByteOffset);
      pData[_uDstIndex] = pData[_uSrcIndex];
      break;
    }
    case EChannelScalarType::Int32:
    {
      int32_t* pData = reinterpret_cast<int32_t*>(_pBuffer + _roSlot.m_uByteOffset);
      pData[_uDstIndex] = pData[_uSrcIndex];
      break;
    }
  }
}

} // namespace

// ============================================================================
// CChannelRegistry
// ============================================================================

CChannelRegistry::CChannelRegistry() noexcept
{
  ResetToBuiltIns();
}

void CChannelRegistry::ResetToBuiltIns() noexcept
{
  std::memset(m_aoDescriptors, 0, sizeof(m_aoDescriptors));
  for (uint32_t uIdx = 0u; uIdx < kMaxChannelIds; ++uIdx)
  {
    m_aoDescriptors[uIdx].m_uId = kInvalidChannelId;
  }
  m_uCount = 0u;

  const SChannelDefaultValue oZeroF = SChannelDefaultValue::FromFloat(0.0f);
  const SChannelDefaultValue oOneF = SChannelDefaultValue::FromFloat(1.0f);

  RegisterBuiltIn(EBuiltInChannel::ParticleId, "Particle.ParticleID", EAttributeNamespace::Particle,
                  EChannelScalarType::UInt32, SChannelDefaultValue::FromUInt(kInvalidParticleId));
  RegisterBuiltIn(EBuiltInChannel::RibbonId, "Particle.RibbonId", EAttributeNamespace::Particle,
                  EChannelScalarType::UInt32, SChannelDefaultValue::FromUInt(kDefaultRibbonId));
  RegisterBuiltIn(EBuiltInChannel::Flags, "Particle.Flags", EAttributeNamespace::Particle,
                  EChannelScalarType::UInt32, SChannelDefaultValue::FromUInt(kParticleFlagVisible));

  RegisterBuiltIn(EBuiltInChannel::Age, "Particle.Age", EAttributeNamespace::Particle,
                  EChannelScalarType::Float32, oZeroF);
  RegisterBuiltIn(EBuiltInChannel::Lifetime, "Particle.Lifetime", EAttributeNamespace::Particle,
                  EChannelScalarType::Float32, oOneF);

  RegisterBuiltIn(EBuiltInChannel::PosX, "Particle.PosX", EAttributeNamespace::Particle,
                  EChannelScalarType::Float32, oZeroF);
  RegisterBuiltIn(EBuiltInChannel::PosY, "Particle.PosY", EAttributeNamespace::Particle,
                  EChannelScalarType::Float32, oZeroF);
  RegisterBuiltIn(EBuiltInChannel::PosZ, "Particle.PosZ", EAttributeNamespace::Particle,
                  EChannelScalarType::Float32, oZeroF);

  RegisterBuiltIn(EBuiltInChannel::VelX, "Particle.VelX", EAttributeNamespace::Particle,
                  EChannelScalarType::Float32, oZeroF);
  RegisterBuiltIn(EBuiltInChannel::VelY, "Particle.VelY", EAttributeNamespace::Particle,
                  EChannelScalarType::Float32, oZeroF);
  RegisterBuiltIn(EBuiltInChannel::VelZ, "Particle.VelZ", EAttributeNamespace::Particle,
                  EChannelScalarType::Float32, oZeroF);

  RegisterBuiltIn(EBuiltInChannel::AccX, "Particle.AccX", EAttributeNamespace::Particle,
                  EChannelScalarType::Float32, oZeroF);
  RegisterBuiltIn(EBuiltInChannel::AccY, "Particle.AccY", EAttributeNamespace::Particle,
                  EChannelScalarType::Float32, oZeroF);
  RegisterBuiltIn(EBuiltInChannel::AccZ, "Particle.AccZ", EAttributeNamespace::Particle,
                  EChannelScalarType::Float32, oZeroF);

  RegisterBuiltIn(EBuiltInChannel::ColorR, "Particle.ColorR", EAttributeNamespace::Particle,
                  EChannelScalarType::Float32, oOneF);
  RegisterBuiltIn(EBuiltInChannel::ColorG, "Particle.ColorG", EAttributeNamespace::Particle,
                  EChannelScalarType::Float32, oOneF);
  RegisterBuiltIn(EBuiltInChannel::ColorB, "Particle.ColorB", EAttributeNamespace::Particle,
                  EChannelScalarType::Float32, oOneF);
  RegisterBuiltIn(EBuiltInChannel::ColorA, "Particle.ColorA", EAttributeNamespace::Particle,
                  EChannelScalarType::Float32, oOneF);

  RegisterBuiltIn(EBuiltInChannel::SizeX, "Particle.SizeX", EAttributeNamespace::Particle,
                  EChannelScalarType::Float32, oOneF);
  RegisterBuiltIn(EBuiltInChannel::SizeY, "Particle.SizeY", EAttributeNamespace::Particle,
                  EChannelScalarType::Float32, oOneF);
  RegisterBuiltIn(EBuiltInChannel::SizeZ, "Particle.SizeZ", EAttributeNamespace::Particle,
                  EChannelScalarType::Float32, oOneF);

  RegisterBuiltIn(EBuiltInChannel::RotX, "Particle.RotX", EAttributeNamespace::Particle,
                  EChannelScalarType::Float32, oZeroF);
  RegisterBuiltIn(EBuiltInChannel::RotY, "Particle.RotY", EAttributeNamespace::Particle,
                  EChannelScalarType::Float32, oZeroF);
  RegisterBuiltIn(EBuiltInChannel::RotZ, "Particle.RotZ", EAttributeNamespace::Particle,
                  EChannelScalarType::Float32, oZeroF);
  RegisterBuiltIn(EBuiltInChannel::RotW, "Particle.RotW", EAttributeNamespace::Particle,
                  EChannelScalarType::Float32, oOneF);

  RegisterBuiltIn(EBuiltInChannel::Roll, "Particle.Roll", EAttributeNamespace::Particle,
                  EChannelScalarType::Float32, oZeroF);
  RegisterBuiltIn(EBuiltInChannel::AngVelX, "Particle.AngVelX", EAttributeNamespace::Particle,
                  EChannelScalarType::Float32, oZeroF);
  RegisterBuiltIn(EBuiltInChannel::AngVelY, "Particle.AngVelY", EAttributeNamespace::Particle,
                  EChannelScalarType::Float32, oZeroF);
  RegisterBuiltIn(EBuiltInChannel::AngVelZ, "Particle.AngVelZ", EAttributeNamespace::Particle,
                  EChannelScalarType::Float32, oZeroF);

  RegisterBuiltIn(EBuiltInChannel::SubUvFrame, "Particle.SubUvFrame", EAttributeNamespace::Particle,
                  EChannelScalarType::Float32, oZeroF);

  RegisterBuiltIn(EBuiltInChannel::SetAge, "Set.Age", EAttributeNamespace::Set,
                  EChannelScalarType::Float32, oZeroF);
  RegisterBuiltIn(EBuiltInChannel::SetDuration, "Set.Duration", EAttributeNamespace::Set,
                  EChannelScalarType::Float32, oZeroF);
  RegisterBuiltIn(EBuiltInChannel::SetSpawnRateScale, "Set.SpawnRateScale", EAttributeNamespace::Set,
                  EChannelScalarType::Float32, oOneF);

  RegisterBuiltIn(EBuiltInChannel::SystemAge, "System.Age", EAttributeNamespace::System,
                  EChannelScalarType::Float32, oZeroF);
  RegisterBuiltIn(EBuiltInChannel::SystemDuration, "System.Duration", EAttributeNamespace::System,
                  EChannelScalarType::Float32, oZeroF);
  RegisterBuiltIn(EBuiltInChannel::SystemDeltaTime, "System.DeltaTime", EAttributeNamespace::System,
                  EChannelScalarType::Float32, oZeroF);

  m_uCount = static_cast<uint32_t>(EBuiltInChannel::Count);
}

const CChannelRegistry& CChannelRegistry::GetDefault() noexcept
{
  static const CChannelRegistry s_oDefaultRegistry{};
  return s_oDefaultRegistry;
}

bool CChannelRegistry::ParseAttributeName(
    std::string_view _svFullName,
    EAttributeNamespace& _reOutNamespace,
    std::string_view* _pOutShortName) noexcept
{
  auto fnCheckPrefix = [&](std::string_view _svPrefix, EAttributeNamespace _eNs) noexcept -> bool
  {
    if (_svFullName.size() > _svPrefix.size() &&
        _svFullName.substr(0u, _svPrefix.size()) == _svPrefix)
    {
      _reOutNamespace = _eNs;
      if (_pOutShortName != nullptr)
      {
        *_pOutShortName = _svFullName.substr(_svPrefix.size());
      }
      return true;
    }
    return false;
  };

  if (fnCheckPrefix(kPrefixParticle, EAttributeNamespace::Particle))
  {
    return true;
  }
  if (fnCheckPrefix(kPrefixSet, EAttributeNamespace::Set))
  {
    return true;
  }
  if (fnCheckPrefix(kPrefixSystem, EAttributeNamespace::System))
  {
    return true;
  }
  return false;
}

ChannelId CChannelRegistry::RegisterChannel(
    std::string_view _svFullName,
    EChannelScalarType _eType,
    SChannelDefaultValue _oDefault) noexcept
{
  if (_svFullName == kAliasRibbonId)
  {
    const ChannelId uRibbonId = ToChannelId(EBuiltInChannel::RibbonId);
    return (m_aoDescriptors[uRibbonId].m_eScalarType == _eType) ? uRibbonId : kInvalidChannelId;
  }

  EAttributeNamespace eNamespace = EAttributeNamespace::Particle;
  if (!ParseAttributeName(_svFullName, eNamespace))
  {
    return kInvalidChannelId;
  }

  if (_svFullName.size() >= kMaxChannelNameCapacity)
  {
    return kInvalidChannelId;
  }

  const ChannelId uExisting = FindChannel(_svFullName);
  if (uExisting != kInvalidChannelId)
  {
    return (m_aoDescriptors[uExisting].m_eScalarType == _eType) ? uExisting : kInvalidChannelId;
  }

  if (m_uCount >= kMaxChannelIds)
  {
    return kInvalidChannelId;
  }

  const ChannelId uNewId = static_cast<ChannelId>(m_uCount);
  SChannelDescriptor& roDesc = m_aoDescriptors[uNewId];
  std::memset(&roDesc, 0, sizeof(roDesc));
  roDesc.m_uNameHash = HashNameFnv1a(_svFullName);
  roDesc.m_uDefaultBits = _oDefault.m_uBits;
  roDesc.m_uId = uNewId;
  roDesc.m_eNamespace = eNamespace;
  roDesc.m_eScalarType = _eType;
  std::memcpy(roDesc.m_acName, _svFullName.data(), _svFullName.size());
  roDesc.m_acName[_svFullName.size()] = '\0';

  ++m_uCount;
  return uNewId;
}

ChannelId CChannelRegistry::FindChannel(std::string_view _svFullName) const noexcept
{
  if (_svFullName.empty())
  {
    return kInvalidChannelId;
  }

  if (_svFullName == kAliasRibbonId)
  {
    return ToChannelId(EBuiltInChannel::RibbonId);
  }

  const uint64_t uTargetHash = HashNameFnv1a(_svFullName);
  for (uint32_t uIdx = 0u; uIdx < m_uCount; ++uIdx)
  {
    const SChannelDescriptor& roDesc = m_aoDescriptors[uIdx];
    if (roDesc.m_uNameHash == uTargetHash && std::string_view(roDesc.m_acName) == _svFullName)
    {
      return roDesc.m_uId;
    }
  }

  return kInvalidChannelId;
}

bool CChannelRegistry::ResolveVectorGroup(
    std::string_view _svVectorName,
    SVectorChannelGroup& _roOutGroup) const noexcept
{
  _roOutGroup = SVectorChannelGroup{};

  EAttributeNamespace eNamespace = EAttributeNamespace::Particle;
  if (!ParseAttributeName(_svVectorName, eNamespace))
  {
    return false;
  }

  if (_svVectorName.size() + 1u >= kMaxChannelNameCapacity)
  {
    return false;
  }

  static constexpr char kSuffixSets[2][4] = {
    {'X', 'Y', 'Z', 'W'},
    {'R', 'G', 'B', 'A'}
  };

  char acNameBuf[kMaxChannelNameCapacity]{};
  std::memcpy(acNameBuf, _svVectorName.data(), _svVectorName.size());
  acNameBuf[_svVectorName.size() + 1u] = '\0';

  for (uint32_t uSet = 0u; uSet < 2u; ++uSet)
  {
    uint8_t uComponentCount = 0u;
    EChannelScalarType eScalarType = EChannelScalarType::Float32;

    for (uint8_t uComp = 0u; uComp < 4u; ++uComp)
    {
      acNameBuf[_svVectorName.size()] = kSuffixSets[uSet][uComp];
      const std::string_view svCandidate(acNameBuf, _svVectorName.size() + 1u);
      const ChannelId uId = FindChannel(svCandidate);
      if (uId == kInvalidChannelId)
      {
        break;
      }

      const SChannelDescriptor* pDesc = GetDescriptor(uId);
      if (pDesc == nullptr || pDesc->m_eNamespace != eNamespace)
      {
        break;
      }

      if (uComp == 0u)
      {
        eScalarType = pDesc->m_eScalarType;
      }
      else if (pDesc->m_eScalarType != eScalarType)
      {
        break;
      }

      _roOutGroup.m_auChannels[uComp] = uId;
      ++uComponentCount;
    }

    if (uComponentCount > 0u)
    {
      _roOutGroup.m_uComponentCount = uComponentCount;
      _roOutGroup.m_eNamespace = eNamespace;
      _roOutGroup.m_eScalarType = eScalarType;
      return true;
    }
  }

  return false;
}

const SChannelDescriptor* CChannelRegistry::GetDescriptor(ChannelId _uId) const noexcept
{
  if (_uId >= m_uCount)
  {
    return nullptr;
  }
  return &m_aoDescriptors[_uId];
}

bool CChannelRegistry::IsValidChannel(ChannelId _uId) const noexcept
{
  return _uId < m_uCount;
}

void CChannelRegistry::RegisterBuiltIn(
    EBuiltInChannel _eBuiltIn,
    std::string_view _svCanonicalName,
    EAttributeNamespace _eNamespace,
    EChannelScalarType _eType,
    SChannelDefaultValue _oDefault) noexcept
{
  const ChannelId uId = ToChannelId(_eBuiltIn);
  SChannelDescriptor& roDesc = m_aoDescriptors[uId];
  std::memset(&roDesc, 0, sizeof(roDesc));
  roDesc.m_uNameHash = HashNameFnv1a(_svCanonicalName);
  roDesc.m_uDefaultBits = _oDefault.m_uBits;
  roDesc.m_uId = uId;
  roDesc.m_eNamespace = _eNamespace;
  roDesc.m_eScalarType = _eType;

  const size_t uCopyLen = (_svCanonicalName.size() < kMaxChannelNameCapacity - 1u)
                              ? _svCanonicalName.size()
                              : (kMaxChannelNameCapacity - 1u);
  std::memcpy(roDesc.m_acName, _svCanonicalName.data(), uCopyLen);
  roDesc.m_acName[uCopyLen] = '\0';
}

// ============================================================================
// CChannelStore
// ============================================================================

CChannelStore::CChannelStore() noexcept
{
  ResetMetadata();
}

CChannelStore::~CChannelStore() noexcept
{
  Shutdown();
}

CChannelStore::CChannelStore(CChannelStore&& _roOther) noexcept
  : m_pBuffer(_roOther.m_pBuffer),
    m_uTotalBytes(_roOther.m_uTotalBytes),
    m_uParticleStrideBytes(_roOther.m_uParticleStrideBytes),
    m_uParticleCapacity(_roOther.m_uParticleCapacity),
    m_uActiveSlotCount(_roOther.m_uActiveSlotCount),
    m_uParticleSlotCount(_roOther.m_uParticleSlotCount),
    m_bInitialized(_roOther.m_bInitialized)
{
  std::memcpy(m_auIdToByteOffset, _roOther.m_auIdToByteOffset, sizeof(m_auIdToByteOffset));
  std::memcpy(m_auIdToSlotIndex, _roOther.m_auIdToSlotIndex, sizeof(m_auIdToSlotIndex));
  std::memcpy(m_aeIdToScalarType, _roOther.m_aeIdToScalarType, sizeof(m_aeIdToScalarType));
  std::memcpy(m_aoActiveSlots, _roOther.m_aoActiveSlots, sizeof(m_aoActiveSlots));

  _roOther.m_pBuffer = nullptr;
  _roOther.ResetMetadata();
}

CChannelStore& CChannelStore::operator=(CChannelStore&& _roOther) noexcept
{
  if (this != &_roOther)
  {
    Shutdown();

    m_pBuffer = _roOther.m_pBuffer;
    m_uTotalBytes = _roOther.m_uTotalBytes;
    m_uParticleStrideBytes = _roOther.m_uParticleStrideBytes;
    m_uParticleCapacity = _roOther.m_uParticleCapacity;
    m_uActiveSlotCount = _roOther.m_uActiveSlotCount;
    m_uParticleSlotCount = _roOther.m_uParticleSlotCount;
    m_bInitialized = _roOther.m_bInitialized;

    std::memcpy(m_auIdToByteOffset, _roOther.m_auIdToByteOffset, sizeof(m_auIdToByteOffset));
    std::memcpy(m_auIdToSlotIndex, _roOther.m_auIdToSlotIndex, sizeof(m_auIdToSlotIndex));
    std::memcpy(m_aeIdToScalarType, _roOther.m_aeIdToScalarType, sizeof(m_aeIdToScalarType));
    std::memcpy(m_aoActiveSlots, _roOther.m_aoActiveSlots, sizeof(m_aoActiveSlots));

    _roOther.m_pBuffer = nullptr;
    _roOther.ResetMetadata();
  }
  return *this;
}

bool CChannelStore::Initialize(
    uint32_t _uMaxParticles,
    const ChannelId* _puChannelIds,
    uint32_t _uChannelCount,
    const CChannelRegistry& _roRegistry) noexcept
{
  Shutdown();

  if (_uChannelCount > 0u && _puChannelIds == nullptr)
  {
    return false;
  }

  bool abSeen[kMaxChannelIds]{};
  ChannelId auParticleIds[kMaxActiveChannelsPerStore]{};
  ChannelId auUniformIds[kMaxActiveChannelsPerStore]{};
  uint32_t uParticleCount = 0u;
  uint32_t uUniformCount = 0u;

  for (uint32_t uIdx = 0u; uIdx < _uChannelCount; ++uIdx)
  {
    const ChannelId uId = _puChannelIds[uIdx];
    const SChannelDescriptor* pDesc = _roRegistry.GetDescriptor(uId);
    if (pDesc == nullptr)
    {
      return false;
    }

    if (abSeen[uId])
    {
      continue;
    }

    if ((uParticleCount + uUniformCount) >= kMaxActiveChannelsPerStore)
    {
      return false;
    }

    abSeen[uId] = true;
    if (pDesc->m_eNamespace == EAttributeNamespace::Particle)
    {
      auParticleIds[uParticleCount++] = uId;
    }
    else
    {
      auUniformIds[uUniformCount++] = uId;
    }
  }

  const size_t uRawParticleBytes = static_cast<size_t>(_uMaxParticles) * sizeof(uint32_t);
  const size_t uAlignedParticleBytes = AlignUp64(uRawParticleBytes);
  const size_t uParticleStride =
      (uAlignedParticleBytes > kPsyChannelAlignment) ? uAlignedParticleBytes : kPsyChannelAlignment;
  const size_t uUniformStride = kPsyChannelAlignment;

  const size_t uTotalBytes =
      static_cast<size_t>(uParticleCount) * uParticleStride +
      static_cast<size_t>(uUniformCount) * uUniformStride;

  uint8_t* pBuffer = nullptr;
  if (uTotalBytes > 0u)
  {
    pBuffer = static_cast<uint8_t*>(
        ::operator new(uTotalBytes, std::align_val_t{kPsyChannelAlignment}, std::nothrow));
    if (pBuffer == nullptr)
    {
      return false;
    }
    std::memset(pBuffer, 0, uTotalBytes);
  }

  m_pBuffer = pBuffer;
  m_uTotalBytes = uTotalBytes;
  m_uParticleStrideBytes = uParticleStride;
  m_uParticleCapacity = _uMaxParticles;
  m_uParticleSlotCount = uParticleCount;
  m_uActiveSlotCount = uParticleCount + uUniformCount;
  m_bInitialized = true;

  size_t uByteOffset = 0u;
  for (uint32_t uIdx = 0u; uIdx < uParticleCount; ++uIdx)
  {
    const ChannelId uId = auParticleIds[uIdx];
    const SChannelDescriptor* pDesc = _roRegistry.GetDescriptor(uId);

    SActiveChannelSlot& roSlot = m_aoActiveSlots[uIdx];
    roSlot.m_uByteOffset = uByteOffset;
    roSlot.m_uStrideBytes = uParticleStride;
    roSlot.m_uElementCapacity = _uMaxParticles;
    roSlot.m_uDefaultBits = pDesc->m_uDefaultBits;
    roSlot.m_uId = uId;
    roSlot.m_eNamespace = pDesc->m_eNamespace;
    roSlot.m_eScalarType = pDesc->m_eScalarType;
    roSlot.m_uReserved = 0u;

    m_auIdToByteOffset[uId] = uByteOffset;
    m_auIdToSlotIndex[uId] = static_cast<uint16_t>(uIdx);
    m_aeIdToScalarType[uId] = pDesc->m_eScalarType;

    uByteOffset += uParticleStride;
  }

  for (uint32_t uIdx = 0u; uIdx < uUniformCount; ++uIdx)
  {
    const ChannelId uId = auUniformIds[uIdx];
    const SChannelDescriptor* pDesc = _roRegistry.GetDescriptor(uId);
    const uint32_t uSlotIdx = uParticleCount + uIdx;

    SActiveChannelSlot& roSlot = m_aoActiveSlots[uSlotIdx];
    roSlot.m_uByteOffset = uByteOffset;
    roSlot.m_uStrideBytes = uUniformStride;
    roSlot.m_uElementCapacity = 1u;
    roSlot.m_uDefaultBits = pDesc->m_uDefaultBits;
    roSlot.m_uId = uId;
    roSlot.m_eNamespace = pDesc->m_eNamespace;
    roSlot.m_eScalarType = pDesc->m_eScalarType;
    roSlot.m_uReserved = 0u;

    m_auIdToByteOffset[uId] = uByteOffset;
    m_auIdToSlotIndex[uId] = static_cast<uint16_t>(uSlotIdx);
    m_aeIdToScalarType[uId] = pDesc->m_eScalarType;

    uByteOffset += uUniformStride;
  }

  ResetUniformsToDefaults();
  return true;
}

void CChannelStore::Shutdown() noexcept
{
  if (m_pBuffer != nullptr)
  {
    ::operator delete(m_pBuffer, std::align_val_t{kPsyChannelAlignment});
    m_pBuffer = nullptr;
  }
  ResetMetadata();
}

bool CChannelStore::HasChannel(ChannelId _uId) const noexcept
{
  return m_bInitialized && (_uId < kMaxChannelIds) && (m_auIdToByteOffset[_uId] != kUnallocatedOffset);
}

size_t CChannelStore::GetChannelByteOffset(ChannelId _uId) const noexcept
{
  if (!HasChannel(_uId))
  {
    return kUnallocatedOffset;
  }
  return m_auIdToByteOffset[_uId];
}

float* CChannelStore::GetFloat(ChannelId _uId) noexcept
{
  if (!HasChannel(_uId) || m_pBuffer == nullptr ||
      m_aeIdToScalarType[_uId] != EChannelScalarType::Float32)
  {
    return nullptr;
  }
  return reinterpret_cast<float*>(m_pBuffer + m_auIdToByteOffset[_uId]);
}

const float* CChannelStore::GetFloat(ChannelId _uId) const noexcept
{
  if (!HasChannel(_uId) || m_pBuffer == nullptr ||
      m_aeIdToScalarType[_uId] != EChannelScalarType::Float32)
  {
    return nullptr;
  }
  return reinterpret_cast<const float*>(m_pBuffer + m_auIdToByteOffset[_uId]);
}

uint32_t* CChannelStore::GetUInt(ChannelId _uId) noexcept
{
  if (!HasChannel(_uId) || m_pBuffer == nullptr ||
      m_aeIdToScalarType[_uId] != EChannelScalarType::UInt32)
  {
    return nullptr;
  }
  return reinterpret_cast<uint32_t*>(m_pBuffer + m_auIdToByteOffset[_uId]);
}

const uint32_t* CChannelStore::GetUInt(ChannelId _uId) const noexcept
{
  if (!HasChannel(_uId) || m_pBuffer == nullptr ||
      m_aeIdToScalarType[_uId] != EChannelScalarType::UInt32)
  {
    return nullptr;
  }
  return reinterpret_cast<const uint32_t*>(m_pBuffer + m_auIdToByteOffset[_uId]);
}

int32_t* CChannelStore::GetInt(ChannelId _uId) noexcept
{
  if (!HasChannel(_uId) || m_pBuffer == nullptr ||
      m_aeIdToScalarType[_uId] != EChannelScalarType::Int32)
  {
    return nullptr;
  }
  return reinterpret_cast<int32_t*>(m_pBuffer + m_auIdToByteOffset[_uId]);
}

const int32_t* CChannelStore::GetInt(ChannelId _uId) const noexcept
{
  if (!HasChannel(_uId) || m_pBuffer == nullptr ||
      m_aeIdToScalarType[_uId] != EChannelScalarType::Int32)
  {
    return nullptr;
  }
  return reinterpret_cast<const int32_t*>(m_pBuffer + m_auIdToByteOffset[_uId]);
}

bool CChannelStore::SetUniformFloat(ChannelId _uId, float _fValue) noexcept
{
  if (!HasChannel(_uId))
  {
    return false;
  }
  const SActiveChannelSlot& roSlot = m_aoActiveSlots[m_auIdToSlotIndex[_uId]];
  if (roSlot.m_eNamespace == EAttributeNamespace::Particle)
  {
    return false;
  }
  float* pPtr = GetFloat(_uId);
  if (pPtr == nullptr)
  {
    return false;
  }
  *pPtr = _fValue;
  return true;
}

float CChannelStore::GetUniformFloat(ChannelId _uId, float _fFallback) const noexcept
{
  if (!HasChannel(_uId))
  {
    return _fFallback;
  }
  const SActiveChannelSlot& roSlot = m_aoActiveSlots[m_auIdToSlotIndex[_uId]];
  if (roSlot.m_eNamespace == EAttributeNamespace::Particle)
  {
    return _fFallback;
  }
  const float* pPtr = GetFloat(_uId);
  return (pPtr != nullptr) ? *pPtr : _fFallback;
}

bool CChannelStore::SetUniformUInt(ChannelId _uId, uint32_t _uValue) noexcept
{
  if (!HasChannel(_uId))
  {
    return false;
  }
  const SActiveChannelSlot& roSlot = m_aoActiveSlots[m_auIdToSlotIndex[_uId]];
  if (roSlot.m_eNamespace == EAttributeNamespace::Particle)
  {
    return false;
  }
  uint32_t* pPtr = GetUInt(_uId);
  if (pPtr == nullptr)
  {
    return false;
  }
  *pPtr = _uValue;
  return true;
}

uint32_t CChannelStore::GetUniformUInt(ChannelId _uId, uint32_t _uFallback) const noexcept
{
  if (!HasChannel(_uId))
  {
    return _uFallback;
  }
  const SActiveChannelSlot& roSlot = m_aoActiveSlots[m_auIdToSlotIndex[_uId]];
  if (roSlot.m_eNamespace == EAttributeNamespace::Particle)
  {
    return _uFallback;
  }
  const uint32_t* pPtr = GetUInt(_uId);
  return (pPtr != nullptr) ? *pPtr : _uFallback;
}

void CChannelStore::ResetParticleToDefaults(uint32_t _uIndex) noexcept
{
  if (!m_bInitialized || m_pBuffer == nullptr || _uIndex >= m_uParticleCapacity)
  {
    return;
  }

  for (uint32_t uSlot = 0u; uSlot < m_uParticleSlotCount; ++uSlot)
  {
    const SActiveChannelSlot& roSlot = m_aoActiveSlots[uSlot];
    WriteSlotScalar(m_pBuffer, roSlot, _uIndex, roSlot.m_uDefaultBits);
  }
}

void CChannelStore::ResetParticleSpanToDefaults(uint32_t _uOffset, uint32_t _uCount) noexcept
{
  if (!m_bInitialized || m_pBuffer == nullptr || _uCount == 0u || _uOffset >= m_uParticleCapacity)
  {
    return;
  }

  const uint32_t uMaxCount = m_uParticleCapacity - _uOffset;
  const uint32_t uClamped = (_uCount <= uMaxCount) ? _uCount : uMaxCount;

  for (uint32_t uSlot = 0u; uSlot < m_uParticleSlotCount; ++uSlot)
  {
    const SActiveChannelSlot& roSlot = m_aoActiveSlots[uSlot];
    FillSlotSpan(m_pBuffer, roSlot, _uOffset, uClamped, roSlot.m_uDefaultBits);
  }
}

void CChannelStore::ResetUniformsToDefaults() noexcept
{
  if (!m_bInitialized || m_pBuffer == nullptr)
  {
    return;
  }

  for (uint32_t uSlot = m_uParticleSlotCount; uSlot < m_uActiveSlotCount; ++uSlot)
  {
    const SActiveChannelSlot& roSlot = m_aoActiveSlots[uSlot];
    WriteSlotScalar(m_pBuffer, roSlot, 0u, roSlot.m_uDefaultBits);
  }
}

void CChannelStore::CopyParticle(uint32_t _uDstIndex, uint32_t _uSrcIndex) noexcept
{
  if (!m_bInitialized || m_pBuffer == nullptr || _uDstIndex == _uSrcIndex ||
      _uDstIndex >= m_uParticleCapacity || _uSrcIndex >= m_uParticleCapacity)
  {
    return;
  }

  for (uint32_t uSlot = 0u; uSlot < m_uParticleSlotCount; ++uSlot)
  {
    CopySlotScalar(m_pBuffer, m_aoActiveSlots[uSlot], _uDstIndex, _uSrcIndex);
  }
}

void CChannelStore::ResetMetadata() noexcept
{
  m_pBuffer = nullptr;
  m_uTotalBytes = 0u;
  m_uParticleStrideBytes = 0u;
  m_uParticleCapacity = 0u;
  m_uActiveSlotCount = 0u;
  m_uParticleSlotCount = 0u;
  m_bInitialized = false;

  for (uint32_t uIdx = 0u; uIdx < kMaxChannelIds; ++uIdx)
  {
    m_auIdToByteOffset[uIdx] = kUnallocatedOffset;
    m_auIdToSlotIndex[uIdx] = kInvalidChannelId;
    m_aeIdToScalarType[uIdx] = EChannelScalarType::Float32;
  }

  std::memset(m_aoActiveSlots, 0, sizeof(m_aoActiveSlots));
}

} // namespace psy
