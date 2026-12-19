#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace render
{
  struct Shader
  {
    std::uint64_t id = 0;
    explicit operator bool() const
    {
      return id != 0;
    }
  };

  Shader LoadShader(const std::string &sVertexSpirv, const std::string &sFragmentSpirv);
  void UseShader(Shader oShader);
  void SetUniform(Shader oShader, const char *pName, float fValue);
  void SetUniform(Shader oShader, const char *pName, const float *afValues, std::uint32_t uCount);
  void DestroyShader(Shader &oShader);
} // namespace render
