#include "render/RenderDevice.h"

#include <stdexcept>

namespace render
{
  namespace
  {
    // The facade owns exactly one backend; replacing this pointer destroys the previous device.
    std::unique_ptr<IRenderDevice> s_spDevice;
  }

  IRenderDevice &Device()
  {
    if (!s_spDevice)
      throw std::runtime_error("Render API was used before Initialize()");
    return *s_spDevice;
  }

  void SetDevice(std::unique_ptr<IRenderDevice> spDevice)
  {
    s_spDevice = std::move(spDevice);
  }
} // namespace render
