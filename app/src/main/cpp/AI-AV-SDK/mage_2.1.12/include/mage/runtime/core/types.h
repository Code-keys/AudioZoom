#ifndef MAGE_RUNTIME_CORE_TYPES_H__
#define MAGE_RUNTIME_CORE_TYPES_H__

#include "mage/config.h"

#include "mage/runtime/core/types/built-in.hpp"
#include "mage/runtime/core/types/range.hpp"
#include "mage/runtime/core/types/point.hpp"
#include "mage/runtime/core/types/sizes.hpp"
#include "mage/runtime/core/types/rect.hpp"
#include "mage/runtime/core/types/keypoint.hpp"
#include "mage/runtime/core/types/scalar.hpp"
#include "mage/runtime/core/types/sequence.hpp"
#if defined(MAGE_BUILD_HOST)
#  include "mage/runtime/core/types/fp16.hpp"
#endif
#endif // MAGE_RUNTIME_CORE_TYPES_H__