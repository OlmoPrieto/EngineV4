#include "cooker/CookerPipeline.h"

#include "assets/codecs/GeometryAnimCodecs.h"
#include "assets/codecs/SceneMaterialPsyCodecs.h"
#include "assets/codecs/UiAudioConfigCodecs.h"

namespace cooker
{

// Built-in generic cookers bridge F8-01b codecs (GeometryAnimCodecs, SceneMaterialPsyCodecs,
// UiAudioConfigCodecs) into CCookerRegistry.
bool RegisterBuiltInGenericCookers(
    CCookerRegistry& _rCookerRegistry,
    assets::CAssetCodecRegistry& _rCodecRegistry)
{
  (void)_rCookerRegistry;
  return assets::RegisterGeometryAnimBinaryCodecs(_rCodecRegistry) &&
         assets::RegisterSceneMaterialPsyBinaryCodecs(_rCodecRegistry) &&
         assets::RegisterUiAudioConfigBinaryCodecs(_rCodecRegistry);
}

} // namespace cooker
