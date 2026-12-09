// majonez: the few SSE2 helpers the node audio needs.
#pragma once
#include <emmintrin.h>

namespace mz::simd
{
inline __m128 floor4 (__m128 x) noexcept
{
    // x - frac, for |x| < 2^31
    const __m128 t = _mm_cvtepi32_ps (_mm_cvttps_epi32 (x));
    return _mm_sub_ps (t, _mm_and_ps (_mm_cmpgt_ps (t, x), _mm_set1_ps (1.f)));
}
inline __m128 wrap01 (__m128 x) noexcept { return _mm_sub_ps (x, floor4 (x)); }
inline __m128 select (__m128 mask, __m128 a, __m128 b) noexcept { return _mm_or_ps (_mm_and_ps (mask, a), _mm_andnot_ps (mask, b)); }
inline __m128 abs4 (__m128 x) noexcept { return _mm_and_ps (x, _mm_castsi128_ps (_mm_set1_epi32 (0x7fffffff))); }

// sin (x) for any x (radians): reduced to [-pi, pi], folded to [-pi/2, pi/2], then a 9th order polynomial (~4e-6)
inline __m128 sin4 (__m128 x) noexcept
{
    const __m128 inv2pi = _mm_set1_ps (0.15915494309f), twopi = _mm_set1_ps (6.28318530718f);
    const __m128 k = _mm_cvtepi32_ps (_mm_cvtps_epi32 (_mm_mul_ps (x, inv2pi)));   // round to nearest
    x = _mm_sub_ps (x, _mm_mul_ps (k, twopi));
    const __m128 hp = _mm_set1_ps (1.57079632679f), pi = _mm_set1_ps (3.14159265359f);
    x = select (_mm_cmpgt_ps (x, hp), _mm_sub_ps (pi, x), x);
    x = select (_mm_cmplt_ps (x, _mm_sub_ps (_mm_setzero_ps(), hp)), _mm_sub_ps (_mm_sub_ps (_mm_setzero_ps(), pi), x), x);
    const __m128 z = _mm_mul_ps (x, x);
    __m128 p = _mm_set1_ps (2.7525562e-6f);
    p = _mm_add_ps (_mm_mul_ps (p, z), _mm_set1_ps (-0.00019840874f));
    p = _mm_add_ps (_mm_mul_ps (p, z), _mm_set1_ps (0.0083333310f));
    p = _mm_add_ps (_mm_mul_ps (p, z), _mm_set1_ps (-0.16666667f));
    p = _mm_add_ps (_mm_mul_ps (p, z), _mm_set1_ps (1.f));
    return _mm_mul_ps (p, x);
}
inline __m128 cos4 (__m128 x) noexcept { return sin4 (_mm_add_ps (x, _mm_set1_ps (1.57079632679f))); }
// sin and cos of x together (one range reduction)
inline void sincos4 (__m128 x, __m128& s, __m128& c) noexcept
{
    const __m128 inv2pi = _mm_set1_ps (0.15915494309f), twopi = _mm_set1_ps (6.28318530718f);
    const __m128 k = _mm_cvtepi32_ps (_mm_cvtps_epi32 (_mm_mul_ps (x, inv2pi)));
    x = _mm_sub_ps (x, _mm_mul_ps (k, twopi));                          // [-pi, pi]
    const __m128 hp = _mm_set1_ps (1.57079632679f), pi = _mm_set1_ps (3.14159265359f), zero = _mm_setzero_ps();
    const __m128 hi = _mm_cmpgt_ps (x, hp), lo = _mm_cmplt_ps (x, _mm_sub_ps (zero, hp));
    __m128 xs = select (hi, _mm_sub_ps (pi, x), x);
    xs = select (lo, _mm_sub_ps (_mm_sub_ps (zero, pi), x), xs);           // [-pi/2, pi/2], same sine
    const __m128 csign = select (_mm_or_ps (hi, lo), _mm_set1_ps (-1.f), _mm_set1_ps (1.f));
    const __m128 z = _mm_mul_ps (xs, xs);
    __m128 p = _mm_set1_ps (2.7525562e-6f);
    p = _mm_add_ps (_mm_mul_ps (p, z), _mm_set1_ps (-0.00019840874f));
    p = _mm_add_ps (_mm_mul_ps (p, z), _mm_set1_ps (0.0083333310f));
    p = _mm_add_ps (_mm_mul_ps (p, z), _mm_set1_ps (-0.16666667f));
    p = _mm_add_ps (_mm_mul_ps (p, z), _mm_set1_ps (1.f));
    s = _mm_mul_ps (p, xs);
    __m128 q = _mm_set1_ps (2.4760495e-5f);
    q = _mm_add_ps (_mm_mul_ps (q, z), _mm_set1_ps (-0.0013888378f));
    q = _mm_add_ps (_mm_mul_ps (q, z), _mm_set1_ps (0.041666638f));
    q = _mm_add_ps (_mm_mul_ps (q, z), _mm_set1_ps (-0.5f));
    q = _mm_add_ps (_mm_mul_ps (q, z), _mm_set1_ps (1.f));
    c = _mm_mul_ps (q, csign);
}
// sin (2 pi p) for a phase p in cycles
inline __m128 sin2pi4 (__m128 p) noexcept { return sin4 (_mm_mul_ps (p, _mm_set1_ps (6.28318530718f))); }

// tanh, rational (good to the clamp)
inline __m128 tanh4 (__m128 x) noexcept
{
    x = _mm_max_ps (_mm_set1_ps (-4.5f), _mm_min_ps (_mm_set1_ps (4.5f), x));
    const __m128 x2 = _mm_mul_ps (x, x);
    return _mm_div_ps (_mm_mul_ps (x, _mm_add_ps (_mm_set1_ps (27.f), x2)), _mm_add_ps (_mm_set1_ps (27.f), _mm_mul_ps (_mm_set1_ps (9.f), x2)));
}
inline float hsum (__m128 v) noexcept
{
    __m128 s = _mm_add_ps (v, _mm_movehl_ps (v, v));
    s = _mm_add_ss (s, _mm_shuffle_ps (s, s, 1));
    return _mm_cvtss_f32 (s);
}
} // namespace mz::simd
