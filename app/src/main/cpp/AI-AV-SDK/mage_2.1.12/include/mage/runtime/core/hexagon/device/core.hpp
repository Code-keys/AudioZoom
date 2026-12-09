#ifndef MAGE_RUNTIME_CORE_HEXAGON_DEVICE_CORE_HPP__
#define MAGE_RUNTIME_CORE_HEXAGON_DEVICE_CORE_HPP__

#include "mage/runtime/core/hexagon/comm.hpp"
#include "mage/runtime/core/types.h"

#include "hexagon_types.h"

#define L2PfParam(s, w, h, d)   static_cast<MI_U64>(HEXAGON_V64_CREATE_H((d), (s), (w), (h)))

namespace mage
{

MAGE_ALWAYS_INLINE void L2Fetch(MI_U32 addr, MI_U64 param)
{
    __asm__ __volatile__ ("l2fetch(%0,%1)" : : "r"(addr), "r"(param));
}

} // namespace mage

#endif // MAGE_RUNTIME_CORE_HEXAGON_DEVICE_CORE_HPP__