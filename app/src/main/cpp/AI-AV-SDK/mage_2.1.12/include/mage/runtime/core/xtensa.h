#ifndef MAGE_RUNTIME_CORE_XTENSA_H__
#define MAGE_RUNTIME_CORE_XTENSA_H__

#if defined(MAGE_ENABLE_XTENSA) || defined(MAGE_BUILD_XTENSA) || defined(MAGE_BUILD_XPLORER)
#  include "mage/runtime/core/xtensa/comm.hpp"
#  if defined(MAGE_BUILD_XTENSA) || defined(MAGE_BUILD_XPLORER)
#    include "mage/runtime/core/xtensa/types.h"
#    include "mage/runtime/core/xtensa/isa.h"
#    include "mage/runtime/core/xtensa/memcpy.hpp"
#    include "mage/runtime/core/xtensa/maths.hpp"
#  endif
#endif

#endif // MAGE_RUNTIME_CORE_XTENSA_H__