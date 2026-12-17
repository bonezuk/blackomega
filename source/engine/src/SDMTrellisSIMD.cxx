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
// V2 Viberti step (SDMTrellisBlock_V2_SPEC.md): the whole step in one fused 4 lane kernel.
//
//   A. calc: the filter state and cost update, the sdmCalcTrellisFilterBlock template
//      above, for groups of 4 parent candidates.
//   B. Path history: dest->path[child] = ((src->path[parent] << 1) & pathMask) + newBit,
//      the two children of a parent at slots ((parent >> 3) << 4) + (parent & 7) and + 8.
//   C. Selection: the min cost candidate over the valid slots, scanned in the base order
//      (slot (i >> 3) << 4 + (i & 7), then + 8, i < noCandidates) so that ties break
//      exactly as in the base scalar step; the output bit is bit (latency - 1) of the
//      winning candidate's parent path.
//   D. Prune and compact: a slot survives when its parent is a current candidate and its
//      output bit equals the winner's; survivors are compacted into dest->cand in slot
//      order with hn::CompressStore. Duplicate next states are left to the caller's hash
//      pass, and a survivor count above the trellis maximum is also the caller's to fall
//      back on (the base handles that cap with its insertion sort).
//
// Returns false when this target has no 128 bit vectors (the caller then runs the base
// scalar step); true otherwise, with *oBitOut, *minCostOut and *writtenOut set.

bool sdmTrellisVibertiStep_V2_Impl(const SDMTrellisStates_Float *src, SDMTrellisStates_Float *dest,
    const SDMTrellisBlockFilter_Float *filter, float x, int noCandidates, uint32_t pathMask,
    uint32_t trellisMask, uint32_t latencyMask, int *oBitOut, float *minCostOut, int *writtenOut)
{
#if HWY_MAX_BYTES >= 16
    const hn::FixedTag<float, 4> d;
    const hn::FixedTag<uint32_t, 4> du;
    using VU = hn::Vec<decltype(du)>;
    using MU = hn::Mask<decltype(du)>;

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

    // B. Path history. For parents p = 4g + j (j = 0..3), with d = g >> 1 and
    // r = 4 * (g & 1) + j, the two children are at slots ((d << 4) + r) and + 8. The
    // invalid lanes of the last group write invalid slots, masked out below.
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

    // C. Min cost candidate in the base scan order, so the output bit matches the base
    // scalar step on ties as well. Costs are sums of squares minus the running minimum,
    // hence never negative; the first scanned slot seeds the minimum.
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

    // D. Prune and compact. Slot s = 4m + j belongs to parent (8 * (m >> 2) + 4 * (m & 1)) + j,
    // so a slot group whose first parent is past the candidate list is fully invalid.
    // Before group m at most 4 * m slots are written, so the 4 lanes CompressStore stores
    // always stay inside dest->cand[2 * c_maxNoSDMTrellisPaths].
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

        const VU slots = hn::Iota(du, static_cast<uint32_t>(baseS));
        written += static_cast<int>(hn::CompressStore(slots, keep, du, &dest->cand[written]));
    }

    *oBitOut = oBit;
    *minCostOut = minCost;
    *writtenOut = written;
    return true;
#else
    (void)src; (void)dest; (void)filter; (void)x; (void)noCandidates; (void)pathMask;
    (void)trellisMask; (void)latencyMask; (void)oBitOut; (void)minCostOut; (void)writtenOut;
    return false;
#endif
}

 //-------------------------------------------------------------------------------------------
// V3 Viberti step (SDMTrellisBlock_V2_SPEC.md): the V2 fused kernel plus a batch
// selection phase that replaces the caller's binary-search insertion sort.
//
//   A. calc: as in V2, the filter state and cost update for groups of 4 parent candidates.
//   B. Path history: as in V2.
//   B2. The hash reset for every next state this step can reach (the two children of every
//       current candidate), as the base stepMinCostAndResetHash does. Moved from the V2
//       caller into the kernel so that one kernel call covers the whole step.
//   C. Selection of the min cost candidate and the output bit: as in V2.
//   D. Prune and compact: as in V2, and the survivors' costs and next states are compacted
//      with the same mask into stack buffers, so the buffers stay aligned with dest->cand.
//   E. Selection by counting. V2 leaves the duplicate pruning and the cap to the caller's
//      scalar loop: a binary search plus a shift insertion per survivor, a dependent load
//      chain the CPU cannot pipeline (measured: 76% of the step). Here every survivor
//      counts, in parallel and without branches, how many other survivors rank below it:
//          rank[i] = #{ j : cost_j < cost_i } + #{ j < i : cost_j == cost_i }
//      The second term breaks exact cost ties by index, the order the base scans in, so
//      the ranks are a permutation of 0..63 even if exact ties ever occur (they never
//      occur on the measured signal). The survivors are padded with +inf, so they take
//      the top ranks and never enter the list. One scatter inverts the ranks; one walk in
//      ascending cost order keeps the first candidate per state (the inherited hash
//      table) until maxNoPaths survivors are found - the same set and the same order the
//      base's insertion sort produces.
//
// Returns false when this target has no 128 bit vectors (the caller then runs the base
// scalar step); true otherwise, with *oBitOut, *minCostOut and *noCandidatesOut set.

bool sdmTrellisVibertiStep_V3_Impl(SDMTrellisStates_Float *src, SDMTrellisStates_Float *dest,
    const SDMTrellisBlockFilter_Float *filter, float x, int noCandidates, int maxNoPaths,
    uint32_t pathMask, uint32_t trellisMask, uint32_t latencyMask, int *stateHashTable,
    int *oBitOut, float *minCostOut, int *noCandidatesOut)
{
#if HWY_MAX_BYTES >= 16
    const hn::FixedTag<float, 4> d;
    const hn::FixedTag<uint32_t, 4> du;
    using VU = hn::Vec<decltype(du)>;
    using MU = hn::Mask<decltype(du)>;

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

    // B2. Reset the hash for every next state this step can reach (the two children of
    // every current candidate), exactly as the base stepMinCostAndResetHash does.
    for(int idx = 0; idx < noCandidates; idx++)
    {
        const int d8 = idx >> 3;
        const int r = idx & 0x7;
        const int nIdxA = (d8 << 4) + r;
        stateHashTable[dest->path[nIdxA] & trellisMask] = -1;
        stateHashTable[dest->path[nIdxA + 8] & trellisMask] = -1;
    }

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

    // E. Selection by counting, as described above.
    // Pad with the +inf bit pattern: it sorts above every finite cost, so the padded
    // survivors take the top ranks and never enter the list.
    for(int s = written; s < 64; s++)
    {
        costBuf[s] = 0x7f800000u;
    }

    HWY_ALIGN uint32_t rankBuf[64];
    HWY_ALIGN uint32_t rankSlot[64];
    {
        const VU oneU = hn::Set(du, 1u);
        const VU zeroU = hn::Set(du, 0u);
        const VU laneIdx = hn::Iota(du, 0u);
        MU laneGt[4];
        for(int t = 0; t < 4; t++)
        {
            laneGt[t] = hn::Gt(laneIdx, hn::Set(du, static_cast<uint32_t>(t)));
        }
        for(int a = 0; a < 16; a++)
        {
            const VU ci = hn::LoadU(du, &costBuf[a << 2]);
            VU acc = zeroU;
            for(int b = 0; b < 16; b++)
            {
                for(int t = 0; t < 4; t++)
                {
                    const VU cjb = hn::Set(du, costBuf[(b << 2) + t]);
                    MU m;
                    if(b < a)
                    {
                        // j is below i in index order: cost_j <= cost_i ranks j below i.
                        m = hn::Le(cjb, ci);
                    }
                    else if(b > a)
                    {
                        // j is above i in index order: only a strictly lower cost ranks j
                        // below i.
                        m = hn::Lt(cjb, ci);
                    }
                    else
                    {
                        // Same tile: a strictly lower cost, or an equal cost and a lower
                        // lane.
                        m = hn::Or(hn::Lt(cjb, ci), hn::And(hn::Eq(cjb, ci), laneGt[t]));
                    }
                    acc = hn::Add(acc, hn::IfThenElse(m, oneU, zeroU));
                }
            }
            hn::StoreU(acc, du, &rankBuf[a << 2]);
        }
    }
    for(int i = 0; i < 64; i++)
    {
        rankSlot[rankBuf[i]] = static_cast<uint32_t>(i);
    }

    // The walk in ascending cost order. r below written addresses real survivors only:
    // every real survivor has a rank below written (the padded ones take the top ranks).
    int n = 0;
    for(int r = 0; r < written; r++)
    {
        const uint32_t i = rankSlot[r];
        const uint32_t state = stateBuf[i];
        if(stateHashTable[state] >= 0)
        {
            // A lower cost candidate with the same next state was already kept.
            continue;
        }
        const int slot = static_cast<int>(dest->cand[i]);
        src->cand[n] = static_cast<uint32_t>(slot);
        stateHashTable[state] = slot;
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
    (void)pathMask; (void)trellisMask; (void)latencyMask; (void)stateHashTable;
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

HWY_EXPORT(sdmTrellisVibertiStep_V2_Impl);

//-------------------------------------------------------------------------------------------

bool sdmTrellisVibertiStep_V2(const SDMTrellisStates_Float *src, SDMTrellisStates_Float *dest,
    const SDMTrellisBlockFilter_Float *filter, float x, int noCandidates, uint32_t pathMask,
    uint32_t trellisMask, uint32_t latencyMask, int *oBitOut, float *minCostOut, int *writtenOut)
{
    return HWY_DYNAMIC_DISPATCH(sdmTrellisVibertiStep_V2_Impl)(src, dest, filter, x, noCandidates,
        pathMask, trellisMask, latencyMask, oBitOut, minCostOut, writtenOut);
}

 //-------------------------------------------------------------------------------------------

HWY_EXPORT(sdmTrellisVibertiStep_V3_Impl);

 //-------------------------------------------------------------------------------------------

bool sdmTrellisVibertiStep_V3(SDMTrellisStates_Float *src, SDMTrellisStates_Float *dest,
    const SDMTrellisBlockFilter_Float *filter, float x, int noCandidates, int maxNoPaths,
    uint32_t pathMask, uint32_t trellisMask, uint32_t latencyMask, int *stateHashTable,
    int *oBitOut, float *minCostOut, int *noCandidatesOut)
{
    return HWY_DYNAMIC_DISPATCH(sdmTrellisVibertiStep_V3_Impl)(src, dest, filter, x, noCandidates,
        maxNoPaths, pathMask, trellisMask, latencyMask, stateHashTable, oBitOut, minCostOut,
        noCandidatesOut);
}

//-------------------------------------------------------------------------------------------
} // namespace engine
} // namespace omega
//-------------------------------------------------------------------------------------------
#endif
//-------------------------------------------------------------------------------------------
