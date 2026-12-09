#ifndef MAGE_RUNTIME_CORE_HEXAGON_DEVICE_ALIGN_HPP__
#define MAGE_RUNTIME_CORE_HEXAGON_DEVICE_ALIGN_HPP__

#include "mage/runtime/core/hexagon/comm.hpp"
#include "mage/runtime/core/types.h"

#include "hexagon_types.h"

namespace mage
{

MAGE_INLINE HVX_Vector Q6_V_vlalign_safe_VVR(HVX_Vector v_u, HVX_Vector v_v, MI_S32 align)
{
    return (MAGE_HVLEN == align) ? v_v : Q6_V_vlalign_VVR(v_u, v_v, align);
}

MAGE_INLINE HVX_Vector Q6_V_valign_safe_VVR(HVX_Vector v_u, HVX_Vector v_v, MI_S32 align)
{
    return (MAGE_HVLEN == align) ? v_u : Q6_V_valign_VVR(v_u, v_v, align);
}

} // namespace mage

#endif // MAGE_RUNTIME_CORE_HEXAGON_DEVICE_ALIGN_HPP__