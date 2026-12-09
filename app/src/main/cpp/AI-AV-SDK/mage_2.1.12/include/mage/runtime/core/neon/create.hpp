#ifndef MAGE_RUNTIME_CORE_NEON_CREATE_HPP__
#define MAGE_RUNTIME_CORE_NEON_CREATE_HPP__

#include <arm_neon.h>

namespace mage
{

namespace neon
{

#define DECLFUN(stype, vtype, prefix, postfix) \
    inline vtype vcreate(const stype v)        \
    {                                          \
        return prefix##_##postfix(v);          \
    }

DECLFUN(MI_U8,    uint8x8_t,   vcreate,  u8)
DECLFUN(MI_S8,    int8x8_t,    vcreate,  s8)
DECLFUN(MI_U16,   uint16x4_t,  vcreate,  u16)
DECLFUN(MI_S16,   int16x4_t,   vcreate,  s16)
DECLFUN(MI_U32,   uint32x2_t,  vcreate,  u32)
DECLFUN(MI_S32,   int32x2_t,   vcreate,  s32)
DECLFUN(MI_U64,   uint64x1_t,  vcreate,  u64)
DECLFUN(MI_S64,   int64x1_t,   vcreate,  s64)
DECLFUN(MI_F32,   float32x2_t, vcreate,  f32)
#  if defined(MAGE_ENABLE_NEON_FP16)
DECLFUN(float16_t,   float16x4_t, vcreate,  f16)
#  endif
#undef DECLFUN

} // namespace neon

} // namespace mage

#endif // MAGE_RUNTIME_CORE_NEON_CREATE_HPP__