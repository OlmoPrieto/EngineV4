#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#ifdef LoadImage
#undef LoadImage
#endif
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#elif defined(__ANDROID__)
#include <android/asset_manager.h>
#include <android/log.h>
#include <android_native_app_glue.h>
#endif

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include "stb/stb_image.h"

#include "render/Texture.h"
#if defined(__ANDROID__)
#include "render/Window.h"
#endif

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>

namespace render
{
  namespace
  {
    bool ReadFileStream(const std::filesystem::path &oFilePath, std::vector<std::uint8_t> &vctOutBytes)
    {
      std::ifstream oFile(oFilePath, std::ios::binary | std::ios::ate);
      if (!oFile)
        return false;
      const auto iSize = oFile.tellg();
      if (iSize <= 0)
        return false;
      vctOutBytes.resize((std::size_t)iSize);
      oFile.seekg(0);
      oFile.read(reinterpret_cast<char *>(vctOutBytes.data()), (std::streamsize)vctOutBytes.size());
      if (!oFile)
      {
        vctOutBytes.clear();
        return false;
      }
      return true;
    }

#if defined(__ANDROID__)
    std::string NormalizeAndroidAssetPath(const std::string &sPath)
    {
      std::string sNormalized = sPath;
      std::replace(sNormalized.begin(), sNormalized.end(), '\\', '/');
      while (!sNormalized.empty())
      {
        if (sNormalized.compare(0, 2, "./") == 0)
          sNormalized.erase(0, 2);
        else if (sNormalized[0] == '/')
          sNormalized.erase(0, 1);
        else
          break;
      }
      if (sNormalized.compare(0, 7, "assets/") == 0)
        sNormalized.erase(0, 7);
      return sNormalized;
    }

    bool ReadAndroidAsset(const std::string &sPath, std::vector<std::uint8_t> &vctOutBytes)
    {
      ::android_app *pApp = GetAndroidApp();
      if (!pApp || !pApp->activity || !pApp->activity->assetManager)
      {
        __android_log_print(ANDROID_LOG_ERROR, "EngineV4Assets",
                            "AAssetManager is unavailable while loading asset: %s", sPath.c_str());
        return false;
      }

      const std::string sAssetPath = NormalizeAndroidAssetPath(sPath);
      if (sAssetPath.empty())
        return false;

      AAsset *pAsset = AAssetManager_open(pApp->activity->assetManager, sAssetPath.c_str(), AASSET_MODE_BUFFER);
      if (!pAsset)
      {
        __android_log_print(ANDROID_LOG_ERROR, "EngineV4Assets", "AAssetManager_open failed for: %s",
                            sAssetPath.c_str());
        return false;
      }

      const off64_t iLength = AAsset_getLength64(pAsset);
      if (iLength <= 0 || (std::uint64_t)iLength > (std::uint64_t)std::numeric_limits<std::size_t>::max())
      {
        AAsset_close(pAsset);
        __android_log_print(ANDROID_LOG_ERROR, "EngineV4Assets", "Invalid APK asset length for: %s",
                            sAssetPath.c_str());
        return false;
      }

      const std::size_t uExpectedBytes = (std::size_t)iLength;
      vctOutBytes.resize(uExpectedBytes);
      std::size_t uTotalRead = 0;
      while (uTotalRead < uExpectedBytes)
      {
        const int iRead = AAsset_read(pAsset, vctOutBytes.data() + uTotalRead, uExpectedBytes - uTotalRead);
        if (iRead <= 0)
          break;
        uTotalRead += (std::size_t)iRead;
      }
      AAsset_close(pAsset);

      if (uTotalRead != uExpectedBytes)
      {
        vctOutBytes.clear();
        __android_log_print(ANDROID_LOG_ERROR, "EngineV4Assets", "Short read on APK asset %s (%zu/%zu bytes)",
                            sAssetPath.c_str(), uTotalRead, uExpectedBytes);
        return false;
      }
      return true;
    }
#endif
  } // namespace

  bool ReadAssetBytes(const std::string &sPath, std::vector<std::uint8_t> &vctOutBytes)
  {
    vctOutBytes.clear();
    if (sPath.empty())
      return false;

#if defined(__ANDROID__)
    if (ReadAndroidAsset(sPath, vctOutBytes))
      return true;
    return ReadFileStream(sPath, vctOutBytes);
#else
    if (ReadFileStream(sPath, vctOutBytes))
      return true;

#if defined(_WIN32)
    wchar_t awExecutable[MAX_PATH]{};
    const DWORD uLength = GetModuleFileNameW(nullptr, awExecutable, MAX_PATH);
    if (uLength > 0)
      return ReadFileStream(std::filesystem::path(awExecutable).parent_path() / sPath, vctOutBytes);
#elif defined(__APPLE__)
    std::uint32_t uSize = 0;
    _NSGetExecutablePath(nullptr, &uSize);
    if (uSize > 0)
    {
      std::string sExecutable(uSize, '\0');
      if (_NSGetExecutablePath(sExecutable.data(), &uSize) == 0)
      {
        const std::filesystem::path oExeDir = std::filesystem::path(sExecutable.c_str()).parent_path();
        if (ReadFileStream(oExeDir / sPath, vctOutBytes))
          return true;
        if (ReadFileStream(oExeDir.parent_path() / "Resources" / sPath, vctOutBytes))
          return true;
      }
    }
#endif
    return false;
#endif
  }

  ImageData LoadImage(const std::string &sPath)
  {
    ImageData oImage;
    std::vector<std::uint8_t> vctBytes;
    if (!ReadAssetBytes(sPath, vctBytes) || vctBytes.size() > (std::size_t)std::numeric_limits<int>::max())
      return oImage;

    int iChannels = 0;
    stbi_uc *pPixels =
        stbi_load_from_memory(vctBytes.data(), (int)vctBytes.size(), &oImage.width, &oImage.height, &iChannels,
                              STBI_rgb_alpha);
    if (!pPixels)
    {
      oImage.width = 0;
      oImage.height = 0;
      return oImage;
    }
    const std::size_t uSize = (std::size_t)oImage.width * (std::size_t)oImage.height * 4u;
    oImage.rgba.assign(pPixels, pPixels + uSize);
    stbi_image_free(pPixels);
    return oImage;
  }
} // namespace render
