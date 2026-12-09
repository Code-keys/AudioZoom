#ifndef MAGE_RUNTIME_CORE_H__
#define MAGE_RUNTIME_CORE_H__

#include "mage/config.h"

#include "mage/runtime/core/defs.hpp"
#include "mage/runtime/core/types.h"
#include "mage/runtime/core/traits.hpp"
#include "mage/runtime/core/xtensa.h"
#if !defined(MAGE_BUILD_XTENSA)
#  if defined(MAGE_BUILD_HOST)
#    include "mage/runtime/core/memcpy.hpp"
#    include "mage/runtime/core/limits.hpp"
#  endif // MAGE_BUILD_HOST
#  include "mage/runtime/core/status.hpp"
#  include "mage/runtime/core/maths.hpp"
#  include "mage/runtime/core/saturate.hpp"
#  include "mage/runtime/core/log.hpp"
#  if defined(MAGE_ENABLE_NEON)
#    include "mage/runtime/core/neon.h"
#  endif
#  include "mage/runtime/core/atomic.hpp"
#  include "mage/runtime/core/time.hpp"
#  include "mage/runtime/core/hexagon.h"
#  include "mage/runtime/core/scope_guard.hpp"
#endif

#endif // MAGE_RUNTIME_CORE_H__