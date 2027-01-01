#include "cooker/CookerTypes.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <limits>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace cooker
{
namespace
{

constexpr uint32_t kVertexCacheSize = 32u;

[[nodiscard]] std::string ToLowerAscii(std::string_view _svText)
{
  std::string sResult;
  sResult.reserve(_svText.size());
  for (char cCh : _svText)
  {
    sResult.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(cCh))));
  }
  return sResult;
}

void AppendUniqueTargetId(std::vector<std::string>& _rvctTargets, std::string_view _svRawTarget)
{
  const std::string sNormalized = ToLowerAscii(_svRawTarget);
  if (sNormalized.empty())
  {
    return;
  }

  if (sNormalized == "all")
  {
    AppendUniqueTargetId(_rvctTargets, kTargetIdPcVulkan);
    AppendUniqueTargetId(_rvctTargets, kTargetIdAndroidVulkan);
    AppendUniqueTargetId(_rvctTargets, kTargetIdQuestVulkan);
    AppendUniqueTargetId(_rvctTargets, kTargetIdIosMetal);
    return;
  }

  if (std::find(_rvctTargets.begin(), _rvctTargets.end(), sNormalized) == _rvctTargets.end())
  {
    _rvctTargets.push_back(sNormalized);
  }
}

void AppendCommaSeparatedTargets(std::vector<std::string>& _rvctTargets, std::string_view _svArg)
{
  size_t uStart = 0u;
  while (uStart <= _svArg.size())
  {
    const size_t uComma = _svArg.find(',', uStart);
    const std::string_view svToken = (uComma == std::string_view::npos)
        ? _svArg.substr(uStart)
        : _svArg.substr(uStart, uComma - uStart);
    AppendUniqueTargetId(_rvctTargets, svToken);
    if (uComma == std::string_view::npos)
    {
      break;
    }
    uStart = uComma + 1u;
  }
}

[[nodiscard]] bool TryParseU32(std::string_view _svText, uint32_t& _ruOutValue) noexcept
{
  if (_svText.empty())
  {
    return false;
  }

  uint64_t uAccum = 0ull;
  for (char cCh : _svText)
  {
    if (cCh < '0' || cCh > '9')
    {
      return false;
    }
    uAccum = uAccum * 10ull + static_cast<uint64_t>(cCh - '0');
    if (uAccum > static_cast<uint64_t>(std::numeric_limits<uint32_t>::max()))
    {
      return false;
    }
  }

  _ruOutValue = static_cast<uint32_t>(uAccum);
  return true;
}

// Simulates a 32-entry LRU post-transform vertex cache and returns Average Cache Miss Ratio (ACMR).
[[nodiscard]] float ComputeMeshAcmr(const assets::MeshAsset& _roMesh) noexcept
{
  const uint32_t uTotalIndices = static_cast<uint32_t>(_roMesh.m_vctIndices.size());
  const uint32_t uVertexCount = static_cast<uint32_t>(_roMesh.m_vctVertices.size());
  if (uTotalIndices < 3u || uVertexCount == 0u)
  {
    return 0.0f;
  }

  auto fnSimulateRange = [&](uint32_t _uFirstIndex, uint32_t _uIndexCount, uint32_t _uBaseVertex, uint64_t& _ruMisses, uint64_t& _ruTris)
  {
    std::array<uint32_t, kVertexCacheSize> auCache{};
    auCache.fill(std::numeric_limits<uint32_t>::max());
    uint32_t uCacheCount = 0u;

    const uint32_t uTriCount = _uIndexCount / 3u;
    for (uint32_t uTri = 0u; uTri < uTriCount; ++uTri)
    {
      const uint32_t uBase = _uFirstIndex + uTri * 3u;
      if (uBase + 2u >= uTotalIndices)
      {
        break;
      }
      ++_ruTris;

      for (uint32_t uCorner = 0u; uCorner < 3u; ++uCorner)
      {
        const uint32_t uVert = _roMesh.m_vctIndices[uBase + uCorner] + _uBaseVertex;
        uint32_t uFoundPos = kVertexCacheSize;
        for (uint32_t uPos = 0u; uPos < uCacheCount; ++uPos)
        {
          if (auCache[uPos] == uVert)
          {
            uFoundPos = uPos;
            break;
          }
        }

        if (uFoundPos == kVertexCacheSize)
        {
          ++_ruMisses;
          const uint32_t uMoveEnd = (uCacheCount < kVertexCacheSize) ? uCacheCount : (kVertexCacheSize - 1u);
          for (uint32_t uPos = uMoveEnd; uPos > 0u; --uPos)
          {
            auCache[uPos] = auCache[uPos - 1u];
          }
          auCache[0] = uVert;
          if (uCacheCount < kVertexCacheSize)
          {
            ++uCacheCount;
          }
        }
        else if (uFoundPos > 0u)
        {
          for (uint32_t uPos = uFoundPos; uPos > 0u; --uPos)
          {
            auCache[uPos] = auCache[uPos - 1u];
          }
          auCache[0] = uVert;
        }
      }
    }
  };

  uint64_t uTotalMisses = 0ull;
  uint64_t uTotalTris = 0ull;

  if (_roMesh.m_vctSubmeshes.empty())
  {
    fnSimulateRange(0u, uTotalIndices, 0u, uTotalMisses, uTotalTris);
  }
  else
  {
    for (const assets::MeshSubmesh& roSub : _roMesh.m_vctSubmeshes)
    {
      if (roSub.m_uFirstIndex >= uTotalIndices || roSub.m_uIndexCount < 3u)
      {
        continue;
      }
      const uint32_t uClampedCount = std::min(roSub.m_uIndexCount, uTotalIndices - roSub.m_uFirstIndex);
      fnSimulateRange(roSub.m_uFirstIndex, uClampedCount, roSub.m_uBaseVertex, uTotalMisses, uTotalTris);
    }
  }

  if (uTotalTris == 0ull)
  {
    return 0.0f;
  }
  return static_cast<float>(static_cast<double>(uTotalMisses) / static_cast<double>(uTotalTris));
}

// Forsyth-style vertex score model (Tom Forsyth, "Linear-Speed Vertex Cache Optimisation").
[[nodiscard]] float ComputeForsythVertexScore(int32_t _iCachePos, uint32_t _uRemainingValence) noexcept
{
  constexpr float kCacheDecayPower = 1.5f;
  constexpr float kLastTriScore = 0.75f;
  constexpr float kValenceBoostScale = 2.0f;
  constexpr float kValenceBoostPower = 0.5f;

  if (_uRemainingValence == 0u)
  {
    return -1.0f;
  }

  float fScore = 0.0f;
  if (_iCachePos >= 0)
  {
    if (_iCachePos < 3)
    {
      fScore = kLastTriScore;
    }
    else
    {
      const float fScaler = 1.0f / static_cast<float>(kVertexCacheSize - 3u);
      const float fNormPos = 1.0f - static_cast<float>(_iCachePos - 3) * fScaler;
      fScore = std::pow(std::max(0.0f, fNormPos), kCacheDecayPower);
    }
  }

  const float fValenceBoost = std::pow(static_cast<float>(_uRemainingValence), -kValenceBoostPower);
  fScore += kValenceBoostScale * fValenceBoost;
  return fScore;
}

void OptimizeSubmeshIndicesForsyth(
    uint32_t* _pIndices,
    uint32_t _uIndexCount,
    uint32_t _uVertexCount)
{
  const uint32_t uTriCount = _uIndexCount / 3u;
  if (uTriCount <= 1u || _uVertexCount == 0u)
  {
    return;
  }

  // Validate indices are within range before building adjacency.
  for (uint32_t uIdx = 0u; uIdx < uTriCount * 3u; ++uIdx)
  {
    if (_pIndices[uIdx] >= _uVertexCount)
    {
      return;
    }
  }

  std::vector<uint32_t> vctValence(_uVertexCount, 0u);
  for (uint32_t uIdx = 0u; uIdx < uTriCount * 3u; ++uIdx)
  {
    ++vctValence[_pIndices[uIdx]];
  }

  // CSR adjacency: vertex -> list of incident triangles.
  std::vector<uint32_t> vctAdjOffsets(_uVertexCount + 1u, 0u);
  for (uint32_t uVert = 0u; uVert < _uVertexCount; ++uVert)
  {
    vctAdjOffsets[uVert + 1u] = vctAdjOffsets[uVert] + vctValence[uVert];
  }

  std::vector<uint32_t> vctAdjTris(vctAdjOffsets[_uVertexCount], 0u);
  std::vector<uint32_t> vctAdjCursor = vctAdjOffsets;
  for (uint32_t uTri = 0u; uTri < uTriCount; ++uTri)
  {
    for (uint32_t uCorner = 0u; uCorner < 3u; ++uCorner)
    {
      const uint32_t uVert = _pIndices[uTri * 3u + uCorner];
      vctAdjTris[vctAdjCursor[uVert]++] = uTri;
    }
  }

  std::vector<int32_t> vctCachePos(_uVertexCount, -1);
  std::vector<float> vctVertexScore(_uVertexCount, 0.0f);
  for (uint32_t uVert = 0u; uVert < _uVertexCount; ++uVert)
  {
    vctVertexScore[uVert] = ComputeForsythVertexScore(-1, vctValence[uVert]);
  }

  std::vector<float> vctTriScore(uTriCount, 0.0f);
  std::vector<uint8_t> vctTriEmitted(uTriCount, 0u);
  for (uint32_t uTri = 0u; uTri < uTriCount; ++uTri)
  {
    vctTriScore[uTri] =
        vctVertexScore[_pIndices[uTri * 3u + 0u]] +
        vctVertexScore[_pIndices[uTri * 3u + 1u]] +
        vctVertexScore[_pIndices[uTri * 3u + 2u]];
  }

  std::vector<uint32_t> vctOutIndices;
  vctOutIndices.reserve(_uIndexCount);

  std::array<uint32_t, kVertexCacheSize + 3u> auCache{};
  uint32_t uCacheCount = 0u;

  uint32_t uScanCursor = 0u;
  int32_t iBestTri = -1;
  float fBestScore = -1.0f;

  // Pick initial best triangle.
  for (uint32_t uTri = 0u; uTri < uTriCount; ++uTri)
  {
    if (vctTriScore[uTri] > fBestScore)
    {
      fBestScore = vctTriScore[uTri];
      iBestTri = static_cast<int32_t>(uTri);
    }
  }

  for (uint32_t uEmitted = 0u; uEmitted < uTriCount; ++uEmitted)
  {
    if (iBestTri < 0)
    {
      // Fallback linear scan for highest-scoring unemitted triangle.
      fBestScore = -1.0f;
      while (uScanCursor < uTriCount && vctTriEmitted[uScanCursor] != 0u)
      {
        ++uScanCursor;
      }
      for (uint32_t uTri = uScanCursor; uTri < uTriCount; ++uTri)
      {
        if (vctTriEmitted[uTri] == 0u && vctTriScore[uTri] > fBestScore)
        {
          fBestScore = vctTriScore[uTri];
          iBestTri = static_cast<int32_t>(uTri);
        }
      }
      if (iBestTri < 0)
      {
        break;
      }
    }

    const uint32_t uTri = static_cast<uint32_t>(iBestTri);
    vctTriEmitted[uTri] = 1u;

    const uint32_t auTriVerts[3] = {
      _pIndices[uTri * 3u + 0u],
      _pIndices[uTri * 3u + 1u],
      _pIndices[uTri * 3u + 2u]
    };

    vctOutIndices.push_back(auTriVerts[0]);
    vctOutIndices.push_back(auTriVerts[1]);
    vctOutIndices.push_back(auTriVerts[2]);

    // Decrement valence and move emitted triangle's vertices to the front of LRU cache.
    for (uint32_t uCorner = 0u; uCorner < 3u; ++uCorner)
    {
      const uint32_t uVert = auTriVerts[uCorner];
      if (vctValence[uVert] > 0u)
      {
        --vctValence[uVert];
      }

      const int32_t iExistingPos = vctCachePos[uVert];
      if (iExistingPos >= 0)
      {
        for (int32_t iPos = iExistingPos; iPos > 0; --iPos)
        {
          auCache[static_cast<size_t>(iPos)] = auCache[static_cast<size_t>(iPos - 1)];
          vctCachePos[auCache[static_cast<size_t>(iPos)]] = iPos;
        }
        auCache[0] = uVert;
        vctCachePos[uVert] = 0;
      }
      else
      {
        const uint32_t uShiftEnd = std::min<uint32_t>(uCacheCount, kVertexCacheSize + 2u);
        for (uint32_t uPos = uShiftEnd; uPos > 0u; --uPos)
        {
          auCache[uPos] = auCache[uPos - 1u];
          vctCachePos[auCache[uPos]] = static_cast<int32_t>(uPos);
        }
        auCache[0] = uVert;
        vctCachePos[uVert] = 0;
        if (uCacheCount < kVertexCacheSize + 3u)
        {
          ++uCacheCount;
        }
      }
    }

    // Update vertex scores for all vertices in cache (including those just evicted at >= kVertexCacheSize)
    // and track the highest-scoring adjacent triangle.
    int32_t iNextBestTri = -1;
    float fNextBestScore = -1.0f;

    for (uint32_t uPos = 0u; uPos < uCacheCount; ++uPos)
    {
      const uint32_t uVert = auCache[uPos];
      int32_t iNewPos = static_cast<int32_t>(uPos);
      if (uPos >= kVertexCacheSize)
      {
        iNewPos = -1;
        vctCachePos[uVert] = -1;
      }

      const float fOldVertScore = vctVertexScore[uVert];
      const float fNewVertScore = ComputeForsythVertexScore(iNewPos, vctValence[uVert]);
      vctVertexScore[uVert] = fNewVertScore;
      const float fDelta = fNewVertScore - fOldVertScore;

      const uint32_t uAdjBegin = vctAdjOffsets[uVert];
      const uint32_t uAdjEnd = vctAdjOffsets[uVert + 1u];
      for (uint32_t uAdj = uAdjBegin; uAdj < uAdjEnd; ++uAdj)
      {
        const uint32_t uAdjTri = vctAdjTris[uAdj];
        if (vctTriEmitted[uAdjTri] != 0u)
        {
          continue;
        }
        vctTriScore[uAdjTri] += fDelta;
        if (vctTriScore[uAdjTri] > fNextBestScore)
        {
          fNextBestScore = vctTriScore[uAdjTri];
          iNextBestTri = static_cast<int32_t>(uAdjTri);
        }
      }
    }

    if (uCacheCount > kVertexCacheSize)
    {
      uCacheCount = kVertexCacheSize;
    }

    iBestTri = iNextBestTri;
    fBestScore = fNextBestScore;
  }

  if (vctOutIndices.size() == static_cast<size_t>(uTriCount) * 3u)
  {
    std::copy(vctOutIndices.begin(), vctOutIndices.end(), _pIndices);
  }
}

// Reorders vertices in order of first index reference (vertex-fetch optimization).
void OptimizeVertexFetch(assets::MeshAsset& _rInOutMesh)
{
  const uint32_t uVertexCount = static_cast<uint32_t>(_rInOutMesh.m_vctVertices.size());
  const uint32_t uIndexCount = static_cast<uint32_t>(_rInOutMesh.m_vctIndices.size());
  if (uVertexCount == 0u || uIndexCount == 0u)
  {
    return;
  }

  // Bake submesh m_uBaseVertex into indices before global remap so all indices are absolute.
  if (!_rInOutMesh.m_vctSubmeshes.empty())
  {
    for (assets::MeshSubmesh& rSub : _rInOutMesh.m_vctSubmeshes)
    {
      if (rSub.m_uBaseVertex == 0u || rSub.m_uFirstIndex >= uIndexCount)
      {
        continue;
      }
      const uint32_t uEnd = std::min(uIndexCount, rSub.m_uFirstIndex + rSub.m_uIndexCount);
      for (uint32_t uIdx = rSub.m_uFirstIndex; uIdx < uEnd; ++uIdx)
      {
        _rInOutMesh.m_vctIndices[uIdx] += rSub.m_uBaseVertex;
      }
      rSub.m_uBaseVertex = 0u;
    }
  }

  constexpr uint32_t kUnmapped = std::numeric_limits<uint32_t>::max();
  std::vector<uint32_t> vctRemap(uVertexCount, kUnmapped);
  std::vector<assets::MeshVertex> vctNewVertices;
  vctNewVertices.reserve(uVertexCount);

  const bool bHasSkin = _rInOutMesh.HasSkinning();
  std::vector<assets::MeshSkinData> vctNewSkin;
  if (bHasSkin)
  {
    vctNewSkin.reserve(uVertexCount);
  }

  for (uint32_t& ruIndex : _rInOutMesh.m_vctIndices)
  {
    if (ruIndex >= uVertexCount)
    {
      return; // Abort remap safely on out-of-range index.
    }
    if (vctRemap[ruIndex] == kUnmapped)
    {
      const uint32_t uNewIdx = static_cast<uint32_t>(vctNewVertices.size());
      vctRemap[ruIndex] = uNewIdx;
      vctNewVertices.push_back(_rInOutMesh.m_vctVertices[ruIndex]);
      if (bHasSkin)
      {
        vctNewSkin.push_back(_rInOutMesh.m_vctSkinData[ruIndex]);
      }
    }
    ruIndex = vctRemap[ruIndex];
  }

  // Preserve any unreferenced vertices at the tail so vertex count never unexpectedly shrinks.
  for (uint32_t uOld = 0u; uOld < uVertexCount; ++uOld)
  {
    if (vctRemap[uOld] == kUnmapped)
    {
      vctNewVertices.push_back(_rInOutMesh.m_vctVertices[uOld]);
      if (bHasSkin)
      {
        vctNewSkin.push_back(_rInOutMesh.m_vctSkinData[uOld]);
      }
    }
  }

  _rInOutMesh.m_vctVertices = std::move(vctNewVertices);
  if (bHasSkin)
  {
    _rInOutMesh.m_vctSkinData = std::move(vctNewSkin);
  }
}

} // namespace

bool ParseCookerCliArgs(
    int _iArgc,
    const char* const* _ppArgv,
    SCookerCliOptions& _rOutOptions,
    std::string* _pOutError)
{
  _rOutOptions = SCookerCliOptions{};

  if (_iArgc <= 0 || _ppArgv == nullptr)
  {
    return true;
  }

  auto fnSetError = [_pOutError](std::string _sMessage) -> bool
  {
    if (_pOutError != nullptr)
    {
      *_pOutError = std::move(_sMessage);
    }
    return false;
  };

  auto fnRequireValue = [&](int& _riIndex, std::string_view _svFlag, std::string_view& _rsvOutValue) -> bool
  {
    if (_riIndex + 1 >= _iArgc || _ppArgv[_riIndex + 1] == nullptr)
    {
      return fnSetError("Missing value for option '" + std::string(_svFlag) + "'.");
    }
    ++_riIndex;
    _rsvOutValue = _ppArgv[_riIndex];
    if (_rsvOutValue.empty())
    {
      return fnSetError("Empty value provided for option '" + std::string(_svFlag) + "'.");
    }
    return true;
  };

  for (int iArg = 1; iArg < _iArgc; ++iArg)
  {
    if (_ppArgv[iArg] == nullptr)
    {
      continue;
    }

    const std::string_view svArg(_ppArgv[iArg]);

    if (svArg == "--help" || svArg == "-h")
    {
      _rOutOptions.m_bShowHelp = true;
      continue;
    }
    if (svArg == "--engine-root")
    {
      std::string_view svVal;
      if (!fnRequireValue(iArg, svArg, svVal))
      {
        return false;
      }
      _rOutOptions.m_sEngineRootPath = std::string(svVal);
      continue;
    }
    if (svArg == "--game")
    {
      std::string_view svVal;
      if (!fnRequireValue(iArg, svArg, svVal))
      {
        return false;
      }
      _rOutOptions.m_sGameProjectPath = std::string(svVal);
      continue;
    }
    if (svArg == "--output" || svArg == "-o")
    {
      std::string_view svVal;
      if (!fnRequireValue(iArg, svArg, svVal))
      {
        return false;
      }
      _rOutOptions.m_sOutputCookedRoot = std::string(svVal);
      continue;
    }
    if (svArg == "--target" || svArg == "-t")
    {
      std::string_view svVal;
      if (!fnRequireValue(iArg, svArg, svVal))
      {
        return false;
      }
      AppendCommaSeparatedTargets(_rOutOptions.m_vctTargetIds, svVal);
      continue;
    }
    if (svArg == "--pack")
    {
      std::string_view svVal;
      if (!fnRequireValue(iArg, svArg, svVal))
      {
        return false;
      }
      AppendCommaSeparatedTargets(_rOutOptions.m_vctPackTargetIds, svVal);
      continue;
    }
    if (svArg == "--compression")
    {
      std::string_view svVal;
      if (!fnRequireValue(iArg, svArg, svVal))
      {
        return false;
      }
      const std::string sCodec = ToLowerAscii(svVal);
      if (sCodec != "none" && sCodec != "lz4" && sCodec != "zstd")
      {
        return fnSetError("Unsupported --compression codec '" + std::string(svVal) + "' (expected: none, lz4, zstd).");
      }
      _rOutOptions.m_sPakCompression = sCodec;
      continue;
    }
    if (svArg == "--jobs" || svArg == "-j")
    {
      std::string_view svVal;
      if (!fnRequireValue(iArg, svArg, svVal))
      {
        return false;
      }
      uint32_t uJobs = 0u;
      if (!TryParseU32(svVal, uJobs))
      {
        return fnSetError("Invalid integer value for --jobs: '" + std::string(svVal) + "'.");
      }
      _rOutOptions.m_uWorkerThreads = uJobs;
      continue;
    }
    if (svArg == "--no-generic")
    {
      _rOutOptions.m_bCookGeneric = false;
      continue;
    }
    if (svArg == "--force" || svArg == "-f")
    {
      _rOutOptions.m_bForceRebuild = true;
      continue;
    }
    if (svArg == "--no-mesh-opt")
    {
      _rOutOptions.m_bOptimizeMeshVertexCache = false;
      continue;
    }
    if (svArg == "--no-validate")
    {
      _rOutOptions.m_bValidateOutputs = false;
      continue;
    }
    if (svArg == "--verbose" || svArg == "-v")
    {
      _rOutOptions.m_bVerbose = true;
      continue;
    }

    return fnSetError("Unknown CLI option: '" + std::string(svArg) + "'. Use --help for usage.");
  }

  return true;
}

std::string BuildCookerCliUsageText()
{
  std::ostringstream oStream;
  oStream
      << "EngineV4 Asset Cooker (engine_cooker)\n"
      << "Usage:\n"
      << "  engine_cooker [options]\n\n"
      << "Options:\n"
      << "  --engine-root <dir>         Engine root or assets directory (auto-detected if omitted)\n"
      << "  --game <project_dir>        Game project directory containing game.json\n"
      << "  -o, --output <dir>          Output cooked root directory (default: cooked)\n"
      << "  -t, --target <id[,id...]>   Platform target(s) to cook: pc-vulkan, android-vulkan,\n"
      << "                              quest-vulkan, ios-metal, all, or custom target IDs\n"
      << "  --pack <id[,id...]>         Package cooked/generic + cooked/<target> into .pak archive(s)\n"
      << "  --compression <codec>       PAK block compression: none | lz4 | zstd (default: lz4)\n"
      << "  -j, --jobs <N>              Worker thread count (0 = auto hardware concurrency)\n"
      << "  --no-generic                Skip cooked/generic/ pass\n"
      << "  -f, --force                 Ignore incremental cook cache and rebuild all outputs\n"
      << "  --no-mesh-opt               Disable post-transform vertex cache optimization\n"
      << "  --no-validate               Skip post-cook container header & XXHash64 verification\n"
      << "  -v, --verbose               Print detailed per-asset diagnostics\n"
      << "  -h, --help                  Show this usage text\n";
  return oStream.str();
}

void OptimizeMeshVertexCache(
    assets::MeshAsset& _rInOutMesh,
    SMeshVertexCacheStats* _pOutStats)
{
  const float fAcmrBefore = ComputeMeshAcmr(_rInOutMesh);

  const uint32_t uTotalIndices = static_cast<uint32_t>(_rInOutMesh.m_vctIndices.size());
  const uint32_t uVertexCount = static_cast<uint32_t>(_rInOutMesh.m_vctVertices.size());

  if (uTotalIndices >= 3u && uVertexCount > 0u)
  {
    if (_rInOutMesh.m_vctSubmeshes.empty())
    {
      OptimizeSubmeshIndicesForsyth(_rInOutMesh.m_vctIndices.data(), uTotalIndices, uVertexCount);
    }
    else
    {
      for (const assets::MeshSubmesh& roSub : _rInOutMesh.m_vctSubmeshes)
      {
        if (roSub.m_uFirstIndex >= uTotalIndices || roSub.m_uIndexCount < 3u)
        {
          continue;
        }
        const uint32_t uClampedCount = std::min(roSub.m_uIndexCount, uTotalIndices - roSub.m_uFirstIndex);
        const uint32_t uSubVertexLimit = (roSub.m_uBaseVertex < uVertexCount)
            ? (uVertexCount - roSub.m_uBaseVertex)
            : 0u;
        if (uSubVertexLimit > 0u)
        {
          OptimizeSubmeshIndicesForsyth(
              _rInOutMesh.m_vctIndices.data() + roSub.m_uFirstIndex,
              uClampedCount,
              uSubVertexLimit);
        }
      }
    }

    OptimizeVertexFetch(_rInOutMesh);
  }

  const float fAcmrAfter = ComputeMeshAcmr(_rInOutMesh);
  if (_pOutStats != nullptr)
  {
    _pOutStats->m_fAcMrBefore = fAcmrBefore;
    _pOutStats->m_fAcMrAfter = fAcmrAfter;
  }
}

} // namespace cooker
