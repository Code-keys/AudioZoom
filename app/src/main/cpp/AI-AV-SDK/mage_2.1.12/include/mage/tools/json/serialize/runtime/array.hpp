#ifndef MAGE_TOOLS_JSON_SERIALIZE_RUNTIME_ARRAY_HPP__
#define MAGE_TOOLS_JSON_SERIALIZE_RUNTIME_ARRAY_HPP__

#include "mage/tools/json/json.hpp"
#include "mage/runtime/array.h"
#include "mage/runtime/mat.h"
#include "mage/runtime/cl_mem.h"

namespace mage
{

/**
 * @brief Define the json serialize method for Mat type reference and pointer.
 *
 */
MAGE_EXPORTS MI_VOID to_json(mage_json::json &json, const Mat *mat);

MAGE_EXPORTS MI_VOID from_json(const mage_json::json &json, Mat *&mat);

MAGE_EXPORTS MI_VOID to_json(mage_json::json &json, const Mat &mat);

MAGE_EXPORTS MI_VOID from_json(const mage_json::json &json, Mat &mat);

/**
 * @brief Define the json serialize method for CLMem type reference and pointer.
 *
 */
#if defined(MAGE_ENABLE_OPENCL)
MAGE_EXPORTS MI_VOID to_json(mage_json::json &json, const CLMem *cl_mem);

MAGE_EXPORTS MI_VOID from_json(const mage_json::json &json, CLMem *&cl_mem);

MAGE_EXPORTS MI_VOID to_json(mage_json::json &json, const CLMem &cl_mem);

MAGE_EXPORTS MI_VOID from_json(const mage_json::json &json, CLMem &cl_mem);
#endif

/**
 * @brief Define the json serialize method for element types enumeration.
 *
 */
MAGE_JSON_SERIALIZE_ENUM(ElemType, {
    {ElemType::INVALID,  "INVALID"},
    {ElemType::U8,       "U8"},
    {ElemType::S8,       "S8"},
    {ElemType::U16,      "U16"},
    {ElemType::S16,      "S16"},
    {ElemType::U32,      "U32"},
    {ElemType::S32,      "S32"},
    {ElemType::F32,      "F32"},
    {ElemType::F64,      "F64"},
    {ElemType::F16,      "F16"},
})

/**
 * @brief Define the json serialize method for array types enumeration.
 *
 */
MAGE_JSON_SERIALIZE_ENUM(ArrayType, {
    {ArrayType::INVALID,    "INVALID"},
    {ArrayType::MAT,        "MAT"},
    {ArrayType::CL_MEMORY,  "CL_MEMORY"},
    {ArrayType::XTENSA_MAT, "XTENSA_MAT"},
})

/**
 * @brief Define the json serialize method for border type enumeration.
 *
 */
MAGE_JSON_SERIALIZE_ENUM(BorderType, {
    {BorderType::CONSTANT,    "CONSTANT"},
    {BorderType::REPLICATE,   "REPLICATE"},
    {BorderType::REFLECT_101, "REFLECT_101"},
})

} // namespace mage

#endif // MAGE_TOOLS_JSON_SERIALIZE_RUNTIME_ARRAY_HPP__