#ifndef MAGE_TOOLS_JSON_SERIALIZE_OPS_MORPH_HPP__
#define MAGE_TOOLS_JSON_SERIALIZE_OPS_MORPH_HPP__

#include "mage/tools/json/json.hpp"
#include "mage/ops/morph.h"

namespace mage
{

/**
 * @brief Define the json serialize method for morphological operations enumeration.
 *
 */
MAGE_JSON_SERIALIZE_ENUM(MorphType, {
    {MorphType::ERODE,    "ERODE"},
    {MorphType::DILATE,   "DILATE"},
    {MorphType::OPEN,     "OPEN"},
    {MorphType::CLOSE,    "CLOSE"},
    {MorphType::GRADIENT, "GRADIENT"},
    {MorphType::TOPHAT,   "TOPHAT"},
    {MorphType::BLACKHAT, "BLACKHAT"},
})

/**
 * @brief Define the json serialize method for morphological shapes enumeration.
 *
 */
MAGE_JSON_SERIALIZE_ENUM(MorphShape, {
    {MorphShape::RECT,    "RECT"},
    {MorphShape::CROSS,   "CROSS"},
    {MorphShape::ELLIPSE, "ELLIPSE"},
})

} // namespace mage

#endif // MAGE_TOOLS_JSON_SERIALIZE_OPS_MORPH_HPP__