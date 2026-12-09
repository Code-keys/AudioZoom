#ifndef MAGE_TOOLS_JSON_JSON_SERIALIZE_H__
#define MAGE_TOOLS_JSON_JSON_SERIALIZE_H__

#include "mage/tools/json/serialize/runtime/array.hpp"
#include "mage/tools/json/serialize/runtime/types.hpp"
#if !defined(MAGE_ENABLE_NN_LITE)
#include "mage/tools/json/serialize/ops/comm.hpp"
#include "mage/tools/json/serialize/ops/cvtcolor.hpp"
#include "mage/tools/json/serialize/ops/feature2d.hpp"
#include "mage/tools/json/serialize/ops/matrix.hpp"
#include "mage/tools/json/serialize/ops/misc.hpp"
#include "mage/tools/json/serialize/ops/morph.hpp"
#endif // MAGE_ENABLE_NN_LITE

#endif // MAGE_TOOLS_JSON_JSON_SERIALIZE_H__