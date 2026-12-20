#include "assets/AssetTypes.h"

#include <atomic>

namespace assets
{

namespace detail
{

AssetTypeId AllocateAssetTypeId() noexcept
{
  static std::atomic<uint32_t> s_uNextId{1u};
  return s_uNextId.fetch_add(1u, std::memory_order_relaxed);
}

} // namespace detail

namespace
{

[[nodiscard]] constexpr char ToLowerAscii(char _cCh) noexcept
{
  return (_cCh >= 'A' && _cCh <= 'Z') ? static_cast<char>(_cCh - 'A' + 'a') : _cCh;
}

[[nodiscard]] constexpr bool IsPathSeparator(char _cCh) noexcept
{
  return _cCh == '/' || _cCh == '\\';
}

} // namespace

std::string NormalizeAssetPath(std::string_view _sVirtualPath)
{
  if (_sVirtualPath.empty())
  {
    return {};
  }

  std::string sNormalized;
  sNormalized.reserve(_sVirtualPath.size());

  bool bPrevWasSlash = false;
  for (char cCh : _sVirtualPath)
  {
    if (IsPathSeparator(cCh))
    {
      if (!bPrevWasSlash)
      {
        sNormalized.push_back('/');
        bPrevWasSlash = true;
      }
      continue;
    }

    sNormalized.push_back(ToLowerAscii(cCh));
    bPrevWasSlash = false;
  }

  size_t uStart = 0u;
  while (uStart < sNormalized.size())
  {
    if (sNormalized[uStart] == '/')
    {
      ++uStart;
    }
    else if (uStart + 1u < sNormalized.size() &&
             sNormalized[uStart] == '.' &&
             sNormalized[uStart + 1u] == '/')
    {
      uStart += 2u;
    }
    else
    {
      break;
    }
  }

  if (uStart > 0u)
  {
    sNormalized.erase(0u, uStart);
  }

  while (!sNormalized.empty() && sNormalized.back() == '/')
  {
    sNormalized.pop_back();
  }

  return sNormalized;
}

std::string NormalizeAssetExtension(std::string_view _sExtension)
{
  while (!_sExtension.empty() && _sExtension.front() == '.')
  {
    _sExtension.remove_prefix(1u);
  }

  if (_sExtension.empty())
  {
    return {};
  }

  std::string sResult;
  sResult.reserve(_sExtension.size() + 1u);
  sResult.push_back('.');
  for (char cCh : _sExtension)
  {
    if (IsPathSeparator(cCh))
    {
      return {};
    }
    sResult.push_back(ToLowerAscii(cCh));
  }

  return sResult;
}

std::string ExtractAssetExtension(std::string_view _sVirtualPath)
{
  if (_sVirtualPath.empty())
  {
    return {};
  }

  size_t uFilenameStart = 0u;
  for (size_t uIndex = _sVirtualPath.size(); uIndex > 0u; --uIndex)
  {
    if (IsPathSeparator(_sVirtualPath[uIndex - 1u]))
    {
      uFilenameStart = uIndex;
      break;
    }
  }

  const std::string_view sFilename = _sVirtualPath.substr(uFilenameStart);
  const size_t uLastDot = sFilename.find_last_of('.');
  if (uLastDot == std::string_view::npos || uLastDot == 0u || uLastDot + 1u >= sFilename.size())
  {
    return {};
  }

  return NormalizeAssetExtension(sFilename.substr(uLastDot));
}

AssetID HashNormalizedAssetPath(std::string_view _sNormalizedPath) noexcept
{
  if (_sNormalizedPath.empty())
  {
    return kInvalidAssetID;
  }

  constexpr uint64_t kFnvOffsetBasis = 14695981039346656037ull;
  constexpr uint64_t kFnvPrime = 1099511628211ull;

  uint64_t uHash = kFnvOffsetBasis;
  for (char cCh : _sNormalizedPath)
  {
    uHash ^= static_cast<uint8_t>(cCh);
    uHash *= kFnvPrime;
  }

  return (uHash == kInvalidAssetID) ? 1ull : uHash;
}

AssetID HashAssetPath(std::string_view _sVirtualPath)
{
  const std::string sNormalized = NormalizeAssetPath(_sVirtualPath);
  return HashNormalizedAssetPath(sNormalized);
}

} // namespace assets
