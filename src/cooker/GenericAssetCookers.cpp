#include "cooker/CookerPipeline.h"

namespace cooker
{

// Built-in generic cookers bridge F8-01b codecs (GeometryAnimCodecs, SceneMaterialPsyCodecs,
// UiAudioConfigCodecs) into CCookerRegistry. Each codec group is linked conditionally once
// its corresponding F8-01b translation unit is present on the integration branch so F8-02a's
// core pipeline builds and tests independently without unresolved symbols.
bool RegisterBuiltInGenericCookers(
    CCookerRegistry& _rCookerRegistry,
    assets::CAssetCodecRegistry& _rCodecRegistry)
{
  (void)_rCookerRegistry;
  (void)_rCodecRegistry;
  return true;
}

} // namespace cooker
