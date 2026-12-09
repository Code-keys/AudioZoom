#ifndef MAGE_RUNTIME_CORE_NEON_SQRT_HPP__
#define MAGE_RUNTIME_CORE_NEON_SQRT_HPP__

#include <arm_neon.h>

namespace mage
{

namespace neon
{
#if defined(__aarch64__)

#  define DECLFUN(vtype, prefix, postfix) \
      inline vtype vsqrt(const vtype &v)  \
      {                                   \
          return prefix##_##postfix(v);   \
      }

#  if defined(MAGE_ENABLE_NEON_FP16)
DECLFUN(float16x4_t, vsqrt,  f16)
DECLFUN(float16x8_t, vsqrtq, f16)
#  endif

DECLFUN(float32x2_t, vsqrt,  f32)
DECLFUN(float32x4_t, vsqrtq, f32)

DECLFUN(float64x1_t, vsqrt,  f64)
DECLFUN(float64x2_t, vsqrtq, f64)

#  undef DECLFUN

#else

inline float32x2_t vrsqrt(const float32x2_t &vdf32_v)
{
    float32x2_t vdf32_e = vrsqrte_f32(vdf32_v);
    vdf32_e = vmul_f32(vdf32_e, vrsqrts_f32(vmul_f32(vdf32_e, vdf32_v), vdf32_e));
    vdf32_e = vmul_f32(vdf32_e, vrsqrts_f32(vmul_f32(vdf32_e, vdf32_v), vdf32_e));
    return vdf32_e;
}

inline float32x2_t vsqrt(const float32x2_t &vdf32_v)
{
    uint32x2_t  vdu32_cmp  = vceq_f32(vdf32_v, vmov_n_f32(0.0f));
    float32x2_t vdf32_sqrt = vmul_f32(vdf32_v, vrsqrt(vdf32_v));
    return vreinterpret_f32_u32(vbic_u32(vreinterpret_u32_f32(vdf32_sqrt), vdu32_cmp));
}

inline float32x4_t vrsqrt(const float32x4_t &vqf32_v)
{
    float32x4_t vqf32_e = vrsqrteq_f32(vqf32_v);
    vqf32_e = vmulq_f32(vqf32_e, vrsqrtsq_f32(vmulq_f32(vqf32_e, vqf32_v), vqf32_e));
    vqf32_e = vmulq_f32(vqf32_e, vrsqrtsq_f32(vmulq_f32(vqf32_e, vqf32_v), vqf32_e));
    return vqf32_e;
}

inline float32x4_t vsqrt(const float32x4_t &vqf32_v)
{
    uint32x4_t  vqu32_cmp  = vceqq_f32(vqf32_v, vmovq_n_f32(0.0f));
    float32x4_t vqf32_sqrt = vmulq_f32(vqf32_v, vrsqrt(vqf32_v));
    return vreinterpretq_f32_u32(vbicq_u32(vreinterpretq_u32_f32(vqf32_sqrt), vqu32_cmp));
}

#endif

} // namespace neon

} // namespace mage

#endif // MAGE_RUNTIME_CORE_NEON_SQRT_HPP__