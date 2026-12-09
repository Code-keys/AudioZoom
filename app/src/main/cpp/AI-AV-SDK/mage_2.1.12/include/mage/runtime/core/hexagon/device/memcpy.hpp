#ifndef MAGE_RUNTIME_CORE_HEXAGON_DEVICE_MEMCPY_HPP__
#define MAGE_RUNTIME_CORE_HEXAGON_DEVICE_MEMCPY_HPP__

#include "mage/runtime/core/types.h"

#if defined(__cplusplus)
extern "C"
{
#endif // __cplusplus

MI_VOID MageMemCopy(MI_VOID *dst, const MI_VOID *src, MI_S32 len);

#if defined(__cplusplus)
}
#endif // __cplusplus

#endif // MAGE_RUNTIME_CORE_HEXAGON_DEVICE_MEMCPY_HPP__