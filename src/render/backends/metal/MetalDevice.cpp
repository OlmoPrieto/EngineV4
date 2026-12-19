#ifndef __APPLE__

#include "render/RenderDevice.h"

namespace render
{
  // Metal is only available on Apple platforms; on other platforms MetalDevice.mm is not compiled.
  std::unique_ptr<IRenderDevice> CreateMetalDevice()
  {
    return nullptr;
  }
} // namespace render

#endif // !__APPLE__
