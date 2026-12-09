#ifndef MAGE_TOOLS_JSON_SERIALIZE_OPS_FEATURE2D_HPP__
#define MAGE_TOOLS_JSON_SERIALIZE_OPS_FEATURE2D_HPP__

#include "mage/tools/json/json.hpp"
#include "mage/ops/feature2d.h"

namespace mage
{

/**
 * @brief Define the json serialize method for FAST corner detector types enumeration.
 *
 */
MAGE_JSON_SERIALIZE_ENUM(FastDetectorType, {
    {FastDetectorType::FAST_5_8,  "FAST_5_8"},
    {FastDetectorType::FAST_7_12, "FAST_7_12"},
    {FastDetectorType::FAST_9_16, "FAST_9_16"},
})

} // namespace mage

#endif // MAGE_TOOLS_JSON_SERIALIZE_OPS_FEATURE2D_HPP__