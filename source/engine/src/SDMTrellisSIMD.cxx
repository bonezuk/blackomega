#include <cstdlib>
#include <cstring>

#include "hwy/aligned_allocator.h"

#undef HWY_TARGET_INCLUDE
#define HWY_TARGET_INCLUDE "engine/src/SDMTrellisSIMD.cxx"
#include "hwy/foreach_target.h"
#include "hwy/highway.h"

#include "engine/inc/SDMTrellis.h"

//-------------------------------------------------------------------------------------------
HWY_BEFORE_NAMESPACE();
namespace omega
{
namespace engine
{
namespace HWY_NAMESPACE
{

namespace hn = hwy::HWY_NAMESPACE;
//-------------------------------------------------------------------------------------------

template <typename T, typename D> void sdmCalcTrellisFilterBlock(D d, const SDMTrellisStates<T> *src, 
    SDMTrellisStates<T> *dest, const SDMTrellisBlockFilter<T> *filter, T x, int fromPathIndex)
{
    using V = hn::Vec<decltype(d)>;
    constexpr size_t N = 8;
    int toPathIndexA = ((fromPathIndex & 0xfffffff8) << 1) + (fromPathIndex & 0x7);
    int toPathIndexB = toPathIndexA + N;

    // s0 = (s0[0], s1[0], s2[0], s3[0])
    const V s0 = hn::Load(d, &src->states[0][fromPathIndex]);
    // d0 = (    x,     x,     x,     x)
    V d0 = hn::Set(d, x);
    // d0 = (x+s0[0], x+s1[0], x+s2[0], x+s3[0])
    d0 = hn::Add(s0, d0);
    // s1 = (s0[1], s1[1], s2[1], s3[1])
    const V s1 = hn::Load(d, &src->states[1][fromPathIndex]);
    // d0 = (x+s0[0]-g[0]*s0[1], x+s1[0]-g[0]*s1[1], x+s2[0]-g[0]*s2[1], x+s3[0]-g[0]*s3[1]) = (d0[0], d1[0], d2[0], d3[0])
    d0 = hn::NegMulAdd(hn::Load(d, &filter->g[0][0]), s1, d0);

    // a0 = (a[0], a1[0], a2[0], a3[0])
    const V a0 = hn::Load(d, &filter->a[0][0]);
    // v = (x+a[0]*d0[0], x+a[0]*d1[0], x+a[0]*d2[0], x+a[0]*d3[0])
    V v = hn::MulAdd(a0, d0, hn::Set(d, x));

    // d1 = (s0[1]+s0[1], s1[1]+s1[1], s2[1]+s2[1], s3[1]+s3[1]) = (d0[1], d1[1], d2[1], d3[1])
    V d1 = hn::Add(s0, s1);
    hn::Store(d1, d, &dest->states[1][toPathIndexA]);
    hn::Store(d1, d, &dest->states[1][toPathIndexB]);
    
    // v += (a[1]*d0[1], a[1]*d1[1], a[1]*d2[1], a[1]*d3[1])
    v = hn::MulAdd(hn::Load(d, &filter->a[1][0]), d1, v);

    // s2 = (s0[2], s1[2], s2[2], s3[2])
    const V s2 = hn::Load(d, &src->states[2][fromPathIndex]);
    // d2 = (s0[1]+s0[2], s1[1]+s1[2], s2[1]+s2[2], s3[1]+s3[2])
    V d2 = hn::Add(s1, s2);
    // s3 = (s0[3], s1[3], s2[3], s3[3])
    const V s3 = hn::Load(d, &src->states[3][fromPathIndex]);
    // d2 = (s0[1]+s0[2]-g[2]*s0[3], s1[1]+s1[2]-g[2]*s1[3], s2[1]+s2[2]-g[2]*s2[3], s3[1]+s3[2]-g[2]*s3[3]) = (d0[2], d1[2], d2[2], d3[2])
    d2 = hn::NegMulAdd(hn::Load(d, &filter->g[1][0]), s3, d2);
    hn::Store(d2, d, &dest->states[2][toPathIndexA]);
    hn::Store(d2, d, &dest->states[2][toPathIndexB]);

    // v += (a[2]*d0[2], a[2]*d1[2], a[2]*d2[2], a[2]*d3[2])
    v = hn::MulAdd(hn::Load(d, &filter->a[2][0]), d2, v);

    // d3 = (s0[2]+s0[3], s1[2]+s1[3], s2[2]+s2[3], s3[2]+s3[3]) = (d0[3], d1[3], d2[3], d3[3])
    V d3 = hn::Add(s2, s3);
    hn::Store(d3, d, &dest->states[3][toPathIndexA]);
    hn::Store(d3, d, &dest->states[3][toPathIndexB]);

    // v += (a[3]*d0[3], a[3]*d1[3], a[3]*d2[3], a[3]*d3[3])
    v = hn::MulAdd(hn::Load(d, &filter->a[3][0]), d3, v);

    // s4 = (s0[4], s1[4], s2[4], s3[4])
    const V s4 = hn::Load(d, &src->states[4][fromPathIndex]);
    // d4 = (s0[3]+s0[4], s1[3]+s1[4], s2[3]+s2[4], s3[3]+s3[4])
    V d4 = hn::Add(s3, s4);
    // s5 = (s0[5], s1[5], s2[5], s3[5])
    const V s5 = hn::Load(d, &src->states[5][fromPathIndex]);
    // d4 = (s0[3]+s0[4]-g[4]*s0[5], s1[3]+s1[4]-g[4]*s1[5], s2[3]+s2[4]-g[4]*s2[5], s3[3]+s3[4]-g[4]*s3[5]) = (d0[4], d1[4], d2[4], d3[4])
    d4 = hn::NegMulAdd(hn::Load(d, &filter->g[2][0]), s5, d4);
    hn::Store(d4, d, &dest->states[4][toPathIndexA]);
    hn::Store(d4, d, &dest->states[4][toPathIndexB]);

    // v += (a[4]*d0[4], a[4]*d1[4], a[4]*d2[4], a[4]*d3[4])
    v = hn::MulAdd(hn::Load(d, &filter->a[4][0]), d4, v);

    // d5 = (s0[4]+s0[5], s1[4]+s1[5], s2[4]+s2[5], s3[4]+s3[5]) = (d0[5], d1[5], d2[5], d3[5])
    V d5 = hn::Add(s4, s5);
    hn::Store(d5, d, &dest->states[5][toPathIndexA]);
    hn::Store(d5, d, &dest->states[5][toPathIndexB]);

    // v += (a[5]*d0[5], a[5]*d1[5], a[5]*d2[5], a[5]*d3[5])
    v = hn::MulAdd(hn::Load(d, &filter->a[5][0]), d5, v);

    // s6 = (s0[6], s1[6], s2[6], s3[6])
    const V s6 = hn::Load(d, &src->states[6][fromPathIndex]);
    // d6 = (s0[5]+s0[6], s1[5]+s1[6], s2[5]+s2[6], s3[5]+s3[6])
    V d6 = hn::Add(s5, s6);
    // s7 = (s0[7], s1[7], s2[7], s3[7])
    const V s7 = hn::Load(d, &src->states[7][fromPathIndex]);
    // d6 = (s0[5]+s0[6]-g[6]*s0[7], s1[5]+s1[6]-g[6]*s1[7], s2[5]+s2[6]-g[6]*s2[7], s3[5]+s3[6]-g[6]*s3[7]) = (d0[6], d1[6], d2[6], d3[6])
    d6 = hn::NegMulAdd(hn::Load(d, &filter->g[3][0]), s7, d6);
    hn::Store(d6, d, &dest->states[6][toPathIndexA]);
    hn::Store(d6, d, &dest->states[6][toPathIndexB]);

    // v += (a[6]*d0[6], a[6]*d1[6], a[6]*d2[6], a[6]*d3[6])
    v = hn::MulAdd(hn::Load(d, &filter->a[6][0]), d6, v);

    // d7 = (s0[6]+s0[7], s1[6]+s1[7], s2[6]+s2[7], s3[6]+s3[7]) = (d0[7], d1[7], d2[7], d3[7])
    V d7 = hn::Add(s6, s7);
    hn::Store(d7, d, &dest->states[7][toPathIndexA]);
    hn::Store(d7, d, &dest->states[7][toPathIndexB]);

    // v += (a[7]*d0[7], a[7]*d1[7], a[7]*d2[7], a[7]*d3[7]) = ( v0, v1, v2, v3)
    v = hn::MulAdd(hn::Load(d, &filter->a[7][0]), d7, v);

    // one = ( 1.0,   1.0,    1.0,   1.0)
    const V one = hn::Set(d, T(1.0));
    // d0A = (d0[0]+1.0, d1[0]+1.0, d2[0]+1.0, d3[0]+1.0)
    const V d0A = hn::Add(d0, one);
    hn::Store(d0A, d, &dest->states[0][toPathIndexA]);
    // d0B = (d0[0]-1.0, d1[0]-1.0, d2[0]-1.0, d3[0]-1.0)
    const V d0B = hn::Sub(d0, one);
    hn::Store(d0B, d, &dest->states[0][toPathIndexB]);
    
    const V costSrc = hn::Load(d, &src->cost[fromPathIndex]);

    // v is the quantiser input. The path cost is the accumulated squared quantisation error
    // (v - y)^2 for the output bit y = -1 (path A) or y = +1 (path B). The sox trellis used
    // (v - a[0]*y)^2, the squared loop filter output after feedback, which is unstable for the
    // DSD128 and DSD256 filters once the trellis looks ahead more than one sample.
    // vA = (v0+1, v1+1, v2+1, v3+1)
    const V vA = hn::Add(v, one);
    // costA = (costA0+sqr(v0+1), costA1+sqr(v1+1), costA2+sqr(v2+1), costA3+sqr(v3+1))
    const V costA = hn::MulAdd(vA, vA, costSrc);
    hn::Store(costA, d, &dest->cost[toPathIndexA]);

    // vB = (v0-1, v1-1, v2-1, v3-1)
    const V vB = hn::Sub(v, one);
    // costB = (costB0+sqr(v0-1), costB1+sqr(v1-1), costB2+sqr(v2-1), costB3+sqr(v3-1))
    const V costB = hn::MulAdd(vB, vB, costSrc);
    hn::Store(costB, d, &dest->cost[toPathIndexB]);
}

//-------------------------------------------------------------------------------------------

bool sdmCalcTrellisBlockFilter_4Lanes_Float(const SDMTrellisStates_Float *src, SDMTrellisStates_Float *dest, 
    const SDMTrellisBlockFilter_Float *filter, float x, int fromPathIndex)
{
#if HWY_MAX_BYTES >= 16
    const hn::FixedTag<float, 4> d;
    sdmCalcTrellisFilterBlock(d, src, dest, filter, x, fromPathIndex);
    return true;
#else
    (void)src; (void)dest; (void)filter; (void)x; (void)fromPathIndex;
    return false;
#endif
}

//-------------------------------------------------------------------------------------------

bool sdmCalcTrellisBlockFilter_8Lanes_Float(const SDMTrellisStates_Float *src, SDMTrellisStates_Float *dest, 
    const SDMTrellisBlockFilter_Float *filter, float x, int fromPathIndex)
{
#if !HWY_HAVE_SCALABLE && HWY_MAX_BYTES >= 32
    const hn::FixedTag<float, 8> d;
    sdmCalcTrellisFilterBlock(d, src, dest, filter, x, fromPathIndex);
    return true;
#else
    (void)src; (void)dest; (void)filter; (void)x; (void)fromPathIndex;
    return false;
#endif
}

//-------------------------------------------------------------------------------------------

bool sdmCalcTrellisBlockFilter_4Lanes_Double(const SDMTrellisStates_Double *src, SDMTrellisStates_Double *dest, 
    const SDMTrellisBlockFilter_Double *filter, double x, int fromPathIndex)
{
#if HWY_HAVE_FLOAT64 && !HWY_HAVE_SCALABLE && HWY_MAX_BYTES >= 32
    const hn::FixedTag<double, 4> d;
    sdmCalcTrellisFilterBlock(d, src, dest, filter, x, fromPathIndex);
    return true;
#else
    (void)src; (void)dest; (void)filter; (void)x; (void)fromPathIndex;
    return false;
#endif
}

//-------------------------------------------------------------------------------------------

bool sdmCalcTrellisBlockFilter_8Lanes_Double(const SDMTrellisStates_Double *src, SDMTrellisStates_Double *dest, 
    const SDMTrellisBlockFilter_Double *filter, double x, int fromPathIndex)
{
#if HWY_HAVE_FLOAT64 && !HWY_HAVE_SCALABLE && HWY_MAX_BYTES >= 64
    const hn::FixedTag<double, 8> d;
    sdmCalcTrellisFilterBlock(d, src, dest, filter, x, fromPathIndex);
    return true;
#else
    (void)src; (void)dest; (void)filter; (void)x; (void)fromPathIndex;
    return false;
#endif
}

//-------------------------------------------------------------------------------------------

bool is4LanesFloatSupported_Impl()
{
#if HWY_MAX_BYTES >= 16
    return true;
#else
    return false;
#endif
}

//-------------------------------------------------------------------------------------------

bool is8LanesFloatSupported_Impl()
{
#if !HWY_HAVE_SCALABLE && HWY_MAX_BYTES >= 32
	return true;
#else
	return false;
#endif
}

//-------------------------------------------------------------------------------------------

bool is4LanesDoubleSupported_Impl()
{
#if HWY_HAVE_FLOAT64 && !HWY_HAVE_SCALABLE && HWY_MAX_BYTES >= 32
	return true;
#else
	return false;
#endif
}

//-------------------------------------------------------------------------------------------

bool is8LanesDoubleSupported_Impl()
{
#if HWY_HAVE_FLOAT64 && !HWY_HAVE_SCALABLE && HWY_MAX_BYTES >= 64
    return true;
#else
    return false;
#endif
}

  //-------------------------------------------------------------------------------------------
// V12 Viberti step (SDMTrellisBlock_V2_SPEC.md): the V11 kernel with the E2 intra
// comparators comparing through a signed BitCast view of the packed keys. Every
// key is below 0x80000000 (the cost bits of non-negative floats, the padding
// 0x7f800000), so signed and unsigned orderings agree and the sorted output is
// bit-identical. On SSE4 Highway lowers unsigned Lt to a sign-flip trick (two
// extra pxors per comparison); the signed Lt lowers to a bare pcmpgtd, removing
// 352 pxors per step from the network's 176 intra rows. The cross rows are
// untouched: their Min/Max already lower to pminud/pmaxud. Everything else is
// the V11 kernel unchanged.
bool sdmTrellisVibertiStep_V12_Impl(SDMTrellisStates_Float *src, SDMTrellisStates_Float *dest,
    const SDMTrellisBlockFilter_Float *filter, float x, int noCandidates, int maxNoPaths,
    uint32_t pathMask, uint32_t trellisMask, uint32_t latencyMask, int *stateHashTable, int gen,
    int *oBitOut, float *minCostOut, int *noCandidatesOut)
{
#if HWY_MAX_BYTES >= 16
    const hn::FixedTag<float, 4> d;
    const hn::FixedTag<uint32_t, 4> du;
    const hn::FixedTag<int32_t, 4> dS;
    using VU = hn::Vec<decltype(du)>;
    using VS = hn::Vec<decltype(dS)>;
    using MU = hn::Mask<decltype(du)>;
    using MS = hn::Mask<decltype(dS)>;

    const VU pathMaskV = hn::Set(du, pathMask);
    const VU trellisMaskV = hn::Set(du, trellisMask);
    const VU latencyMaskV = hn::Set(du, latencyMask);

    // A. calc, groups of 4 parents. The lanes of invalid parents (>= noCandidates) write
    // stale slots that phases C and D mask out by parent < noCandidates.
    const int noGroups = (noCandidates + 3) >> 2;
    for(int g = 0; g < noGroups; g++)
    {
        sdmCalcTrellisFilterBlock(d, src, dest, filter, x, g << 2);
    }

    // B. Path history, as in V2.
    const VU one = hn::Set(du, 1u);
    for(int g = 0; g < noGroups; g++)
    {
        const VU p = hn::Load(du, &src->path[g << 2]);
        const VU pathA = hn::And(hn::Add(p, p), pathMaskV);
        const VU pathB = hn::Add(pathA, one);
        const int base = ((g >> 1) << 4) + (4 * (g & 1));
        hn::Store(pathA, du, &dest->path[base]);
        hn::Store(pathB, du, &dest->path[base + 8]);
    }

    // B2 is gone: V8 reset the hash table for every next state this step can reach (the
    // two children of every current candidate) with ~2 * noCandidates random stores. V10
    // tags every mark with the step's generation instead: an entry belongs to this step
    // when its high bits equal gen (the caller keeps gen and resets the table when gen
    // wraps), so the reset loop has nothing to do and the walk below only compares the
    // high bits. See the walk's comment for the entry encoding.

    // C. Min cost candidate in the base scan order, as in V2. Costs are sums of squares
    // minus the running minimum, hence never negative; the first scanned slot seeds the
    // minimum.
    float minCost = dest->cost[0];
    int minIdx = 0;
    {
        bool first = true;
        for(int i = 0; i < noCandidates; i++)
        {
            const int base = ((i >> 3) << 4) + (i & 7);
            for(int j = 0; j < 2; j++)
            {
                const int idx = base + (j << 3);
                if(first || dest->cost[idx] < minCost)
                {
                    first = false;
                    minCost = dest->cost[idx];
                    minIdx = idx;
                }
            }
        }
    }
    const int minParent = ((minIdx >> 4) << 3) + (minIdx & 7);
    const int oBit = (src->path[minParent] & latencyMask) ? 1 : 0;

    // D. Prune and compact, as in V2, and compact the survivors' costs and next states
    // with the same mask. Slot s = 4m + j belongs to parent (8 * (m >> 2) + 4 * (m & 1)) + j.
    // Before group m at most 4 * m slots are written, so the 4 lanes CompressStore stores
    // always stay inside the 64 entry buffers. The costs are stored as their raw bits:
    // they are sums of squares minus the running minimum, hence never negative, and a
    // never-negative float compares in the same order as its raw uint32 bits, which lets
    // phase E compare costs with the same uint32 mask type as everything else.
    HWY_ALIGN uint32_t costBuf[64];
    HWY_ALIGN uint32_t stateBuf[64];
    int written = 0;
    const VU oBitTarget = hn::Set(du, (oBit != 0) ? latencyMask : 0u);
    for(int m = 0; m < 16; m++)
    {
        const int baseP = (8 * (m >> 2)) + (4 * (m & 1));
        if(baseP >= noCandidates)
        {
            continue;
        }
        const int baseS = m << 2;

        const VU parents = hn::Iota(du, static_cast<uint32_t>(baseP));
        const MU valid = hn::Lt(parents, hn::Set(du, static_cast<uint32_t>(noCandidates)));
        const VU outVec = hn::And(hn::Load(du, &src->path[baseP]), latencyMaskV);
        MU keep = hn::Eq(outVec, oBitTarget);
        keep = hn::And(keep, valid);

        const VU costs = hn::BitCast(du, hn::Load(d, &dest->cost[baseS]));
        const VU states = hn::And(hn::Load(du, &dest->path[baseS]), trellisMaskV);
        const VU slots = hn::Iota(du, static_cast<uint32_t>(baseS));
        const int w = written;
        written += static_cast<int>(hn::CompressStore(slots, keep, du, &dest->cand[w]));
        hn::CompressStore(costs, keep, du, &costBuf[w]);
        hn::CompressStore(states, keep, du, &stateBuf[w]);
    }

    // E. Selection by sorting on packed keys. E1: pad the slots past the survivors
    // with the +inf bit pattern (it sorts above every finite cost: the costs are sums
    // of squares minus the running minimum, hence never negative and never NaN), then
    // pack each survivor's cost bits and its slot into one uint32 key:
    //     keyBuf[s] = (costBuf[s] & 0xFFFFFFC0) | s
    // The six stolen mantissa bits carry the slot, so the sort needs no payload
    // vectors (half the live vectors and three-op comparators instead of five to six)
    // and the walk reads the slot straight from the key. Quantisation can only reorder
    // costs inside one 64-ULP bucket: a strictly smaller bucket of raw bits is always
    // a strictly smaller cost. V5 restored the exact order inside every such bucket
    // with a stable insertion sort; V8 drops that fixup - its 64-iteration run scan
    // is pure overhead on real signals, bucket runs of length > 1 being rare - so
    // inside a bucket run the keys keep their ascending slot order. The walked order
    // is ascending (bucket, slot); the base's list holds equal costs in descending
    // slot order (its insertIndex puts an equal cost before the existing entries);
    // the sets are the same except inside bucket runs, which the spec allows.
    HWY_ALIGN uint32_t keyBuf[64];
    for(int s = written; s < 64; s++)
    {
        costBuf[s] = 0x7f800000u;
    }
    {
        const VU mKeep = hn::Set(du, 0xFFFFFFC0u);
        const VU laneI = hn::Iota(du, 0u);
        for(int m = 0; m < 16; m++)
        {
            const VU c = hn::Load(du, &costBuf[m << 2]);
            const VU slots = hn::Add(hn::Set(du, static_cast<uint32_t>(m << 2)), laneI);
            hn::Store(hn::Or(hn::And(c, mKeep), slots), du, &keyBuf[m << 2]);
        }
    }

    // E2: the bitonic sorting network over the 64 keys, generated code (the network was
    // verified against a scalar simulation and 200k random trials against real Highway;
    // the payload-free variant is the costs-only network of that verification). The keys
    // are distinct (the slot occupies the six low bits), so the network is an exact
    // ascending sort of (bucket, slot). b* hold the keys.
    // E2. Bitonic sorting network over the 64 packed keys: 21 stages, 672
    // compare-exchanges, unrolled with constant directions. b* hold the keys;
    // slot s is lane s&3 of vector s>>2. The keys are distinct (the slot occupies
    // the six low bits), so the network is an exact ascending sort.
    VU b0 = hn::Load(du, &keyBuf[0]);
    VU b1 = hn::Load(du, &keyBuf[4]);
    VU b2 = hn::Load(du, &keyBuf[8]);
    VU b3 = hn::Load(du, &keyBuf[12]);
    VU b4 = hn::Load(du, &keyBuf[16]);
    VU b5 = hn::Load(du, &keyBuf[20]);
    VU b6 = hn::Load(du, &keyBuf[24]);
    VU b7 = hn::Load(du, &keyBuf[28]);
    VU b8 = hn::Load(du, &keyBuf[32]);
    VU b9 = hn::Load(du, &keyBuf[36]);
    VU b10 = hn::Load(du, &keyBuf[40]);
    VU b11 = hn::Load(du, &keyBuf[44]);
    VU b12 = hn::Load(du, &keyBuf[48]);
    VU b13 = hn::Load(du, &keyBuf[52]);
    VU b14 = hn::Load(du, &keyBuf[56]);
    VU b15 = hn::Load(du, &keyBuf[60]);
    const VS laneS = hn::Iota(dS, 0);
    // The lane masks the minimum lands in, per stage shape (see above). Signed tag:
    // the V12 intra comparators' less-than yields a signed mask (see below).
    const MS mJ1A = hn::Eq(hn::And(laneS, hn::Set(dS, 1)), hn::Set(dS, 0));
    const MS mJ1D = hn::Eq(hn::And(laneS, hn::Set(dS, 1)), hn::Set(dS, 1));
    const MS mJ2A = hn::Lt(laneS, hn::Set(dS, 2));
    const MS mJ2D = hn::Gt(laneS, hn::Set(dS, 1));
    const MS mK2J1 = hn::Or(hn::Eq(laneS, hn::Set(dS, 0)), hn::Eq(laneS, hn::Set(dS, 3)));
    // V12: the intra comparators compare through a signed BitCast view (dS). Every key
    // is below 0x80000000 (the cost bits of non-negative floats, the padding
    // 0x7f800000), so signed and unsigned orderings agree and the output is
    // bit-identical, while Highway lowers the signed less-than to a bare pcmpgtd:
    // unsigned Lt needs a sign-flip trick, two extra pxors per row (352 per step).
    // The cross rows are untouched: their Min/Max already lower to pminud/pmaxud.
    // Stage k=2 j=1: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0); const VS sB = hn::BitCast(dS, b0); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mK2J1, hn::Lt(sB, sVp)); b0 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1); const VS sB = hn::BitCast(dS, b1); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mK2J1, hn::Lt(sB, sVp)); b1 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const VS sB = hn::BitCast(dS, b2); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mK2J1, hn::Lt(sB, sVp)); b2 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const VS sB = hn::BitCast(dS, b3); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mK2J1, hn::Lt(sB, sVp)); b3 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b4); const VS sB = hn::BitCast(dS, b4); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mK2J1, hn::Lt(sB, sVp)); b4 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b5); const VS sB = hn::BitCast(dS, b5); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mK2J1, hn::Lt(sB, sVp)); b5 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b6); const VS sB = hn::BitCast(dS, b6); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mK2J1, hn::Lt(sB, sVp)); b6 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b7); const VS sB = hn::BitCast(dS, b7); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mK2J1, hn::Lt(sB, sVp)); b7 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b8); const VS sB = hn::BitCast(dS, b8); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mK2J1, hn::Lt(sB, sVp)); b8 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b9); const VS sB = hn::BitCast(dS, b9); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mK2J1, hn::Lt(sB, sVp)); b9 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b10); const VS sB = hn::BitCast(dS, b10); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mK2J1, hn::Lt(sB, sVp)); b10 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b11); const VS sB = hn::BitCast(dS, b11); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mK2J1, hn::Lt(sB, sVp)); b11 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b12); const VS sB = hn::BitCast(dS, b12); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mK2J1, hn::Lt(sB, sVp)); b12 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b13); const VS sB = hn::BitCast(dS, b13); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mK2J1, hn::Lt(sB, sVp)); b13 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b14); const VS sB = hn::BitCast(dS, b14); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mK2J1, hn::Lt(sB, sVp)); b14 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b15); const VS sB = hn::BitCast(dS, b15); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mK2J1, hn::Lt(sB, sVp)); b15 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    // Stage k=4 j=2: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b0); const VS sB = hn::BitCast(dS, b0); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b0 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b1); const VS sB = hn::BitCast(dS, b1); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2D, hn::Lt(sB, sVp)); b1 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b2); const VS sB = hn::BitCast(dS, b2); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b2 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b3); const VS sB = hn::BitCast(dS, b3); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2D, hn::Lt(sB, sVp)); b3 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b4); const VS sB = hn::BitCast(dS, b4); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b4 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b5); const VS sB = hn::BitCast(dS, b5); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2D, hn::Lt(sB, sVp)); b5 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b6); const VS sB = hn::BitCast(dS, b6); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b6 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b7); const VS sB = hn::BitCast(dS, b7); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2D, hn::Lt(sB, sVp)); b7 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b8); const VS sB = hn::BitCast(dS, b8); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b8 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b9); const VS sB = hn::BitCast(dS, b9); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2D, hn::Lt(sB, sVp)); b9 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b10); const VS sB = hn::BitCast(dS, b10); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b10 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b11); const VS sB = hn::BitCast(dS, b11); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2D, hn::Lt(sB, sVp)); b11 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b12); const VS sB = hn::BitCast(dS, b12); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b12 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b13); const VS sB = hn::BitCast(dS, b13); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2D, hn::Lt(sB, sVp)); b13 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b14); const VS sB = hn::BitCast(dS, b14); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b14 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b15); const VS sB = hn::BitCast(dS, b15); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2D, hn::Lt(sB, sVp)); b15 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    // Stage k=4 j=1: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0); const VS sB = hn::BitCast(dS, b0); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b0 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1); const VS sB = hn::BitCast(dS, b1); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1D, hn::Lt(sB, sVp)); b1 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const VS sB = hn::BitCast(dS, b2); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b2 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const VS sB = hn::BitCast(dS, b3); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1D, hn::Lt(sB, sVp)); b3 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b4); const VS sB = hn::BitCast(dS, b4); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b4 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b5); const VS sB = hn::BitCast(dS, b5); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1D, hn::Lt(sB, sVp)); b5 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b6); const VS sB = hn::BitCast(dS, b6); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b6 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b7); const VS sB = hn::BitCast(dS, b7); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1D, hn::Lt(sB, sVp)); b7 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b8); const VS sB = hn::BitCast(dS, b8); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b8 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b9); const VS sB = hn::BitCast(dS, b9); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1D, hn::Lt(sB, sVp)); b9 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b10); const VS sB = hn::BitCast(dS, b10); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b10 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b11); const VS sB = hn::BitCast(dS, b11); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1D, hn::Lt(sB, sVp)); b11 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b12); const VS sB = hn::BitCast(dS, b12); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b12 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b13); const VS sB = hn::BitCast(dS, b13); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1D, hn::Lt(sB, sVp)); b13 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b14); const VS sB = hn::BitCast(dS, b14); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b14 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b15); const VS sB = hn::BitCast(dS, b15); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1D, hn::Lt(sB, sVp)); b15 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    // Stage k=8 j=4: vector pairs (m, m+1).
    { const MU lt = hn::Lt(b0, b1); const VU mn = hn::Min(b0, b1); const VU mx = hn::Max(b0, b1); b0 = mn; b1 = mx; }
    { const MU lt = hn::Lt(b2, b3); const VU mn = hn::Min(b2, b3); const VU mx = hn::Max(b2, b3); b2 = mx; b3 = mn; }
    { const MU lt = hn::Lt(b4, b5); const VU mn = hn::Min(b4, b5); const VU mx = hn::Max(b4, b5); b4 = mn; b5 = mx; }
    { const MU lt = hn::Lt(b6, b7); const VU mn = hn::Min(b6, b7); const VU mx = hn::Max(b6, b7); b6 = mx; b7 = mn; }
    { const MU lt = hn::Lt(b8, b9); const VU mn = hn::Min(b8, b9); const VU mx = hn::Max(b8, b9); b8 = mn; b9 = mx; }
    { const MU lt = hn::Lt(b10, b11); const VU mn = hn::Min(b10, b11); const VU mx = hn::Max(b10, b11); b10 = mx; b11 = mn; }
    { const MU lt = hn::Lt(b12, b13); const VU mn = hn::Min(b12, b13); const VU mx = hn::Max(b12, b13); b12 = mn; b13 = mx; }
    { const MU lt = hn::Lt(b14, b15); const VU mn = hn::Min(b14, b15); const VU mx = hn::Max(b14, b15); b14 = mx; b15 = mn; }
    // Stage k=8 j=2: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b0); const VS sB = hn::BitCast(dS, b0); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b0 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b1); const VS sB = hn::BitCast(dS, b1); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b1 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b2); const VS sB = hn::BitCast(dS, b2); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2D, hn::Lt(sB, sVp)); b2 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b3); const VS sB = hn::BitCast(dS, b3); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2D, hn::Lt(sB, sVp)); b3 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b4); const VS sB = hn::BitCast(dS, b4); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b4 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b5); const VS sB = hn::BitCast(dS, b5); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b5 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b6); const VS sB = hn::BitCast(dS, b6); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2D, hn::Lt(sB, sVp)); b6 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b7); const VS sB = hn::BitCast(dS, b7); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2D, hn::Lt(sB, sVp)); b7 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b8); const VS sB = hn::BitCast(dS, b8); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b8 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b9); const VS sB = hn::BitCast(dS, b9); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b9 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b10); const VS sB = hn::BitCast(dS, b10); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2D, hn::Lt(sB, sVp)); b10 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b11); const VS sB = hn::BitCast(dS, b11); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2D, hn::Lt(sB, sVp)); b11 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b12); const VS sB = hn::BitCast(dS, b12); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b12 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b13); const VS sB = hn::BitCast(dS, b13); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b13 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b14); const VS sB = hn::BitCast(dS, b14); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2D, hn::Lt(sB, sVp)); b14 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b15); const VS sB = hn::BitCast(dS, b15); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2D, hn::Lt(sB, sVp)); b15 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    // Stage k=8 j=1: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0); const VS sB = hn::BitCast(dS, b0); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b0 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1); const VS sB = hn::BitCast(dS, b1); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b1 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const VS sB = hn::BitCast(dS, b2); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1D, hn::Lt(sB, sVp)); b2 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const VS sB = hn::BitCast(dS, b3); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1D, hn::Lt(sB, sVp)); b3 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b4); const VS sB = hn::BitCast(dS, b4); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b4 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b5); const VS sB = hn::BitCast(dS, b5); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b5 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b6); const VS sB = hn::BitCast(dS, b6); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1D, hn::Lt(sB, sVp)); b6 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b7); const VS sB = hn::BitCast(dS, b7); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1D, hn::Lt(sB, sVp)); b7 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b8); const VS sB = hn::BitCast(dS, b8); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b8 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b9); const VS sB = hn::BitCast(dS, b9); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b9 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b10); const VS sB = hn::BitCast(dS, b10); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1D, hn::Lt(sB, sVp)); b10 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b11); const VS sB = hn::BitCast(dS, b11); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1D, hn::Lt(sB, sVp)); b11 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b12); const VS sB = hn::BitCast(dS, b12); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b12 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b13); const VS sB = hn::BitCast(dS, b13); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b13 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b14); const VS sB = hn::BitCast(dS, b14); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1D, hn::Lt(sB, sVp)); b14 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b15); const VS sB = hn::BitCast(dS, b15); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1D, hn::Lt(sB, sVp)); b15 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    // Stage k=16 j=8: vector pairs (m, m+2).
    { const MU lt = hn::Lt(b0, b2); const VU mn = hn::Min(b0, b2); const VU mx = hn::Max(b0, b2); b0 = mn; b2 = mx; }
    { const MU lt = hn::Lt(b1, b3); const VU mn = hn::Min(b1, b3); const VU mx = hn::Max(b1, b3); b1 = mn; b3 = mx; }
    { const MU lt = hn::Lt(b4, b6); const VU mn = hn::Min(b4, b6); const VU mx = hn::Max(b4, b6); b4 = mx; b6 = mn; }
    { const MU lt = hn::Lt(b5, b7); const VU mn = hn::Min(b5, b7); const VU mx = hn::Max(b5, b7); b5 = mx; b7 = mn; }
    { const MU lt = hn::Lt(b8, b10); const VU mn = hn::Min(b8, b10); const VU mx = hn::Max(b8, b10); b8 = mn; b10 = mx; }
    { const MU lt = hn::Lt(b9, b11); const VU mn = hn::Min(b9, b11); const VU mx = hn::Max(b9, b11); b9 = mn; b11 = mx; }
    { const MU lt = hn::Lt(b12, b14); const VU mn = hn::Min(b12, b14); const VU mx = hn::Max(b12, b14); b12 = mx; b14 = mn; }
    { const MU lt = hn::Lt(b13, b15); const VU mn = hn::Min(b13, b15); const VU mx = hn::Max(b13, b15); b13 = mx; b15 = mn; }
    // Stage k=16 j=4: vector pairs (m, m+1).
    { const MU lt = hn::Lt(b0, b1); const VU mn = hn::Min(b0, b1); const VU mx = hn::Max(b0, b1); b0 = mn; b1 = mx; }
    { const MU lt = hn::Lt(b2, b3); const VU mn = hn::Min(b2, b3); const VU mx = hn::Max(b2, b3); b2 = mn; b3 = mx; }
    { const MU lt = hn::Lt(b4, b5); const VU mn = hn::Min(b4, b5); const VU mx = hn::Max(b4, b5); b4 = mx; b5 = mn; }
    { const MU lt = hn::Lt(b6, b7); const VU mn = hn::Min(b6, b7); const VU mx = hn::Max(b6, b7); b6 = mx; b7 = mn; }
    { const MU lt = hn::Lt(b8, b9); const VU mn = hn::Min(b8, b9); const VU mx = hn::Max(b8, b9); b8 = mn; b9 = mx; }
    { const MU lt = hn::Lt(b10, b11); const VU mn = hn::Min(b10, b11); const VU mx = hn::Max(b10, b11); b10 = mn; b11 = mx; }
    { const MU lt = hn::Lt(b12, b13); const VU mn = hn::Min(b12, b13); const VU mx = hn::Max(b12, b13); b12 = mx; b13 = mn; }
    { const MU lt = hn::Lt(b14, b15); const VU mn = hn::Min(b14, b15); const VU mx = hn::Max(b14, b15); b14 = mx; b15 = mn; }
    // Stage k=16 j=2: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b0); const VS sB = hn::BitCast(dS, b0); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b0 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b1); const VS sB = hn::BitCast(dS, b1); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b1 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b2); const VS sB = hn::BitCast(dS, b2); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b2 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b3); const VS sB = hn::BitCast(dS, b3); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b3 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b4); const VS sB = hn::BitCast(dS, b4); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2D, hn::Lt(sB, sVp)); b4 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b5); const VS sB = hn::BitCast(dS, b5); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2D, hn::Lt(sB, sVp)); b5 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b6); const VS sB = hn::BitCast(dS, b6); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2D, hn::Lt(sB, sVp)); b6 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b7); const VS sB = hn::BitCast(dS, b7); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2D, hn::Lt(sB, sVp)); b7 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b8); const VS sB = hn::BitCast(dS, b8); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b8 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b9); const VS sB = hn::BitCast(dS, b9); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b9 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b10); const VS sB = hn::BitCast(dS, b10); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b10 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b11); const VS sB = hn::BitCast(dS, b11); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b11 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b12); const VS sB = hn::BitCast(dS, b12); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2D, hn::Lt(sB, sVp)); b12 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b13); const VS sB = hn::BitCast(dS, b13); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2D, hn::Lt(sB, sVp)); b13 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b14); const VS sB = hn::BitCast(dS, b14); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2D, hn::Lt(sB, sVp)); b14 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b15); const VS sB = hn::BitCast(dS, b15); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2D, hn::Lt(sB, sVp)); b15 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    // Stage k=16 j=1: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0); const VS sB = hn::BitCast(dS, b0); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b0 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1); const VS sB = hn::BitCast(dS, b1); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b1 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const VS sB = hn::BitCast(dS, b2); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b2 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const VS sB = hn::BitCast(dS, b3); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b3 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b4); const VS sB = hn::BitCast(dS, b4); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1D, hn::Lt(sB, sVp)); b4 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b5); const VS sB = hn::BitCast(dS, b5); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1D, hn::Lt(sB, sVp)); b5 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b6); const VS sB = hn::BitCast(dS, b6); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1D, hn::Lt(sB, sVp)); b6 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b7); const VS sB = hn::BitCast(dS, b7); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1D, hn::Lt(sB, sVp)); b7 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b8); const VS sB = hn::BitCast(dS, b8); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b8 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b9); const VS sB = hn::BitCast(dS, b9); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b9 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b10); const VS sB = hn::BitCast(dS, b10); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b10 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b11); const VS sB = hn::BitCast(dS, b11); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b11 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b12); const VS sB = hn::BitCast(dS, b12); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1D, hn::Lt(sB, sVp)); b12 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b13); const VS sB = hn::BitCast(dS, b13); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1D, hn::Lt(sB, sVp)); b13 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b14); const VS sB = hn::BitCast(dS, b14); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1D, hn::Lt(sB, sVp)); b14 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b15); const VS sB = hn::BitCast(dS, b15); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1D, hn::Lt(sB, sVp)); b15 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    // Stage k=32 j=16: vector pairs (m, m+4).
    { const MU lt = hn::Lt(b0, b4); const VU mn = hn::Min(b0, b4); const VU mx = hn::Max(b0, b4); b0 = mn; b4 = mx; }
    { const MU lt = hn::Lt(b1, b5); const VU mn = hn::Min(b1, b5); const VU mx = hn::Max(b1, b5); b1 = mn; b5 = mx; }
    { const MU lt = hn::Lt(b2, b6); const VU mn = hn::Min(b2, b6); const VU mx = hn::Max(b2, b6); b2 = mn; b6 = mx; }
    { const MU lt = hn::Lt(b3, b7); const VU mn = hn::Min(b3, b7); const VU mx = hn::Max(b3, b7); b3 = mn; b7 = mx; }
    { const MU lt = hn::Lt(b8, b12); const VU mn = hn::Min(b8, b12); const VU mx = hn::Max(b8, b12); b8 = mx; b12 = mn; }
    { const MU lt = hn::Lt(b9, b13); const VU mn = hn::Min(b9, b13); const VU mx = hn::Max(b9, b13); b9 = mx; b13 = mn; }
    { const MU lt = hn::Lt(b10, b14); const VU mn = hn::Min(b10, b14); const VU mx = hn::Max(b10, b14); b10 = mx; b14 = mn; }
    { const MU lt = hn::Lt(b11, b15); const VU mn = hn::Min(b11, b15); const VU mx = hn::Max(b11, b15); b11 = mx; b15 = mn; }
    // Stage k=32 j=8: vector pairs (m, m+2).
    { const MU lt = hn::Lt(b0, b2); const VU mn = hn::Min(b0, b2); const VU mx = hn::Max(b0, b2); b0 = mn; b2 = mx; }
    { const MU lt = hn::Lt(b1, b3); const VU mn = hn::Min(b1, b3); const VU mx = hn::Max(b1, b3); b1 = mn; b3 = mx; }
    { const MU lt = hn::Lt(b4, b6); const VU mn = hn::Min(b4, b6); const VU mx = hn::Max(b4, b6); b4 = mn; b6 = mx; }
    { const MU lt = hn::Lt(b5, b7); const VU mn = hn::Min(b5, b7); const VU mx = hn::Max(b5, b7); b5 = mn; b7 = mx; }
    { const MU lt = hn::Lt(b8, b10); const VU mn = hn::Min(b8, b10); const VU mx = hn::Max(b8, b10); b8 = mx; b10 = mn; }
    { const MU lt = hn::Lt(b9, b11); const VU mn = hn::Min(b9, b11); const VU mx = hn::Max(b9, b11); b9 = mx; b11 = mn; }
    { const MU lt = hn::Lt(b12, b14); const VU mn = hn::Min(b12, b14); const VU mx = hn::Max(b12, b14); b12 = mx; b14 = mn; }
    { const MU lt = hn::Lt(b13, b15); const VU mn = hn::Min(b13, b15); const VU mx = hn::Max(b13, b15); b13 = mx; b15 = mn; }
    // Stage k=32 j=4: vector pairs (m, m+1).
    { const MU lt = hn::Lt(b0, b1); const VU mn = hn::Min(b0, b1); const VU mx = hn::Max(b0, b1); b0 = mn; b1 = mx; }
    { const MU lt = hn::Lt(b2, b3); const VU mn = hn::Min(b2, b3); const VU mx = hn::Max(b2, b3); b2 = mn; b3 = mx; }
    { const MU lt = hn::Lt(b4, b5); const VU mn = hn::Min(b4, b5); const VU mx = hn::Max(b4, b5); b4 = mn; b5 = mx; }
    { const MU lt = hn::Lt(b6, b7); const VU mn = hn::Min(b6, b7); const VU mx = hn::Max(b6, b7); b6 = mn; b7 = mx; }
    { const MU lt = hn::Lt(b8, b9); const VU mn = hn::Min(b8, b9); const VU mx = hn::Max(b8, b9); b8 = mx; b9 = mn; }
    { const MU lt = hn::Lt(b10, b11); const VU mn = hn::Min(b10, b11); const VU mx = hn::Max(b10, b11); b10 = mx; b11 = mn; }
    { const MU lt = hn::Lt(b12, b13); const VU mn = hn::Min(b12, b13); const VU mx = hn::Max(b12, b13); b12 = mx; b13 = mn; }
    { const MU lt = hn::Lt(b14, b15); const VU mn = hn::Min(b14, b15); const VU mx = hn::Max(b14, b15); b14 = mx; b15 = mn; }
    // Stage k=32 j=2: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b0); const VS sB = hn::BitCast(dS, b0); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b0 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b1); const VS sB = hn::BitCast(dS, b1); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b1 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b2); const VS sB = hn::BitCast(dS, b2); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b2 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b3); const VS sB = hn::BitCast(dS, b3); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b3 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b4); const VS sB = hn::BitCast(dS, b4); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b4 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b5); const VS sB = hn::BitCast(dS, b5); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b5 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b6); const VS sB = hn::BitCast(dS, b6); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b6 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b7); const VS sB = hn::BitCast(dS, b7); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b7 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b8); const VS sB = hn::BitCast(dS, b8); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2D, hn::Lt(sB, sVp)); b8 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b9); const VS sB = hn::BitCast(dS, b9); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2D, hn::Lt(sB, sVp)); b9 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b10); const VS sB = hn::BitCast(dS, b10); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2D, hn::Lt(sB, sVp)); b10 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b11); const VS sB = hn::BitCast(dS, b11); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2D, hn::Lt(sB, sVp)); b11 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b12); const VS sB = hn::BitCast(dS, b12); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2D, hn::Lt(sB, sVp)); b12 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b13); const VS sB = hn::BitCast(dS, b13); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2D, hn::Lt(sB, sVp)); b13 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b14); const VS sB = hn::BitCast(dS, b14); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2D, hn::Lt(sB, sVp)); b14 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b15); const VS sB = hn::BitCast(dS, b15); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2D, hn::Lt(sB, sVp)); b15 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    // Stage k=32 j=1: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0); const VS sB = hn::BitCast(dS, b0); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b0 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1); const VS sB = hn::BitCast(dS, b1); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b1 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const VS sB = hn::BitCast(dS, b2); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b2 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const VS sB = hn::BitCast(dS, b3); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b3 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b4); const VS sB = hn::BitCast(dS, b4); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b4 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b5); const VS sB = hn::BitCast(dS, b5); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b5 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b6); const VS sB = hn::BitCast(dS, b6); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b6 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b7); const VS sB = hn::BitCast(dS, b7); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b7 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b8); const VS sB = hn::BitCast(dS, b8); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1D, hn::Lt(sB, sVp)); b8 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b9); const VS sB = hn::BitCast(dS, b9); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1D, hn::Lt(sB, sVp)); b9 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b10); const VS sB = hn::BitCast(dS, b10); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1D, hn::Lt(sB, sVp)); b10 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b11); const VS sB = hn::BitCast(dS, b11); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1D, hn::Lt(sB, sVp)); b11 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b12); const VS sB = hn::BitCast(dS, b12); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1D, hn::Lt(sB, sVp)); b12 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b13); const VS sB = hn::BitCast(dS, b13); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1D, hn::Lt(sB, sVp)); b13 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b14); const VS sB = hn::BitCast(dS, b14); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1D, hn::Lt(sB, sVp)); b14 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b15); const VS sB = hn::BitCast(dS, b15); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1D, hn::Lt(sB, sVp)); b15 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    // Stage k=64 j=32: vector pairs (m, m+8).
    { const MU lt = hn::Lt(b0, b8); const VU mn = hn::Min(b0, b8); const VU mx = hn::Max(b0, b8); b0 = mn; b8 = mx; }
    { const MU lt = hn::Lt(b1, b9); const VU mn = hn::Min(b1, b9); const VU mx = hn::Max(b1, b9); b1 = mn; b9 = mx; }
    { const MU lt = hn::Lt(b2, b10); const VU mn = hn::Min(b2, b10); const VU mx = hn::Max(b2, b10); b2 = mn; b10 = mx; }
    { const MU lt = hn::Lt(b3, b11); const VU mn = hn::Min(b3, b11); const VU mx = hn::Max(b3, b11); b3 = mn; b11 = mx; }
    { const MU lt = hn::Lt(b4, b12); const VU mn = hn::Min(b4, b12); const VU mx = hn::Max(b4, b12); b4 = mn; b12 = mx; }
    { const MU lt = hn::Lt(b5, b13); const VU mn = hn::Min(b5, b13); const VU mx = hn::Max(b5, b13); b5 = mn; b13 = mx; }
    { const MU lt = hn::Lt(b6, b14); const VU mn = hn::Min(b6, b14); const VU mx = hn::Max(b6, b14); b6 = mn; b14 = mx; }
    { const MU lt = hn::Lt(b7, b15); const VU mn = hn::Min(b7, b15); const VU mx = hn::Max(b7, b15); b7 = mn; b15 = mx; }
    // Stage k=64 j=16: vector pairs (m, m+4).
    { const MU lt = hn::Lt(b0, b4); const VU mn = hn::Min(b0, b4); const VU mx = hn::Max(b0, b4); b0 = mn; b4 = mx; }
    { const MU lt = hn::Lt(b1, b5); const VU mn = hn::Min(b1, b5); const VU mx = hn::Max(b1, b5); b1 = mn; b5 = mx; }
    { const MU lt = hn::Lt(b2, b6); const VU mn = hn::Min(b2, b6); const VU mx = hn::Max(b2, b6); b2 = mn; b6 = mx; }
    { const MU lt = hn::Lt(b3, b7); const VU mn = hn::Min(b3, b7); const VU mx = hn::Max(b3, b7); b3 = mn; b7 = mx; }
    { const MU lt = hn::Lt(b8, b12); const VU mn = hn::Min(b8, b12); const VU mx = hn::Max(b8, b12); b8 = mn; b12 = mx; }
    { const MU lt = hn::Lt(b9, b13); const VU mn = hn::Min(b9, b13); const VU mx = hn::Max(b9, b13); b9 = mn; b13 = mx; }
    { const MU lt = hn::Lt(b10, b14); const VU mn = hn::Min(b10, b14); const VU mx = hn::Max(b10, b14); b10 = mn; b14 = mx; }
    { const MU lt = hn::Lt(b11, b15); const VU mn = hn::Min(b11, b15); const VU mx = hn::Max(b11, b15); b11 = mn; b15 = mx; }
    // Stage k=64 j=8: vector pairs (m, m+2).
    { const MU lt = hn::Lt(b0, b2); const VU mn = hn::Min(b0, b2); const VU mx = hn::Max(b0, b2); b0 = mn; b2 = mx; }
    { const MU lt = hn::Lt(b1, b3); const VU mn = hn::Min(b1, b3); const VU mx = hn::Max(b1, b3); b1 = mn; b3 = mx; }
    { const MU lt = hn::Lt(b4, b6); const VU mn = hn::Min(b4, b6); const VU mx = hn::Max(b4, b6); b4 = mn; b6 = mx; }
    { const MU lt = hn::Lt(b5, b7); const VU mn = hn::Min(b5, b7); const VU mx = hn::Max(b5, b7); b5 = mn; b7 = mx; }
    { const MU lt = hn::Lt(b8, b10); const VU mn = hn::Min(b8, b10); const VU mx = hn::Max(b8, b10); b8 = mn; b10 = mx; }
    { const MU lt = hn::Lt(b9, b11); const VU mn = hn::Min(b9, b11); const VU mx = hn::Max(b9, b11); b9 = mn; b11 = mx; }
    { const MU lt = hn::Lt(b12, b14); const VU mn = hn::Min(b12, b14); const VU mx = hn::Max(b12, b14); b12 = mn; b14 = mx; }
    { const MU lt = hn::Lt(b13, b15); const VU mn = hn::Min(b13, b15); const VU mx = hn::Max(b13, b15); b13 = mn; b15 = mx; }
    // Stage k=64 j=4: vector pairs (m, m+1).
    { const MU lt = hn::Lt(b0, b1); const VU mn = hn::Min(b0, b1); const VU mx = hn::Max(b0, b1); b0 = mn; b1 = mx; }
    { const MU lt = hn::Lt(b2, b3); const VU mn = hn::Min(b2, b3); const VU mx = hn::Max(b2, b3); b2 = mn; b3 = mx; }
    { const MU lt = hn::Lt(b4, b5); const VU mn = hn::Min(b4, b5); const VU mx = hn::Max(b4, b5); b4 = mn; b5 = mx; }
    { const MU lt = hn::Lt(b6, b7); const VU mn = hn::Min(b6, b7); const VU mx = hn::Max(b6, b7); b6 = mn; b7 = mx; }
    { const MU lt = hn::Lt(b8, b9); const VU mn = hn::Min(b8, b9); const VU mx = hn::Max(b8, b9); b8 = mn; b9 = mx; }
    { const MU lt = hn::Lt(b10, b11); const VU mn = hn::Min(b10, b11); const VU mx = hn::Max(b10, b11); b10 = mn; b11 = mx; }
    { const MU lt = hn::Lt(b12, b13); const VU mn = hn::Min(b12, b13); const VU mx = hn::Max(b12, b13); b12 = mn; b13 = mx; }
    { const MU lt = hn::Lt(b14, b15); const VU mn = hn::Min(b14, b15); const VU mx = hn::Max(b14, b15); b14 = mn; b15 = mx; }
    // Stage k=64 j=2: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b0); const VS sB = hn::BitCast(dS, b0); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b0 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b1); const VS sB = hn::BitCast(dS, b1); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b1 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b2); const VS sB = hn::BitCast(dS, b2); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b2 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b3); const VS sB = hn::BitCast(dS, b3); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b3 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b4); const VS sB = hn::BitCast(dS, b4); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b4 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b5); const VS sB = hn::BitCast(dS, b5); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b5 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b6); const VS sB = hn::BitCast(dS, b6); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b6 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b7); const VS sB = hn::BitCast(dS, b7); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b7 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b8); const VS sB = hn::BitCast(dS, b8); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b8 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b9); const VS sB = hn::BitCast(dS, b9); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b9 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b10); const VS sB = hn::BitCast(dS, b10); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b10 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b11); const VS sB = hn::BitCast(dS, b11); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b11 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b12); const VS sB = hn::BitCast(dS, b12); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b12 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b13); const VS sB = hn::BitCast(dS, b13); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b13 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b14); const VS sB = hn::BitCast(dS, b14); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b14 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b15); const VS sB = hn::BitCast(dS, b15); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b15 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    // Stage k=64 j=1: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0); const VS sB = hn::BitCast(dS, b0); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b0 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1); const VS sB = hn::BitCast(dS, b1); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b1 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const VS sB = hn::BitCast(dS, b2); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b2 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const VS sB = hn::BitCast(dS, b3); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b3 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b4); const VS sB = hn::BitCast(dS, b4); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b4 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b5); const VS sB = hn::BitCast(dS, b5); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b5 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b6); const VS sB = hn::BitCast(dS, b6); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b6 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b7); const VS sB = hn::BitCast(dS, b7); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b7 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b8); const VS sB = hn::BitCast(dS, b8); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b8 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b9); const VS sB = hn::BitCast(dS, b9); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b9 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b10); const VS sB = hn::BitCast(dS, b10); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b10 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b11); const VS sB = hn::BitCast(dS, b11); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b11 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b12); const VS sB = hn::BitCast(dS, b12); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b12 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b13); const VS sB = hn::BitCast(dS, b13); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b13 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b14); const VS sB = hn::BitCast(dS, b14); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b14 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b15); const VS sB = hn::BitCast(dS, b15); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b15 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    hn::Store(b0, du, &keyBuf[0]);
    hn::Store(b1, du, &keyBuf[4]);
    hn::Store(b2, du, &keyBuf[8]);
    hn::Store(b3, du, &keyBuf[12]);
    hn::Store(b4, du, &keyBuf[16]);
    hn::Store(b5, du, &keyBuf[20]);
    hn::Store(b6, du, &keyBuf[24]);
    hn::Store(b7, du, &keyBuf[28]);
    hn::Store(b8, du, &keyBuf[32]);
    hn::Store(b9, du, &keyBuf[36]);
    hn::Store(b10, du, &keyBuf[40]);
    hn::Store(b11, du, &keyBuf[44]);
    hn::Store(b12, du, &keyBuf[48]);
    hn::Store(b13, du, &keyBuf[52]);
    hn::Store(b14, du, &keyBuf[56]);
    hn::Store(b15, du, &keyBuf[60]);

    // E3b. The walk in ascending (bucket, slot) order: keyBuf[p] & 63 is the slot of
    // the p-th cheapest survivor (exact within a bucket). The first candidate per next
    // state (the generation-tagged hash table)
    // is kept until maxNoPaths survivors are found - the set the base's hash logic
    // produces (cheapest per state, the lowest slot on exact ties).
    int n = 0;
    for(int p = 0; p < written; p++)
    {
        const uint32_t i = keyBuf[p] & 63u;
        const uint32_t state = stateBuf[i];
        // The hash entry is (gen << 6) | slot: the high bits carry the step's generation,
        // the low six bits the kept slot (slots are < 64). An entry belongs to this step
        // when its high bits equal gen; entries from earlier steps are stale and need no
        // reset, which is why the kernel runs no B2 reset loop. The caller zeroes the
        // table when gen wraps so a stale entry can never match the current generation.
        if(static_cast<uint32_t>(stateHashTable[state]) >> 6 == static_cast<uint32_t>(gen))
        {
            // A cheaper candidate with the same next state was already kept.
            continue;
        }
        const int slot = static_cast<int>(dest->cand[i]);
        src->cand[n] = static_cast<uint32_t>(slot);
        // V11 fuses the base's copyStates into the walk: this survivor's states, cost
        // and path move from dest's slot to src's compact position n here, so the
        // caller runs no second pass over the survivor data. The values and positions
        // are exactly what SDMTrellis::copyStates writes, so the output is unchanged.
        for(int j = 0; j < 8; j++)
        {
            src->states[j][n] = dest->states[j][slot];
        }
        src->cost[n] = dest->cost[slot] - minCost;
        src->path[n] = dest->path[slot];
        stateHashTable[state] = static_cast<int>((static_cast<uint32_t>(gen) << 6) |
            static_cast<uint32_t>(slot));
        if(++n == maxNoPaths)
        {
            break;
        }
    }

    *oBitOut = oBit;
    *minCostOut = minCost;
    *noCandidatesOut = n;
    return true;
#else
    (void)src; (void)dest; (void)filter; (void)x; (void)noCandidates; (void)maxNoPaths;
    (void)pathMask; (void)trellisMask; (void)latencyMask; (void)stateHashTable; (void)gen;
    (void)oBitOut; (void)minCostOut; (void)noCandidatesOut;
    return false;
#endif
}

  //-------------------------------------------------------------------------------------------
// The sorting network of the 8 lane V12 kernel: an exact ascending sort of 64 uint32 keys
// held as 8 vectors of 8 lanes. On return key s is in lane s & 7 of vector s >> 3; the
// keys may be passed in any arrangement.
//
// Inside the network the vectors are the rows and the lanes the columns of a matrix, and
// key index s is lane s >> 3 of vector s & 7 (a column holds 8 consecutive keys):
//   1. Sort every column: a 19 comparator, 8 input network on whole vectors.
//   2. Merge the columns into runs of 16, 32 and 64 keys. Each merge is a bitonic merge
//      in its flip form: the first stage compares key i of a run with key (run - 1 - i),
//      which pairs vector v with vector 7 - v and lane c with lane c ^ L (L = 1, 3, 7);
//      the rest are half cleaners, first between lanes of one vector (2 or 1 apart),
//      then between whole vectors (4, 2, 1 apart).
//   3. Transpose, so that every vector holds 8 consecutive keys.
// All comparators point the same way (the minimum goes to the lower index), so a whole
// vector pair is one Min and one Max with no blend.
//
// Why this shape: the unsigned Min and Max are the scarce operations (two ports on the
// AMD Zen cores), and a stage between lanes of one vector computes both for all 8 lanes
// and then throws half away. The earlier layout (key s in lane s & 7 of vector s >> 3
// throughout, the 4 lane kernel's alternating direction network) ran 15 of its 21 stages
// inside vectors and three of them across the 128 bit halves, where the swap costs 6
// cycles on Zen 2; here 3 stages are inside vectors, 3 are flips and 15 are whole vector
// pairs: 182 Min/Max against 288, and only the last flip and the transpose cross the
// halves. Generated code; the generator ran the same operation list in a scalar model
// against a sort, and the unit test SDMTrellisBlock_V2_Test.V12_8LaneSortNetwork checks
// the compiled network.
#if !HWY_HAVE_SCALABLE && HWY_MAX_BYTES >= 32
HWY_INLINE void sdmTrellisSortKeys64_8Lanes_Network(hn::Vec<hn::FixedTag<uint32_t, 8>>& b0, hn::Vec<hn::FixedTag<uint32_t, 8>>& b1,
    hn::Vec<hn::FixedTag<uint32_t, 8>>& b2, hn::Vec<hn::FixedTag<uint32_t, 8>>& b3,
    hn::Vec<hn::FixedTag<uint32_t, 8>>& b4, hn::Vec<hn::FixedTag<uint32_t, 8>>& b5,
    hn::Vec<hn::FixedTag<uint32_t, 8>>& b6, hn::Vec<hn::FixedTag<uint32_t, 8>>& b7)
{
    const hn::FixedTag<uint32_t, 8> du;
    const hn::FixedTag<uint64_t, 4> du64;
    using VU = hn::Vec<decltype(du)>;
    const hn::Half<decltype(du)> dh;
    using VH = hn::Vec<decltype(dh)>;

    // Columns: vector pairs (0, 2), (1, 3), (4, 6), (5, 7).
    { const VU mn = hn::Min(b0, b2); const VU mx = hn::Max(b0, b2); b0 = mn; b2 = mx; }
    { const VU mn = hn::Min(b1, b3); const VU mx = hn::Max(b1, b3); b1 = mn; b3 = mx; }
    { const VU mn = hn::Min(b4, b6); const VU mx = hn::Max(b4, b6); b4 = mn; b6 = mx; }
    { const VU mn = hn::Min(b5, b7); const VU mx = hn::Max(b5, b7); b5 = mn; b7 = mx; }
    // Columns: vector pairs (0, 4), (1, 5), (2, 6), (3, 7).
    { const VU mn = hn::Min(b0, b4); const VU mx = hn::Max(b0, b4); b0 = mn; b4 = mx; }
    { const VU mn = hn::Min(b1, b5); const VU mx = hn::Max(b1, b5); b1 = mn; b5 = mx; }
    { const VU mn = hn::Min(b2, b6); const VU mx = hn::Max(b2, b6); b2 = mn; b6 = mx; }
    { const VU mn = hn::Min(b3, b7); const VU mx = hn::Max(b3, b7); b3 = mn; b7 = mx; }
    // Columns: vector pairs (0, 1), (2, 3), (4, 5), (6, 7).
    { const VU mn = hn::Min(b0, b1); const VU mx = hn::Max(b0, b1); b0 = mn; b1 = mx; }
    { const VU mn = hn::Min(b2, b3); const VU mx = hn::Max(b2, b3); b2 = mn; b3 = mx; }
    { const VU mn = hn::Min(b4, b5); const VU mx = hn::Max(b4, b5); b4 = mn; b5 = mx; }
    { const VU mn = hn::Min(b6, b7); const VU mx = hn::Max(b6, b7); b6 = mn; b7 = mx; }
    // Columns: vector pairs (2, 4), (3, 5).
    { const VU mn = hn::Min(b2, b4); const VU mx = hn::Max(b2, b4); b2 = mn; b4 = mx; }
    { const VU mn = hn::Min(b3, b5); const VU mx = hn::Max(b3, b5); b3 = mn; b5 = mx; }
    // Columns: vector pairs (1, 4), (3, 6).
    { const VU mn = hn::Min(b1, b4); const VU mx = hn::Max(b1, b4); b1 = mn; b4 = mx; }
    { const VU mn = hn::Min(b3, b6); const VU mx = hn::Max(b3, b6); b3 = mn; b6 = mx; }
    // Columns: vector pairs (1, 2), (3, 4), (5, 6).
    { const VU mn = hn::Min(b1, b2); const VU mx = hn::Max(b1, b2); b1 = mn; b2 = mx; }
    { const VU mn = hn::Min(b3, b4); const VU mx = hn::Max(b3, b4); b3 = mn; b4 = mx; }
    { const VU mn = hn::Min(b5, b6); const VU mx = hn::Max(b5, b6); b5 = mn; b6 = mx; }
    // Merge to runs of 16: flip, lanes c <-> c ^ 1 of vectors (v, 7 - v).
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b7); const VU mn = hn::Min(b0, vp); const VU mx = hn::Max(b0, vp); b0 = hn::OddEven(mx, mn); b7 = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(hn::OddEven(mn, mx)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b6); const VU mn = hn::Min(b1, vp); const VU mx = hn::Max(b1, vp); b1 = hn::OddEven(mx, mn); b6 = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(hn::OddEven(mn, mx)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b5); const VU mn = hn::Min(b2, vp); const VU mx = hn::Max(b2, vp); b2 = hn::OddEven(mx, mn); b5 = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(hn::OddEven(mn, mx)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b4); const VU mn = hn::Min(b3, vp); const VU mx = hn::Max(b3, vp); b3 = hn::OddEven(mx, mn); b4 = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(hn::OddEven(mn, mx)); }
    // Merge to runs of 16: vector pairs (v, v + 4).
    { const VU mn = hn::Min(b0, b4); const VU mx = hn::Max(b0, b4); b0 = mn; b4 = mx; }
    { const VU mn = hn::Min(b1, b5); const VU mx = hn::Max(b1, b5); b1 = mn; b5 = mx; }
    { const VU mn = hn::Min(b2, b6); const VU mx = hn::Max(b2, b6); b2 = mn; b6 = mx; }
    { const VU mn = hn::Min(b3, b7); const VU mx = hn::Max(b3, b7); b3 = mn; b7 = mx; }
    // Merge to runs of 16: vector pairs (v, v + 2).
    { const VU mn = hn::Min(b0, b2); const VU mx = hn::Max(b0, b2); b0 = mn; b2 = mx; }
    { const VU mn = hn::Min(b1, b3); const VU mx = hn::Max(b1, b3); b1 = mn; b3 = mx; }
    { const VU mn = hn::Min(b4, b6); const VU mx = hn::Max(b4, b6); b4 = mn; b6 = mx; }
    { const VU mn = hn::Min(b5, b7); const VU mx = hn::Max(b5, b7); b5 = mn; b7 = mx; }
    // Merge to runs of 16: vector pairs (v, v + 1).
    { const VU mn = hn::Min(b0, b1); const VU mx = hn::Max(b0, b1); b0 = mn; b1 = mx; }
    { const VU mn = hn::Min(b2, b3); const VU mx = hn::Max(b2, b3); b2 = mn; b3 = mx; }
    { const VU mn = hn::Min(b4, b5); const VU mx = hn::Max(b4, b5); b4 = mn; b5 = mx; }
    { const VU mn = hn::Min(b6, b7); const VU mx = hn::Max(b6, b7); b6 = mn; b7 = mx; }
    // Merge to runs of 32: flip, lanes c <-> c ^ 3 of vectors (v, 7 - v).
    { const VU vp = hn::Per4LaneBlockShuffle<0, 1, 2, 3>(b7); const VU mn = hn::Min(b0, vp); const VU mx = hn::Max(b0, vp); b0 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); b7 = hn::Per4LaneBlockShuffle<0, 1, 2, 3>(hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mn), hn::BitCast(du64, mx)))); }
    { const VU vp = hn::Per4LaneBlockShuffle<0, 1, 2, 3>(b6); const VU mn = hn::Min(b1, vp); const VU mx = hn::Max(b1, vp); b1 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); b6 = hn::Per4LaneBlockShuffle<0, 1, 2, 3>(hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mn), hn::BitCast(du64, mx)))); }
    { const VU vp = hn::Per4LaneBlockShuffle<0, 1, 2, 3>(b5); const VU mn = hn::Min(b2, vp); const VU mx = hn::Max(b2, vp); b2 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); b5 = hn::Per4LaneBlockShuffle<0, 1, 2, 3>(hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mn), hn::BitCast(du64, mx)))); }
    { const VU vp = hn::Per4LaneBlockShuffle<0, 1, 2, 3>(b4); const VU mn = hn::Min(b3, vp); const VU mx = hn::Max(b3, vp); b3 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); b4 = hn::Per4LaneBlockShuffle<0, 1, 2, 3>(hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mn), hn::BitCast(du64, mx)))); }
    // Merge to runs of 32: lanes 1 apart, inside each vector.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0); const VU mn = hn::Min(b0, vp); const VU mx = hn::Max(b0, vp); b0 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1); const VU mn = hn::Min(b1, vp); const VU mx = hn::Max(b1, vp); b1 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const VU mn = hn::Min(b2, vp); const VU mx = hn::Max(b2, vp); b2 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const VU mn = hn::Min(b3, vp); const VU mx = hn::Max(b3, vp); b3 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b4); const VU mn = hn::Min(b4, vp); const VU mx = hn::Max(b4, vp); b4 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b5); const VU mn = hn::Min(b5, vp); const VU mx = hn::Max(b5, vp); b5 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b6); const VU mn = hn::Min(b6, vp); const VU mx = hn::Max(b6, vp); b6 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b7); const VU mn = hn::Min(b7, vp); const VU mx = hn::Max(b7, vp); b7 = hn::OddEven(mx, mn); }
    // Merge to runs of 32: vector pairs (v, v + 4).
    { const VU mn = hn::Min(b0, b4); const VU mx = hn::Max(b0, b4); b0 = mn; b4 = mx; }
    { const VU mn = hn::Min(b1, b5); const VU mx = hn::Max(b1, b5); b1 = mn; b5 = mx; }
    { const VU mn = hn::Min(b2, b6); const VU mx = hn::Max(b2, b6); b2 = mn; b6 = mx; }
    { const VU mn = hn::Min(b3, b7); const VU mx = hn::Max(b3, b7); b3 = mn; b7 = mx; }
    // Merge to runs of 32: vector pairs (v, v + 2).
    { const VU mn = hn::Min(b0, b2); const VU mx = hn::Max(b0, b2); b0 = mn; b2 = mx; }
    { const VU mn = hn::Min(b1, b3); const VU mx = hn::Max(b1, b3); b1 = mn; b3 = mx; }
    { const VU mn = hn::Min(b4, b6); const VU mx = hn::Max(b4, b6); b4 = mn; b6 = mx; }
    { const VU mn = hn::Min(b5, b7); const VU mx = hn::Max(b5, b7); b5 = mn; b7 = mx; }
    // Merge to runs of 32: vector pairs (v, v + 1).
    { const VU mn = hn::Min(b0, b1); const VU mx = hn::Max(b0, b1); b0 = mn; b1 = mx; }
    { const VU mn = hn::Min(b2, b3); const VU mx = hn::Max(b2, b3); b2 = mn; b3 = mx; }
    { const VU mn = hn::Min(b4, b5); const VU mx = hn::Max(b4, b5); b4 = mn; b5 = mx; }
    { const VU mn = hn::Min(b6, b7); const VU mx = hn::Max(b6, b7); b6 = mn; b7 = mx; }
    // Merge to runs of 64: flip, lanes c <-> c ^ 7 of vectors (v, 7 - v).
    { const VH xlo = hn::LowerHalf(dh, b0); const VH xhi = hn::UpperHalf(dh, b0); const VH ylo = hn::LowerHalf(dh, b7); const VH yhi = hn::UpperHalf(dh, b7);
      const VH p = hn::Shuffle0123(yhi); const VH q = hn::Shuffle0123(xhi);
      b0 = hn::Combine(du, hn::Shuffle0123(hn::Max(ylo, q)), hn::Min(xlo, p));
      b7 = hn::Combine(du, hn::Shuffle0123(hn::Max(xlo, p)), hn::Min(ylo, q)); }
    { const VH xlo = hn::LowerHalf(dh, b1); const VH xhi = hn::UpperHalf(dh, b1); const VH ylo = hn::LowerHalf(dh, b6); const VH yhi = hn::UpperHalf(dh, b6);
      const VH p = hn::Shuffle0123(yhi); const VH q = hn::Shuffle0123(xhi);
      b1 = hn::Combine(du, hn::Shuffle0123(hn::Max(ylo, q)), hn::Min(xlo, p));
      b6 = hn::Combine(du, hn::Shuffle0123(hn::Max(xlo, p)), hn::Min(ylo, q)); }
    { const VH xlo = hn::LowerHalf(dh, b2); const VH xhi = hn::UpperHalf(dh, b2); const VH ylo = hn::LowerHalf(dh, b5); const VH yhi = hn::UpperHalf(dh, b5);
      const VH p = hn::Shuffle0123(yhi); const VH q = hn::Shuffle0123(xhi);
      b2 = hn::Combine(du, hn::Shuffle0123(hn::Max(ylo, q)), hn::Min(xlo, p));
      b5 = hn::Combine(du, hn::Shuffle0123(hn::Max(xlo, p)), hn::Min(ylo, q)); }
    { const VH xlo = hn::LowerHalf(dh, b3); const VH xhi = hn::UpperHalf(dh, b3); const VH ylo = hn::LowerHalf(dh, b4); const VH yhi = hn::UpperHalf(dh, b4);
      const VH p = hn::Shuffle0123(yhi); const VH q = hn::Shuffle0123(xhi);
      b3 = hn::Combine(du, hn::Shuffle0123(hn::Max(ylo, q)), hn::Min(xlo, p));
      b4 = hn::Combine(du, hn::Shuffle0123(hn::Max(xlo, p)), hn::Min(ylo, q)); }
    // Merge to runs of 64: lanes 2 apart, inside each vector.
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b0); const VU mn = hn::Min(b0, vp); const VU mx = hn::Max(b0, vp); b0 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b1); const VU mn = hn::Min(b1, vp); const VU mx = hn::Max(b1, vp); b1 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b2); const VU mn = hn::Min(b2, vp); const VU mx = hn::Max(b2, vp); b2 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b3); const VU mn = hn::Min(b3, vp); const VU mx = hn::Max(b3, vp); b3 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b4); const VU mn = hn::Min(b4, vp); const VU mx = hn::Max(b4, vp); b4 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b5); const VU mn = hn::Min(b5, vp); const VU mx = hn::Max(b5, vp); b5 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b6); const VU mn = hn::Min(b6, vp); const VU mx = hn::Max(b6, vp); b6 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b7); const VU mn = hn::Min(b7, vp); const VU mx = hn::Max(b7, vp); b7 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); }
    // Merge to runs of 64: lanes 1 apart, inside each vector.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0); const VU mn = hn::Min(b0, vp); const VU mx = hn::Max(b0, vp); b0 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1); const VU mn = hn::Min(b1, vp); const VU mx = hn::Max(b1, vp); b1 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const VU mn = hn::Min(b2, vp); const VU mx = hn::Max(b2, vp); b2 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const VU mn = hn::Min(b3, vp); const VU mx = hn::Max(b3, vp); b3 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b4); const VU mn = hn::Min(b4, vp); const VU mx = hn::Max(b4, vp); b4 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b5); const VU mn = hn::Min(b5, vp); const VU mx = hn::Max(b5, vp); b5 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b6); const VU mn = hn::Min(b6, vp); const VU mx = hn::Max(b6, vp); b6 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b7); const VU mn = hn::Min(b7, vp); const VU mx = hn::Max(b7, vp); b7 = hn::OddEven(mx, mn); }
    // Merge to runs of 64: vector pairs (v, v + 4).
    { const VU mn = hn::Min(b0, b4); const VU mx = hn::Max(b0, b4); b0 = mn; b4 = mx; }
    { const VU mn = hn::Min(b1, b5); const VU mx = hn::Max(b1, b5); b1 = mn; b5 = mx; }
    { const VU mn = hn::Min(b2, b6); const VU mx = hn::Max(b2, b6); b2 = mn; b6 = mx; }
    { const VU mn = hn::Min(b3, b7); const VU mx = hn::Max(b3, b7); b3 = mn; b7 = mx; }
    // Merge to runs of 64: vector pairs (v, v + 2).
    { const VU mn = hn::Min(b0, b2); const VU mx = hn::Max(b0, b2); b0 = mn; b2 = mx; }
    { const VU mn = hn::Min(b1, b3); const VU mx = hn::Max(b1, b3); b1 = mn; b3 = mx; }
    { const VU mn = hn::Min(b4, b6); const VU mx = hn::Max(b4, b6); b4 = mn; b6 = mx; }
    { const VU mn = hn::Min(b5, b7); const VU mx = hn::Max(b5, b7); b5 = mn; b7 = mx; }
    // Merge to runs of 64: vector pairs (v, v + 1).
    { const VU mn = hn::Min(b0, b1); const VU mx = hn::Max(b0, b1); b0 = mn; b1 = mx; }
    { const VU mn = hn::Min(b2, b3); const VU mx = hn::Max(b2, b3); b2 = mn; b3 = mx; }
    { const VU mn = hn::Min(b4, b5); const VU mx = hn::Max(b4, b5); b4 = mn; b5 = mx; }
    { const VU mn = hn::Min(b6, b7); const VU mx = hn::Max(b6, b7); b6 = mn; b7 = mx; }
    // Transpose: vector m takes the sorted keys 8m .. 8m+7.
    const VU t0 = hn::InterleaveLower(du, b0, b1);
    const VU t1 = hn::InterleaveUpper(du, b0, b1);
    const VU t2 = hn::InterleaveLower(du, b2, b3);
    const VU t3 = hn::InterleaveUpper(du, b2, b3);
    const VU t4 = hn::InterleaveLower(du, b4, b5);
    const VU t5 = hn::InterleaveUpper(du, b4, b5);
    const VU t6 = hn::InterleaveLower(du, b6, b7);
    const VU t7 = hn::InterleaveUpper(du, b6, b7);
    const VU u0 = hn::BitCast(du, hn::InterleaveLower(du64, hn::BitCast(du64, t0), hn::BitCast(du64, t2)));
    const VU u1 = hn::BitCast(du, hn::InterleaveUpper(du64, hn::BitCast(du64, t0), hn::BitCast(du64, t2)));
    const VU u2 = hn::BitCast(du, hn::InterleaveLower(du64, hn::BitCast(du64, t1), hn::BitCast(du64, t3)));
    const VU u3 = hn::BitCast(du, hn::InterleaveUpper(du64, hn::BitCast(du64, t1), hn::BitCast(du64, t3)));
    const VU u4 = hn::BitCast(du, hn::InterleaveLower(du64, hn::BitCast(du64, t4), hn::BitCast(du64, t6)));
    const VU u5 = hn::BitCast(du, hn::InterleaveUpper(du64, hn::BitCast(du64, t4), hn::BitCast(du64, t6)));
    const VU u6 = hn::BitCast(du, hn::InterleaveLower(du64, hn::BitCast(du64, t5), hn::BitCast(du64, t7)));
    const VU u7 = hn::BitCast(du, hn::InterleaveUpper(du64, hn::BitCast(du64, t5), hn::BitCast(du64, t7)));
    b0 = hn::ConcatLowerLower(du, u4, u0);
    b1 = hn::ConcatLowerLower(du, u5, u1);
    b2 = hn::ConcatLowerLower(du, u6, u2);
    b3 = hn::ConcatLowerLower(du, u7, u3);
    b4 = hn::ConcatUpperUpper(du, u4, u0);
    b5 = hn::ConcatUpperUpper(du, u5, u1);
    b6 = hn::ConcatUpperUpper(du, u6, u2);
    b7 = hn::ConcatUpperUpper(du, u7, u3);
}
#endif

  //-------------------------------------------------------------------------------------------
// The network on its own, for the unit test. keys holds 64 values and need not be aligned.
bool sdmTrellisSortKeys64_8Lanes_Impl(uint32_t *keys)
{
#if !HWY_HAVE_SCALABLE && HWY_MAX_BYTES >= 32
    const hn::FixedTag<uint32_t, 8> du;
    hn::Vec<decltype(du)> b0 = hn::LoadU(du, &keys[0]);
    hn::Vec<decltype(du)> b1 = hn::LoadU(du, &keys[8]);
    hn::Vec<decltype(du)> b2 = hn::LoadU(du, &keys[16]);
    hn::Vec<decltype(du)> b3 = hn::LoadU(du, &keys[24]);
    hn::Vec<decltype(du)> b4 = hn::LoadU(du, &keys[32]);
    hn::Vec<decltype(du)> b5 = hn::LoadU(du, &keys[40]);
    hn::Vec<decltype(du)> b6 = hn::LoadU(du, &keys[48]);
    hn::Vec<decltype(du)> b7 = hn::LoadU(du, &keys[56]);
    sdmTrellisSortKeys64_8Lanes_Network(b0, b1, b2, b3, b4, b5, b6, b7);
    hn::StoreU(b0, du, &keys[0]);
    hn::StoreU(b1, du, &keys[8]);
    hn::StoreU(b2, du, &keys[16]);
    hn::StoreU(b3, du, &keys[24]);
    hn::StoreU(b4, du, &keys[32]);
    hn::StoreU(b5, du, &keys[40]);
    hn::StoreU(b6, du, &keys[48]);
    hn::StoreU(b7, du, &keys[56]);
    return true;
#else
    (void)keys;
    return false;
#endif
}

  //-------------------------------------------------------------------------------------------
// Helpers of the 8 lane kernels below.
//
// The upper halves: a rule every change to the 8 lane kernels and these helpers has to
// keep. MSVC compiles this file without /arch:AVX2 (the AVX2 target is chosen at run
// time), so whatever is not a Highway operation is legacy SSE code: scalar float
// arithmetic, and the saves and restores of xmm6 .. xmm15 at function entry and exit. A
// legacy SSE instruction that runs while the upper half of a 256 bit register is in use
// costs a state transition, and so does the next 256 bit instruction after it: measured
// on an AMD Zen 2 core, the two together took 30% of the 16 path kernel's step. The
// compiler puts a vzeroupper in front of the SSE code, but not always in the right
// place: an earlier version of the kernels took the minimum cost with a 256 bit
// ReduceMin, and MSVC reloaded that vector after the vzeroupper to get at the scalar, so
// the kernel returned with the upper halves in use. Hence:
//   - no scalar is taken from a 256 bit vector. The reductions end on the 128 bit halves
//     (sdmTrellisMinOfLanes_8Lanes, sdmTrellisCountMasks_8Lanes).
//   - nothing that takes or returns a vector is a lambda or an out of line function: a
//     real call with vector arguments is SSE code around 256 bit values. The helpers are
//     HWY_INLINE functions.
// The check is the disassembly of the kernels: after an instruction that writes a ymm
// register there has to be a vzeroupper before the next non VEX instruction, call or ret.
#if !HWY_HAVE_SCALABLE && HWY_MAX_BYTES >= 32

// The survivor records of the 8 lane kernels: what a survivor takes over, laid out so
// that the copy back (phase F) needs no lane crossing permute. A record is a quad of 4
// values (16 bytes). Per parent there are two, shared by its children:
//     shared plane 0: d1, d2, d3, d4          shared plane 1: d5, d6, d7, (unused)
// and one per child:
//     child plane: state 0, cost, path, (unused)
//
// sdmTrellisStoreRecords_8Lanes writes the quads of one plane for 8 lanes: r0 .. r3 hold
// the four values, and two rounds of interleaves inside the 128 bit blocks transpose them
// into the quads. The four vectors stored are (quad 0 | quad 4), (quad 1 | quad 5),
// (quad 2 | quad 6) and (quad 3 | quad 7), stride floats apart, so the quad of lane l is
// at float offset (l & 3) * stride + (l & 4) from rec.
//
// The shared planes store a group of 8 parents with stride 8, 32 floats per group. The
// child plane stores child A with stride 16 and child B with stride 16 from 8 floats
// further on, 64 floats per group. For slot s = 16g + 8c + l (child c of parent 8g + l)
// that puts the quads at the float offsets
//     shared: 32g + 8 * (l & 3) + (l & 4)
//     child:  64g + 16 * (l & 3) + 8c + (l & 4)
// of their planes. c_sdmTrellisSurvivorCodes_8Lanes.code[s] holds both, the shared offset
// in bits 0..7 and the child offset in bits 8..15: the walk looks the code of a survivor
// up, and the copy back addresses the records with it.
struct SDMTrellisSurvivorCodes_8Lanes
{
    uint32_t code[64];
    constexpr SDMTrellisSurvivorCodes_8Lanes() : code()
    {
        for(int s = 0; s < 64; s++)
        {
            const int g = s >> 4;
            const int c = (s >> 3) & 1;
            const int l = s & 7;
            const int shared = (g << 5) + ((l & 3) << 3) + (l & 4);
            const int child = (g << 6) + ((l & 3) << 4) + (c << 3) + (l & 4);
            code[s] = static_cast<uint32_t>(shared | (child << 8));
        }
    }
};
constexpr SDMTrellisSurvivorCodes_8Lanes c_sdmTrellisSurvivorCodes_8Lanes;

template <class V> HWY_INLINE void sdmTrellisStoreRecords_8Lanes(V r0, V r1, V r2, V r3, float *rec, int stride)
{
    const hn::FixedTag<float, 8> d;
    const V t0 = hn::InterleaveLower(d, r0, r2);
    const V t1 = hn::InterleaveLower(d, r1, r3);
    const V t2 = hn::InterleaveUpper(d, r0, r2);
    const V t3 = hn::InterleaveUpper(d, r1, r3);
    hn::Store(hn::InterleaveLower(d, t0, t1), d, rec);
    hn::Store(hn::InterleaveUpper(d, t0, t1), d, rec + stride);
    hn::Store(hn::InterleaveLower(d, t2, t3), d, rec + 2 * stride);
    hn::Store(hn::InterleaveUpper(d, t2, t3), d, rec + 3 * stride);
}

// The reverse for 8 survivors: survivor j's quad is at float offset
// (code[j] >> shift) & 255 of rec, and f0 .. f3 receive the four values of the plane,
// survivor j in lane j.
template <class V> HWY_INLINE void sdmTrellisLoadRecords_8Lanes(const float *rec, const uint32_t *code, int shift,
    V& f0, V& f1, V& f2, V& f3)
{
    const hn::FixedTag<float, 8> d;
    const hn::Half<decltype(d)> dh;
    const V x0 = hn::Combine(d, hn::Load(dh, rec + ((code[4] >> shift) & 255u)), hn::Load(dh, rec + ((code[0] >> shift) & 255u)));
    const V x1 = hn::Combine(d, hn::Load(dh, rec + ((code[5] >> shift) & 255u)), hn::Load(dh, rec + ((code[1] >> shift) & 255u)));
    const V x2 = hn::Combine(d, hn::Load(dh, rec + ((code[6] >> shift) & 255u)), hn::Load(dh, rec + ((code[2] >> shift) & 255u)));
    const V x3 = hn::Combine(d, hn::Load(dh, rec + ((code[7] >> shift) & 255u)), hn::Load(dh, rec + ((code[3] >> shift) & 255u)));
    const V t0 = hn::InterleaveLower(d, x0, x2);
    const V t1 = hn::InterleaveLower(d, x1, x3);
    const V t2 = hn::InterleaveUpper(d, x0, x2);
    const V t3 = hn::InterleaveUpper(d, x1, x3);
    f0 = hn::InterleaveLower(d, t0, t1);
    f1 = hn::InterleaveUpper(d, t0, t1);
    f2 = hn::InterleaveLower(d, t2, t3);
    f3 = hn::InterleaveUpper(d, t2, t3);
}

// Phases A and B of the 8 lane kernels for the group g of parents 8g .. 8g+7.
//
// A is sdmCalcTrellisFilterBlock for 8 float lanes, inlined. The arithmetic is that
// template's, operation for operation and in the same order, so the values are the same;
// see the template for the derivation. An out of line call costs a vzeroupper, the save
// and restore of ten vector registers and a stack check per group of 8 parents, and the
// kernel's own vector constants have to be reloaded after it.
//
// What it writes differs from the template. The costs of the 16 children go to
// dest->cost, slots 16g .. 16g+7 for child A and 16g+8 .. 16g+15 for child B: phases C
// and D read them as vectors. The filter states go to the survivor records and not to
// dest->states, which the 8 lane kernels leave untouched. rec holds the two shared
// planes of planeFloats floats each and then the child plane of twice that.
//
// B, the path history, is here because the records take the paths as well. They also go
// to dest->path, at the slots of the costs, where the walk reads them.
HWY_INLINE void sdmTrellisCalc_8Lanes(const SDMTrellisStates_Float *src, SDMTrellisStates_Float *dest,
    const SDMTrellisBlockFilter_Float *filter, float x, int g,
    hn::Vec<hn::FixedTag<uint32_t, 8>> pathMaskV, float *rec, int planeFloats)
{
    const hn::FixedTag<float, 8> d;
    const hn::FixedTag<uint32_t, 8> du;
    using V = hn::Vec<decltype(d)>;
    using VU = hn::Vec<decltype(du)>;
    const int fromPathIndex = g << 3;
    const int toPathIndexA = g << 4;
    const int toPathIndexB = toPathIndexA + 8;
    float *recShared = rec + (g << 5);
    float *recChild = rec + 2 * planeFloats + (g << 6);
    const V xV = hn::Set(d, x);
    const V one = hn::Set(d, 1.0f);

    const V s0 = hn::Load(d, &src->states[0][fromPathIndex]);
    const V s1 = hn::Load(d, &src->states[1][fromPathIndex]);
    const V s2 = hn::Load(d, &src->states[2][fromPathIndex]);
    const V s3 = hn::Load(d, &src->states[3][fromPathIndex]);
    const V s4 = hn::Load(d, &src->states[4][fromPathIndex]);
    const V s5 = hn::Load(d, &src->states[5][fromPathIndex]);
    const V s6 = hn::Load(d, &src->states[6][fromPathIndex]);
    const V s7 = hn::Load(d, &src->states[7][fromPathIndex]);

    // d0 = x + s0 - g0 * s1; the quantiser input v accumulates a[k] * dk on top of x.
    const V d0 = hn::NegMulAdd(hn::Load(d, &filter->g[0][0]), s1, hn::Add(s0, xV));
    V v = hn::MulAdd(hn::Load(d, &filter->a[0][0]), d0, xV);

    const V d1 = hn::Add(s0, s1);
    v = hn::MulAdd(hn::Load(d, &filter->a[1][0]), d1, v);

    const V d2 = hn::NegMulAdd(hn::Load(d, &filter->g[1][0]), s3, hn::Add(s1, s2));
    v = hn::MulAdd(hn::Load(d, &filter->a[2][0]), d2, v);

    const V d3 = hn::Add(s2, s3);
    v = hn::MulAdd(hn::Load(d, &filter->a[3][0]), d3, v);

    const V d4 = hn::NegMulAdd(hn::Load(d, &filter->g[2][0]), s5, hn::Add(s3, s4));
    v = hn::MulAdd(hn::Load(d, &filter->a[4][0]), d4, v);
    sdmTrellisStoreRecords_8Lanes(d1, d2, d3, d4, recShared, 8);

    const V d5 = hn::Add(s4, s5);
    v = hn::MulAdd(hn::Load(d, &filter->a[5][0]), d5, v);

    const V d6 = hn::NegMulAdd(hn::Load(d, &filter->g[3][0]), s7, hn::Add(s5, s6));
    v = hn::MulAdd(hn::Load(d, &filter->a[6][0]), d6, v);

    const V d7 = hn::Add(s6, s7);
    v = hn::MulAdd(hn::Load(d, &filter->a[7][0]), d7, v);
    sdmTrellisStoreRecords_8Lanes(d5, d6, d7, d7, recShared + planeFloats, 8);

    // The path cost is the accumulated squared quantisation error (v - y)^2, the output
    // y being -1 for child A and +1 for child B.
    const V costSrc = hn::Load(d, &src->cost[fromPathIndex]);
    const V vA = hn::Add(v, one);
    const V costA = hn::MulAdd(vA, vA, costSrc);
    hn::Store(costA, d, &dest->cost[toPathIndexA]);
    const V vB = hn::Sub(v, one);
    const V costB = hn::MulAdd(vB, vB, costSrc);
    hn::Store(costB, d, &dest->cost[toPathIndexB]);

    // B. Path history.
    const VU p = hn::Load(du, &src->path[fromPathIndex]);
    const VU pathA = hn::And(hn::Add(p, p), pathMaskV);
    const VU pathB = hn::Add(pathA, hn::Set(du, 1u));
    hn::Store(pathA, du, &dest->path[toPathIndexA]);
    hn::Store(pathB, du, &dest->path[toPathIndexB]);

    // The child records. State 0 takes the feedback of the output bit: +1 for child A
    // (bit -1), -1 for child B (bit +1). The path travels as a bit pattern: it is only
    // ever moved.
    const V pathBitsA = hn::BitCast(d, pathA);
    const V pathBitsB = hn::BitCast(d, pathB);
    sdmTrellisStoreRecords_8Lanes(hn::Add(d0, one), costA, pathBitsA, pathBitsA, recChild, 16);
    sdmTrellisStoreRecords_8Lanes(hn::Sub(d0, one), costB, pathBitsB, pathBitsB, recChild + 8, 16);
}

// All four lanes of the result hold the minimum of the 8 lanes of v. The reduction runs
// on the 128 bit halves: Highway's 256 bit ReduceMin swaps the halves with a lane
// crossing permute (6 cycles on Zen 2), and its scalar result would be the low lane of a
// 256 bit register (see the note on the upper halves above).
template <class DH, class V> HWY_INLINE hn::Vec<DH> sdmTrellisMinOfLanes_8Lanes(DH dh, V v)
{
    hn::Vec<DH> m = hn::Min(hn::LowerHalf(dh, v), hn::UpperHalf(dh, v));
    m = hn::Min(m, hn::Shuffle1032(m));
    return hn::Min(m, hn::Shuffle2301(m));
}

// The number of true lanes in the masks added up in maskSum (as vectors: a true lane is
// -1). A vector sum on the 128 bit halves: CountTrue goes through a population count,
// which is a 25 instruction bit trick where the compiler has no popcnt to use (MSVC
// without /arch:AVX).
HWY_INLINE int sdmTrellisCountMasks_8Lanes(hn::Vec<hn::FixedTag<uint32_t, 8>> maskSum)
{
    const hn::FixedTag<uint32_t, 4> dh;
    hn::Vec<decltype(dh)> s = hn::Add(hn::LowerHalf(dh, maskSum), hn::UpperHalf(dh, maskSum));
    s = hn::Add(s, hn::Shuffle1032(s));
    s = hn::Add(s, hn::Shuffle2301(s));
    return static_cast<int>(0u - hn::GetLane(s));
}

// Phase C for the parents 8g .. 8g+7 (slots 16g .. 16g+15): minV holds the running
// minimum of each lane over the valid slots (invalid parents read as +inf) and ordV the
// scan position of that minimum, with a flag in its low bit:
//     ord = 2 * (16 * group + 2 * lane + child) + (parent's latency bits are zero)
// The position ascends in the order the scalar scan of the 4 lane kernel visits the
// slots (parent ascending, child A then B). The strict less-than keeps the first minimum
// of a lane; across the lanes the smallest ord among the lanes holding the overall
// minimum is the first one in scan order. The flag rides along: it is what the step
// needs from the minimum's parent (the output bit), so the kernel does not have to move
// the position to a general register and load the parent's path with it. isZero is the
// flag of the 8 parents as a vector mask.
HWY_INLINE void sdmTrellisMinScan_8Lanes(const SDMTrellisStates_Float *dest, int g,
    hn::Mask<hn::FixedTag<uint32_t, 8>> valid, hn::Vec<hn::FixedTag<uint32_t, 8>> isZero,
    hn::Vec<hn::FixedTag<float, 8>>& minV, hn::Vec<hn::FixedTag<uint32_t, 8>>& ordV)
{
    const hn::FixedTag<float, 8> d;
    const hn::FixedTag<uint32_t, 8> du;
    using VF = hn::Vec<decltype(d)>;
    using VU = hn::Vec<decltype(du)>;
    const VF inf = hn::Inf(d);
    const hn::Mask<decltype(d)> validF = hn::RebindMask(d, valid);
    // 4 * parent is the position of child A; subtracting the mask (-1) adds the flag.
    const VU ordA = hn::Sub(hn::ShiftLeft<2>(hn::Iota(du, static_cast<uint32_t>(g << 3))), isZero);

    const VF costA = hn::IfThenElse(validF, hn::Load(d, &dest->cost[g << 4]), inf);
    ordV = hn::IfThenElse(hn::RebindMask(du, hn::Lt(costA, minV)), ordA, ordV);
    minV = hn::Min(costA, minV);

    const VF costB = hn::IfThenElse(validF, hn::Load(d, &dest->cost[(g << 4) + 8]), inf);
    ordV = hn::IfThenElse(hn::RebindMask(du, hn::Lt(costB, minV)), hn::Add(ordA, hn::Set(du, 2u)), ordV);
    minV = hn::Min(costB, minV);
}

// The keep mask of phase D for 8 parents: a parent is kept when it is valid and its
// latency bits (latency = path & latencyMask) equal the output bit's pattern, which is
// zero when the minimum's parent has them zero (minIsZero, all lanes alike) and
// latencyMask otherwise.
HWY_INLINE hn::Mask<hn::FixedTag<uint32_t, 8>> sdmTrellisKeep_8Lanes(hn::Vec<hn::FixedTag<uint32_t, 8>> latency,
    hn::Vec<hn::FixedTag<uint32_t, 8>> isZero, hn::Vec<hn::FixedTag<uint32_t, 8>> latencyMaskV,
    hn::Vec<hn::FixedTag<uint32_t, 8>> minIsZero, hn::Mask<hn::FixedTag<uint32_t, 8>> valid)
{
    const hn::FixedTag<uint32_t, 8> du;
    const hn::Vec<decltype(du)> isFull = hn::VecFromMask(du, hn::Eq(latency, latencyMaskV));
    return hn::And(hn::MaskFromVec(hn::IfVecThenElse(minIsZero, isZero, isFull)), valid);
}

// The sort keys of the 8 candidate slots baseS .. baseS+7:
//     (cost bits & 0xFFFFFFC0) | slot     for a kept candidate,
//     (+inf bits) | slot                  for a pruned or invalid one,
// so the pruned slots sort above every kept one. The costs are never negative, so their
// raw bits order as uint32.
HWY_INLINE hn::Vec<hn::FixedTag<uint32_t, 8>> sdmTrellisSortKeys_8Lanes(const SDMTrellisStates_Float *dest,
    int baseS, hn::Mask<hn::FixedTag<uint32_t, 8>> keep)
{
    const hn::FixedTag<float, 8> d;
    const hn::FixedTag<uint32_t, 8> du;
    const hn::Vec<decltype(du)> costs = hn::BitCast(du, hn::Load(d, &dest->cost[baseS]));
    const hn::Vec<decltype(du)> slots = hn::Iota(du, static_cast<uint32_t>(baseS));
    return hn::Or(hn::IfThenElse(keep, hn::And(costs, hn::Set(du, 0xFFFFFFC0u)), hn::Set(du, 0x7f800000u)), slots);
}

// The walk of the 8 lane kernels: keyBuf holds the sorted keys, keyBuf[p] & 63 being the
// slot of the p-th cheapest kept candidate, and written is the number of kept candidates.
// The first candidate per next state is kept until maxNoPaths survivors are found.
// Returns the number of survivors. The walk only selects: survivors[n] receives the
// record code of survivor n (c_sdmTrellisSurvivorCodes_8Lanes), and the copy back moves
// the survivors. The entries up to the next multiple of 8 are filled with survivor 0's
// code, as the copy back handles 8 survivors at a time.
//
// The hash entry is (gen << 6) | slot; it belongs to this step when its high bits equal
// gen (see the 4 lane kernel's walk). The loop has no branch on the duplicate test: a
// duplicate is unpredictable, and a mispredicted branch costs more than the few
// instructions it skips. Every candidate marks its state (a duplicate rewrites the mark
// with the same generation; only the generation is ever compared) and writes its code to
// survivors[n], and n moves on only for a new state, so a duplicate's code is overwritten
// by the next candidate. The mark does not depend on the entry read, so a later read of
// the same entry can take it straight from the store.
HWY_INLINE int sdmTrellisWalk_8Lanes(const uint32_t *keyBuf, int written, const SDMTrellisStates_Float *dest,
    uint32_t trellisMask, int *stateHashTable, int gen, int maxNoPaths, uint32_t *survivors)
{
    const uint32_t tag = static_cast<uint32_t>(gen) << 6;
    const size_t noKeys = static_cast<size_t>(written);
    const size_t maxSurvivors = static_cast<size_t>(maxNoPaths);
    size_t n = 0;
    for(size_t p = 0; p < noKeys; p++)
    {
        const uint32_t slot = keyBuf[p] & 63u;
        const uint32_t state = dest->path[slot] & trellisMask;
        const size_t isNew = (static_cast<uint32_t>(stateHashTable[state]) >> 6 != static_cast<uint32_t>(gen)) ? 1 : 0;
        stateHashTable[state] = static_cast<int>(tag | slot);
        survivors[n] = c_sdmTrellisSurvivorCodes_8Lanes.code[slot];
        n += isNew;
        if(n == maxSurvivors)
        {
            break;
        }
    }
    for(size_t j = n; (j & 7) != 0; j++)
    {
        survivors[j] = survivors[0];
    }
    return static_cast<int>(n);
}

// The copy back of the 8 lane kernels: moves the survivors to src's compact positions, 8
// survivors per vector, as SDMTrellis::copyStates does one value at a time. survivors
// holds the record codes the walk wrote, rec the survivor records of phase A and kGroups
// is the number of groups of 8 parents (2 for the 16 path kernel, 4 for the 32 path
// kernel). A survivor takes states 1..7 from the shared records of its parent, and state
// 0, the cost and the path from its own child record; the cost has minCost subtracted,
// as in the 4 lane kernel's walk.
//
// All 8 lanes of a vector are written. The lanes past the last survivor repeat survivor
// 0 (the walk pads the codes), so they hold ordinary values; they are never read as
// survivors, as the next step masks the parents >= noCandidates.
//
// Why records. A survivor's values sit in one lane of 10 different vectors of its
// parent's group, and any of the kGroups groups can hold it: picking 8 survivors out of
// the vectors directly takes a lane crossing permute per group and value (48 of them for
// 16 paths, 192 for 32), and that permute is slow on the AMD Zen cores (two cycles each
// on Zen 2). Moving one survivor at a time takes 10 scalar stores each. The records turn
// both sides into 4 by 4 transposes inside the 128 bit blocks: 8 interleaves and 4 stores
// per plane in phase A, 8 loads and 8 interleaves per plane here. The codes are scalars
// from the walk to the addresses of the loads: a vector load of what the walk has just
// stored one value at a time would have to wait for those stores to leave the store
// buffer.
template <int kGroups> HWY_INLINE void sdmTrellisCopySurvivors_8Lanes(SDMTrellisStates_Float *src,
    const float *rec, const uint32_t *survivors, int noSurvivors, float minCost)
{
    const hn::FixedTag<float, 8> d;
    const hn::FixedTag<uint32_t, 8> du;
    using VF = hn::Vec<decltype(d)>;

    const int planeFloats = 32 * kGroups;
    const VF minCostV = hn::Set(d, minCost);

    for(int n = 0; n < noSurvivors; n += 8)
    {
        const uint32_t *code = &survivors[n];
        VF f0, f1, f2, f3;

        sdmTrellisLoadRecords_8Lanes(rec, code, 0, f0, f1, f2, f3);
        hn::Store(f0, d, &src->states[1][n]);
        hn::Store(f1, d, &src->states[2][n]);
        hn::Store(f2, d, &src->states[3][n]);
        hn::Store(f3, d, &src->states[4][n]);

        sdmTrellisLoadRecords_8Lanes(rec + planeFloats, code, 0, f0, f1, f2, f3);
        hn::Store(f0, d, &src->states[5][n]);
        hn::Store(f1, d, &src->states[6][n]);
        hn::Store(f2, d, &src->states[7][n]);

        sdmTrellisLoadRecords_8Lanes(rec + 2 * planeFloats, code, 8, f0, f1, f2, f3);
        hn::Store(f0, d, &src->states[0][n]);
        hn::Store(hn::Sub(f1, minCostV), d, &src->cost[n]);
        hn::Store(hn::BitCast(du, f2), du, &src->path[n]);
    }
}
#endif

  //-------------------------------------------------------------------------------------------
// 8 lane V12 Viberti step: the V12 kernel above on 256 bit vectors, for targets that have
// them (AVX2 and up). Same arguments and same results (the output bit, the minimum cost
// and the survivors in the same order); a caller can run either kernel on the same
// trellis state. The phases, with the helpers above that hold the reasoning:
//   A + B. calc and path history on groups of 8 parents, inlined. The costs and paths
//      of the candidates go to dest; the filter states go to survivor records on the
//      stack and not to dest->states (sdmTrellisCalc_8Lanes).
//   C. the min cost scan is vectorised: a running minimum per lane over the valid
//      slots, then one reduction. Each lane also tracks the scan position of its
//      minimum, so on an exact tie the candidate the scalar scan meets first wins,
//      as in the 4 lane kernel. The output bit stays in the vector domain
//      (sdmTrellisMinScan_8Lanes).
//   D + E1. prune and key packing are one pass in registers. Nothing is compacted:
//      every slot gets a key and the pruned ones sort last (sdmTrellisSortKeys_8Lanes).
//   E2. the 8 lane sorting network above, on the registers.
//   E3b. the walk only selects the survivors (sdmTrellisWalk_8Lanes).
//   F. the copy back moves them from the records to src, 8 survivors per vector
//      (sdmTrellisCopySurvivors_8Lanes).
// Of dest only cost and path are written; the cand arrays are not used.
// Returns false, having done nothing, when the target has no 256 bit vectors.
bool sdmTrellisVibertiStep_V12_8Lanes_Impl(SDMTrellisStates_Float *src, SDMTrellisStates_Float *dest,
    const SDMTrellisBlockFilter_Float *filter, float x, int noCandidates, int maxNoPaths,
    uint32_t pathMask, uint32_t trellisMask, uint32_t latencyMask, int *stateHashTable, int gen,
    int *oBitOut, float *minCostOut, int *noCandidatesOut)
{
#if !HWY_HAVE_SCALABLE && HWY_MAX_BYTES >= 32
    const hn::FixedTag<float, 8> d;
    const hn::FixedTag<uint32_t, 8> du;
    const hn::FixedTag<int32_t, 8> dS;
    const hn::Half<decltype(d)> dH;
    const hn::Half<decltype(du)> duH;
    using VF = hn::Vec<decltype(d)>;
    using VU = hn::Vec<decltype(du)>;
    using VS = hn::Vec<decltype(dS)>;
    using MU = hn::Mask<decltype(du)>;

    const VU pathMaskV = hn::Set(du, pathMask);
    const VU latencyMaskV = hn::Set(du, latencyMask);
    // The candidate count as a signed vector: every index compared in this kernel is
    // small and non-negative, and the signed less-than is a bare pcmpgtd where the
    // unsigned one needs a sign flip.
    const VS noCandidatesS = hn::Set(dS, noCandidates);

    // A + B. calc and path history, groups of 8 parents (sdmTrellisCalc_8Lanes). Parents
    // 8g .. 8g+7 write the costs and paths of their A children to slots 16g .. 16g+7 and
    // of their B children to slots 16g+8 .. 16g+15, and their survivor records to rec.
    // The lanes of invalid parents (>= noCandidates) write stale values that phases C
    // and D mask out by parent < noCandidates.
    HWY_ALIGN float rec[4 * 128];
    const int noGroups = (noCandidates + 7) >> 3;
    for(int g = 0; g < noGroups; g++)
    {
        sdmTrellisCalc_8Lanes(src, dest, filter, x, g, pathMaskV, rec, 128);
    }

    // C. Min cost candidate and the output bit (sdmTrellisMinScan_8Lanes). Phases C and
    // D run over all 4 groups of parents whatever noCandidates is: the valid masks
    // take the parents >= noCandidates out, and their slots only hold stale values.
    const MU valid0 = hn::RebindMask(du, hn::Lt(hn::Iota(dS, 0), noCandidatesS));
    const MU valid1 = hn::RebindMask(du, hn::Lt(hn::Iota(dS, 8), noCandidatesS));
    const MU valid2 = hn::RebindMask(du, hn::Lt(hn::Iota(dS, 16), noCandidatesS));
    const MU valid3 = hn::RebindMask(du, hn::Lt(hn::Iota(dS, 24), noCandidatesS));
    const VU latency0 = hn::And(hn::Load(du, &src->path[0]), latencyMaskV);
    const VU latency1 = hn::And(hn::Load(du, &src->path[8]), latencyMaskV);
    const VU latency2 = hn::And(hn::Load(du, &src->path[16]), latencyMaskV);
    const VU latency3 = hn::And(hn::Load(du, &src->path[24]), latencyMaskV);
    const VU isZero0 = hn::VecFromMask(du, hn::Eq(latency0, hn::Zero(du)));
    const VU isZero1 = hn::VecFromMask(du, hn::Eq(latency1, hn::Zero(du)));
    const VU isZero2 = hn::VecFromMask(du, hn::Eq(latency2, hn::Zero(du)));
    const VU isZero3 = hn::VecFromMask(du, hn::Eq(latency3, hn::Zero(du)));
    VF minV = hn::Inf(d);
    VU ordV = hn::Zero(du);
    sdmTrellisMinScan_8Lanes(dest, 0, valid0, isZero0, minV, ordV);
    sdmTrellisMinScan_8Lanes(dest, 1, valid1, isZero1, minV, ordV);
    sdmTrellisMinScan_8Lanes(dest, 2, valid2, isZero2, minV, ordV);
    sdmTrellisMinScan_8Lanes(dest, 3, valid3, isZero3, minV, ordV);
    // The overall minimum, then the smallest position among the lanes that hold it. Both
    // reductions leave their result in every lane of a 128 bit vector, and the position's
    // flag is widened from there, so the keep masks of phase D depend on it through
    // vector operations only.
    const hn::Vec<decltype(dH)> minH = sdmTrellisMinOfLanes_8Lanes(dH, minV);
    const float minCost = hn::GetLane(minH);
    const MU isMin = hn::RebindMask(du, hn::Eq(minV, hn::Combine(d, minH, minH)));
    const hn::Vec<decltype(duH)> ordH = sdmTrellisMinOfLanes_8Lanes(duH,
        hn::IfThenElse(isMin, ordV, hn::Set(du, 0xFFFFFFFFu)));
    const hn::Vec<decltype(duH)> minIsZeroH = hn::VecFromMask(duH, hn::TestBit(ordH, hn::Set(duH, 1u)));
    const VU minIsZero = hn::Combine(du, minIsZeroH, minIsZeroH);
    const int oBit = 1 - static_cast<int>(hn::GetLane(ordH) & 1u);

    // D + E1. Prune, and build the sort keys in registers (sdmTrellisSortKeys_8Lanes).
    // The A and the B children of parents 8q .. 8q+7 share one keep mask. Every one of
    // the 64 slots gets a key: the pruned and the invalid ones sort last, and the walk
    // stops after the `written` kept keys.
    //
    // Earlier versions of this kernel compacted the kept slots, costs and states with
    // CompressStore and keyed on the compact index. The compact index ascends with the
    // slot, so keying on the slot gives the same order; the walk reads the slot straight
    // from the key and the state from dest->path. Gone are twelve CompressStore calls (a
    // table lookup, a variable shift and a lane crossing permute each), the pass over
    // the compacted costs and its store to load forwarding stalls.
    const MU keep0 = sdmTrellisKeep_8Lanes(latency0, isZero0, latencyMaskV, minIsZero, valid0);
    const MU keep1 = sdmTrellisKeep_8Lanes(latency1, isZero1, latencyMaskV, minIsZero, valid1);
    const MU keep2 = sdmTrellisKeep_8Lanes(latency2, isZero2, latencyMaskV, minIsZero, valid2);
    const MU keep3 = sdmTrellisKeep_8Lanes(latency3, isZero3, latencyMaskV, minIsZero, valid3);
    const int written = 2 * sdmTrellisCountMasks_8Lanes(hn::Add(
        hn::Add(hn::VecFromMask(du, keep0), hn::VecFromMask(du, keep1)),
        hn::Add(hn::VecFromMask(du, keep2), hn::VecFromMask(du, keep3))));
    VU b0 = sdmTrellisSortKeys_8Lanes(dest, 0, keep0);
    VU b1 = sdmTrellisSortKeys_8Lanes(dest, 8, keep0);
    VU b2 = sdmTrellisSortKeys_8Lanes(dest, 16, keep1);
    VU b3 = sdmTrellisSortKeys_8Lanes(dest, 24, keep1);
    VU b4 = sdmTrellisSortKeys_8Lanes(dest, 32, keep2);
    VU b5 = sdmTrellisSortKeys_8Lanes(dest, 40, keep2);
    VU b6 = sdmTrellisSortKeys_8Lanes(dest, 48, keep3);
    VU b7 = sdmTrellisSortKeys_8Lanes(dest, 56, keep3);

    // E2. Sort the 64 keys. They are distinct (the slot occupies the six low bits), so
    // the result is the exact ascending (bucket, slot) order the 4 lane network gives.
    sdmTrellisSortKeys64_8Lanes_Network(b0, b1, b2, b3, b4, b5, b6, b7);
    HWY_ALIGN uint32_t keyBuf[64];
    hn::Store(b0, du, &keyBuf[0]);
    hn::Store(b1, du, &keyBuf[8]);
    hn::Store(b2, du, &keyBuf[16]);
    hn::Store(b3, du, &keyBuf[24]);
    hn::Store(b4, du, &keyBuf[32]);
    hn::Store(b5, du, &keyBuf[40]);
    hn::Store(b6, du, &keyBuf[48]);
    hn::Store(b7, du, &keyBuf[56]);

    // E3b. The walk: keyBuf[p] & 63 is the slot of the p-th cheapest kept candidate.
    // The first candidate per next state (the generation-tagged hash table) is kept
    // until maxNoPaths survivors are found. The walk only selects: it writes the record
    // code of survivor n to survivors[n], and phase F moves the survivors.
    uint32_t survivors[32];
    const int n = sdmTrellisWalk_8Lanes(keyBuf, written, dest, trellisMask, stateHashTable, gen, maxNoPaths, survivors);

    // F. Move the survivors' states, costs and paths to src at their compact positions.
    sdmTrellisCopySurvivors_8Lanes<4>(src, rec, survivors, n, minCost);

    *oBitOut = oBit;
    *minCostOut = minCost;
    *noCandidatesOut = n;
    return true;
#else
    (void)src; (void)dest; (void)filter; (void)x; (void)noCandidates; (void)maxNoPaths;
    (void)pathMask; (void)trellisMask; (void)latencyMask; (void)stateHashTable; (void)gen;
    (void)oBitOut; (void)minCostOut; (void)noCandidatesOut;
    return false;
#endif
}

  //-------------------------------------------------------------------------------------------
// The 32 key sorting network of the Low (16 path) 4 lane kernel: the High kernel's E2
// network cut down. The first 15 stages of the 64 key bitonic network (k = 2, 4, 8, 16,
// 32), applied only to keys 0..31, sort those 32 keys ascending, because every key below
// 32 has bit 5 clear and so is sorted ascending by stage k=32. Checked against a scalar
// simulation (50000 trials). b0..b7 hold the keys, slot s is lane s&3 of vector s>>2.
// 15 stages, 72 intra-vector rows, 24 vector-pair rows, the same signed BitCast view as
// the High kernel's E2.
#if HWY_MAX_BYTES >= 16
HWY_INLINE void sdmTrellisSortKeys32_4Lanes_Network(uint32_t *keyBuf)
{
    const hn::FixedTag<uint32_t, 4> du;
    const hn::FixedTag<int32_t, 4> dS;
    using VU = hn::Vec<decltype(du)>;
    using VS = hn::Vec<decltype(dS)>;
    using MU = hn::Mask<decltype(du)>;
    using MS = hn::Mask<decltype(dS)>;

    VU b0 = hn::Load(du, &keyBuf[0]);
    VU b1 = hn::Load(du, &keyBuf[4]);
    VU b2 = hn::Load(du, &keyBuf[8]);
    VU b3 = hn::Load(du, &keyBuf[12]);
    VU b4 = hn::Load(du, &keyBuf[16]);
    VU b5 = hn::Load(du, &keyBuf[20]);
    VU b6 = hn::Load(du, &keyBuf[24]);
    VU b7 = hn::Load(du, &keyBuf[28]);
    const VS laneS = hn::Iota(dS, 0);
    // The lane masks the minimum lands in, per stage shape (see above). Signed tag:
    // the V12 intra comparators' less-than yields a signed mask (see below).
    const MS mJ1A = hn::Eq(hn::And(laneS, hn::Set(dS, 1)), hn::Set(dS, 0));
    const MS mJ1D = hn::Eq(hn::And(laneS, hn::Set(dS, 1)), hn::Set(dS, 1));
    const MS mJ2A = hn::Lt(laneS, hn::Set(dS, 2));
    const MS mJ2D = hn::Gt(laneS, hn::Set(dS, 1));
    const MS mK2J1 = hn::Or(hn::Eq(laneS, hn::Set(dS, 0)), hn::Eq(laneS, hn::Set(dS, 3)));
    // V12: the intra comparators compare through a signed BitCast view (dS). Every key
    // is below 0x80000000 (the cost bits of non-negative floats, the padding
    // 0x7f800000), so signed and unsigned orderings agree and the output is
    // bit-identical, while Highway lowers the signed less-than to a bare pcmpgtd:
    // unsigned Lt needs a sign-flip trick, two extra pxors per row (352 per step).
    // The cross rows are untouched: their Min/Max already lower to pminud/pmaxud.
    // Stage k=2 j=1: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0); const VS sB = hn::BitCast(dS, b0); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mK2J1, hn::Lt(sB, sVp)); b0 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1); const VS sB = hn::BitCast(dS, b1); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mK2J1, hn::Lt(sB, sVp)); b1 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const VS sB = hn::BitCast(dS, b2); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mK2J1, hn::Lt(sB, sVp)); b2 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const VS sB = hn::BitCast(dS, b3); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mK2J1, hn::Lt(sB, sVp)); b3 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b4); const VS sB = hn::BitCast(dS, b4); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mK2J1, hn::Lt(sB, sVp)); b4 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b5); const VS sB = hn::BitCast(dS, b5); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mK2J1, hn::Lt(sB, sVp)); b5 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b6); const VS sB = hn::BitCast(dS, b6); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mK2J1, hn::Lt(sB, sVp)); b6 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b7); const VS sB = hn::BitCast(dS, b7); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mK2J1, hn::Lt(sB, sVp)); b7 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    // Stage k=4 j=2: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b0); const VS sB = hn::BitCast(dS, b0); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b0 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b1); const VS sB = hn::BitCast(dS, b1); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2D, hn::Lt(sB, sVp)); b1 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b2); const VS sB = hn::BitCast(dS, b2); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b2 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b3); const VS sB = hn::BitCast(dS, b3); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2D, hn::Lt(sB, sVp)); b3 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b4); const VS sB = hn::BitCast(dS, b4); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b4 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b5); const VS sB = hn::BitCast(dS, b5); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2D, hn::Lt(sB, sVp)); b5 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b6); const VS sB = hn::BitCast(dS, b6); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b6 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b7); const VS sB = hn::BitCast(dS, b7); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2D, hn::Lt(sB, sVp)); b7 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    // Stage k=4 j=1: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0); const VS sB = hn::BitCast(dS, b0); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b0 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1); const VS sB = hn::BitCast(dS, b1); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1D, hn::Lt(sB, sVp)); b1 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const VS sB = hn::BitCast(dS, b2); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b2 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const VS sB = hn::BitCast(dS, b3); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1D, hn::Lt(sB, sVp)); b3 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b4); const VS sB = hn::BitCast(dS, b4); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b4 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b5); const VS sB = hn::BitCast(dS, b5); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1D, hn::Lt(sB, sVp)); b5 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b6); const VS sB = hn::BitCast(dS, b6); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b6 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b7); const VS sB = hn::BitCast(dS, b7); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1D, hn::Lt(sB, sVp)); b7 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    // Stage k=8 j=4: vector pairs (m, m+1).
    { const MU lt = hn::Lt(b0, b1); const VU mn = hn::Min(b0, b1); const VU mx = hn::Max(b0, b1); b0 = mn; b1 = mx; }
    { const MU lt = hn::Lt(b2, b3); const VU mn = hn::Min(b2, b3); const VU mx = hn::Max(b2, b3); b2 = mx; b3 = mn; }
    { const MU lt = hn::Lt(b4, b5); const VU mn = hn::Min(b4, b5); const VU mx = hn::Max(b4, b5); b4 = mn; b5 = mx; }
    { const MU lt = hn::Lt(b6, b7); const VU mn = hn::Min(b6, b7); const VU mx = hn::Max(b6, b7); b6 = mx; b7 = mn; }
    // Stage k=8 j=2: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b0); const VS sB = hn::BitCast(dS, b0); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b0 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b1); const VS sB = hn::BitCast(dS, b1); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b1 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b2); const VS sB = hn::BitCast(dS, b2); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2D, hn::Lt(sB, sVp)); b2 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b3); const VS sB = hn::BitCast(dS, b3); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2D, hn::Lt(sB, sVp)); b3 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b4); const VS sB = hn::BitCast(dS, b4); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b4 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b5); const VS sB = hn::BitCast(dS, b5); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b5 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b6); const VS sB = hn::BitCast(dS, b6); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2D, hn::Lt(sB, sVp)); b6 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b7); const VS sB = hn::BitCast(dS, b7); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2D, hn::Lt(sB, sVp)); b7 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    // Stage k=8 j=1: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0); const VS sB = hn::BitCast(dS, b0); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b0 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1); const VS sB = hn::BitCast(dS, b1); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b1 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const VS sB = hn::BitCast(dS, b2); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1D, hn::Lt(sB, sVp)); b2 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const VS sB = hn::BitCast(dS, b3); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1D, hn::Lt(sB, sVp)); b3 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b4); const VS sB = hn::BitCast(dS, b4); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b4 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b5); const VS sB = hn::BitCast(dS, b5); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b5 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b6); const VS sB = hn::BitCast(dS, b6); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1D, hn::Lt(sB, sVp)); b6 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b7); const VS sB = hn::BitCast(dS, b7); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1D, hn::Lt(sB, sVp)); b7 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    // Stage k=16 j=8: vector pairs (m, m+2).
    { const MU lt = hn::Lt(b0, b2); const VU mn = hn::Min(b0, b2); const VU mx = hn::Max(b0, b2); b0 = mn; b2 = mx; }
    { const MU lt = hn::Lt(b1, b3); const VU mn = hn::Min(b1, b3); const VU mx = hn::Max(b1, b3); b1 = mn; b3 = mx; }
    { const MU lt = hn::Lt(b4, b6); const VU mn = hn::Min(b4, b6); const VU mx = hn::Max(b4, b6); b4 = mx; b6 = mn; }
    { const MU lt = hn::Lt(b5, b7); const VU mn = hn::Min(b5, b7); const VU mx = hn::Max(b5, b7); b5 = mx; b7 = mn; }
    // Stage k=16 j=4: vector pairs (m, m+1).
    { const MU lt = hn::Lt(b0, b1); const VU mn = hn::Min(b0, b1); const VU mx = hn::Max(b0, b1); b0 = mn; b1 = mx; }
    { const MU lt = hn::Lt(b2, b3); const VU mn = hn::Min(b2, b3); const VU mx = hn::Max(b2, b3); b2 = mn; b3 = mx; }
    { const MU lt = hn::Lt(b4, b5); const VU mn = hn::Min(b4, b5); const VU mx = hn::Max(b4, b5); b4 = mx; b5 = mn; }
    { const MU lt = hn::Lt(b6, b7); const VU mn = hn::Min(b6, b7); const VU mx = hn::Max(b6, b7); b6 = mx; b7 = mn; }
    // Stage k=16 j=2: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b0); const VS sB = hn::BitCast(dS, b0); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b0 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b1); const VS sB = hn::BitCast(dS, b1); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b1 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b2); const VS sB = hn::BitCast(dS, b2); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b2 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b3); const VS sB = hn::BitCast(dS, b3); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b3 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b4); const VS sB = hn::BitCast(dS, b4); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2D, hn::Lt(sB, sVp)); b4 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b5); const VS sB = hn::BitCast(dS, b5); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2D, hn::Lt(sB, sVp)); b5 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b6); const VS sB = hn::BitCast(dS, b6); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2D, hn::Lt(sB, sVp)); b6 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b7); const VS sB = hn::BitCast(dS, b7); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2D, hn::Lt(sB, sVp)); b7 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    // Stage k=16 j=1: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0); const VS sB = hn::BitCast(dS, b0); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b0 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1); const VS sB = hn::BitCast(dS, b1); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b1 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const VS sB = hn::BitCast(dS, b2); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b2 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const VS sB = hn::BitCast(dS, b3); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b3 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b4); const VS sB = hn::BitCast(dS, b4); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1D, hn::Lt(sB, sVp)); b4 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b5); const VS sB = hn::BitCast(dS, b5); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1D, hn::Lt(sB, sVp)); b5 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b6); const VS sB = hn::BitCast(dS, b6); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1D, hn::Lt(sB, sVp)); b6 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b7); const VS sB = hn::BitCast(dS, b7); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1D, hn::Lt(sB, sVp)); b7 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    // Stage k=32 j=16: vector pairs (m, m+4).
    { const MU lt = hn::Lt(b0, b4); const VU mn = hn::Min(b0, b4); const VU mx = hn::Max(b0, b4); b0 = mn; b4 = mx; }
    { const MU lt = hn::Lt(b1, b5); const VU mn = hn::Min(b1, b5); const VU mx = hn::Max(b1, b5); b1 = mn; b5 = mx; }
    { const MU lt = hn::Lt(b2, b6); const VU mn = hn::Min(b2, b6); const VU mx = hn::Max(b2, b6); b2 = mn; b6 = mx; }
    { const MU lt = hn::Lt(b3, b7); const VU mn = hn::Min(b3, b7); const VU mx = hn::Max(b3, b7); b3 = mn; b7 = mx; }
    // Stage k=32 j=8: vector pairs (m, m+2).
    { const MU lt = hn::Lt(b0, b2); const VU mn = hn::Min(b0, b2); const VU mx = hn::Max(b0, b2); b0 = mn; b2 = mx; }
    { const MU lt = hn::Lt(b1, b3); const VU mn = hn::Min(b1, b3); const VU mx = hn::Max(b1, b3); b1 = mn; b3 = mx; }
    { const MU lt = hn::Lt(b4, b6); const VU mn = hn::Min(b4, b6); const VU mx = hn::Max(b4, b6); b4 = mn; b6 = mx; }
    { const MU lt = hn::Lt(b5, b7); const VU mn = hn::Min(b5, b7); const VU mx = hn::Max(b5, b7); b5 = mn; b7 = mx; }
    // Stage k=32 j=4: vector pairs (m, m+1).
    { const MU lt = hn::Lt(b0, b1); const VU mn = hn::Min(b0, b1); const VU mx = hn::Max(b0, b1); b0 = mn; b1 = mx; }
    { const MU lt = hn::Lt(b2, b3); const VU mn = hn::Min(b2, b3); const VU mx = hn::Max(b2, b3); b2 = mn; b3 = mx; }
    { const MU lt = hn::Lt(b4, b5); const VU mn = hn::Min(b4, b5); const VU mx = hn::Max(b4, b5); b4 = mn; b5 = mx; }
    { const MU lt = hn::Lt(b6, b7); const VU mn = hn::Min(b6, b7); const VU mx = hn::Max(b6, b7); b6 = mn; b7 = mx; }
    // Stage k=32 j=2: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b0); const VS sB = hn::BitCast(dS, b0); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b0 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b1); const VS sB = hn::BitCast(dS, b1); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b1 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b2); const VS sB = hn::BitCast(dS, b2); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b2 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b3); const VS sB = hn::BitCast(dS, b3); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b3 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b4); const VS sB = hn::BitCast(dS, b4); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b4 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b5); const VS sB = hn::BitCast(dS, b5); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b5 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b6); const VS sB = hn::BitCast(dS, b6); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b6 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b7); const VS sB = hn::BitCast(dS, b7); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ2A, hn::Lt(sB, sVp)); b7 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    // Stage k=32 j=1: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0); const VS sB = hn::BitCast(dS, b0); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b0 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1); const VS sB = hn::BitCast(dS, b1); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b1 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const VS sB = hn::BitCast(dS, b2); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b2 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const VS sB = hn::BitCast(dS, b3); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b3 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b4); const VS sB = hn::BitCast(dS, b4); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b4 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b5); const VS sB = hn::BitCast(dS, b5); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b5 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b6); const VS sB = hn::BitCast(dS, b6); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b6 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b7); const VS sB = hn::BitCast(dS, b7); const VS sVp = hn::BitCast(dS, vp); const MS mm = hn::Xor(mJ1A, hn::Lt(sB, sVp)); b7 = hn::BitCast(du, hn::IfThenElse(mm, sVp, sB)); }
    hn::Store(b0, du, &keyBuf[0]);
    hn::Store(b1, du, &keyBuf[4]);
    hn::Store(b2, du, &keyBuf[8]);
    hn::Store(b3, du, &keyBuf[12]);
    hn::Store(b4, du, &keyBuf[16]);
    hn::Store(b5, du, &keyBuf[20]);
    hn::Store(b6, du, &keyBuf[24]);
    hn::Store(b7, du, &keyBuf[28]);
}
#endif

  //-------------------------------------------------------------------------------------------
// The 32 key network on its own, for the unit test. keys holds 32 values and need not
// be aligned.
bool sdmTrellisSortKeys32_4Lanes_Impl(uint32_t *keys)
{
#if HWY_MAX_BYTES >= 16
    HWY_ALIGN uint32_t keyBuf[32];
    memcpy(keyBuf, keys, sizeof(keyBuf));
    sdmTrellisSortKeys32_4Lanes_Network(keyBuf);
    memcpy(keys, keyBuf, sizeof(keyBuf));
    return true;
#else
    (void)keys;
    return false;
#endif
}

  //-------------------------------------------------------------------------------------------
// Low (16 path) V12 Viberti step, 4 lane: sdmTrellisVibertiStep_V12_Impl above with 16
// paths kept, so every step evaluates 32 candidates instead of 64. The buffers and the
// sorting network hold 32 keys instead of 64, and phase D covers only the groups of
// parents 0..15. Everything else - the arguments, the results, the state layout, the
// walk and the (gen << 6) | slot hash encoding - is the High kernel unchanged. Returns
// false, having done nothing, when maxNoPaths or noCandidates is above 16 (the caller
// then runs the base scalar step) or when the Highway target in use has no 128 bit
// vectors.
bool sdmTrellisVibertiStep_V12_Paths16_Impl(SDMTrellisStates_Float *src, SDMTrellisStates_Float *dest,
    const SDMTrellisBlockFilter_Float *filter, float x, int noCandidates, int maxNoPaths,
    uint32_t pathMask, uint32_t trellisMask, uint32_t latencyMask, int *stateHashTable, int gen,
    int *oBitOut, float *minCostOut, int *noCandidatesOut)
{
#if HWY_MAX_BYTES >= 16
    if(maxNoPaths > 16 || noCandidates > 16)
    {
        // More than 16 paths kept or more than 16 parents: the step would evaluate more
        // than the 32 candidate slots the buffers below hold. The caller runs the base
        // scalar step instead.
        return false;
    }

    const hn::FixedTag<float, 4> d;
    const hn::FixedTag<uint32_t, 4> du;
    const hn::FixedTag<int32_t, 4> dS;
    using VU = hn::Vec<decltype(du)>;
    using VS = hn::Vec<decltype(dS)>;
    using MU = hn::Mask<decltype(du)>;
    using MS = hn::Mask<decltype(dS)>;

    const VU pathMaskV = hn::Set(du, pathMask);
    const VU trellisMaskV = hn::Set(du, trellisMask);
    const VU latencyMaskV = hn::Set(du, latencyMask);

    // A. calc, groups of 4 parents. The lanes of invalid parents (>= noCandidates) write
    // stale slots that phases C and D mask out by parent < noCandidates.
    const int noGroups = (noCandidates + 3) >> 2;
    for(int g = 0; g < noGroups; g++)
    {
        sdmCalcTrellisFilterBlock(d, src, dest, filter, x, g << 2);
    }

    // B. Path history, as in V2.
    const VU one = hn::Set(du, 1u);
    for(int g = 0; g < noGroups; g++)
    {
        const VU p = hn::Load(du, &src->path[g << 2]);
        const VU pathA = hn::And(hn::Add(p, p), pathMaskV);
        const VU pathB = hn::Add(pathA, one);
        const int base = ((g >> 1) << 4) + (4 * (g & 1));
        hn::Store(pathA, du, &dest->path[base]);
        hn::Store(pathB, du, &dest->path[base + 8]);
    }

    // B2 is gone: V8 reset the hash table for every next state this step can reach (the
    // two children of every current candidate) with ~2 * noCandidates random stores. V10
    // tags every mark with the step's generation instead: an entry belongs to this step
    // when its high bits equal gen (the caller keeps gen and resets the table when gen
    // wraps), so the reset loop has nothing to do and the walk below only compares the
    // high bits. See the walk's comment for the entry encoding.

    // C. Min cost candidate in the base scan order, as in V2. Costs are sums of squares
    // minus the running minimum, hence never negative; the first scanned slot seeds the
    // minimum.
    float minCost = dest->cost[0];
    int minIdx = 0;
    {
        bool first = true;
        for(int i = 0; i < noCandidates; i++)
        {
            const int base = ((i >> 3) << 4) + (i & 7);
            for(int j = 0; j < 2; j++)
            {
                const int idx = base + (j << 3);
                if(first || dest->cost[idx] < minCost)
                {
                    first = false;
                    minCost = dest->cost[idx];
                    minIdx = idx;
                }
            }
        }
    }
    const int minParent = ((minIdx >> 4) << 3) + (minIdx & 7);
    const int oBit = (src->path[minParent] & latencyMask) ? 1 : 0;

    // D. Prune and compact, as in V2, and compact the survivors' costs and next states
    // with the same mask. Slot s = 4m + j belongs to parent (8 * (m >> 2) + 4 * (m & 1)) + j.
    // Before group m at most 4 * m slots are written, so the 4 lanes CompressStore stores
    // always stay inside the 32 entry buffers. The costs are stored as their raw bits:
    // they are sums of squares minus the running minimum, hence never negative, and a
    // never-negative float compares in the same order as its raw uint32 bits, which lets
    // phase E compare costs with the same uint32 mask type as everything else.
    HWY_ALIGN uint32_t costBuf[32];
    HWY_ALIGN uint32_t stateBuf[32];
    int written = 0;
    const VU oBitTarget = hn::Set(du, (oBit != 0) ? latencyMask : 0u);
    for(int m = 0; m < 8; m++)
    {
        const int baseP = (8 * (m >> 2)) + (4 * (m & 1));
        if(baseP >= noCandidates)
        {
            continue;
        }
        const int baseS = m << 2;

        const VU parents = hn::Iota(du, static_cast<uint32_t>(baseP));
        const MU valid = hn::Lt(parents, hn::Set(du, static_cast<uint32_t>(noCandidates)));
        const VU outVec = hn::And(hn::Load(du, &src->path[baseP]), latencyMaskV);
        MU keep = hn::Eq(outVec, oBitTarget);
        keep = hn::And(keep, valid);

        const VU costs = hn::BitCast(du, hn::Load(d, &dest->cost[baseS]));
        const VU states = hn::And(hn::Load(du, &dest->path[baseS]), trellisMaskV);
        const VU slots = hn::Iota(du, static_cast<uint32_t>(baseS));
        const int w = written;
        written += static_cast<int>(hn::CompressStore(slots, keep, du, &dest->cand[w]));
        hn::CompressStore(costs, keep, du, &costBuf[w]);
        hn::CompressStore(states, keep, du, &stateBuf[w]);
    }

    // E. Selection by sorting on packed keys. E1: pad the slots past the survivors
    // with the +inf bit pattern (it sorts above every finite cost: the costs are sums
    // of squares minus the running minimum, hence never negative and never NaN), then
    // pack each survivor's cost bits and its slot into one uint32 key:
    //     keyBuf[s] = (costBuf[s] & 0xFFFFFFC0) | s
    // The six stolen mantissa bits carry the slot, so the sort needs no payload
    // vectors (half the live vectors and three-op comparators instead of five to six)
    // and the walk reads the slot straight from the key. Quantisation can only reorder
    // costs inside one 64-ULP bucket: a strictly smaller bucket of raw bits is always
    // a strictly smaller cost. V5 restored the exact order inside every such bucket
    // with a stable insertion sort; V8 drops that fixup - its 64-iteration run scan
    // is pure overhead on real signals, bucket runs of length > 1 being rare - so
    // inside a bucket run the keys keep their ascending slot order. The walked order
    // is ascending (bucket, slot); the base's list holds equal costs in descending
    // slot order (its insertIndex puts an equal cost before the existing entries);
    // the sets are the same except inside bucket runs, which the spec allows.
    HWY_ALIGN uint32_t keyBuf[32];
    for(int s = written; s < 32; s++)
    {
        costBuf[s] = 0x7f800000u;
    }
    {
        const VU mKeep = hn::Set(du, 0xFFFFFFC0u);
        const VU laneI = hn::Iota(du, 0u);
        for(int m = 0; m < 8; m++)
        {
            const VU c = hn::Load(du, &costBuf[m << 2]);
            const VU slots = hn::Add(hn::Set(du, static_cast<uint32_t>(m << 2)), laneI);
            hn::Store(hn::Or(hn::And(c, mKeep), slots), du, &keyBuf[m << 2]);
        }
    }

    // E2: the 32 key sorting network (sdmTrellisSortKeys32_4Lanes_Network): the High
    // kernel's 64 key network cut down to keys 0..31 and to the stages up to k=32. The
    // keys are distinct (the slot occupies the six low bits), so the network is an exact
    // ascending sort of (bucket, slot).
    sdmTrellisSortKeys32_4Lanes_Network(keyBuf);

    // E3b. The walk in ascending (bucket, slot) order: keyBuf[p] & 63 is the slot of
    // the p-th cheapest survivor (exact within a bucket). The first candidate per next
    // state (the generation-tagged hash table)
    // is kept until maxNoPaths survivors are found - the set the base's hash logic
    // produces (cheapest per state, the lowest slot on exact ties).
    int n = 0;
    for(int p = 0; p < written; p++)
    {
        const uint32_t i = keyBuf[p] & 63u;
        const uint32_t state = stateBuf[i];
        // The hash entry is (gen << 6) | slot: the high bits carry the step's generation,
        // the low six bits the kept slot (slots are < 64). An entry belongs to this step
        // when its high bits equal gen; entries from earlier steps are stale and need no
        // reset, which is why the kernel runs no B2 reset loop. The caller zeroes the
        // table when gen wraps so a stale entry can never match the current generation.
        if(static_cast<uint32_t>(stateHashTable[state]) >> 6 == static_cast<uint32_t>(gen))
        {
            // A cheaper candidate with the same next state was already kept.
            continue;
        }
        const int slot = static_cast<int>(dest->cand[i]);
        src->cand[n] = static_cast<uint32_t>(slot);
        // V11 fuses the base's copyStates into the walk: this survivor's states, cost
        // and path move from dest's slot to src's compact position n here, so the
        // caller runs no second pass over the survivor data. The values and positions
        // are exactly what SDMTrellis::copyStates writes, so the output is unchanged.
        for(int j = 0; j < 8; j++)
        {
            src->states[j][n] = dest->states[j][slot];
        }
        src->cost[n] = dest->cost[slot] - minCost;
        src->path[n] = dest->path[slot];
        stateHashTable[state] = static_cast<int>((static_cast<uint32_t>(gen) << 6) |
            static_cast<uint32_t>(slot));
        if(++n == maxNoPaths)
        {
            break;
        }
    }

    *oBitOut = oBit;
    *minCostOut = minCost;
    *noCandidatesOut = n;
    return true;
#else
    (void)src; (void)dest; (void)filter; (void)x; (void)noCandidates; (void)maxNoPaths;
    (void)pathMask; (void)trellisMask; (void)latencyMask; (void)stateHashTable; (void)gen;
    (void)oBitOut; (void)minCostOut; (void)noCandidatesOut;
    return false;
#endif
}

  //-------------------------------------------------------------------------------------------
// The 32 key sorting network of the Low (16 path) 8 lane kernel: an exact ascending sort
// of 32 uint32 keys held as 4 vectors of 8 lanes. On return key s is in lane s & 7 of
// vector s >> 3; the keys may be passed in any arrangement. They stay in registers: the
// kernel builds them there, and a store followed by a reload would only add latency.
//
// The shape is sdmTrellisSortKeys64_8Lanes_Network's with 4 vectors instead of 8: inside
// the network key index s is lane s >> 2 of vector s & 3. The columns are sorted by a 5
// comparator network, merged into runs of 8, 16 and 32 keys (flip between vectors v and
// 3 - v, half cleaners between lanes, half cleaners between vectors 2 and 1 apart) and
// transposed. 3 stages inside vectors, 3 flips, 9 whole vector pair stages; 70 Min/Max
// against the 108 of the earlier layout. Generated code, checked by the unit test
// SDMTrellisBlock_V2_Test.V12_8LaneSortNetwork32.
#if !HWY_HAVE_SCALABLE && HWY_MAX_BYTES >= 32
HWY_INLINE void sdmTrellisSortKeys32_8Lanes_Network(hn::Vec<hn::FixedTag<uint32_t, 8>>& b0,
    hn::Vec<hn::FixedTag<uint32_t, 8>>& b1, hn::Vec<hn::FixedTag<uint32_t, 8>>& b2,
    hn::Vec<hn::FixedTag<uint32_t, 8>>& b3)
{
    const hn::FixedTag<uint32_t, 8> du;
    const hn::FixedTag<uint64_t, 4> du64;
    using VU = hn::Vec<decltype(du)>;
    const hn::Half<decltype(du)> dh;
    using VH = hn::Vec<decltype(dh)>;

    // Columns: vector pairs (0, 1), (2, 3).
    { const VU mn = hn::Min(b0, b1); const VU mx = hn::Max(b0, b1); b0 = mn; b1 = mx; }
    { const VU mn = hn::Min(b2, b3); const VU mx = hn::Max(b2, b3); b2 = mn; b3 = mx; }
    // Columns: vector pairs (0, 2), (1, 3).
    { const VU mn = hn::Min(b0, b2); const VU mx = hn::Max(b0, b2); b0 = mn; b2 = mx; }
    { const VU mn = hn::Min(b1, b3); const VU mx = hn::Max(b1, b3); b1 = mn; b3 = mx; }
    // Columns: vector pairs (1, 2).
    { const VU mn = hn::Min(b1, b2); const VU mx = hn::Max(b1, b2); b1 = mn; b2 = mx; }
    // Merge to runs of 8: flip, lanes c <-> c ^ 1 of vectors (v, 3 - v).
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const VU mn = hn::Min(b0, vp); const VU mx = hn::Max(b0, vp); b0 = hn::OddEven(mx, mn); b3 = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(hn::OddEven(mn, mx)); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const VU mn = hn::Min(b1, vp); const VU mx = hn::Max(b1, vp); b1 = hn::OddEven(mx, mn); b2 = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(hn::OddEven(mn, mx)); }
    // Merge to runs of 8: vector pairs (v, v + 2).
    { const VU mn = hn::Min(b0, b2); const VU mx = hn::Max(b0, b2); b0 = mn; b2 = mx; }
    { const VU mn = hn::Min(b1, b3); const VU mx = hn::Max(b1, b3); b1 = mn; b3 = mx; }
    // Merge to runs of 8: vector pairs (v, v + 1).
    { const VU mn = hn::Min(b0, b1); const VU mx = hn::Max(b0, b1); b0 = mn; b1 = mx; }
    { const VU mn = hn::Min(b2, b3); const VU mx = hn::Max(b2, b3); b2 = mn; b3 = mx; }
    // Merge to runs of 16: flip, lanes c <-> c ^ 3 of vectors (v, 3 - v).
    { const VU vp = hn::Per4LaneBlockShuffle<0, 1, 2, 3>(b3); const VU mn = hn::Min(b0, vp); const VU mx = hn::Max(b0, vp); b0 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); b3 = hn::Per4LaneBlockShuffle<0, 1, 2, 3>(hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mn), hn::BitCast(du64, mx)))); }
    { const VU vp = hn::Per4LaneBlockShuffle<0, 1, 2, 3>(b2); const VU mn = hn::Min(b1, vp); const VU mx = hn::Max(b1, vp); b1 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); b2 = hn::Per4LaneBlockShuffle<0, 1, 2, 3>(hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mn), hn::BitCast(du64, mx)))); }
    // Merge to runs of 16: lanes 1 apart, inside each vector.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0); const VU mn = hn::Min(b0, vp); const VU mx = hn::Max(b0, vp); b0 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1); const VU mn = hn::Min(b1, vp); const VU mx = hn::Max(b1, vp); b1 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const VU mn = hn::Min(b2, vp); const VU mx = hn::Max(b2, vp); b2 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const VU mn = hn::Min(b3, vp); const VU mx = hn::Max(b3, vp); b3 = hn::OddEven(mx, mn); }
    // Merge to runs of 16: vector pairs (v, v + 2).
    { const VU mn = hn::Min(b0, b2); const VU mx = hn::Max(b0, b2); b0 = mn; b2 = mx; }
    { const VU mn = hn::Min(b1, b3); const VU mx = hn::Max(b1, b3); b1 = mn; b3 = mx; }
    // Merge to runs of 16: vector pairs (v, v + 1).
    { const VU mn = hn::Min(b0, b1); const VU mx = hn::Max(b0, b1); b0 = mn; b1 = mx; }
    { const VU mn = hn::Min(b2, b3); const VU mx = hn::Max(b2, b3); b2 = mn; b3 = mx; }
    // Merge to runs of 32: flip, lanes c <-> c ^ 7 of vectors (v, 3 - v).
    { const VH xlo = hn::LowerHalf(dh, b0); const VH xhi = hn::UpperHalf(dh, b0); const VH ylo = hn::LowerHalf(dh, b3); const VH yhi = hn::UpperHalf(dh, b3);
      const VH p = hn::Shuffle0123(yhi); const VH q = hn::Shuffle0123(xhi);
      b0 = hn::Combine(du, hn::Shuffle0123(hn::Max(ylo, q)), hn::Min(xlo, p));
      b3 = hn::Combine(du, hn::Shuffle0123(hn::Max(xlo, p)), hn::Min(ylo, q)); }
    { const VH xlo = hn::LowerHalf(dh, b1); const VH xhi = hn::UpperHalf(dh, b1); const VH ylo = hn::LowerHalf(dh, b2); const VH yhi = hn::UpperHalf(dh, b2);
      const VH p = hn::Shuffle0123(yhi); const VH q = hn::Shuffle0123(xhi);
      b1 = hn::Combine(du, hn::Shuffle0123(hn::Max(ylo, q)), hn::Min(xlo, p));
      b2 = hn::Combine(du, hn::Shuffle0123(hn::Max(xlo, p)), hn::Min(ylo, q)); }
    // Merge to runs of 32: lanes 2 apart, inside each vector.
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b0); const VU mn = hn::Min(b0, vp); const VU mx = hn::Max(b0, vp); b0 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b1); const VU mn = hn::Min(b1, vp); const VU mx = hn::Max(b1, vp); b1 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b2); const VU mn = hn::Min(b2, vp); const VU mx = hn::Max(b2, vp); b2 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b3); const VU mn = hn::Min(b3, vp); const VU mx = hn::Max(b3, vp); b3 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); }
    // Merge to runs of 32: lanes 1 apart, inside each vector.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0); const VU mn = hn::Min(b0, vp); const VU mx = hn::Max(b0, vp); b0 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1); const VU mn = hn::Min(b1, vp); const VU mx = hn::Max(b1, vp); b1 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const VU mn = hn::Min(b2, vp); const VU mx = hn::Max(b2, vp); b2 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const VU mn = hn::Min(b3, vp); const VU mx = hn::Max(b3, vp); b3 = hn::OddEven(mx, mn); }
    // Merge to runs of 32: vector pairs (v, v + 2).
    { const VU mn = hn::Min(b0, b2); const VU mx = hn::Max(b0, b2); b0 = mn; b2 = mx; }
    { const VU mn = hn::Min(b1, b3); const VU mx = hn::Max(b1, b3); b1 = mn; b3 = mx; }
    // Merge to runs of 32: vector pairs (v, v + 1).
    { const VU mn = hn::Min(b0, b1); const VU mx = hn::Max(b0, b1); b0 = mn; b1 = mx; }
    { const VU mn = hn::Min(b2, b3); const VU mx = hn::Max(b2, b3); b2 = mn; b3 = mx; }
    // Transpose: vector m takes the sorted keys 8m .. 8m+7.
    const VU t0 = hn::InterleaveLower(du, b0, b1);
    const VU t1 = hn::InterleaveUpper(du, b0, b1);
    const VU t2 = hn::InterleaveLower(du, b2, b3);
    const VU t3 = hn::InterleaveUpper(du, b2, b3);
    const VU u0 = hn::BitCast(du, hn::InterleaveLower(du64, hn::BitCast(du64, t0), hn::BitCast(du64, t2)));
    const VU u1 = hn::BitCast(du, hn::InterleaveUpper(du64, hn::BitCast(du64, t0), hn::BitCast(du64, t2)));
    const VU u2 = hn::BitCast(du, hn::InterleaveLower(du64, hn::BitCast(du64, t1), hn::BitCast(du64, t3)));
    const VU u3 = hn::BitCast(du, hn::InterleaveUpper(du64, hn::BitCast(du64, t1), hn::BitCast(du64, t3)));
    b0 = hn::ConcatLowerLower(du, u1, u0);
    b1 = hn::ConcatLowerLower(du, u3, u2);
    b2 = hn::ConcatUpperUpper(du, u1, u0);
    b3 = hn::ConcatUpperUpper(du, u3, u2);
}
#endif

  //-------------------------------------------------------------------------------------------
// The 32 key network on its own, for the unit test. keys holds 32 values and need not be
// aligned.
bool sdmTrellisSortKeys32_8Lanes_Impl(uint32_t *keys)
{
#if !HWY_HAVE_SCALABLE && HWY_MAX_BYTES >= 32
    const hn::FixedTag<uint32_t, 8> du;
    hn::Vec<decltype(du)> b0 = hn::LoadU(du, &keys[0]);
    hn::Vec<decltype(du)> b1 = hn::LoadU(du, &keys[8]);
    hn::Vec<decltype(du)> b2 = hn::LoadU(du, &keys[16]);
    hn::Vec<decltype(du)> b3 = hn::LoadU(du, &keys[24]);
    sdmTrellisSortKeys32_8Lanes_Network(b0, b1, b2, b3);
    hn::StoreU(b0, du, &keys[0]);
    hn::StoreU(b1, du, &keys[8]);
    hn::StoreU(b2, du, &keys[16]);
    hn::StoreU(b3, du, &keys[24]);
    return true;
#else
    (void)keys;
    return false;
#endif
}

  //-------------------------------------------------------------------------------------------
// Low (16 path) V12 Viberti step, 8 lane: sdmTrellisVibertiStep_V12_8Lanes_Impl above with
// 16 paths kept, so every step evaluates 32 candidates instead of 64. The buffers and the
// sorting network hold 32 keys instead of 64, and phases C and D cover only the groups
// of parents 0..15 (noGroups is at most 2 under the guard below). Everything else - the
// arguments, the results, the state layout, the helpers of every phase and the
// (gen << 6) | slot hash encoding - is the High kernel unchanged. Returns false, having
// done nothing, when maxNoPaths or noCandidates is above 16 (the caller then runs the
// base scalar step) or when the Highway target in use has no 256 bit vectors.
bool sdmTrellisVibertiStep_V12_8Lanes_Paths16_Impl(SDMTrellisStates_Float *src, SDMTrellisStates_Float *dest,
    const SDMTrellisBlockFilter_Float *filter, float x, int noCandidates, int maxNoPaths,
    uint32_t pathMask, uint32_t trellisMask, uint32_t latencyMask, int *stateHashTable, int gen,
    int *oBitOut, float *minCostOut, int *noCandidatesOut)
{
#if !HWY_HAVE_SCALABLE && HWY_MAX_BYTES >= 32
    if(maxNoPaths > 16 || noCandidates > 16)
    {
        // More than 16 paths kept or more than 16 parents: the step would evaluate more
        // than the 32 candidate slots the buffers below hold. The caller runs the base
        // scalar step instead.
        return false;
    }

    const hn::FixedTag<float, 8> d;
    const hn::FixedTag<uint32_t, 8> du;
    const hn::FixedTag<int32_t, 8> dS;
    const hn::Half<decltype(d)> dH;
    const hn::Half<decltype(du)> duH;
    using VF = hn::Vec<decltype(d)>;
    using VU = hn::Vec<decltype(du)>;
    using VS = hn::Vec<decltype(dS)>;
    using MU = hn::Mask<decltype(du)>;

    const VU pathMaskV = hn::Set(du, pathMask);
    const VU latencyMaskV = hn::Set(du, latencyMask);
    // The candidate count as a signed vector: every index compared in this kernel is
    // small and non-negative, and the signed less-than is a bare pcmpgtd where the
    // unsigned one needs a sign flip.
    const VS noCandidatesS = hn::Set(dS, noCandidates);

    // A + B. calc and path history, groups of 8 parents (sdmTrellisCalc_8Lanes). Parents
    // 8g .. 8g+7 write the costs and paths of their A children to slots 16g .. 16g+7 and
    // of their B children to slots 16g+8 .. 16g+15, and their survivor records to rec.
    // The lanes of invalid parents (>= noCandidates) write stale values that phases C
    // and D mask out by parent < noCandidates.
    HWY_ALIGN float rec[4 * 64];
    const int noGroups = (noCandidates + 7) >> 3;
    for(int g = 0; g < noGroups; g++)
    {
        sdmTrellisCalc_8Lanes(src, dest, filter, x, g, pathMaskV, rec, 64);
    }

    // C. Min cost candidate and the output bit (sdmTrellisMinScan_8Lanes). Phases C and
    // D run over all 2 groups of parents whatever noCandidates is: the valid masks
    // take the parents >= noCandidates out, and their slots only hold stale values.
    const MU valid0 = hn::RebindMask(du, hn::Lt(hn::Iota(dS, 0), noCandidatesS));
    const MU valid1 = hn::RebindMask(du, hn::Lt(hn::Iota(dS, 8), noCandidatesS));
    const VU latency0 = hn::And(hn::Load(du, &src->path[0]), latencyMaskV);
    const VU latency1 = hn::And(hn::Load(du, &src->path[8]), latencyMaskV);
    const VU isZero0 = hn::VecFromMask(du, hn::Eq(latency0, hn::Zero(du)));
    const VU isZero1 = hn::VecFromMask(du, hn::Eq(latency1, hn::Zero(du)));
    VF minV = hn::Inf(d);
    VU ordV = hn::Zero(du);
    sdmTrellisMinScan_8Lanes(dest, 0, valid0, isZero0, minV, ordV);
    sdmTrellisMinScan_8Lanes(dest, 1, valid1, isZero1, minV, ordV);
    // The overall minimum, then the smallest position among the lanes that hold it. Both
    // reductions leave their result in every lane of a 128 bit vector, and the position's
    // flag is widened from there, so the keep masks of phase D depend on it through
    // vector operations only.
    const hn::Vec<decltype(dH)> minH = sdmTrellisMinOfLanes_8Lanes(dH, minV);
    const float minCost = hn::GetLane(minH);
    const MU isMin = hn::RebindMask(du, hn::Eq(minV, hn::Combine(d, minH, minH)));
    const hn::Vec<decltype(duH)> ordH = sdmTrellisMinOfLanes_8Lanes(duH,
        hn::IfThenElse(isMin, ordV, hn::Set(du, 0xFFFFFFFFu)));
    const hn::Vec<decltype(duH)> minIsZeroH = hn::VecFromMask(duH, hn::TestBit(ordH, hn::Set(duH, 1u)));
    const VU minIsZero = hn::Combine(du, minIsZeroH, minIsZeroH);
    const int oBit = 1 - static_cast<int>(hn::GetLane(ordH) & 1u);

    // D + E1. Prune, and build the sort keys in registers (sdmTrellisSortKeys_8Lanes).
    // The A and the B children of parents 8q .. 8q+7 share one keep mask. Every one of
    // the 32 slots gets a key: the pruned and the invalid ones sort last, and the walk
    // stops after the `written` kept keys.
    //
    // Earlier versions of this kernel compacted the kept slots, costs and states with
    // CompressStore and keyed on the compact index. The compact index ascends with the
    // slot, so keying on the slot gives the same order; the walk reads the slot straight
    // from the key and the state from dest->path. Gone are six CompressStore calls (a
    // table lookup, a variable shift and a lane crossing permute each), the pass over
    // the compacted costs and its store to load forwarding stalls.
    const MU keep0 = sdmTrellisKeep_8Lanes(latency0, isZero0, latencyMaskV, minIsZero, valid0);
    const MU keep1 = sdmTrellisKeep_8Lanes(latency1, isZero1, latencyMaskV, minIsZero, valid1);
    const int written = 2 * sdmTrellisCountMasks_8Lanes(hn::Add(hn::VecFromMask(du, keep0), hn::VecFromMask(du, keep1)));
    VU b0 = sdmTrellisSortKeys_8Lanes(dest, 0, keep0);
    VU b1 = sdmTrellisSortKeys_8Lanes(dest, 8, keep0);
    VU b2 = sdmTrellisSortKeys_8Lanes(dest, 16, keep1);
    VU b3 = sdmTrellisSortKeys_8Lanes(dest, 24, keep1);

    // E2. Sort the 32 keys. They are distinct (the slot occupies the six low bits), so
    // the result is the exact ascending (bucket, slot) order the 4 lane Low kernel's
    // network gives.
    sdmTrellisSortKeys32_8Lanes_Network(b0, b1, b2, b3);
    HWY_ALIGN uint32_t keyBuf[32];
    hn::Store(b0, du, &keyBuf[0]);
    hn::Store(b1, du, &keyBuf[8]);
    hn::Store(b2, du, &keyBuf[16]);
    hn::Store(b3, du, &keyBuf[24]);

    // E3b. The walk: keyBuf[p] & 63 is the slot of the p-th cheapest kept candidate.
    // The first candidate per next state (the generation-tagged hash table) is kept
    // until maxNoPaths survivors are found. The walk only selects: it writes the record
    // code of survivor n to survivors[n], and phase F moves the survivors.
    uint32_t survivors[16];
    const int n = sdmTrellisWalk_8Lanes(keyBuf, written, dest, trellisMask, stateHashTable, gen, maxNoPaths, survivors);

    // F. Move the survivors' states, costs and paths to src at their compact positions.
    sdmTrellisCopySurvivors_8Lanes<2>(src, rec, survivors, n, minCost);

    *oBitOut = oBit;
    *minCostOut = minCost;
    *noCandidatesOut = n;
    return true;
#else
    (void)src; (void)dest; (void)filter; (void)x; (void)noCandidates; (void)maxNoPaths;
    (void)pathMask; (void)trellisMask; (void)latencyMask; (void)stateHashTable; (void)gen;
    (void)oBitOut; (void)minCostOut; (void)noCandidatesOut;
    return false;
#endif
}

//-------------------------------------------------------------------------------------------
} // namespace HWY_NAMESPACE
} // namespace engine
} // namespace omega
HWY_AFTER_NAMESPACE();
//-------------------------------------------------------------------------------------------
#if HWY_ONCE
//-------------------------------------------------------------------------------------------
namespace omega
{
namespace engine
{
//-------------------------------------------------------------------------------------------

template <typename T> void freeSDMFreeTrellisBlockFilter(SDMTrellisBlockFilter<T> *filter)
{
    if(filter != nullptr)
    {
        delete filter;
    }
}

//-------------------------------------------------------------------------------------------

template <typename T> SDMTrellisBlockFilter<T> *getSDMTrellisBlockFilter(int dsdRate, bool isClans)
{
    const SDMTrellisFilterBase *bFilter = getTrellisBaseFilter(dsdRate, isClans);
    SDMTrellisBlockFilter<T> *filter;

    if(bFilter != nullptr)
    {
        filter = new SDMTrellisBlockFilter<T>();
        if(filter != nullptr)
        {
            for(int coeffIdx = 0; coeffIdx < 8; coeffIdx++)
            {
                for(int idx = 0; idx < 8; idx++)
                {
                    filter->a[coeffIdx][idx] = static_cast<T>(bFilter->a[coeffIdx]);
                }
                filter->aCoeff[coeffIdx] = static_cast<T>(bFilter->a[coeffIdx]);
            }
            for(int coeffIdx = 0; coeffIdx < 4; coeffIdx++)
            {
                for(int idx = 0; idx < 8; idx++)
                {
                    filter->g[coeffIdx][idx] = static_cast<T>(bFilter->g[coeffIdx << 1]);
                }
                filter->gCoeff[coeffIdx] = static_cast<T>(bFilter->g[coeffIdx << 1]);
            }
            filter->gain = static_cast<T>(bFilter->gain);
        }
    }
    return filter;
}

//-------------------------------------------------------------------------------------------

template <typename T> SDMTrellisStates<T> *allocateSDMTrellisStates()
{
    SDMTrellisStates<T> *states = new SDMTrellisStates<T>();
    if(states != nullptr)
    {
        for(int idx = 0; idx < c_maxNoSDMTrellisPaths; idx++)
        {
            for(int j = 0; j < 8; j++)
            {
                states->states[j][idx] = static_cast<T>(0.0);
            }
            states->cost[idx] = static_cast<T>(0.0);
            // https://pieterharpe.nl/docs/report_trunc.pdf Page.12
            // 0b01010101... zero DC level.
            states->path[idx] = 0x55555555;
        }
    }
    return states;
}

//-------------------------------------------------------------------------------------------

template <typename T> void freeSDMTrellisStates(SDMTrellisStates<T> *states)
{
    if(states != nullptr)
    {
        delete states;
    }
}

//-------------------------------------------------------------------------------------------
// Explicit instantiations
//-------------------------------------------------------------------------------------------

template ENGINE_EXPORT SDMTrellisBlockFilter<float> *getSDMTrellisBlockFilter(int dsdRate, bool isClans);
template ENGINE_EXPORT void freeSDMFreeTrellisBlockFilter(SDMTrellisBlockFilter<float> *filter);
template ENGINE_EXPORT SDMTrellisStates<float> *allocateSDMTrellisStates();
template ENGINE_EXPORT void freeSDMTrellisStates(SDMTrellisStates<float> *states);

template ENGINE_EXPORT SDMTrellisBlockFilter<double> *getSDMTrellisBlockFilter(int dsdRate, bool isClans);
template ENGINE_EXPORT void freeSDMFreeTrellisBlockFilter(SDMTrellisBlockFilter<double> *filter);
template ENGINE_EXPORT SDMTrellisStates<double> *allocateSDMTrellisStates();
template ENGINE_EXPORT void freeSDMTrellisStates(SDMTrellisStates<double> *states);

//-------------------------------------------------------------------------------------------

HWY_EXPORT(sdmCalcTrellisBlockFilter_4Lanes_Float);
HWY_EXPORT(sdmCalcTrellisBlockFilter_8Lanes_Float);
HWY_EXPORT(sdmCalcTrellisBlockFilter_4Lanes_Double);
HWY_EXPORT(sdmCalcTrellisBlockFilter_8Lanes_Double);

//-------------------------------------------------------------------------------------------

bool sdmCalcTrellisBlockFilter4Lanes(const SDMTrellisStates_Float *src, SDMTrellisStates_Float *dest, 
    const SDMTrellisBlockFilter_Float *filter, float x, int fromPathIndex)
{
    return HWY_DYNAMIC_DISPATCH(sdmCalcTrellisBlockFilter_4Lanes_Float)(src, dest, filter, x, fromPathIndex);
}

//-------------------------------------------------------------------------------------------

bool sdmCalcTrellisBlockFilter8Lanes(const SDMTrellisStates_Float *src, SDMTrellisStates_Float *dest, 
    const SDMTrellisBlockFilter_Float *filter, float x, int fromPathIndex)
{
    return HWY_DYNAMIC_DISPATCH(sdmCalcTrellisBlockFilter_8Lanes_Float)(src, dest, filter, x, fromPathIndex);
}

//-------------------------------------------------------------------------------------------

bool sdmCalcTrellisBlockFilter4Lanes(const SDMTrellisStates_Double *src, SDMTrellisStates_Double *dest, 
    const SDMTrellisBlockFilter_Double *filter, double x, int fromPathIndex)
{
    return HWY_DYNAMIC_DISPATCH(sdmCalcTrellisBlockFilter_4Lanes_Double)(src, dest, filter, x, fromPathIndex);
}

//-------------------------------------------------------------------------------------------

bool sdmCalcTrellisBlockFilter8Lanes(const SDMTrellisStates_Double *src, SDMTrellisStates_Double *dest, 
    const SDMTrellisBlockFilter_Double *filter, double x, int fromPathIndex)
{
    return HWY_DYNAMIC_DISPATCH(sdmCalcTrellisBlockFilter_8Lanes_Double)(src, dest, filter, x, fromPathIndex);
}

//-------------------------------------------------------------------------------------------

HWY_EXPORT(is4LanesFloatSupported_Impl);
HWY_EXPORT(is8LanesFloatSupported_Impl);
HWY_EXPORT(is4LanesDoubleSupported_Impl);
HWY_EXPORT(is8LanesDoubleSupported_Impl);

//-------------------------------------------------------------------------------------------

bool is4LanesFloatSupported()
{
	return HWY_DYNAMIC_DISPATCH(is4LanesFloatSupported_Impl)();
}

//-------------------------------------------------------------------------------------------

bool is8LanesFloatSupported()
{
	return HWY_DYNAMIC_DISPATCH(is8LanesFloatSupported_Impl)();
}

//-------------------------------------------------------------------------------------------

bool is4LanesDoubleSupported()
{
	return HWY_DYNAMIC_DISPATCH(is4LanesDoubleSupported_Impl)();
}

//-------------------------------------------------------------------------------------------

bool is8LanesDoubleSupported()
{
	return HWY_DYNAMIC_DISPATCH(is8LanesDoubleSupported_Impl)();
}

//-------------------------------------------------------------------------------------------

std::vector<int64_t> sdmTrellisSupportedTargets()
{
    return hwy::SupportedAndGeneratedTargets();
}

//-------------------------------------------------------------------------------------------

const char *sdmTrellisTargetName(int64_t target)
{
    return hwy::TargetName(target);
}

//-------------------------------------------------------------------------------------------

void sdmTrellisSetTarget(int64_t target)
{
    hwy::SetSupportedTargetsForTest(target);
}

  //-------------------------------------------------------------------------------------------

HWY_EXPORT(sdmTrellisVibertiStep_V12_Impl);

  //-------------------------------------------------------------------------------------------

bool sdmTrellisVibertiStep_V12(SDMTrellisStates_Float *src, SDMTrellisStates_Float *dest,
    const SDMTrellisBlockFilter_Float *filter, float x, int noCandidates, int maxNoPaths,
    uint32_t pathMask, uint32_t trellisMask, uint32_t latencyMask, int *stateHashTable,
    int gen, int *oBitOut, float *minCostOut, int *noCandidatesOut)
{
    return HWY_DYNAMIC_DISPATCH(sdmTrellisVibertiStep_V12_Impl)(src, dest, filter, x, noCandidates,
        maxNoPaths, pathMask, trellisMask, latencyMask, stateHashTable, gen, oBitOut, minCostOut,
        noCandidatesOut);
}

  //-------------------------------------------------------------------------------------------

HWY_EXPORT(sdmTrellisVibertiStep_V12_8Lanes_Impl);

  //-------------------------------------------------------------------------------------------

bool sdmTrellisVibertiStep_V12_8Lanes(SDMTrellisStates_Float *src, SDMTrellisStates_Float *dest,
    const SDMTrellisBlockFilter_Float *filter, float x, int noCandidates, int maxNoPaths,
    uint32_t pathMask, uint32_t trellisMask, uint32_t latencyMask, int *stateHashTable,
    int gen, int *oBitOut, float *minCostOut, int *noCandidatesOut)
{
    return HWY_DYNAMIC_DISPATCH(sdmTrellisVibertiStep_V12_8Lanes_Impl)(src, dest, filter, x, noCandidates,
        maxNoPaths, pathMask, trellisMask, latencyMask, stateHashTable, gen, oBitOut, minCostOut,
        noCandidatesOut);
}

  //-------------------------------------------------------------------------------------------

HWY_EXPORT(sdmTrellisSortKeys64_8Lanes_Impl);

  //-------------------------------------------------------------------------------------------

bool sdmTrellisSortKeys64_8Lanes(uint32_t *keys)
{
    return HWY_DYNAMIC_DISPATCH(sdmTrellisSortKeys64_8Lanes_Impl)(keys);
}

  //-------------------------------------------------------------------------------------------

HWY_EXPORT(sdmTrellisVibertiStep_V12_Paths16_Impl);

  //-------------------------------------------------------------------------------------------

bool sdmTrellisVibertiStep_V12_Paths16(SDMTrellisStates_Float *src, SDMTrellisStates_Float *dest,
    const SDMTrellisBlockFilter_Float *filter, float x, int noCandidates, int maxNoPaths,
    uint32_t pathMask, uint32_t trellisMask, uint32_t latencyMask, int *stateHashTable,
    int gen, int *oBitOut, float *minCostOut, int *noCandidatesOut)
{
    return HWY_DYNAMIC_DISPATCH(sdmTrellisVibertiStep_V12_Paths16_Impl)(src, dest, filter, x, noCandidates,
        maxNoPaths, pathMask, trellisMask, latencyMask, stateHashTable, gen, oBitOut, minCostOut,
        noCandidatesOut);
}

  //-------------------------------------------------------------------------------------------

HWY_EXPORT(sdmTrellisSortKeys32_4Lanes_Impl);

  //-------------------------------------------------------------------------------------------

bool sdmTrellisSortKeys32_4Lanes(uint32_t *keys)
{
    return HWY_DYNAMIC_DISPATCH(sdmTrellisSortKeys32_4Lanes_Impl)(keys);
}

  //-------------------------------------------------------------------------------------------

HWY_EXPORT(sdmTrellisVibertiStep_V12_8Lanes_Paths16_Impl);

  //-------------------------------------------------------------------------------------------

bool sdmTrellisVibertiStep_V12_8Lanes_Paths16(SDMTrellisStates_Float *src, SDMTrellisStates_Float *dest,
    const SDMTrellisBlockFilter_Float *filter, float x, int noCandidates, int maxNoPaths,
    uint32_t pathMask, uint32_t trellisMask, uint32_t latencyMask, int *stateHashTable,
    int gen, int *oBitOut, float *minCostOut, int *noCandidatesOut)
{
    return HWY_DYNAMIC_DISPATCH(sdmTrellisVibertiStep_V12_8Lanes_Paths16_Impl)(src, dest, filter, x,
        noCandidates, maxNoPaths, pathMask, trellisMask, latencyMask, stateHashTable, gen, oBitOut,
        minCostOut, noCandidatesOut);
}

  //-------------------------------------------------------------------------------------------

HWY_EXPORT(sdmTrellisSortKeys32_8Lanes_Impl);

  //-------------------------------------------------------------------------------------------

bool sdmTrellisSortKeys32_8Lanes(uint32_t *keys)
{
    return HWY_DYNAMIC_DISPATCH(sdmTrellisSortKeys32_8Lanes_Impl)(keys);
}

//-------------------------------------------------------------------------------------------
} // namespace engine
} // namespace omega
//-------------------------------------------------------------------------------------------
#endif
//-------------------------------------------------------------------------------------------
