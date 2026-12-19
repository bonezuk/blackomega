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
// held as 8 vectors of 8 lanes, key s in lane s & 7 of vector s >> 3. It is the same
// bitonic network as the 4 lane kernel's E2 (21 stages, 672 compare-exchanges, alternating
// directions), laid out for 256 bit vectors: the stages of distance j >= 8 are whole
// vector min/max pairs (24 pairs instead of 80), the stages of distance 1, 2 and 4 pair
// lanes of one vector (120 vectors instead of 176). An in-vector stage shuffles the
// partner lanes into place, takes the unsigned Min and Max (vpminud / vpmaxud) and blends
// them with the stage's fixed lane pattern; the patterns of all but the first three stages
// are plain immediate blends (OddEven on 32 or 64 bit lanes, ConcatUpperLower). Generated
// code; the generator simulated the network against a scalar sort, and the unit test
// SDMTrellisBlock_V2_Test.V12_8LaneSortNetwork checks the compiled network.
#if !HWY_HAVE_SCALABLE && HWY_MAX_BYTES >= 32
HWY_INLINE void sdmTrellisSortKeys64_8Lanes_Network(uint32_t *keyBuf)
{
    const hn::FixedTag<uint32_t, 8> du;
    const hn::FixedTag<uint64_t, 4> du64;
    using VU = hn::Vec<decltype(du)>;
    using MU = hn::Mask<decltype(du)>;

    VU b0 = hn::Load(du, &keyBuf[0]);
    VU b1 = hn::Load(du, &keyBuf[8]);
    VU b2 = hn::Load(du, &keyBuf[16]);
    VU b3 = hn::Load(du, &keyBuf[24]);
    VU b4 = hn::Load(du, &keyBuf[32]);
    VU b5 = hn::Load(du, &keyBuf[40]);
    VU b6 = hn::Load(du, &keyBuf[48]);
    VU b7 = hn::Load(du, &keyBuf[56]);
    // Lanes the minimum lands in, for the stages whose pattern is not a plain blend.
    HWY_ALIGN static const uint32_t c_minLanes[3][8] = {
        { 0xFFFFFFFFu, 0xFFFFFFFFu, 0u, 0u, 0u, 0u, 0xFFFFFFFFu, 0xFFFFFFFFu },
        { 0xFFFFFFFFu, 0u, 0xFFFFFFFFu, 0u, 0u, 0xFFFFFFFFu, 0u, 0xFFFFFFFFu },
        { 0xFFFFFFFFu, 0u, 0u, 0xFFFFFFFFu, 0xFFFFFFFFu, 0u, 0u, 0xFFFFFFFFu },
    };
    const MU mMin0167 = hn::MaskFromVec(hn::Load(du, c_minLanes[0]));
    const MU mMin0257 = hn::MaskFromVec(hn::Load(du, c_minLanes[1]));
    const MU mMin0347 = hn::MaskFromVec(hn::Load(du, c_minLanes[2]));
    // Stage k=2 j=1: intra-vector.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0); const VU mn = hn::Min(b0, vp); const VU mx = hn::Max(b0, vp); b0 = hn::IfThenElse(mMin0347, mn, mx); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1); const VU mn = hn::Min(b1, vp); const VU mx = hn::Max(b1, vp); b1 = hn::IfThenElse(mMin0347, mn, mx); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const VU mn = hn::Min(b2, vp); const VU mx = hn::Max(b2, vp); b2 = hn::IfThenElse(mMin0347, mn, mx); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const VU mn = hn::Min(b3, vp); const VU mx = hn::Max(b3, vp); b3 = hn::IfThenElse(mMin0347, mn, mx); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b4); const VU mn = hn::Min(b4, vp); const VU mx = hn::Max(b4, vp); b4 = hn::IfThenElse(mMin0347, mn, mx); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b5); const VU mn = hn::Min(b5, vp); const VU mx = hn::Max(b5, vp); b5 = hn::IfThenElse(mMin0347, mn, mx); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b6); const VU mn = hn::Min(b6, vp); const VU mx = hn::Max(b6, vp); b6 = hn::IfThenElse(mMin0347, mn, mx); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b7); const VU mn = hn::Min(b7, vp); const VU mx = hn::Max(b7, vp); b7 = hn::IfThenElse(mMin0347, mn, mx); }
    // Stage k=4 j=2: intra-vector.
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b0); const VU mn = hn::Min(b0, vp); const VU mx = hn::Max(b0, vp); b0 = hn::IfThenElse(mMin0167, mn, mx); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b1); const VU mn = hn::Min(b1, vp); const VU mx = hn::Max(b1, vp); b1 = hn::IfThenElse(mMin0167, mn, mx); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b2); const VU mn = hn::Min(b2, vp); const VU mx = hn::Max(b2, vp); b2 = hn::IfThenElse(mMin0167, mn, mx); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b3); const VU mn = hn::Min(b3, vp); const VU mx = hn::Max(b3, vp); b3 = hn::IfThenElse(mMin0167, mn, mx); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b4); const VU mn = hn::Min(b4, vp); const VU mx = hn::Max(b4, vp); b4 = hn::IfThenElse(mMin0167, mn, mx); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b5); const VU mn = hn::Min(b5, vp); const VU mx = hn::Max(b5, vp); b5 = hn::IfThenElse(mMin0167, mn, mx); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b6); const VU mn = hn::Min(b6, vp); const VU mx = hn::Max(b6, vp); b6 = hn::IfThenElse(mMin0167, mn, mx); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b7); const VU mn = hn::Min(b7, vp); const VU mx = hn::Max(b7, vp); b7 = hn::IfThenElse(mMin0167, mn, mx); }
    // Stage k=4 j=1: intra-vector.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0); const VU mn = hn::Min(b0, vp); const VU mx = hn::Max(b0, vp); b0 = hn::IfThenElse(mMin0257, mn, mx); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1); const VU mn = hn::Min(b1, vp); const VU mx = hn::Max(b1, vp); b1 = hn::IfThenElse(mMin0257, mn, mx); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const VU mn = hn::Min(b2, vp); const VU mx = hn::Max(b2, vp); b2 = hn::IfThenElse(mMin0257, mn, mx); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const VU mn = hn::Min(b3, vp); const VU mx = hn::Max(b3, vp); b3 = hn::IfThenElse(mMin0257, mn, mx); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b4); const VU mn = hn::Min(b4, vp); const VU mx = hn::Max(b4, vp); b4 = hn::IfThenElse(mMin0257, mn, mx); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b5); const VU mn = hn::Min(b5, vp); const VU mx = hn::Max(b5, vp); b5 = hn::IfThenElse(mMin0257, mn, mx); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b6); const VU mn = hn::Min(b6, vp); const VU mx = hn::Max(b6, vp); b6 = hn::IfThenElse(mMin0257, mn, mx); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b7); const VU mn = hn::Min(b7, vp); const VU mx = hn::Max(b7, vp); b7 = hn::IfThenElse(mMin0257, mn, mx); }
    // Stage k=8 j=4: intra-vector.
    { const VU vp = hn::SwapAdjacentBlocks(b0); const VU mn = hn::Min(b0, vp); const VU mx = hn::Max(b0, vp); b0 = hn::ConcatUpperLower(du, mx, mn); }
    { const VU vp = hn::SwapAdjacentBlocks(b1); const VU mn = hn::Min(b1, vp); const VU mx = hn::Max(b1, vp); b1 = hn::ConcatUpperLower(du, mn, mx); }
    { const VU vp = hn::SwapAdjacentBlocks(b2); const VU mn = hn::Min(b2, vp); const VU mx = hn::Max(b2, vp); b2 = hn::ConcatUpperLower(du, mx, mn); }
    { const VU vp = hn::SwapAdjacentBlocks(b3); const VU mn = hn::Min(b3, vp); const VU mx = hn::Max(b3, vp); b3 = hn::ConcatUpperLower(du, mn, mx); }
    { const VU vp = hn::SwapAdjacentBlocks(b4); const VU mn = hn::Min(b4, vp); const VU mx = hn::Max(b4, vp); b4 = hn::ConcatUpperLower(du, mx, mn); }
    { const VU vp = hn::SwapAdjacentBlocks(b5); const VU mn = hn::Min(b5, vp); const VU mx = hn::Max(b5, vp); b5 = hn::ConcatUpperLower(du, mn, mx); }
    { const VU vp = hn::SwapAdjacentBlocks(b6); const VU mn = hn::Min(b6, vp); const VU mx = hn::Max(b6, vp); b6 = hn::ConcatUpperLower(du, mx, mn); }
    { const VU vp = hn::SwapAdjacentBlocks(b7); const VU mn = hn::Min(b7, vp); const VU mx = hn::Max(b7, vp); b7 = hn::ConcatUpperLower(du, mn, mx); }
    // Stage k=8 j=2: intra-vector.
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b0); const VU mn = hn::Min(b0, vp); const VU mx = hn::Max(b0, vp); b0 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b1); const VU mn = hn::Min(b1, vp); const VU mx = hn::Max(b1, vp); b1 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mn), hn::BitCast(du64, mx))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b2); const VU mn = hn::Min(b2, vp); const VU mx = hn::Max(b2, vp); b2 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b3); const VU mn = hn::Min(b3, vp); const VU mx = hn::Max(b3, vp); b3 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mn), hn::BitCast(du64, mx))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b4); const VU mn = hn::Min(b4, vp); const VU mx = hn::Max(b4, vp); b4 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b5); const VU mn = hn::Min(b5, vp); const VU mx = hn::Max(b5, vp); b5 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mn), hn::BitCast(du64, mx))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b6); const VU mn = hn::Min(b6, vp); const VU mx = hn::Max(b6, vp); b6 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b7); const VU mn = hn::Min(b7, vp); const VU mx = hn::Max(b7, vp); b7 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mn), hn::BitCast(du64, mx))); }
    // Stage k=8 j=1: intra-vector.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0); const VU mn = hn::Min(b0, vp); const VU mx = hn::Max(b0, vp); b0 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1); const VU mn = hn::Min(b1, vp); const VU mx = hn::Max(b1, vp); b1 = hn::OddEven(mn, mx); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const VU mn = hn::Min(b2, vp); const VU mx = hn::Max(b2, vp); b2 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const VU mn = hn::Min(b3, vp); const VU mx = hn::Max(b3, vp); b3 = hn::OddEven(mn, mx); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b4); const VU mn = hn::Min(b4, vp); const VU mx = hn::Max(b4, vp); b4 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b5); const VU mn = hn::Min(b5, vp); const VU mx = hn::Max(b5, vp); b5 = hn::OddEven(mn, mx); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b6); const VU mn = hn::Min(b6, vp); const VU mx = hn::Max(b6, vp); b6 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b7); const VU mn = hn::Min(b7, vp); const VU mx = hn::Max(b7, vp); b7 = hn::OddEven(mn, mx); }
    // Stage k=16 j=8: vector pairs (m, m+1).
    { const VU mn = hn::Min(b0, b1); const VU mx = hn::Max(b0, b1); b0 = mn; b1 = mx; }
    { const VU mn = hn::Min(b2, b3); const VU mx = hn::Max(b2, b3); b2 = mx; b3 = mn; }
    { const VU mn = hn::Min(b4, b5); const VU mx = hn::Max(b4, b5); b4 = mn; b5 = mx; }
    { const VU mn = hn::Min(b6, b7); const VU mx = hn::Max(b6, b7); b6 = mx; b7 = mn; }
    // Stage k=16 j=4: intra-vector.
    { const VU vp = hn::SwapAdjacentBlocks(b0); const VU mn = hn::Min(b0, vp); const VU mx = hn::Max(b0, vp); b0 = hn::ConcatUpperLower(du, mx, mn); }
    { const VU vp = hn::SwapAdjacentBlocks(b1); const VU mn = hn::Min(b1, vp); const VU mx = hn::Max(b1, vp); b1 = hn::ConcatUpperLower(du, mx, mn); }
    { const VU vp = hn::SwapAdjacentBlocks(b2); const VU mn = hn::Min(b2, vp); const VU mx = hn::Max(b2, vp); b2 = hn::ConcatUpperLower(du, mn, mx); }
    { const VU vp = hn::SwapAdjacentBlocks(b3); const VU mn = hn::Min(b3, vp); const VU mx = hn::Max(b3, vp); b3 = hn::ConcatUpperLower(du, mn, mx); }
    { const VU vp = hn::SwapAdjacentBlocks(b4); const VU mn = hn::Min(b4, vp); const VU mx = hn::Max(b4, vp); b4 = hn::ConcatUpperLower(du, mx, mn); }
    { const VU vp = hn::SwapAdjacentBlocks(b5); const VU mn = hn::Min(b5, vp); const VU mx = hn::Max(b5, vp); b5 = hn::ConcatUpperLower(du, mx, mn); }
    { const VU vp = hn::SwapAdjacentBlocks(b6); const VU mn = hn::Min(b6, vp); const VU mx = hn::Max(b6, vp); b6 = hn::ConcatUpperLower(du, mn, mx); }
    { const VU vp = hn::SwapAdjacentBlocks(b7); const VU mn = hn::Min(b7, vp); const VU mx = hn::Max(b7, vp); b7 = hn::ConcatUpperLower(du, mn, mx); }
    // Stage k=16 j=2: intra-vector.
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b0); const VU mn = hn::Min(b0, vp); const VU mx = hn::Max(b0, vp); b0 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b1); const VU mn = hn::Min(b1, vp); const VU mx = hn::Max(b1, vp); b1 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b2); const VU mn = hn::Min(b2, vp); const VU mx = hn::Max(b2, vp); b2 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mn), hn::BitCast(du64, mx))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b3); const VU mn = hn::Min(b3, vp); const VU mx = hn::Max(b3, vp); b3 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mn), hn::BitCast(du64, mx))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b4); const VU mn = hn::Min(b4, vp); const VU mx = hn::Max(b4, vp); b4 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b5); const VU mn = hn::Min(b5, vp); const VU mx = hn::Max(b5, vp); b5 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b6); const VU mn = hn::Min(b6, vp); const VU mx = hn::Max(b6, vp); b6 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mn), hn::BitCast(du64, mx))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b7); const VU mn = hn::Min(b7, vp); const VU mx = hn::Max(b7, vp); b7 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mn), hn::BitCast(du64, mx))); }
    // Stage k=16 j=1: intra-vector.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0); const VU mn = hn::Min(b0, vp); const VU mx = hn::Max(b0, vp); b0 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1); const VU mn = hn::Min(b1, vp); const VU mx = hn::Max(b1, vp); b1 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const VU mn = hn::Min(b2, vp); const VU mx = hn::Max(b2, vp); b2 = hn::OddEven(mn, mx); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const VU mn = hn::Min(b3, vp); const VU mx = hn::Max(b3, vp); b3 = hn::OddEven(mn, mx); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b4); const VU mn = hn::Min(b4, vp); const VU mx = hn::Max(b4, vp); b4 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b5); const VU mn = hn::Min(b5, vp); const VU mx = hn::Max(b5, vp); b5 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b6); const VU mn = hn::Min(b6, vp); const VU mx = hn::Max(b6, vp); b6 = hn::OddEven(mn, mx); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b7); const VU mn = hn::Min(b7, vp); const VU mx = hn::Max(b7, vp); b7 = hn::OddEven(mn, mx); }
    // Stage k=32 j=16: vector pairs (m, m+2).
    { const VU mn = hn::Min(b0, b2); const VU mx = hn::Max(b0, b2); b0 = mn; b2 = mx; }
    { const VU mn = hn::Min(b1, b3); const VU mx = hn::Max(b1, b3); b1 = mn; b3 = mx; }
    { const VU mn = hn::Min(b4, b6); const VU mx = hn::Max(b4, b6); b4 = mx; b6 = mn; }
    { const VU mn = hn::Min(b5, b7); const VU mx = hn::Max(b5, b7); b5 = mx; b7 = mn; }
    // Stage k=32 j=8: vector pairs (m, m+1).
    { const VU mn = hn::Min(b0, b1); const VU mx = hn::Max(b0, b1); b0 = mn; b1 = mx; }
    { const VU mn = hn::Min(b2, b3); const VU mx = hn::Max(b2, b3); b2 = mn; b3 = mx; }
    { const VU mn = hn::Min(b4, b5); const VU mx = hn::Max(b4, b5); b4 = mx; b5 = mn; }
    { const VU mn = hn::Min(b6, b7); const VU mx = hn::Max(b6, b7); b6 = mx; b7 = mn; }
    // Stage k=32 j=4: intra-vector.
    { const VU vp = hn::SwapAdjacentBlocks(b0); const VU mn = hn::Min(b0, vp); const VU mx = hn::Max(b0, vp); b0 = hn::ConcatUpperLower(du, mx, mn); }
    { const VU vp = hn::SwapAdjacentBlocks(b1); const VU mn = hn::Min(b1, vp); const VU mx = hn::Max(b1, vp); b1 = hn::ConcatUpperLower(du, mx, mn); }
    { const VU vp = hn::SwapAdjacentBlocks(b2); const VU mn = hn::Min(b2, vp); const VU mx = hn::Max(b2, vp); b2 = hn::ConcatUpperLower(du, mx, mn); }
    { const VU vp = hn::SwapAdjacentBlocks(b3); const VU mn = hn::Min(b3, vp); const VU mx = hn::Max(b3, vp); b3 = hn::ConcatUpperLower(du, mx, mn); }
    { const VU vp = hn::SwapAdjacentBlocks(b4); const VU mn = hn::Min(b4, vp); const VU mx = hn::Max(b4, vp); b4 = hn::ConcatUpperLower(du, mn, mx); }
    { const VU vp = hn::SwapAdjacentBlocks(b5); const VU mn = hn::Min(b5, vp); const VU mx = hn::Max(b5, vp); b5 = hn::ConcatUpperLower(du, mn, mx); }
    { const VU vp = hn::SwapAdjacentBlocks(b6); const VU mn = hn::Min(b6, vp); const VU mx = hn::Max(b6, vp); b6 = hn::ConcatUpperLower(du, mn, mx); }
    { const VU vp = hn::SwapAdjacentBlocks(b7); const VU mn = hn::Min(b7, vp); const VU mx = hn::Max(b7, vp); b7 = hn::ConcatUpperLower(du, mn, mx); }
    // Stage k=32 j=2: intra-vector.
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b0); const VU mn = hn::Min(b0, vp); const VU mx = hn::Max(b0, vp); b0 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b1); const VU mn = hn::Min(b1, vp); const VU mx = hn::Max(b1, vp); b1 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b2); const VU mn = hn::Min(b2, vp); const VU mx = hn::Max(b2, vp); b2 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b3); const VU mn = hn::Min(b3, vp); const VU mx = hn::Max(b3, vp); b3 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b4); const VU mn = hn::Min(b4, vp); const VU mx = hn::Max(b4, vp); b4 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mn), hn::BitCast(du64, mx))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b5); const VU mn = hn::Min(b5, vp); const VU mx = hn::Max(b5, vp); b5 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mn), hn::BitCast(du64, mx))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b6); const VU mn = hn::Min(b6, vp); const VU mx = hn::Max(b6, vp); b6 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mn), hn::BitCast(du64, mx))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b7); const VU mn = hn::Min(b7, vp); const VU mx = hn::Max(b7, vp); b7 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mn), hn::BitCast(du64, mx))); }
    // Stage k=32 j=1: intra-vector.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0); const VU mn = hn::Min(b0, vp); const VU mx = hn::Max(b0, vp); b0 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1); const VU mn = hn::Min(b1, vp); const VU mx = hn::Max(b1, vp); b1 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const VU mn = hn::Min(b2, vp); const VU mx = hn::Max(b2, vp); b2 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const VU mn = hn::Min(b3, vp); const VU mx = hn::Max(b3, vp); b3 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b4); const VU mn = hn::Min(b4, vp); const VU mx = hn::Max(b4, vp); b4 = hn::OddEven(mn, mx); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b5); const VU mn = hn::Min(b5, vp); const VU mx = hn::Max(b5, vp); b5 = hn::OddEven(mn, mx); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b6); const VU mn = hn::Min(b6, vp); const VU mx = hn::Max(b6, vp); b6 = hn::OddEven(mn, mx); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b7); const VU mn = hn::Min(b7, vp); const VU mx = hn::Max(b7, vp); b7 = hn::OddEven(mn, mx); }
    // Stage k=64 j=32: vector pairs (m, m+4).
    { const VU mn = hn::Min(b0, b4); const VU mx = hn::Max(b0, b4); b0 = mn; b4 = mx; }
    { const VU mn = hn::Min(b1, b5); const VU mx = hn::Max(b1, b5); b1 = mn; b5 = mx; }
    { const VU mn = hn::Min(b2, b6); const VU mx = hn::Max(b2, b6); b2 = mn; b6 = mx; }
    { const VU mn = hn::Min(b3, b7); const VU mx = hn::Max(b3, b7); b3 = mn; b7 = mx; }
    // Stage k=64 j=16: vector pairs (m, m+2).
    { const VU mn = hn::Min(b0, b2); const VU mx = hn::Max(b0, b2); b0 = mn; b2 = mx; }
    { const VU mn = hn::Min(b1, b3); const VU mx = hn::Max(b1, b3); b1 = mn; b3 = mx; }
    { const VU mn = hn::Min(b4, b6); const VU mx = hn::Max(b4, b6); b4 = mn; b6 = mx; }
    { const VU mn = hn::Min(b5, b7); const VU mx = hn::Max(b5, b7); b5 = mn; b7 = mx; }
    // Stage k=64 j=8: vector pairs (m, m+1).
    { const VU mn = hn::Min(b0, b1); const VU mx = hn::Max(b0, b1); b0 = mn; b1 = mx; }
    { const VU mn = hn::Min(b2, b3); const VU mx = hn::Max(b2, b3); b2 = mn; b3 = mx; }
    { const VU mn = hn::Min(b4, b5); const VU mx = hn::Max(b4, b5); b4 = mn; b5 = mx; }
    { const VU mn = hn::Min(b6, b7); const VU mx = hn::Max(b6, b7); b6 = mn; b7 = mx; }
    // Stage k=64 j=4: intra-vector.
    { const VU vp = hn::SwapAdjacentBlocks(b0); const VU mn = hn::Min(b0, vp); const VU mx = hn::Max(b0, vp); b0 = hn::ConcatUpperLower(du, mx, mn); }
    { const VU vp = hn::SwapAdjacentBlocks(b1); const VU mn = hn::Min(b1, vp); const VU mx = hn::Max(b1, vp); b1 = hn::ConcatUpperLower(du, mx, mn); }
    { const VU vp = hn::SwapAdjacentBlocks(b2); const VU mn = hn::Min(b2, vp); const VU mx = hn::Max(b2, vp); b2 = hn::ConcatUpperLower(du, mx, mn); }
    { const VU vp = hn::SwapAdjacentBlocks(b3); const VU mn = hn::Min(b3, vp); const VU mx = hn::Max(b3, vp); b3 = hn::ConcatUpperLower(du, mx, mn); }
    { const VU vp = hn::SwapAdjacentBlocks(b4); const VU mn = hn::Min(b4, vp); const VU mx = hn::Max(b4, vp); b4 = hn::ConcatUpperLower(du, mx, mn); }
    { const VU vp = hn::SwapAdjacentBlocks(b5); const VU mn = hn::Min(b5, vp); const VU mx = hn::Max(b5, vp); b5 = hn::ConcatUpperLower(du, mx, mn); }
    { const VU vp = hn::SwapAdjacentBlocks(b6); const VU mn = hn::Min(b6, vp); const VU mx = hn::Max(b6, vp); b6 = hn::ConcatUpperLower(du, mx, mn); }
    { const VU vp = hn::SwapAdjacentBlocks(b7); const VU mn = hn::Min(b7, vp); const VU mx = hn::Max(b7, vp); b7 = hn::ConcatUpperLower(du, mx, mn); }
    // Stage k=64 j=2: intra-vector.
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b0); const VU mn = hn::Min(b0, vp); const VU mx = hn::Max(b0, vp); b0 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b1); const VU mn = hn::Min(b1, vp); const VU mx = hn::Max(b1, vp); b1 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b2); const VU mn = hn::Min(b2, vp); const VU mx = hn::Max(b2, vp); b2 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b3); const VU mn = hn::Min(b3, vp); const VU mx = hn::Max(b3, vp); b3 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b4); const VU mn = hn::Min(b4, vp); const VU mx = hn::Max(b4, vp); b4 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b5); const VU mn = hn::Min(b5, vp); const VU mx = hn::Max(b5, vp); b5 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b6); const VU mn = hn::Min(b6, vp); const VU mx = hn::Max(b6, vp); b6 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b7); const VU mn = hn::Min(b7, vp); const VU mx = hn::Max(b7, vp); b7 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); }
    // Stage k=64 j=1: intra-vector.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0); const VU mn = hn::Min(b0, vp); const VU mx = hn::Max(b0, vp); b0 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1); const VU mn = hn::Min(b1, vp); const VU mx = hn::Max(b1, vp); b1 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const VU mn = hn::Min(b2, vp); const VU mx = hn::Max(b2, vp); b2 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const VU mn = hn::Min(b3, vp); const VU mx = hn::Max(b3, vp); b3 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b4); const VU mn = hn::Min(b4, vp); const VU mx = hn::Max(b4, vp); b4 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b5); const VU mn = hn::Min(b5, vp); const VU mx = hn::Max(b5, vp); b5 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b6); const VU mn = hn::Min(b6, vp); const VU mx = hn::Max(b6, vp); b6 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b7); const VU mn = hn::Min(b7, vp); const VU mx = hn::Max(b7, vp); b7 = hn::OddEven(mx, mn); }
    hn::Store(b0, du, &keyBuf[0]);
    hn::Store(b1, du, &keyBuf[8]);
    hn::Store(b2, du, &keyBuf[16]);
    hn::Store(b3, du, &keyBuf[24]);
    hn::Store(b4, du, &keyBuf[32]);
    hn::Store(b5, du, &keyBuf[40]);
    hn::Store(b6, du, &keyBuf[48]);
    hn::Store(b7, du, &keyBuf[56]);
}
#endif

  //-------------------------------------------------------------------------------------------
// The network on its own, for the unit test. keys holds 64 values and need not be aligned.
bool sdmTrellisSortKeys64_8Lanes_Impl(uint32_t *keys)
{
#if !HWY_HAVE_SCALABLE && HWY_MAX_BYTES >= 32
    HWY_ALIGN uint32_t keyBuf[64];
    memcpy(keyBuf, keys, sizeof(keyBuf));
    sdmTrellisSortKeys64_8Lanes_Network(keyBuf);
    memcpy(keys, keyBuf, sizeof(keyBuf));
    return true;
#else
    (void)keys;
    return false;
#endif
}

  //-------------------------------------------------------------------------------------------
// 8 lane V12 Viberti step: the V12 kernel above widened to 256 bit vectors, for targets
// that have them (AVX2 and up). Same arguments, same results and the same walk; a caller
// can run either kernel on the same trellis state. What changes per phase:
//   A. calc runs on groups of 8 parents (half the calls of the 4 lane kernel).
//   B. the path history step handles 8 parents per vector.
//   C. the min cost scan is vectorised: a running minimum per lane over the valid
//      slots, then one reduction. Each lane also tracks the scan position of its
//      minimum, so on an exact tie the candidate the scalar scan meets first wins,
//      as in the 4 lane kernel.
//   D. prune and compact take 8 slots per CompressStore.
//   E1. the padding and the key packing are one vector pass.
//   E2. the 8 lane sorting network above.
//   E3b. the walk is the 4 lane kernel's scalar walk, unchanged.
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
    using VF = hn::Vec<decltype(d)>;
    using VU = hn::Vec<decltype(du)>;
    using VS = hn::Vec<decltype(dS)>;
    using MF = hn::Mask<decltype(d)>;
    using MU = hn::Mask<decltype(du)>;

    const VU pathMaskV = hn::Set(du, pathMask);
    const VU trellisMaskV = hn::Set(du, trellisMask);
    const VU latencyMaskV = hn::Set(du, latencyMask);
    const VU one = hn::Set(du, 1u);
    // Lane numbers and the candidate count as signed vectors: every index compared in
    // this kernel is small and non-negative, and the signed less-than is a bare pcmpgtd
    // where the unsigned one needs a sign flip.
    const VS laneS = hn::Iota(dS, 0);
    const VU laneU = hn::BitCast(du, laneS);
    const VS noCandidatesS = hn::Set(dS, noCandidates);

    // A. calc, groups of 8 parents. The lanes of invalid parents (>= noCandidates) write
    // stale slots that phases C and D mask out by parent < noCandidates.
    const int noGroups = (noCandidates + 7) >> 3;
    for(int g = 0; g < noGroups; g++)
    {
        sdmCalcTrellisFilterBlock(d, src, dest, filter, x, g << 3);
    }

    // B. Path history. Parents 8g .. 8g+7 write their A children to slots 16g .. 16g+7
    // and their B children to slots 16g+8 .. 16g+15.
    for(int g = 0; g < noGroups; g++)
    {
        const VU p = hn::Load(du, &src->path[g << 3]);
        const VU pathA = hn::And(hn::Add(p, p), pathMaskV);
        const VU pathB = hn::Add(pathA, one);
        hn::Store(pathA, du, &dest->path[g << 4]);
        hn::Store(pathB, du, &dest->path[(g << 4) + 8]);
    }

    // C. Min cost candidate. minV holds the running minimum of each lane over the valid
    // slots (invalid parents read as +inf) and ordV the scan position of that minimum:
    // ord = 16 * group + 2 * lane + child, which ascends in the order the scalar scan of
    // the 4 lane kernel visits the slots (parent ascending, child A then B). The strict
    // less-than keeps the first minimum of a lane; across the lanes the smallest ord
    // among the lanes holding the overall minimum is the first one in scan order.
    const VF inf = hn::Inf(d);
    VF minV = inf;
    VU ordV = hn::Zero(du);
    {
        const VU laneOrd = hn::Add(laneU, laneU);
        for(int g = 0; g < noGroups; g++)
        {
            const MF valid = hn::RebindMask(d, hn::Lt(hn::Add(hn::Set(dS, g << 3), laneS), noCandidatesS));
            const VU ordA = hn::Add(hn::Set(du, static_cast<uint32_t>(g << 4)), laneOrd);

            const VF costA = hn::IfThenElse(valid, hn::Load(d, &dest->cost[g << 4]), inf);
            ordV = hn::IfThenElse(hn::RebindMask(du, hn::Lt(costA, minV)), ordA, ordV);
            minV = hn::Min(costA, minV);

            const VF costB = hn::IfThenElse(valid, hn::Load(d, &dest->cost[(g << 4) + 8]), inf);
            ordV = hn::IfThenElse(hn::RebindMask(du, hn::Lt(costB, minV)), hn::Add(ordA, one), ordV);
            minV = hn::Min(costB, minV);
        }
    }
    const float minCost = hn::ReduceMin(d, minV);
    const MU isMin = hn::RebindMask(du, hn::Eq(minV, hn::Set(d, minCost)));
    const uint32_t minOrd = hn::ReduceMin(du, hn::IfThenElse(isMin, ordV, hn::Set(du, 0xFFFFFFFFu)));
    const int minParent = static_cast<int>(((minOrd >> 4) << 3) + ((minOrd >> 1) & 7u));
    const int oBit = (src->path[minParent] & latencyMask) ? 1 : 0;

    // D. Prune and compact, and compact the survivors' costs and next states with the
    // same mask. The A and the B children of parents 8q .. 8q+7 share one keep mask.
    // The slots are visited in ascending order, as in the 4 lane kernel, so the compact
    // order is the same. Before the store of slot group 16q + 8j at most that many slots
    // are written, so the 8 lane CompressStore stores always stay inside the 64 entry
    // buffers. The costs are stored as their raw bits (never negative, so they compare
    // in the same order as uint32).
    HWY_ALIGN uint32_t costBuf[64];
    HWY_ALIGN uint32_t stateBuf[64];
    int written = 0;
    const VU oBitTarget = hn::Set(du, (oBit != 0) ? latencyMask : 0u);
    for(int q = 0; q < noGroups; q++)
    {
        const int baseP = q << 3;
        const MU valid = hn::RebindMask(du, hn::Lt(hn::Add(hn::Set(dS, baseP), laneS), noCandidatesS));
        const VU outVec = hn::And(hn::Load(du, &src->path[baseP]), latencyMaskV);
        const MU keep = hn::And(hn::Eq(outVec, oBitTarget), valid);

        for(int j = 0; j < 2; j++)
        {
            const int baseS = (q << 4) + (j << 3);
            const VU costs = hn::BitCast(du, hn::Load(d, &dest->cost[baseS]));
            const VU states = hn::And(hn::Load(du, &dest->path[baseS]), trellisMaskV);
            const VU slots = hn::Add(hn::Set(du, static_cast<uint32_t>(baseS)), laneU);
            const int w = written;
            written += static_cast<int>(hn::CompressStore(slots, keep, du, &dest->cand[w]));
            hn::CompressStore(costs, keep, du, &costBuf[w]);
            hn::CompressStore(states, keep, du, &stateBuf[w]);
        }
    }

    // E1. Pack each survivor's cost bits and its compact index into one uint32 key, as
    // in the 4 lane kernel: keyBuf[s] = (costBuf[s] & 0xFFFFFFC0) | s. The entries past
    // the survivors take the +inf bit pattern in the same pass (it sorts above every
    // finite cost), so costBuf is never read past what phase D wrote without being
    // replaced.
    HWY_ALIGN uint32_t keyBuf[64];
    {
        const VU mKeep = hn::Set(du, 0xFFFFFFC0u);
        const VU infBits = hn::Set(du, 0x7f800000u);
        const VS writtenS = hn::Set(dS, written);
        for(int m = 0; m < 8; m++)
        {
            const VS idx = hn::Add(hn::Set(dS, m << 3), laneS);
            const MU isSurvivor = hn::RebindMask(du, hn::Lt(idx, writtenS));
            const VU c = hn::IfThenElse(isSurvivor, hn::Load(du, &costBuf[m << 3]), infBits);
            hn::Store(hn::Or(hn::And(c, mKeep), hn::BitCast(du, idx)), du, &keyBuf[m << 3]);
        }
    }

    // E2. Sort the 64 keys. They are distinct (the index occupies the six low bits), so
    // the result is the exact ascending (bucket, index) order the 4 lane network gives.
    sdmTrellisSortKeys64_8Lanes_Network(keyBuf);

    // E3b. The walk, as in the 4 lane kernel: keyBuf[p] & 63 is the compact index of
    // the p-th cheapest survivor. The first candidate per next state (the
    // generation-tagged hash table) is kept until maxNoPaths survivors are found, and
    // each kept survivor's states, cost and path move to src at its compact position.
    int n = 0;
    for(int p = 0; p < written; p++)
    {
        const uint32_t i = keyBuf[p] & 63u;
        const uint32_t state = stateBuf[i];
        // The hash entry is (gen << 6) | slot; it belongs to this step when its high
        // bits equal gen. See the 4 lane kernel's walk.
        if(static_cast<uint32_t>(stateHashTable[state]) >> 6 == static_cast<uint32_t>(gen))
        {
            // A cheaper candidate with the same next state was already kept.
            continue;
        }
        const int slot = static_cast<int>(dest->cand[i]);
        src->cand[n] = static_cast<uint32_t>(slot);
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
// The 32 key sorting network of the Low (16 path) 8 lane kernel: the High kernel's E2
// network cut down. The first 15 stages of the 64 key bitonic network (k = 2, 4, 8, 16,
// 32), applied only to keys 0..31, sort those 32 keys ascending, because every key below
// 32 has bit 5 clear and so is sorted ascending by stage k=32. b0..b3 hold the keys,
// slot s is lane s&7 of vector s>>3. 15 stages, 48 intra-vector rows, 6 vector-pair
// rows, the unsigned Min/Max of the High kernel's E2.
#if !HWY_HAVE_SCALABLE && HWY_MAX_BYTES >= 32
HWY_INLINE void sdmTrellisSortKeys32_8Lanes_Network(uint32_t *keyBuf)
{
    const hn::FixedTag<uint32_t, 8> du;
    const hn::FixedTag<uint64_t, 4> du64;
    using VU = hn::Vec<decltype(du)>;
    using MU = hn::Mask<decltype(du)>;

    VU b0 = hn::Load(du, &keyBuf[0]);
    VU b1 = hn::Load(du, &keyBuf[8]);
    VU b2 = hn::Load(du, &keyBuf[16]);
    VU b3 = hn::Load(du, &keyBuf[24]);
    // Lanes the minimum lands in, for the stages whose pattern is not a plain blend.
    HWY_ALIGN static const uint32_t c_minLanes[3][8] = {
        { 0xFFFFFFFFu, 0xFFFFFFFFu, 0u, 0u, 0u, 0u, 0xFFFFFFFFu, 0xFFFFFFFFu },
        { 0xFFFFFFFFu, 0u, 0xFFFFFFFFu, 0u, 0u, 0xFFFFFFFFu, 0u, 0xFFFFFFFFu },
        { 0xFFFFFFFFu, 0u, 0u, 0xFFFFFFFFu, 0xFFFFFFFFu, 0u, 0u, 0xFFFFFFFFu },
    };
    const MU mMin0167 = hn::MaskFromVec(hn::Load(du, c_minLanes[0]));
    const MU mMin0257 = hn::MaskFromVec(hn::Load(du, c_minLanes[1]));
    const MU mMin0347 = hn::MaskFromVec(hn::Load(du, c_minLanes[2]));
    // Stage k=2 j=1: intra-vector.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0); const VU mn = hn::Min(b0, vp); const VU mx = hn::Max(b0, vp); b0 = hn::IfThenElse(mMin0347, mn, mx); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1); const VU mn = hn::Min(b1, vp); const VU mx = hn::Max(b1, vp); b1 = hn::IfThenElse(mMin0347, mn, mx); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const VU mn = hn::Min(b2, vp); const VU mx = hn::Max(b2, vp); b2 = hn::IfThenElse(mMin0347, mn, mx); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const VU mn = hn::Min(b3, vp); const VU mx = hn::Max(b3, vp); b3 = hn::IfThenElse(mMin0347, mn, mx); }
    // Stage k=4 j=2: intra-vector.
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b0); const VU mn = hn::Min(b0, vp); const VU mx = hn::Max(b0, vp); b0 = hn::IfThenElse(mMin0167, mn, mx); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b1); const VU mn = hn::Min(b1, vp); const VU mx = hn::Max(b1, vp); b1 = hn::IfThenElse(mMin0167, mn, mx); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b2); const VU mn = hn::Min(b2, vp); const VU mx = hn::Max(b2, vp); b2 = hn::IfThenElse(mMin0167, mn, mx); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b3); const VU mn = hn::Min(b3, vp); const VU mx = hn::Max(b3, vp); b3 = hn::IfThenElse(mMin0167, mn, mx); }
    // Stage k=4 j=1: intra-vector.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0); const VU mn = hn::Min(b0, vp); const VU mx = hn::Max(b0, vp); b0 = hn::IfThenElse(mMin0257, mn, mx); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1); const VU mn = hn::Min(b1, vp); const VU mx = hn::Max(b1, vp); b1 = hn::IfThenElse(mMin0257, mn, mx); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const VU mn = hn::Min(b2, vp); const VU mx = hn::Max(b2, vp); b2 = hn::IfThenElse(mMin0257, mn, mx); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const VU mn = hn::Min(b3, vp); const VU mx = hn::Max(b3, vp); b3 = hn::IfThenElse(mMin0257, mn, mx); }
    // Stage k=8 j=4: intra-vector.
    { const VU vp = hn::SwapAdjacentBlocks(b0); const VU mn = hn::Min(b0, vp); const VU mx = hn::Max(b0, vp); b0 = hn::ConcatUpperLower(du, mx, mn); }
    { const VU vp = hn::SwapAdjacentBlocks(b1); const VU mn = hn::Min(b1, vp); const VU mx = hn::Max(b1, vp); b1 = hn::ConcatUpperLower(du, mn, mx); }
    { const VU vp = hn::SwapAdjacentBlocks(b2); const VU mn = hn::Min(b2, vp); const VU mx = hn::Max(b2, vp); b2 = hn::ConcatUpperLower(du, mx, mn); }
    { const VU vp = hn::SwapAdjacentBlocks(b3); const VU mn = hn::Min(b3, vp); const VU mx = hn::Max(b3, vp); b3 = hn::ConcatUpperLower(du, mn, mx); }
    // Stage k=8 j=2: intra-vector.
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b0); const VU mn = hn::Min(b0, vp); const VU mx = hn::Max(b0, vp); b0 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b1); const VU mn = hn::Min(b1, vp); const VU mx = hn::Max(b1, vp); b1 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mn), hn::BitCast(du64, mx))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b2); const VU mn = hn::Min(b2, vp); const VU mx = hn::Max(b2, vp); b2 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b3); const VU mn = hn::Min(b3, vp); const VU mx = hn::Max(b3, vp); b3 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mn), hn::BitCast(du64, mx))); }
    // Stage k=8 j=1: intra-vector.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0); const VU mn = hn::Min(b0, vp); const VU mx = hn::Max(b0, vp); b0 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1); const VU mn = hn::Min(b1, vp); const VU mx = hn::Max(b1, vp); b1 = hn::OddEven(mn, mx); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const VU mn = hn::Min(b2, vp); const VU mx = hn::Max(b2, vp); b2 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const VU mn = hn::Min(b3, vp); const VU mx = hn::Max(b3, vp); b3 = hn::OddEven(mn, mx); }
    // Stage k=16 j=8: vector pairs (m, m+1).
    { const VU mn = hn::Min(b0, b1); const VU mx = hn::Max(b0, b1); b0 = mn; b1 = mx; }
    { const VU mn = hn::Min(b2, b3); const VU mx = hn::Max(b2, b3); b2 = mx; b3 = mn; }
    // Stage k=16 j=4: intra-vector.
    { const VU vp = hn::SwapAdjacentBlocks(b0); const VU mn = hn::Min(b0, vp); const VU mx = hn::Max(b0, vp); b0 = hn::ConcatUpperLower(du, mx, mn); }
    { const VU vp = hn::SwapAdjacentBlocks(b1); const VU mn = hn::Min(b1, vp); const VU mx = hn::Max(b1, vp); b1 = hn::ConcatUpperLower(du, mx, mn); }
    { const VU vp = hn::SwapAdjacentBlocks(b2); const VU mn = hn::Min(b2, vp); const VU mx = hn::Max(b2, vp); b2 = hn::ConcatUpperLower(du, mn, mx); }
    { const VU vp = hn::SwapAdjacentBlocks(b3); const VU mn = hn::Min(b3, vp); const VU mx = hn::Max(b3, vp); b3 = hn::ConcatUpperLower(du, mn, mx); }
    // Stage k=16 j=2: intra-vector.
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b0); const VU mn = hn::Min(b0, vp); const VU mx = hn::Max(b0, vp); b0 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b1); const VU mn = hn::Min(b1, vp); const VU mx = hn::Max(b1, vp); b1 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b2); const VU mn = hn::Min(b2, vp); const VU mx = hn::Max(b2, vp); b2 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mn), hn::BitCast(du64, mx))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b3); const VU mn = hn::Min(b3, vp); const VU mx = hn::Max(b3, vp); b3 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mn), hn::BitCast(du64, mx))); }
    // Stage k=16 j=1: intra-vector.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0); const VU mn = hn::Min(b0, vp); const VU mx = hn::Max(b0, vp); b0 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1); const VU mn = hn::Min(b1, vp); const VU mx = hn::Max(b1, vp); b1 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const VU mn = hn::Min(b2, vp); const VU mx = hn::Max(b2, vp); b2 = hn::OddEven(mn, mx); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const VU mn = hn::Min(b3, vp); const VU mx = hn::Max(b3, vp); b3 = hn::OddEven(mn, mx); }
    // Stage k=32 j=16: vector pairs (m, m+2).
    { const VU mn = hn::Min(b0, b2); const VU mx = hn::Max(b0, b2); b0 = mn; b2 = mx; }
    { const VU mn = hn::Min(b1, b3); const VU mx = hn::Max(b1, b3); b1 = mn; b3 = mx; }
    // Stage k=32 j=8: vector pairs (m, m+1).
    { const VU mn = hn::Min(b0, b1); const VU mx = hn::Max(b0, b1); b0 = mn; b1 = mx; }
    { const VU mn = hn::Min(b2, b3); const VU mx = hn::Max(b2, b3); b2 = mn; b3 = mx; }
    // Stage k=32 j=4: intra-vector.
    { const VU vp = hn::SwapAdjacentBlocks(b0); const VU mn = hn::Min(b0, vp); const VU mx = hn::Max(b0, vp); b0 = hn::ConcatUpperLower(du, mx, mn); }
    { const VU vp = hn::SwapAdjacentBlocks(b1); const VU mn = hn::Min(b1, vp); const VU mx = hn::Max(b1, vp); b1 = hn::ConcatUpperLower(du, mx, mn); }
    { const VU vp = hn::SwapAdjacentBlocks(b2); const VU mn = hn::Min(b2, vp); const VU mx = hn::Max(b2, vp); b2 = hn::ConcatUpperLower(du, mx, mn); }
    { const VU vp = hn::SwapAdjacentBlocks(b3); const VU mn = hn::Min(b3, vp); const VU mx = hn::Max(b3, vp); b3 = hn::ConcatUpperLower(du, mx, mn); }
    // Stage k=32 j=2: intra-vector.
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b0); const VU mn = hn::Min(b0, vp); const VU mx = hn::Max(b0, vp); b0 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b1); const VU mn = hn::Min(b1, vp); const VU mx = hn::Max(b1, vp); b1 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b2); const VU mn = hn::Min(b2, vp); const VU mx = hn::Max(b2, vp); b2 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b3); const VU mn = hn::Min(b3, vp); const VU mx = hn::Max(b3, vp); b3 = hn::BitCast(du, hn::OddEven(hn::BitCast(du64, mx), hn::BitCast(du64, mn))); }
    // Stage k=32 j=1: intra-vector.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0); const VU mn = hn::Min(b0, vp); const VU mx = hn::Max(b0, vp); b0 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1); const VU mn = hn::Min(b1, vp); const VU mx = hn::Max(b1, vp); b1 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const VU mn = hn::Min(b2, vp); const VU mx = hn::Max(b2, vp); b2 = hn::OddEven(mx, mn); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const VU mn = hn::Min(b3, vp); const VU mx = hn::Max(b3, vp); b3 = hn::OddEven(mx, mn); }
    hn::Store(b0, du, &keyBuf[0]);
    hn::Store(b1, du, &keyBuf[8]);
    hn::Store(b2, du, &keyBuf[16]);
    hn::Store(b3, du, &keyBuf[24]);
}
#endif

  //-------------------------------------------------------------------------------------------
// The 32 key network on its own, for the unit test. keys holds 32 values and need not be
// aligned.
bool sdmTrellisSortKeys32_8Lanes_Impl(uint32_t *keys)
{
#if !HWY_HAVE_SCALABLE && HWY_MAX_BYTES >= 32
    HWY_ALIGN uint32_t keyBuf[32];
    memcpy(keyBuf, keys, sizeof(keyBuf));
    sdmTrellisSortKeys32_8Lanes_Network(keyBuf);
    memcpy(keys, keyBuf, sizeof(keyBuf));
    return true;
#else
    (void)keys;
    return false;
#endif
}

  //-------------------------------------------------------------------------------------------
// Low (16 path) V12 Viberti step, 8 lane: sdmTrellisVibertiStep_V12_8Lanes_Impl above with
// 16 paths kept, so every step evaluates 32 candidates instead of 64. The buffers and the
// sorting network hold 32 keys instead of 64, and phase D covers only the groups of
// parents 0..15 (noGroups is at most 2 under the guard below). Everything else - the
// arguments, the results, the state layout, the walk and the (gen << 6) | slot hash
// encoding - is the High kernel unchanged. Returns false, having done nothing, when
// maxNoPaths or noCandidates is above 16 (the caller then runs the base scalar step) or
// when the Highway target in use has no 256 bit vectors.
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
    using VF = hn::Vec<decltype(d)>;
    using VU = hn::Vec<decltype(du)>;
    using VS = hn::Vec<decltype(dS)>;
    using MF = hn::Mask<decltype(d)>;
    using MU = hn::Mask<decltype(du)>;

    const VU pathMaskV = hn::Set(du, pathMask);
    const VU trellisMaskV = hn::Set(du, trellisMask);
    const VU latencyMaskV = hn::Set(du, latencyMask);
    const VU one = hn::Set(du, 1u);
    // Lane numbers and the candidate count as signed vectors: every index compared in
    // this kernel is small and non-negative, and the signed less-than is a bare pcmpgtd
    // where the unsigned one needs a sign flip.
    const VS laneS = hn::Iota(dS, 0);
    const VU laneU = hn::BitCast(du, laneS);
    const VS noCandidatesS = hn::Set(dS, noCandidates);

    // A. calc, groups of 8 parents. The lanes of invalid parents (>= noCandidates) write
    // stale slots that phases C and D mask out by parent < noCandidates.
    const int noGroups = (noCandidates + 7) >> 3;
    for(int g = 0; g < noGroups; g++)
    {
        sdmCalcTrellisFilterBlock(d, src, dest, filter, x, g << 3);
    }

    // B. Path history. Parents 8g .. 8g+7 write their A children to slots 16g .. 16g+7
    // and their B children to slots 16g+8 .. 16g+15.
    for(int g = 0; g < noGroups; g++)
    {
        const VU p = hn::Load(du, &src->path[g << 3]);
        const VU pathA = hn::And(hn::Add(p, p), pathMaskV);
        const VU pathB = hn::Add(pathA, one);
        hn::Store(pathA, du, &dest->path[g << 4]);
        hn::Store(pathB, du, &dest->path[(g << 4) + 8]);
    }

    // C. Min cost candidate. minV holds the running minimum of each lane over the valid
    // slots (invalid parents read as +inf) and ordV the scan position of that minimum:
    // ord = 16 * group + 2 * lane + child, which ascends in the order the scalar scan of
    // the 4 lane kernel visits the slots (parent ascending, child A then B). The strict
    // less-than keeps the first minimum of a lane; across the lanes the smallest ord
    // among the lanes holding the overall minimum is the first one in scan order.
    const VF inf = hn::Inf(d);
    VF minV = inf;
    VU ordV = hn::Zero(du);
    {
        const VU laneOrd = hn::Add(laneU, laneU);
        for(int g = 0; g < noGroups; g++)
        {
            const MF valid = hn::RebindMask(d, hn::Lt(hn::Add(hn::Set(dS, g << 3), laneS), noCandidatesS));
            const VU ordA = hn::Add(hn::Set(du, static_cast<uint32_t>(g << 4)), laneOrd);

            const VF costA = hn::IfThenElse(valid, hn::Load(d, &dest->cost[g << 4]), inf);
            ordV = hn::IfThenElse(hn::RebindMask(du, hn::Lt(costA, minV)), ordA, ordV);
            minV = hn::Min(costA, minV);

            const VF costB = hn::IfThenElse(valid, hn::Load(d, &dest->cost[(g << 4) + 8]), inf);
            ordV = hn::IfThenElse(hn::RebindMask(du, hn::Lt(costB, minV)), hn::Add(ordA, one), ordV);
            minV = hn::Min(costB, minV);
        }
    }
    const float minCost = hn::ReduceMin(d, minV);
    const MU isMin = hn::RebindMask(du, hn::Eq(minV, hn::Set(d, minCost)));
    const uint32_t minOrd = hn::ReduceMin(du, hn::IfThenElse(isMin, ordV, hn::Set(du, 0xFFFFFFFFu)));
    const int minParent = static_cast<int>(((minOrd >> 4) << 3) + ((minOrd >> 1) & 7u));
    const int oBit = (src->path[minParent] & latencyMask) ? 1 : 0;

    // D. Prune and compact, and compact the survivors' costs and next states with the
    // same mask. The A and the B children of parents 8q .. 8q+7 share one keep mask.
    // The slots are visited in ascending order, as in the 4 lane kernel, so the compact
    // order is the same. Before the store of slot group 16q + 8j at most that many slots
    // are written, so the 8 lane CompressStore stores always stay inside the 32 entry
    // buffers. The costs are stored as their raw bits (never negative, so they compare
    // in the same order as uint32).
    HWY_ALIGN uint32_t costBuf[32];
    HWY_ALIGN uint32_t stateBuf[32];
    int written = 0;
    const VU oBitTarget = hn::Set(du, (oBit != 0) ? latencyMask : 0u);
    for(int q = 0; q < noGroups; q++)
    {
        const int baseP = q << 3;
        const MU valid = hn::RebindMask(du, hn::Lt(hn::Add(hn::Set(dS, baseP), laneS), noCandidatesS));
        const VU outVec = hn::And(hn::Load(du, &src->path[baseP]), latencyMaskV);
        const MU keep = hn::And(hn::Eq(outVec, oBitTarget), valid);

        for(int j = 0; j < 2; j++)
        {
            const int baseS = (q << 4) + (j << 3);
            const VU costs = hn::BitCast(du, hn::Load(d, &dest->cost[baseS]));
            const VU states = hn::And(hn::Load(du, &dest->path[baseS]), trellisMaskV);
            const VU slots = hn::Add(hn::Set(du, static_cast<uint32_t>(baseS)), laneU);
            const int w = written;
            written += static_cast<int>(hn::CompressStore(slots, keep, du, &dest->cand[w]));
            hn::CompressStore(costs, keep, du, &costBuf[w]);
            hn::CompressStore(states, keep, du, &stateBuf[w]);
        }
    }

    // E1. Pack each survivor's cost bits and its compact index into one uint32 key, as
    // in the 4 lane kernel: keyBuf[s] = (costBuf[s] & 0xFFFFFFC0) | s. The entries past
    // the survivors take the +inf bit pattern in the same pass (it sorts above every
    // finite cost), so costBuf is never read past what phase D wrote without being
    // replaced.
    HWY_ALIGN uint32_t keyBuf[32];
    {
        const VU mKeep = hn::Set(du, 0xFFFFFFC0u);
        const VU infBits = hn::Set(du, 0x7f800000u);
        const VS writtenS = hn::Set(dS, written);
        for(int m = 0; m < 4; m++)
        {
            const VS idx = hn::Add(hn::Set(dS, m << 3), laneS);
            const MU isSurvivor = hn::RebindMask(du, hn::Lt(idx, writtenS));
            const VU c = hn::IfThenElse(isSurvivor, hn::Load(du, &costBuf[m << 3]), infBits);
            hn::Store(hn::Or(hn::And(c, mKeep), hn::BitCast(du, idx)), du, &keyBuf[m << 3]);
        }
    }

    // E2. Sort the 32 keys. They are distinct (the index occupies the six low bits), so
    // the result is the exact ascending (bucket, index) order the 4 lane Low kernel's
    // network gives.
    sdmTrellisSortKeys32_8Lanes_Network(keyBuf);

    // E3b. The walk, as in the 4 lane kernel: keyBuf[p] & 63 is the compact index of
    // the p-th cheapest survivor (the index is below 32, so bit 5 is clear and the mask
    // still extracts it). The first candidate per next state (the generation-tagged hash
    // table) is kept until maxNoPaths survivors are found, and each kept survivor's
    // states, cost and path move to src at its compact position.
    int n = 0;
    for(int p = 0; p < written; p++)
    {
        const uint32_t i = keyBuf[p] & 63u;
        const uint32_t state = stateBuf[i];
        // The hash entry is (gen << 6) | slot; it belongs to this step when its high
        // bits equal gen. See the 4 lane kernel's walk.
        if(static_cast<uint32_t>(stateHashTable[state]) >> 6 == static_cast<uint32_t>(gen))
        {
            // A cheaper candidate with the same next state was already kept.
            continue;
        }
        const int slot = static_cast<int>(dest->cand[i]);
        src->cand[n] = static_cast<uint32_t>(slot);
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
