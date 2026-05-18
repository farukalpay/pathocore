#include "test_support.hpp"

#include "pathocore/model/model.hpp"
#include "pathocore/model/runtime.hpp"

PATHOCORE_TEST(model_registry_contains_product_virchow) {
  const std::optional<pathocore::ModelSpec> spec = pathocore::findModel("virchow");
  PATHOCORE_REQUIRE(spec.has_value());
  PATHOCORE_REQUIRE(spec->track == pathocore::ModelTrack::Product);
  PATHOCORE_REQUIRE(spec->license_class == pathocore::ModelLicenseClass::CommercialFriendly);
}

PATHOCORE_TEST(model_runtime_embeds_demo_tile) {
  const pathocore::ModelSpec spec = *pathocore::findModel("virchow");
  std::unique_ptr<pathocore::ModelRuntime> runtime =
      pathocore::createModelRuntime(spec, spec.default_artifact);
  pathocore::ImageBuffer image{.width = 2,
                               .height = 2,
                               .rgba = {220, 180, 210, 255, 210, 120, 190, 255,
                                        230, 160, 205, 255, 205, 100, 180, 255}};
  const pathocore::EmbeddingResult result = runtime->embedTile(image);
  PATHOCORE_REQUIRE(result.model_id == "virchow");
  PATHOCORE_REQUIRE(!result.embedding.empty());
}
