#ifndef MAGE_RUNTIME_CORE_HEXAGON_H__
#define MAGE_RUNTIME_CORE_HEXAGON_H__

#if (defined(MAGE_ENABLE_HEXAGON) || defined(MAGE_BUILD_HEXAGON))
#  include "mage/runtime/core/hexagon/comm.hpp"
#  if defined(MAGE_BUILD_HEXAGON)
#    include "mage/runtime/core/hexagon/device/core.hpp"
#    include "mage/runtime/core/hexagon/device/load.hpp"
#    include "mage/runtime/core/hexagon/device/splat.hpp"
#    include "mage/runtime/core/hexagon/device/traits.hpp"
#    include "mage/runtime/core/hexagon/device/add.hpp"
#    include "mage/runtime/core/hexagon/device/mul.hpp"
#    include "mage/runtime/core/hexagon/device/cmp.hpp"
#    include "mage/runtime/core/hexagon/device/cvt.hpp"
#    include "mage/runtime/core/hexagon/device/sub.hpp"
#    include "mage/runtime/core/hexagon/device/print.hpp"
#    include "mage/runtime/core/hexagon/device/lut.hpp"
#    include "mage/runtime/core/hexagon/device/div.hpp"
#    include "mage/runtime/core/hexagon/device/divn.hpp"
#    include "mage/runtime/core/hexagon/device/memcpy.hpp"
#    include "mage/runtime/core/hexagon/device/align.hpp"
#    include "mage/runtime/core/hexagon/device/minmax.hpp"
#  endif
#endif

#endif // MAGE_RUNTIME_CORE_HEXAGON_H__