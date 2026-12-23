/* Ranges of integer results. Bounds only: every function returns a range that
 * contains all results, not always the smallest one. */
#include "paot_int.h"

static paot_range mk(int64_t lo, int64_t hi, bool wide)
{
    paot_range r = { lo, hi, wide };
    return r;
}

paot_range paot_r_add(paot_range a, paot_range b)
{
    int64_t lo, hi;
    bool w1 = __builtin_add_overflow(a.lo, b.lo, &lo);
    bool w2 = __builtin_add_overflow(a.hi, b.hi, &hi);
    if (w1) lo = INT64_MIN;
    if (w2) hi = INT64_MAX;
    /* both ends past the same side: nothing fits, any range will do */
    if (lo > hi || (w1 && a.lo > 0) || (w2 && a.hi < 0)) return mk(INT64_MIN, INT64_MAX, true);
    return mk(lo, hi, w1 || w2);
}

paot_range paot_r_sub(paot_range a, paot_range b)
{
    int64_t lo, hi;
    bool w1 = __builtin_sub_overflow(a.lo, b.hi, &lo);
    bool w2 = __builtin_sub_overflow(a.hi, b.lo, &hi);
    if (w1) lo = INT64_MIN;
    if (w2) hi = INT64_MAX;
    if (lo > hi || (w1 && a.lo >= 0) || (w2 && a.hi < 0)) return mk(INT64_MIN, INT64_MAX, true);
    return mk(lo, hi, w1 || w2);
}

paot_range paot_r_mul(paot_range a, paot_range b)
{
    int64_t lo = INT64_MAX, hi = INT64_MIN;
    for (int i = 0; i < 4; i++) {
        int64_t p;
        if (__builtin_mul_overflow(i & 1 ? a.hi : a.lo, i & 2 ? b.hi : b.lo, &p))
            return mk(INT64_MIN, INT64_MAX, true);
        if (p < lo) lo = p;
        if (p > hi) hi = p;
    }
    return mk(lo, hi, false);
}

static int64_t fdiv(int64_t a, int64_t b)
{
    int64_t q = a / b;
    return q - ((a % b != 0) && ((a ^ b) < 0));
}

paot_range paot_r_div(paot_range a, paot_range b)
{
    if (b.lo > 0)
        return mk(fdiv(a.lo, a.lo < 0 ? b.lo : b.hi), fdiv(a.hi, a.hi < 0 ? b.hi : b.lo), false);
    if (a.lo == INT64_MIN) return mk(INT64_MIN, INT64_MAX, b.hi >= -1);
    int64_t m = a.lo < 0 ? -a.lo : a.lo, n = a.hi < 0 ? -a.hi : a.hi;
    if (n > m) m = n;
    return mk(-m, m, false);
}

paot_range paot_r_mod(paot_range a, paot_range b)
{
    if (a.lo >= 0 && b.lo > 0) return mk(0, a.hi < b.hi - 1 ? a.hi : b.hi - 1, false);
    return mk(b.lo < 0 ? b.lo + 1 : 0, b.hi > 0 ? b.hi - 1 : 0, false);
}

/* The smallest 2^k - 1 that is >= v, for v >= 0 */
static int64_t ones(int64_t v)
{
    uint64_t u = (uint64_t)v;
    for (int s = 1; s < 64; s <<= 1) u |= u >> s;
    return (int64_t)u;
}

/* The same for both signs: -2^k .. 2^k - 1 contains v */
static int64_t span(paot_range a, paot_range b)
{
    int64_t m = 0;
    for (int i = 0; i < 4; i++) {
        int64_t v = i == 0 ? a.lo : i == 1 ? a.hi : i == 2 ? b.lo : b.hi;
        if (v < 0) v = ~v;
        m |= ones(v);
    }
    return m;
}

paot_range paot_r_and(paot_range a, paot_range b)
{
    if (a.lo >= 0 && b.lo >= 0) return mk(0, a.hi < b.hi ? a.hi : b.hi, false);
    if (a.lo >= 0) return mk(0, a.hi, false);
    if (b.lo >= 0) return mk(0, b.hi, false);
    int64_t s = span(a, b);
    return mk(~s, a.hi > b.hi ? a.hi : b.hi, false);
}

paot_range paot_r_or(paot_range a, paot_range b)
{
    int64_t s = span(a, b);
    if (a.lo >= 0 && b.lo >= 0) return mk(a.lo > b.lo ? a.lo : b.lo, s, false);
    return mk(a.lo < b.lo ? a.lo : b.lo, a.hi < 0 || b.hi < 0 ? -1 : s, false);
}

paot_range paot_r_xor(paot_range a, paot_range b)
{
    int64_t s = span(a, b);
    return mk(a.lo >= 0 && b.lo >= 0 ? 0 : ~s, s, false);
}

paot_range paot_r_shl(paot_range a, paot_range n)
{
    return paot_r_mul(a, mk((int64_t)1 << n.lo, (int64_t)1 << n.hi, false));
}

paot_range paot_r_shr(paot_range a, paot_range n)
{
    return mk(a.lo >> (a.lo < 0 ? n.lo : n.hi), a.hi >> (a.hi < 0 ? n.hi : n.lo), false);
}

paot_range paot_r_abs(paot_range a)
{
    if (a.lo >= 0) return a;
    bool wide = a.lo == INT64_MIN;
    int64_t m = wide ? INT64_MAX : -a.lo;
    int64_t n = a.hi >= 0 ? a.hi : a.hi == INT64_MIN ? INT64_MAX : -a.hi;
    if (a.hi < 0) return mk(n < m ? n : m, m, wide);
    return mk(0, n > m ? n : m, wide);
}

paot_range paot_r_type(int type)
{
    switch (type) {
    case PAOT_I32: return mk(INT32_MIN, INT32_MAX, false);
    case PAOT_U32: return mk(0, UINT32_MAX, false);
    default: return mk(INT64_MIN, INT64_MAX, false);
    }
}

bool paot_r_in(paot_range r, int type)
{
    paot_range t = paot_r_type(type);
    return r.lo >= t.lo && r.hi <= t.hi;
}

int paot_r_fit(paot_range r)
{
    return paot_r_in(r, PAOT_I32) ? PAOT_I32 : paot_r_in(r, PAOT_U32) ? PAOT_U32 : PAOT_I64;
}
