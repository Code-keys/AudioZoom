#ifndef MAGE_TOOLS_JSON_SERIALIZE_RUNTIME_TYPES_HPP__
#define MAGE_TOOLS_JSON_SERIALIZE_RUNTIME_TYPES_HPP__

#include "mage/tools/json/json.hpp"
#include "mage/runtime/core/types.h"

namespace mage
{

/**
 * @brief Define the json serialize method for KeyPoint class.
 *
 */
MAGE_EXPORTS MI_VOID to_json(mage_json::json &json, const KeyPoint &key_point);

MAGE_EXPORTS MI_VOID from_json(const mage_json::json &json, KeyPoint &key_point);

MAGE_EXPORTS MI_VOID to_json(mage_json::json &json, const KeyPointi &key_pointi);

MAGE_EXPORTS MI_VOID from_json(const mage_json::json &json, KeyPointi &key_pointi);

/**
 * @brief Define the json serialize method for 2D points class.
 *
 */
MAGE_EXPORTS MI_VOID to_json(mage_json::json &json, const Point2i &point2i);

MAGE_EXPORTS MI_VOID from_json(const mage_json::json &json, Point2i &point2i);

MAGE_EXPORTS MI_VOID to_json(mage_json::json &json, const Point2f &point2f);

MAGE_EXPORTS MI_VOID from_json(const mage_json::json &json, Point2f &point2f);

MAGE_EXPORTS MI_VOID to_json(mage_json::json &json, const Point2d &point2d);

MAGE_EXPORTS MI_VOID from_json(const mage_json::json &json, Point2d &point2d);

/**
 * @brief Define the json serialize method for 3D points class.
 *
 */
MAGE_EXPORTS MI_VOID to_json(mage_json::json &json, const Point3i &point3i);

MAGE_EXPORTS MI_VOID from_json(const mage_json::json &json, Point3i &point3i);

MAGE_EXPORTS MI_VOID to_json(mage_json::json &json, const Point3f &point3f);

MAGE_EXPORTS MI_VOID from_json(const mage_json::json &json, Point3f &point3f);

MAGE_EXPORTS MI_VOID to_json(mage_json::json &json, const Point3d &point3d);

MAGE_EXPORTS MI_VOID from_json(const mage_json::json &json, Point3d &point3d);

/**
 * @brief Define the json serialize method for 2D rectangles class.
 *
 */
MAGE_EXPORTS MI_VOID to_json(mage_json::json &json, const Rect2i &rect2i);

MAGE_EXPORTS MI_VOID from_json(const mage_json::json &json, Rect2i &rect2i);

MAGE_EXPORTS MI_VOID to_json(mage_json::json &json, const Rect2f &rect2f);

MAGE_EXPORTS MI_VOID from_json(const mage_json::json &json, Rect2f &rect2f);

MAGE_EXPORTS MI_VOID to_json(mage_json::json &json, const Rect2d &rect2d);

MAGE_EXPORTS MI_VOID from_json(const mage_json::json &json, Rect2d &rect2d);

/**
 * @brief Define the json serialize method for 4-element scalar arrary class.
 *
 */
MAGE_EXPORTS MI_VOID to_json(mage_json::json &json, const Scalar &scalar);

MAGE_EXPORTS MI_VOID from_json(const mage_json::json &json, Scalar &scalar);

MAGE_EXPORTS MI_VOID to_json(mage_json::json &json, const Scalari &scalari);

MAGE_EXPORTS MI_VOID from_json(const mage_json::json &json, Scalari &scalari);

/**
 * @brief Define the json serialize method for size of 2D images or matrices class.
 *
 */
MAGE_EXPORTS MI_VOID to_json(mage_json::json &json, const Sizes &sizes);

MAGE_EXPORTS MI_VOID from_json(const mage_json::json &json, Sizes &sizes);

MAGE_EXPORTS MI_VOID to_json(mage_json::json &json, const Sizesl &sizesl);

MAGE_EXPORTS MI_VOID from_json(const mage_json::json &json, Sizesl &sizesl);

MAGE_EXPORTS MI_VOID to_json(mage_json::json &json, const Sizesf &sizesf);

MAGE_EXPORTS MI_VOID from_json(const mage_json::json &json, Sizesf &sizesf);

MAGE_EXPORTS MI_VOID to_json(mage_json::json &json, const Sizesd &sizesd);

MAGE_EXPORTS MI_VOID from_json(const mage_json::json &json, Sizesd &sizesd);

/**
 * @brief Define the json serialize method for size of 3D images or matrices class.
 *
 */
MAGE_EXPORTS MI_VOID to_json(mage_json::json &json, const Sizes3 &sizes3);

MAGE_EXPORTS MI_VOID from_json(const mage_json::json &json, Sizes3 &sizes3);

MAGE_EXPORTS MI_VOID to_json(mage_json::json &json, const Sizes3l &sizes3l);

MAGE_EXPORTS MI_VOID from_json(const mage_json::json &json, Sizes3l &sizes3l);

MAGE_EXPORTS MI_VOID to_json(mage_json::json &json, const Sizes3f &sizes3f);

MAGE_EXPORTS MI_VOID from_json(const mage_json::json &json, Sizes3f &sizes3f);

MAGE_EXPORTS MI_VOID to_json(mage_json::json &json, const Sizes3d &sizes3d);

MAGE_EXPORTS MI_VOID from_json(const mage_json::json &json, Sizes3d &sizes3d);

} // namespace mage

#endif // MAGE_TOOLS_JSON_SERIALIZE_RUNTIME_TYPES_HPP__