#include "cooker/CookerPipeline.h"
#include "cooker/CookerTypes.h"

#include <cstdio>
#include <string>
#include <vector>

int main(int _iArgc, char** _ppArgv)
{
  cooker::SCookerCliOptions oOptions{};
  std::string sParseError;
  if (!cooker::ParseCookerCliArgs(_iArgc, _ppArgv, oOptions, &sParseError))
  {
    std::fprintf(stderr, "[engine_cooker] Error: %s\n", sParseError.c_str());
    return 1;
  }

  if (oOptions.m_bShowHelp)
  {
    const std::string sUsage = cooker::BuildCookerCliUsageText();
    std::fputs(sUsage.c_str(), stdout);
    return 0;
  }

  cooker::CCookerPipeline oPipeline;
  if (!cooker::RegisterBuiltInGenericCookers(oPipeline.GetRegistry(), oPipeline.GetCodecRegistry()))
  {
    std::fprintf(stderr, "[engine_cooker] Error: Failed to register built-in generic cookers.\n");
    return 1;
  }

  cooker::SCookSessionStats oStats{};
  std::vector<cooker::SCookDiagnostic> vctDiagnostics;
  const bool bSucceeded = oPipeline.ExecuteSession(oOptions, &oStats, &vctDiagnostics);

  for (const cooker::SCookDiagnostic& roDiag : vctDiagnostics)
  {
    const char* szPrefix = "INFO";
    std::FILE* pStream = stdout;
    if (roDiag.m_eSeverity == cooker::ECookSeverity::Warning)
    {
      szPrefix = "WARN";
      pStream = stderr;
    }
    else if (roDiag.m_eSeverity == cooker::ECookSeverity::Error)
    {
      szPrefix = "ERROR";
      pStream = stderr;
    }

    if (!roDiag.m_sSourceVirtualPath.empty())
    {
      std::fprintf(
          pStream,
          "[engine_cooker][%s][%s] %s: %s\n",
          szPrefix,
          roDiag.m_sTargetId.c_str(),
          roDiag.m_sSourceVirtualPath.c_str(),
          roDiag.m_sMessage.c_str());
    }
    else
    {
      std::fprintf(
          pStream,
          "[engine_cooker][%s] %s\n",
          szPrefix,
          roDiag.m_sMessage.c_str());
    }
  }

  std::fprintf(
      stdout,
      "[engine_cooker] Done in %.3fs | discovered=%u | generic=%u (skipped=%u) | platform=%u (skipped=%u) | validated=%u | paks=%u | failed=%u | bytes=%llu\n",
      oStats.m_dElapsedSeconds,
      oStats.m_uDiscoveredSourceFiles,
      oStats.m_uGenericCookedCount,
      oStats.m_uGenericSkippedUpToDateCount,
      oStats.m_uPlatformCookedCount,
      oStats.m_uPlatformSkippedUpToDateCount,
      oStats.m_uValidatedArtifactCount,
      oStats.m_uBuiltPakCount,
      oStats.m_uFailedCount,
      static_cast<unsigned long long>(oStats.m_uTotalOutputBytes));

  return bSucceeded ? 0 : 1;
}
