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
// V4 Viberti step (SDMTrellisBlock_V2_SPEC.md): the V3 fused kernel with the selection
// phase replaced by a bitonic sorting network. Phases A to D are the V3 kernel verbatim;
// phase E sorts the 64 (cost bits, slot) keys with a generated bitonic network (21
// stages, 672 compare-exchanges, every stage a set of independent comparators) and walks
// the sorted list. See the phase comments below.

bool sdmTrellisVibertiStep_V4_Impl(SDMTrellisStates_Float *src, SDMTrellisStates_Float *dest,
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

    // E. Selection by sorting. E1: the payload of slot s is s, and the costs of the
    // slots past the survivors are padded with the +inf bit pattern: it sorts above
    // every finite cost (the costs are sums of squares minus the running minimum, hence
    // never negative), so the padded survivors end up behind the real ones and the walk
    // below stops at the first padding.
    HWY_ALIGN uint32_t payBuf[64];
    for(int s = 0; s < 64; s++)
    {
        payBuf[s] = static_cast<uint32_t>(s);
    }
    for(int s = written; s < 64; s++)
    {
        costBuf[s] = 0x7f800000u;
    }

    // E2: the bitonic sorting network, generated code (the stage and direction table was
    // verified against a scalar simulation and 200k random trials against real Highway).
    // b0..b15 hold the cost bits, q0..q15 the slot payloads; slot s is lane s & 3 of
    // vector s >> 2. The comparators compare the cost bits only: exact ties never occur
    // on the measured signal (0 in 23.4M steps) and the spec allows a different tie
    // handling than the base - on equal bits a comparator keeps the partner payload in
    // both lanes, so a tied candidate can drop out of the list.
    // E2. Bitonic sorting network over the 64 (costBits, slot) keys: 21 stages,
    // 672 compare-exchanges, unrolled with constant directions. b* hold the cost
    // bits, q* the slot payloads; slot s is lane s&3 of vector s>>2.
    VU b0 = hn::Load(du, &costBuf[0]);
    VU b1 = hn::Load(du, &costBuf[4]);
    VU b2 = hn::Load(du, &costBuf[8]);
    VU b3 = hn::Load(du, &costBuf[12]);
    VU b4 = hn::Load(du, &costBuf[16]);
    VU b5 = hn::Load(du, &costBuf[20]);
    VU b6 = hn::Load(du, &costBuf[24]);
    VU b7 = hn::Load(du, &costBuf[28]);
    VU b8 = hn::Load(du, &costBuf[32]);
    VU b9 = hn::Load(du, &costBuf[36]);
    VU b10 = hn::Load(du, &costBuf[40]);
    VU b11 = hn::Load(du, &costBuf[44]);
    VU b12 = hn::Load(du, &costBuf[48]);
    VU b13 = hn::Load(du, &costBuf[52]);
    VU b14 = hn::Load(du, &costBuf[56]);
    VU b15 = hn::Load(du, &costBuf[60]);
    VU q0 = hn::Load(du, &payBuf[0]);
    VU q1 = hn::Load(du, &payBuf[4]);
    VU q2 = hn::Load(du, &payBuf[8]);
    VU q3 = hn::Load(du, &payBuf[12]);
    VU q4 = hn::Load(du, &payBuf[16]);
    VU q5 = hn::Load(du, &payBuf[20]);
    VU q6 = hn::Load(du, &payBuf[24]);
    VU q7 = hn::Load(du, &payBuf[28]);
    VU q8 = hn::Load(du, &payBuf[32]);
    VU q9 = hn::Load(du, &payBuf[36]);
    VU q10 = hn::Load(du, &payBuf[40]);
    VU q11 = hn::Load(du, &payBuf[44]);
    VU q12 = hn::Load(du, &payBuf[48]);
    VU q13 = hn::Load(du, &payBuf[52]);
    VU q14 = hn::Load(du, &payBuf[56]);
    VU q15 = hn::Load(du, &payBuf[60]);
    const VU laneI = hn::Iota(du, 0u);
    // The lane masks the minimum lands in, per stage shape (see above).
    const MU mJ1A = hn::Eq(hn::And(laneI, hn::Set(du, 1u)), hn::Set(du, 0u));
    const MU mJ1D = hn::Eq(hn::And(laneI, hn::Set(du, 1u)), hn::Set(du, 1u));
    const MU mJ2A = hn::Lt(laneI, hn::Set(du, 2u));
    const MU mJ2D = hn::Gt(laneI, hn::Set(du, 1u));
    const MU mK2J1 = hn::Or(hn::Eq(laneI, hn::Set(du, 0u)), hn::Eq(laneI, hn::Set(du, 3u)));
    // Stage k=2 j=1: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q0); const MU mm = hn::Xor(mK2J1, hn::Lt(b0, vp)); b0 = hn::IfThenElse(mm, vp, b0); q0 = hn::IfThenElse(mm, qp, q0); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q1); const MU mm = hn::Xor(mK2J1, hn::Lt(b1, vp)); b1 = hn::IfThenElse(mm, vp, b1); q1 = hn::IfThenElse(mm, qp, q1); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q2); const MU mm = hn::Xor(mK2J1, hn::Lt(b2, vp)); b2 = hn::IfThenElse(mm, vp, b2); q2 = hn::IfThenElse(mm, qp, q2); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q3); const MU mm = hn::Xor(mK2J1, hn::Lt(b3, vp)); b3 = hn::IfThenElse(mm, vp, b3); q3 = hn::IfThenElse(mm, qp, q3); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b4), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q4); const MU mm = hn::Xor(mK2J1, hn::Lt(b4, vp)); b4 = hn::IfThenElse(mm, vp, b4); q4 = hn::IfThenElse(mm, qp, q4); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b5), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q5); const MU mm = hn::Xor(mK2J1, hn::Lt(b5, vp)); b5 = hn::IfThenElse(mm, vp, b5); q5 = hn::IfThenElse(mm, qp, q5); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b6), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q6); const MU mm = hn::Xor(mK2J1, hn::Lt(b6, vp)); b6 = hn::IfThenElse(mm, vp, b6); q6 = hn::IfThenElse(mm, qp, q6); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b7), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q7); const MU mm = hn::Xor(mK2J1, hn::Lt(b7, vp)); b7 = hn::IfThenElse(mm, vp, b7); q7 = hn::IfThenElse(mm, qp, q7); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b8), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q8); const MU mm = hn::Xor(mK2J1, hn::Lt(b8, vp)); b8 = hn::IfThenElse(mm, vp, b8); q8 = hn::IfThenElse(mm, qp, q8); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b9), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q9); const MU mm = hn::Xor(mK2J1, hn::Lt(b9, vp)); b9 = hn::IfThenElse(mm, vp, b9); q9 = hn::IfThenElse(mm, qp, q9); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b10), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q10); const MU mm = hn::Xor(mK2J1, hn::Lt(b10, vp)); b10 = hn::IfThenElse(mm, vp, b10); q10 = hn::IfThenElse(mm, qp, q10); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b11), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q11); const MU mm = hn::Xor(mK2J1, hn::Lt(b11, vp)); b11 = hn::IfThenElse(mm, vp, b11); q11 = hn::IfThenElse(mm, qp, q11); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b12), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q12); const MU mm = hn::Xor(mK2J1, hn::Lt(b12, vp)); b12 = hn::IfThenElse(mm, vp, b12); q12 = hn::IfThenElse(mm, qp, q12); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b13), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q13); const MU mm = hn::Xor(mK2J1, hn::Lt(b13, vp)); b13 = hn::IfThenElse(mm, vp, b13); q13 = hn::IfThenElse(mm, qp, q13); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b14), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q14); const MU mm = hn::Xor(mK2J1, hn::Lt(b14, vp)); b14 = hn::IfThenElse(mm, vp, b14); q14 = hn::IfThenElse(mm, qp, q14); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b15), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q15); const MU mm = hn::Xor(mK2J1, hn::Lt(b15, vp)); b15 = hn::IfThenElse(mm, vp, b15); q15 = hn::IfThenElse(mm, qp, q15); }
    // Stage k=4 j=2: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b0), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q0); const MU mm = hn::Xor(mJ2A, hn::Lt(b0, vp)); b0 = hn::IfThenElse(mm, vp, b0); q0 = hn::IfThenElse(mm, qp, q0); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b1), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q1); const MU mm = hn::Xor(mJ2D, hn::Lt(b1, vp)); b1 = hn::IfThenElse(mm, vp, b1); q1 = hn::IfThenElse(mm, qp, q1); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b2), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q2); const MU mm = hn::Xor(mJ2A, hn::Lt(b2, vp)); b2 = hn::IfThenElse(mm, vp, b2); q2 = hn::IfThenElse(mm, qp, q2); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b3), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q3); const MU mm = hn::Xor(mJ2D, hn::Lt(b3, vp)); b3 = hn::IfThenElse(mm, vp, b3); q3 = hn::IfThenElse(mm, qp, q3); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b4), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q4); const MU mm = hn::Xor(mJ2A, hn::Lt(b4, vp)); b4 = hn::IfThenElse(mm, vp, b4); q4 = hn::IfThenElse(mm, qp, q4); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b5), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q5); const MU mm = hn::Xor(mJ2D, hn::Lt(b5, vp)); b5 = hn::IfThenElse(mm, vp, b5); q5 = hn::IfThenElse(mm, qp, q5); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b6), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q6); const MU mm = hn::Xor(mJ2A, hn::Lt(b6, vp)); b6 = hn::IfThenElse(mm, vp, b6); q6 = hn::IfThenElse(mm, qp, q6); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b7), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q7); const MU mm = hn::Xor(mJ2D, hn::Lt(b7, vp)); b7 = hn::IfThenElse(mm, vp, b7); q7 = hn::IfThenElse(mm, qp, q7); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b8), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q8); const MU mm = hn::Xor(mJ2A, hn::Lt(b8, vp)); b8 = hn::IfThenElse(mm, vp, b8); q8 = hn::IfThenElse(mm, qp, q8); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b9), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q9); const MU mm = hn::Xor(mJ2D, hn::Lt(b9, vp)); b9 = hn::IfThenElse(mm, vp, b9); q9 = hn::IfThenElse(mm, qp, q9); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b10), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q10); const MU mm = hn::Xor(mJ2A, hn::Lt(b10, vp)); b10 = hn::IfThenElse(mm, vp, b10); q10 = hn::IfThenElse(mm, qp, q10); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b11), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q11); const MU mm = hn::Xor(mJ2D, hn::Lt(b11, vp)); b11 = hn::IfThenElse(mm, vp, b11); q11 = hn::IfThenElse(mm, qp, q11); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b12), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q12); const MU mm = hn::Xor(mJ2A, hn::Lt(b12, vp)); b12 = hn::IfThenElse(mm, vp, b12); q12 = hn::IfThenElse(mm, qp, q12); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b13), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q13); const MU mm = hn::Xor(mJ2D, hn::Lt(b13, vp)); b13 = hn::IfThenElse(mm, vp, b13); q13 = hn::IfThenElse(mm, qp, q13); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b14), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q14); const MU mm = hn::Xor(mJ2A, hn::Lt(b14, vp)); b14 = hn::IfThenElse(mm, vp, b14); q14 = hn::IfThenElse(mm, qp, q14); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b15), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q15); const MU mm = hn::Xor(mJ2D, hn::Lt(b15, vp)); b15 = hn::IfThenElse(mm, vp, b15); q15 = hn::IfThenElse(mm, qp, q15); }
    // Stage k=4 j=1: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q0); const MU mm = hn::Xor(mJ1A, hn::Lt(b0, vp)); b0 = hn::IfThenElse(mm, vp, b0); q0 = hn::IfThenElse(mm, qp, q0); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q1); const MU mm = hn::Xor(mJ1D, hn::Lt(b1, vp)); b1 = hn::IfThenElse(mm, vp, b1); q1 = hn::IfThenElse(mm, qp, q1); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q2); const MU mm = hn::Xor(mJ1A, hn::Lt(b2, vp)); b2 = hn::IfThenElse(mm, vp, b2); q2 = hn::IfThenElse(mm, qp, q2); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q3); const MU mm = hn::Xor(mJ1D, hn::Lt(b3, vp)); b3 = hn::IfThenElse(mm, vp, b3); q3 = hn::IfThenElse(mm, qp, q3); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b4), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q4); const MU mm = hn::Xor(mJ1A, hn::Lt(b4, vp)); b4 = hn::IfThenElse(mm, vp, b4); q4 = hn::IfThenElse(mm, qp, q4); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b5), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q5); const MU mm = hn::Xor(mJ1D, hn::Lt(b5, vp)); b5 = hn::IfThenElse(mm, vp, b5); q5 = hn::IfThenElse(mm, qp, q5); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b6), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q6); const MU mm = hn::Xor(mJ1A, hn::Lt(b6, vp)); b6 = hn::IfThenElse(mm, vp, b6); q6 = hn::IfThenElse(mm, qp, q6); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b7), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q7); const MU mm = hn::Xor(mJ1D, hn::Lt(b7, vp)); b7 = hn::IfThenElse(mm, vp, b7); q7 = hn::IfThenElse(mm, qp, q7); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b8), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q8); const MU mm = hn::Xor(mJ1A, hn::Lt(b8, vp)); b8 = hn::IfThenElse(mm, vp, b8); q8 = hn::IfThenElse(mm, qp, q8); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b9), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q9); const MU mm = hn::Xor(mJ1D, hn::Lt(b9, vp)); b9 = hn::IfThenElse(mm, vp, b9); q9 = hn::IfThenElse(mm, qp, q9); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b10), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q10); const MU mm = hn::Xor(mJ1A, hn::Lt(b10, vp)); b10 = hn::IfThenElse(mm, vp, b10); q10 = hn::IfThenElse(mm, qp, q10); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b11), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q11); const MU mm = hn::Xor(mJ1D, hn::Lt(b11, vp)); b11 = hn::IfThenElse(mm, vp, b11); q11 = hn::IfThenElse(mm, qp, q11); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b12), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q12); const MU mm = hn::Xor(mJ1A, hn::Lt(b12, vp)); b12 = hn::IfThenElse(mm, vp, b12); q12 = hn::IfThenElse(mm, qp, q12); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b13), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q13); const MU mm = hn::Xor(mJ1D, hn::Lt(b13, vp)); b13 = hn::IfThenElse(mm, vp, b13); q13 = hn::IfThenElse(mm, qp, q13); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b14), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q14); const MU mm = hn::Xor(mJ1A, hn::Lt(b14, vp)); b14 = hn::IfThenElse(mm, vp, b14); q14 = hn::IfThenElse(mm, qp, q14); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b15), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q15); const MU mm = hn::Xor(mJ1D, hn::Lt(b15, vp)); b15 = hn::IfThenElse(mm, vp, b15); q15 = hn::IfThenElse(mm, qp, q15); }
    // Stage k=8 j=4: vector pairs (m, m+1).
    { const MU lt = hn::Lt(b0, b1); const VU mn = hn::Min(b0, b1); const VU mx = hn::Max(b0, b1); const VU qmn = hn::IfThenElse(lt, q0, q1); const VU qmx = hn::IfThenElse(lt, q1, q0); b0 = mn; b1 = mx; q0 = qmn; q1 = qmx; }
    { const MU lt = hn::Lt(b2, b3); const VU mn = hn::Min(b2, b3); const VU mx = hn::Max(b2, b3); const VU qmn = hn::IfThenElse(lt, q2, q3); const VU qmx = hn::IfThenElse(lt, q3, q2); b2 = mx; b3 = mn; q2 = qmx; q3 = qmn; }
    { const MU lt = hn::Lt(b4, b5); const VU mn = hn::Min(b4, b5); const VU mx = hn::Max(b4, b5); const VU qmn = hn::IfThenElse(lt, q4, q5); const VU qmx = hn::IfThenElse(lt, q5, q4); b4 = mn; b5 = mx; q4 = qmn; q5 = qmx; }
    { const MU lt = hn::Lt(b6, b7); const VU mn = hn::Min(b6, b7); const VU mx = hn::Max(b6, b7); const VU qmn = hn::IfThenElse(lt, q6, q7); const VU qmx = hn::IfThenElse(lt, q7, q6); b6 = mx; b7 = mn; q6 = qmx; q7 = qmn; }
    { const MU lt = hn::Lt(b8, b9); const VU mn = hn::Min(b8, b9); const VU mx = hn::Max(b8, b9); const VU qmn = hn::IfThenElse(lt, q8, q9); const VU qmx = hn::IfThenElse(lt, q9, q8); b8 = mn; b9 = mx; q8 = qmn; q9 = qmx; }
    { const MU lt = hn::Lt(b10, b11); const VU mn = hn::Min(b10, b11); const VU mx = hn::Max(b10, b11); const VU qmn = hn::IfThenElse(lt, q10, q11); const VU qmx = hn::IfThenElse(lt, q11, q10); b10 = mx; b11 = mn; q10 = qmx; q11 = qmn; }
    { const MU lt = hn::Lt(b12, b13); const VU mn = hn::Min(b12, b13); const VU mx = hn::Max(b12, b13); const VU qmn = hn::IfThenElse(lt, q12, q13); const VU qmx = hn::IfThenElse(lt, q13, q12); b12 = mn; b13 = mx; q12 = qmn; q13 = qmx; }
    { const MU lt = hn::Lt(b14, b15); const VU mn = hn::Min(b14, b15); const VU mx = hn::Max(b14, b15); const VU qmn = hn::IfThenElse(lt, q14, q15); const VU qmx = hn::IfThenElse(lt, q15, q14); b14 = mx; b15 = mn; q14 = qmx; q15 = qmn; }
    // Stage k=8 j=2: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b0), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q0); const MU mm = hn::Xor(mJ2A, hn::Lt(b0, vp)); b0 = hn::IfThenElse(mm, vp, b0); q0 = hn::IfThenElse(mm, qp, q0); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b1), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q1); const MU mm = hn::Xor(mJ2A, hn::Lt(b1, vp)); b1 = hn::IfThenElse(mm, vp, b1); q1 = hn::IfThenElse(mm, qp, q1); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b2), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q2); const MU mm = hn::Xor(mJ2D, hn::Lt(b2, vp)); b2 = hn::IfThenElse(mm, vp, b2); q2 = hn::IfThenElse(mm, qp, q2); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b3), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q3); const MU mm = hn::Xor(mJ2D, hn::Lt(b3, vp)); b3 = hn::IfThenElse(mm, vp, b3); q3 = hn::IfThenElse(mm, qp, q3); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b4), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q4); const MU mm = hn::Xor(mJ2A, hn::Lt(b4, vp)); b4 = hn::IfThenElse(mm, vp, b4); q4 = hn::IfThenElse(mm, qp, q4); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b5), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q5); const MU mm = hn::Xor(mJ2A, hn::Lt(b5, vp)); b5 = hn::IfThenElse(mm, vp, b5); q5 = hn::IfThenElse(mm, qp, q5); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b6), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q6); const MU mm = hn::Xor(mJ2D, hn::Lt(b6, vp)); b6 = hn::IfThenElse(mm, vp, b6); q6 = hn::IfThenElse(mm, qp, q6); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b7), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q7); const MU mm = hn::Xor(mJ2D, hn::Lt(b7, vp)); b7 = hn::IfThenElse(mm, vp, b7); q7 = hn::IfThenElse(mm, qp, q7); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b8), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q8); const MU mm = hn::Xor(mJ2A, hn::Lt(b8, vp)); b8 = hn::IfThenElse(mm, vp, b8); q8 = hn::IfThenElse(mm, qp, q8); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b9), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q9); const MU mm = hn::Xor(mJ2A, hn::Lt(b9, vp)); b9 = hn::IfThenElse(mm, vp, b9); q9 = hn::IfThenElse(mm, qp, q9); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b10), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q10); const MU mm = hn::Xor(mJ2D, hn::Lt(b10, vp)); b10 = hn::IfThenElse(mm, vp, b10); q10 = hn::IfThenElse(mm, qp, q10); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b11), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q11); const MU mm = hn::Xor(mJ2D, hn::Lt(b11, vp)); b11 = hn::IfThenElse(mm, vp, b11); q11 = hn::IfThenElse(mm, qp, q11); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b12), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q12); const MU mm = hn::Xor(mJ2A, hn::Lt(b12, vp)); b12 = hn::IfThenElse(mm, vp, b12); q12 = hn::IfThenElse(mm, qp, q12); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b13), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q13); const MU mm = hn::Xor(mJ2A, hn::Lt(b13, vp)); b13 = hn::IfThenElse(mm, vp, b13); q13 = hn::IfThenElse(mm, qp, q13); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b14), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q14); const MU mm = hn::Xor(mJ2D, hn::Lt(b14, vp)); b14 = hn::IfThenElse(mm, vp, b14); q14 = hn::IfThenElse(mm, qp, q14); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b15), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q15); const MU mm = hn::Xor(mJ2D, hn::Lt(b15, vp)); b15 = hn::IfThenElse(mm, vp, b15); q15 = hn::IfThenElse(mm, qp, q15); }
    // Stage k=8 j=1: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q0); const MU mm = hn::Xor(mJ1A, hn::Lt(b0, vp)); b0 = hn::IfThenElse(mm, vp, b0); q0 = hn::IfThenElse(mm, qp, q0); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q1); const MU mm = hn::Xor(mJ1A, hn::Lt(b1, vp)); b1 = hn::IfThenElse(mm, vp, b1); q1 = hn::IfThenElse(mm, qp, q1); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q2); const MU mm = hn::Xor(mJ1D, hn::Lt(b2, vp)); b2 = hn::IfThenElse(mm, vp, b2); q2 = hn::IfThenElse(mm, qp, q2); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q3); const MU mm = hn::Xor(mJ1D, hn::Lt(b3, vp)); b3 = hn::IfThenElse(mm, vp, b3); q3 = hn::IfThenElse(mm, qp, q3); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b4), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q4); const MU mm = hn::Xor(mJ1A, hn::Lt(b4, vp)); b4 = hn::IfThenElse(mm, vp, b4); q4 = hn::IfThenElse(mm, qp, q4); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b5), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q5); const MU mm = hn::Xor(mJ1A, hn::Lt(b5, vp)); b5 = hn::IfThenElse(mm, vp, b5); q5 = hn::IfThenElse(mm, qp, q5); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b6), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q6); const MU mm = hn::Xor(mJ1D, hn::Lt(b6, vp)); b6 = hn::IfThenElse(mm, vp, b6); q6 = hn::IfThenElse(mm, qp, q6); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b7), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q7); const MU mm = hn::Xor(mJ1D, hn::Lt(b7, vp)); b7 = hn::IfThenElse(mm, vp, b7); q7 = hn::IfThenElse(mm, qp, q7); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b8), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q8); const MU mm = hn::Xor(mJ1A, hn::Lt(b8, vp)); b8 = hn::IfThenElse(mm, vp, b8); q8 = hn::IfThenElse(mm, qp, q8); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b9), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q9); const MU mm = hn::Xor(mJ1A, hn::Lt(b9, vp)); b9 = hn::IfThenElse(mm, vp, b9); q9 = hn::IfThenElse(mm, qp, q9); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b10), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q10); const MU mm = hn::Xor(mJ1D, hn::Lt(b10, vp)); b10 = hn::IfThenElse(mm, vp, b10); q10 = hn::IfThenElse(mm, qp, q10); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b11), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q11); const MU mm = hn::Xor(mJ1D, hn::Lt(b11, vp)); b11 = hn::IfThenElse(mm, vp, b11); q11 = hn::IfThenElse(mm, qp, q11); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b12), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q12); const MU mm = hn::Xor(mJ1A, hn::Lt(b12, vp)); b12 = hn::IfThenElse(mm, vp, b12); q12 = hn::IfThenElse(mm, qp, q12); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b13), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q13); const MU mm = hn::Xor(mJ1A, hn::Lt(b13, vp)); b13 = hn::IfThenElse(mm, vp, b13); q13 = hn::IfThenElse(mm, qp, q13); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b14), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q14); const MU mm = hn::Xor(mJ1D, hn::Lt(b14, vp)); b14 = hn::IfThenElse(mm, vp, b14); q14 = hn::IfThenElse(mm, qp, q14); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b15), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q15); const MU mm = hn::Xor(mJ1D, hn::Lt(b15, vp)); b15 = hn::IfThenElse(mm, vp, b15); q15 = hn::IfThenElse(mm, qp, q15); }
    // Stage k=16 j=8: vector pairs (m, m+2).
    { const MU lt = hn::Lt(b0, b2); const VU mn = hn::Min(b0, b2); const VU mx = hn::Max(b0, b2); const VU qmn = hn::IfThenElse(lt, q0, q2); const VU qmx = hn::IfThenElse(lt, q2, q0); b0 = mn; b2 = mx; q0 = qmn; q2 = qmx; }
    { const MU lt = hn::Lt(b1, b3); const VU mn = hn::Min(b1, b3); const VU mx = hn::Max(b1, b3); const VU qmn = hn::IfThenElse(lt, q1, q3); const VU qmx = hn::IfThenElse(lt, q3, q1); b1 = mn; b3 = mx; q1 = qmn; q3 = qmx; }
    { const MU lt = hn::Lt(b4, b6); const VU mn = hn::Min(b4, b6); const VU mx = hn::Max(b4, b6); const VU qmn = hn::IfThenElse(lt, q4, q6); const VU qmx = hn::IfThenElse(lt, q6, q4); b4 = mx; b6 = mn; q4 = qmx; q6 = qmn; }
    { const MU lt = hn::Lt(b5, b7); const VU mn = hn::Min(b5, b7); const VU mx = hn::Max(b5, b7); const VU qmn = hn::IfThenElse(lt, q5, q7); const VU qmx = hn::IfThenElse(lt, q7, q5); b5 = mx; b7 = mn; q5 = qmx; q7 = qmn; }
    { const MU lt = hn::Lt(b8, b10); const VU mn = hn::Min(b8, b10); const VU mx = hn::Max(b8, b10); const VU qmn = hn::IfThenElse(lt, q8, q10); const VU qmx = hn::IfThenElse(lt, q10, q8); b8 = mn; b10 = mx; q8 = qmn; q10 = qmx; }
    { const MU lt = hn::Lt(b9, b11); const VU mn = hn::Min(b9, b11); const VU mx = hn::Max(b9, b11); const VU qmn = hn::IfThenElse(lt, q9, q11); const VU qmx = hn::IfThenElse(lt, q11, q9); b9 = mn; b11 = mx; q9 = qmn; q11 = qmx; }
    { const MU lt = hn::Lt(b12, b14); const VU mn = hn::Min(b12, b14); const VU mx = hn::Max(b12, b14); const VU qmn = hn::IfThenElse(lt, q12, q14); const VU qmx = hn::IfThenElse(lt, q14, q12); b12 = mx; b14 = mn; q12 = qmx; q14 = qmn; }
    { const MU lt = hn::Lt(b13, b15); const VU mn = hn::Min(b13, b15); const VU mx = hn::Max(b13, b15); const VU qmn = hn::IfThenElse(lt, q13, q15); const VU qmx = hn::IfThenElse(lt, q15, q13); b13 = mx; b15 = mn; q13 = qmx; q15 = qmn; }
    // Stage k=16 j=4: vector pairs (m, m+1).
    { const MU lt = hn::Lt(b0, b1); const VU mn = hn::Min(b0, b1); const VU mx = hn::Max(b0, b1); const VU qmn = hn::IfThenElse(lt, q0, q1); const VU qmx = hn::IfThenElse(lt, q1, q0); b0 = mn; b1 = mx; q0 = qmn; q1 = qmx; }
    { const MU lt = hn::Lt(b2, b3); const VU mn = hn::Min(b2, b3); const VU mx = hn::Max(b2, b3); const VU qmn = hn::IfThenElse(lt, q2, q3); const VU qmx = hn::IfThenElse(lt, q3, q2); b2 = mn; b3 = mx; q2 = qmn; q3 = qmx; }
    { const MU lt = hn::Lt(b4, b5); const VU mn = hn::Min(b4, b5); const VU mx = hn::Max(b4, b5); const VU qmn = hn::IfThenElse(lt, q4, q5); const VU qmx = hn::IfThenElse(lt, q5, q4); b4 = mx; b5 = mn; q4 = qmx; q5 = qmn; }
    { const MU lt = hn::Lt(b6, b7); const VU mn = hn::Min(b6, b7); const VU mx = hn::Max(b6, b7); const VU qmn = hn::IfThenElse(lt, q6, q7); const VU qmx = hn::IfThenElse(lt, q7, q6); b6 = mx; b7 = mn; q6 = qmx; q7 = qmn; }
    { const MU lt = hn::Lt(b8, b9); const VU mn = hn::Min(b8, b9); const VU mx = hn::Max(b8, b9); const VU qmn = hn::IfThenElse(lt, q8, q9); const VU qmx = hn::IfThenElse(lt, q9, q8); b8 = mn; b9 = mx; q8 = qmn; q9 = qmx; }
    { const MU lt = hn::Lt(b10, b11); const VU mn = hn::Min(b10, b11); const VU mx = hn::Max(b10, b11); const VU qmn = hn::IfThenElse(lt, q10, q11); const VU qmx = hn::IfThenElse(lt, q11, q10); b10 = mn; b11 = mx; q10 = qmn; q11 = qmx; }
    { const MU lt = hn::Lt(b12, b13); const VU mn = hn::Min(b12, b13); const VU mx = hn::Max(b12, b13); const VU qmn = hn::IfThenElse(lt, q12, q13); const VU qmx = hn::IfThenElse(lt, q13, q12); b12 = mx; b13 = mn; q12 = qmx; q13 = qmn; }
    { const MU lt = hn::Lt(b14, b15); const VU mn = hn::Min(b14, b15); const VU mx = hn::Max(b14, b15); const VU qmn = hn::IfThenElse(lt, q14, q15); const VU qmx = hn::IfThenElse(lt, q15, q14); b14 = mx; b15 = mn; q14 = qmx; q15 = qmn; }
    // Stage k=16 j=2: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b0), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q0); const MU mm = hn::Xor(mJ2A, hn::Lt(b0, vp)); b0 = hn::IfThenElse(mm, vp, b0); q0 = hn::IfThenElse(mm, qp, q0); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b1), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q1); const MU mm = hn::Xor(mJ2A, hn::Lt(b1, vp)); b1 = hn::IfThenElse(mm, vp, b1); q1 = hn::IfThenElse(mm, qp, q1); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b2), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q2); const MU mm = hn::Xor(mJ2A, hn::Lt(b2, vp)); b2 = hn::IfThenElse(mm, vp, b2); q2 = hn::IfThenElse(mm, qp, q2); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b3), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q3); const MU mm = hn::Xor(mJ2A, hn::Lt(b3, vp)); b3 = hn::IfThenElse(mm, vp, b3); q3 = hn::IfThenElse(mm, qp, q3); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b4), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q4); const MU mm = hn::Xor(mJ2D, hn::Lt(b4, vp)); b4 = hn::IfThenElse(mm, vp, b4); q4 = hn::IfThenElse(mm, qp, q4); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b5), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q5); const MU mm = hn::Xor(mJ2D, hn::Lt(b5, vp)); b5 = hn::IfThenElse(mm, vp, b5); q5 = hn::IfThenElse(mm, qp, q5); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b6), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q6); const MU mm = hn::Xor(mJ2D, hn::Lt(b6, vp)); b6 = hn::IfThenElse(mm, vp, b6); q6 = hn::IfThenElse(mm, qp, q6); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b7), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q7); const MU mm = hn::Xor(mJ2D, hn::Lt(b7, vp)); b7 = hn::IfThenElse(mm, vp, b7); q7 = hn::IfThenElse(mm, qp, q7); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b8), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q8); const MU mm = hn::Xor(mJ2A, hn::Lt(b8, vp)); b8 = hn::IfThenElse(mm, vp, b8); q8 = hn::IfThenElse(mm, qp, q8); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b9), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q9); const MU mm = hn::Xor(mJ2A, hn::Lt(b9, vp)); b9 = hn::IfThenElse(mm, vp, b9); q9 = hn::IfThenElse(mm, qp, q9); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b10), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q10); const MU mm = hn::Xor(mJ2A, hn::Lt(b10, vp)); b10 = hn::IfThenElse(mm, vp, b10); q10 = hn::IfThenElse(mm, qp, q10); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b11), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q11); const MU mm = hn::Xor(mJ2A, hn::Lt(b11, vp)); b11 = hn::IfThenElse(mm, vp, b11); q11 = hn::IfThenElse(mm, qp, q11); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b12), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q12); const MU mm = hn::Xor(mJ2D, hn::Lt(b12, vp)); b12 = hn::IfThenElse(mm, vp, b12); q12 = hn::IfThenElse(mm, qp, q12); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b13), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q13); const MU mm = hn::Xor(mJ2D, hn::Lt(b13, vp)); b13 = hn::IfThenElse(mm, vp, b13); q13 = hn::IfThenElse(mm, qp, q13); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b14), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q14); const MU mm = hn::Xor(mJ2D, hn::Lt(b14, vp)); b14 = hn::IfThenElse(mm, vp, b14); q14 = hn::IfThenElse(mm, qp, q14); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b15), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q15); const MU mm = hn::Xor(mJ2D, hn::Lt(b15, vp)); b15 = hn::IfThenElse(mm, vp, b15); q15 = hn::IfThenElse(mm, qp, q15); }
    // Stage k=16 j=1: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q0); const MU mm = hn::Xor(mJ1A, hn::Lt(b0, vp)); b0 = hn::IfThenElse(mm, vp, b0); q0 = hn::IfThenElse(mm, qp, q0); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q1); const MU mm = hn::Xor(mJ1A, hn::Lt(b1, vp)); b1 = hn::IfThenElse(mm, vp, b1); q1 = hn::IfThenElse(mm, qp, q1); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q2); const MU mm = hn::Xor(mJ1A, hn::Lt(b2, vp)); b2 = hn::IfThenElse(mm, vp, b2); q2 = hn::IfThenElse(mm, qp, q2); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q3); const MU mm = hn::Xor(mJ1A, hn::Lt(b3, vp)); b3 = hn::IfThenElse(mm, vp, b3); q3 = hn::IfThenElse(mm, qp, q3); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b4), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q4); const MU mm = hn::Xor(mJ1D, hn::Lt(b4, vp)); b4 = hn::IfThenElse(mm, vp, b4); q4 = hn::IfThenElse(mm, qp, q4); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b5), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q5); const MU mm = hn::Xor(mJ1D, hn::Lt(b5, vp)); b5 = hn::IfThenElse(mm, vp, b5); q5 = hn::IfThenElse(mm, qp, q5); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b6), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q6); const MU mm = hn::Xor(mJ1D, hn::Lt(b6, vp)); b6 = hn::IfThenElse(mm, vp, b6); q6 = hn::IfThenElse(mm, qp, q6); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b7), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q7); const MU mm = hn::Xor(mJ1D, hn::Lt(b7, vp)); b7 = hn::IfThenElse(mm, vp, b7); q7 = hn::IfThenElse(mm, qp, q7); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b8), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q8); const MU mm = hn::Xor(mJ1A, hn::Lt(b8, vp)); b8 = hn::IfThenElse(mm, vp, b8); q8 = hn::IfThenElse(mm, qp, q8); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b9), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q9); const MU mm = hn::Xor(mJ1A, hn::Lt(b9, vp)); b9 = hn::IfThenElse(mm, vp, b9); q9 = hn::IfThenElse(mm, qp, q9); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b10), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q10); const MU mm = hn::Xor(mJ1A, hn::Lt(b10, vp)); b10 = hn::IfThenElse(mm, vp, b10); q10 = hn::IfThenElse(mm, qp, q10); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b11), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q11); const MU mm = hn::Xor(mJ1A, hn::Lt(b11, vp)); b11 = hn::IfThenElse(mm, vp, b11); q11 = hn::IfThenElse(mm, qp, q11); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b12), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q12); const MU mm = hn::Xor(mJ1D, hn::Lt(b12, vp)); b12 = hn::IfThenElse(mm, vp, b12); q12 = hn::IfThenElse(mm, qp, q12); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b13), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q13); const MU mm = hn::Xor(mJ1D, hn::Lt(b13, vp)); b13 = hn::IfThenElse(mm, vp, b13); q13 = hn::IfThenElse(mm, qp, q13); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b14), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q14); const MU mm = hn::Xor(mJ1D, hn::Lt(b14, vp)); b14 = hn::IfThenElse(mm, vp, b14); q14 = hn::IfThenElse(mm, qp, q14); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b15), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q15); const MU mm = hn::Xor(mJ1D, hn::Lt(b15, vp)); b15 = hn::IfThenElse(mm, vp, b15); q15 = hn::IfThenElse(mm, qp, q15); }
    // Stage k=32 j=16: vector pairs (m, m+4).
    { const MU lt = hn::Lt(b0, b4); const VU mn = hn::Min(b0, b4); const VU mx = hn::Max(b0, b4); const VU qmn = hn::IfThenElse(lt, q0, q4); const VU qmx = hn::IfThenElse(lt, q4, q0); b0 = mn; b4 = mx; q0 = qmn; q4 = qmx; }
    { const MU lt = hn::Lt(b1, b5); const VU mn = hn::Min(b1, b5); const VU mx = hn::Max(b1, b5); const VU qmn = hn::IfThenElse(lt, q1, q5); const VU qmx = hn::IfThenElse(lt, q5, q1); b1 = mn; b5 = mx; q1 = qmn; q5 = qmx; }
    { const MU lt = hn::Lt(b2, b6); const VU mn = hn::Min(b2, b6); const VU mx = hn::Max(b2, b6); const VU qmn = hn::IfThenElse(lt, q2, q6); const VU qmx = hn::IfThenElse(lt, q6, q2); b2 = mn; b6 = mx; q2 = qmn; q6 = qmx; }
    { const MU lt = hn::Lt(b3, b7); const VU mn = hn::Min(b3, b7); const VU mx = hn::Max(b3, b7); const VU qmn = hn::IfThenElse(lt, q3, q7); const VU qmx = hn::IfThenElse(lt, q7, q3); b3 = mn; b7 = mx; q3 = qmn; q7 = qmx; }
    { const MU lt = hn::Lt(b8, b12); const VU mn = hn::Min(b8, b12); const VU mx = hn::Max(b8, b12); const VU qmn = hn::IfThenElse(lt, q8, q12); const VU qmx = hn::IfThenElse(lt, q12, q8); b8 = mx; b12 = mn; q8 = qmx; q12 = qmn; }
    { const MU lt = hn::Lt(b9, b13); const VU mn = hn::Min(b9, b13); const VU mx = hn::Max(b9, b13); const VU qmn = hn::IfThenElse(lt, q9, q13); const VU qmx = hn::IfThenElse(lt, q13, q9); b9 = mx; b13 = mn; q9 = qmx; q13 = qmn; }
    { const MU lt = hn::Lt(b10, b14); const VU mn = hn::Min(b10, b14); const VU mx = hn::Max(b10, b14); const VU qmn = hn::IfThenElse(lt, q10, q14); const VU qmx = hn::IfThenElse(lt, q14, q10); b10 = mx; b14 = mn; q10 = qmx; q14 = qmn; }
    { const MU lt = hn::Lt(b11, b15); const VU mn = hn::Min(b11, b15); const VU mx = hn::Max(b11, b15); const VU qmn = hn::IfThenElse(lt, q11, q15); const VU qmx = hn::IfThenElse(lt, q15, q11); b11 = mx; b15 = mn; q11 = qmx; q15 = qmn; }
    // Stage k=32 j=8: vector pairs (m, m+2).
    { const MU lt = hn::Lt(b0, b2); const VU mn = hn::Min(b0, b2); const VU mx = hn::Max(b0, b2); const VU qmn = hn::IfThenElse(lt, q0, q2); const VU qmx = hn::IfThenElse(lt, q2, q0); b0 = mn; b2 = mx; q0 = qmn; q2 = qmx; }
    { const MU lt = hn::Lt(b1, b3); const VU mn = hn::Min(b1, b3); const VU mx = hn::Max(b1, b3); const VU qmn = hn::IfThenElse(lt, q1, q3); const VU qmx = hn::IfThenElse(lt, q3, q1); b1 = mn; b3 = mx; q1 = qmn; q3 = qmx; }
    { const MU lt = hn::Lt(b4, b6); const VU mn = hn::Min(b4, b6); const VU mx = hn::Max(b4, b6); const VU qmn = hn::IfThenElse(lt, q4, q6); const VU qmx = hn::IfThenElse(lt, q6, q4); b4 = mn; b6 = mx; q4 = qmn; q6 = qmx; }
    { const MU lt = hn::Lt(b5, b7); const VU mn = hn::Min(b5, b7); const VU mx = hn::Max(b5, b7); const VU qmn = hn::IfThenElse(lt, q5, q7); const VU qmx = hn::IfThenElse(lt, q7, q5); b5 = mn; b7 = mx; q5 = qmn; q7 = qmx; }
    { const MU lt = hn::Lt(b8, b10); const VU mn = hn::Min(b8, b10); const VU mx = hn::Max(b8, b10); const VU qmn = hn::IfThenElse(lt, q8, q10); const VU qmx = hn::IfThenElse(lt, q10, q8); b8 = mx; b10 = mn; q8 = qmx; q10 = qmn; }
    { const MU lt = hn::Lt(b9, b11); const VU mn = hn::Min(b9, b11); const VU mx = hn::Max(b9, b11); const VU qmn = hn::IfThenElse(lt, q9, q11); const VU qmx = hn::IfThenElse(lt, q11, q9); b9 = mx; b11 = mn; q9 = qmx; q11 = qmn; }
    { const MU lt = hn::Lt(b12, b14); const VU mn = hn::Min(b12, b14); const VU mx = hn::Max(b12, b14); const VU qmn = hn::IfThenElse(lt, q12, q14); const VU qmx = hn::IfThenElse(lt, q14, q12); b12 = mx; b14 = mn; q12 = qmx; q14 = qmn; }
    { const MU lt = hn::Lt(b13, b15); const VU mn = hn::Min(b13, b15); const VU mx = hn::Max(b13, b15); const VU qmn = hn::IfThenElse(lt, q13, q15); const VU qmx = hn::IfThenElse(lt, q15, q13); b13 = mx; b15 = mn; q13 = qmx; q15 = qmn; }
    // Stage k=32 j=4: vector pairs (m, m+1).
    { const MU lt = hn::Lt(b0, b1); const VU mn = hn::Min(b0, b1); const VU mx = hn::Max(b0, b1); const VU qmn = hn::IfThenElse(lt, q0, q1); const VU qmx = hn::IfThenElse(lt, q1, q0); b0 = mn; b1 = mx; q0 = qmn; q1 = qmx; }
    { const MU lt = hn::Lt(b2, b3); const VU mn = hn::Min(b2, b3); const VU mx = hn::Max(b2, b3); const VU qmn = hn::IfThenElse(lt, q2, q3); const VU qmx = hn::IfThenElse(lt, q3, q2); b2 = mn; b3 = mx; q2 = qmn; q3 = qmx; }
    { const MU lt = hn::Lt(b4, b5); const VU mn = hn::Min(b4, b5); const VU mx = hn::Max(b4, b5); const VU qmn = hn::IfThenElse(lt, q4, q5); const VU qmx = hn::IfThenElse(lt, q5, q4); b4 = mn; b5 = mx; q4 = qmn; q5 = qmx; }
    { const MU lt = hn::Lt(b6, b7); const VU mn = hn::Min(b6, b7); const VU mx = hn::Max(b6, b7); const VU qmn = hn::IfThenElse(lt, q6, q7); const VU qmx = hn::IfThenElse(lt, q7, q6); b6 = mn; b7 = mx; q6 = qmn; q7 = qmx; }
    { const MU lt = hn::Lt(b8, b9); const VU mn = hn::Min(b8, b9); const VU mx = hn::Max(b8, b9); const VU qmn = hn::IfThenElse(lt, q8, q9); const VU qmx = hn::IfThenElse(lt, q9, q8); b8 = mx; b9 = mn; q8 = qmx; q9 = qmn; }
    { const MU lt = hn::Lt(b10, b11); const VU mn = hn::Min(b10, b11); const VU mx = hn::Max(b10, b11); const VU qmn = hn::IfThenElse(lt, q10, q11); const VU qmx = hn::IfThenElse(lt, q11, q10); b10 = mx; b11 = mn; q10 = qmx; q11 = qmn; }
    { const MU lt = hn::Lt(b12, b13); const VU mn = hn::Min(b12, b13); const VU mx = hn::Max(b12, b13); const VU qmn = hn::IfThenElse(lt, q12, q13); const VU qmx = hn::IfThenElse(lt, q13, q12); b12 = mx; b13 = mn; q12 = qmx; q13 = qmn; }
    { const MU lt = hn::Lt(b14, b15); const VU mn = hn::Min(b14, b15); const VU mx = hn::Max(b14, b15); const VU qmn = hn::IfThenElse(lt, q14, q15); const VU qmx = hn::IfThenElse(lt, q15, q14); b14 = mx; b15 = mn; q14 = qmx; q15 = qmn; }
    // Stage k=32 j=2: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b0), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q0); const MU mm = hn::Xor(mJ2A, hn::Lt(b0, vp)); b0 = hn::IfThenElse(mm, vp, b0); q0 = hn::IfThenElse(mm, qp, q0); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b1), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q1); const MU mm = hn::Xor(mJ2A, hn::Lt(b1, vp)); b1 = hn::IfThenElse(mm, vp, b1); q1 = hn::IfThenElse(mm, qp, q1); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b2), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q2); const MU mm = hn::Xor(mJ2A, hn::Lt(b2, vp)); b2 = hn::IfThenElse(mm, vp, b2); q2 = hn::IfThenElse(mm, qp, q2); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b3), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q3); const MU mm = hn::Xor(mJ2A, hn::Lt(b3, vp)); b3 = hn::IfThenElse(mm, vp, b3); q3 = hn::IfThenElse(mm, qp, q3); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b4), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q4); const MU mm = hn::Xor(mJ2A, hn::Lt(b4, vp)); b4 = hn::IfThenElse(mm, vp, b4); q4 = hn::IfThenElse(mm, qp, q4); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b5), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q5); const MU mm = hn::Xor(mJ2A, hn::Lt(b5, vp)); b5 = hn::IfThenElse(mm, vp, b5); q5 = hn::IfThenElse(mm, qp, q5); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b6), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q6); const MU mm = hn::Xor(mJ2A, hn::Lt(b6, vp)); b6 = hn::IfThenElse(mm, vp, b6); q6 = hn::IfThenElse(mm, qp, q6); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b7), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q7); const MU mm = hn::Xor(mJ2A, hn::Lt(b7, vp)); b7 = hn::IfThenElse(mm, vp, b7); q7 = hn::IfThenElse(mm, qp, q7); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b8), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q8); const MU mm = hn::Xor(mJ2D, hn::Lt(b8, vp)); b8 = hn::IfThenElse(mm, vp, b8); q8 = hn::IfThenElse(mm, qp, q8); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b9), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q9); const MU mm = hn::Xor(mJ2D, hn::Lt(b9, vp)); b9 = hn::IfThenElse(mm, vp, b9); q9 = hn::IfThenElse(mm, qp, q9); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b10), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q10); const MU mm = hn::Xor(mJ2D, hn::Lt(b10, vp)); b10 = hn::IfThenElse(mm, vp, b10); q10 = hn::IfThenElse(mm, qp, q10); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b11), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q11); const MU mm = hn::Xor(mJ2D, hn::Lt(b11, vp)); b11 = hn::IfThenElse(mm, vp, b11); q11 = hn::IfThenElse(mm, qp, q11); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b12), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q12); const MU mm = hn::Xor(mJ2D, hn::Lt(b12, vp)); b12 = hn::IfThenElse(mm, vp, b12); q12 = hn::IfThenElse(mm, qp, q12); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b13), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q13); const MU mm = hn::Xor(mJ2D, hn::Lt(b13, vp)); b13 = hn::IfThenElse(mm, vp, b13); q13 = hn::IfThenElse(mm, qp, q13); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b14), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q14); const MU mm = hn::Xor(mJ2D, hn::Lt(b14, vp)); b14 = hn::IfThenElse(mm, vp, b14); q14 = hn::IfThenElse(mm, qp, q14); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b15), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q15); const MU mm = hn::Xor(mJ2D, hn::Lt(b15, vp)); b15 = hn::IfThenElse(mm, vp, b15); q15 = hn::IfThenElse(mm, qp, q15); }
    // Stage k=32 j=1: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q0); const MU mm = hn::Xor(mJ1A, hn::Lt(b0, vp)); b0 = hn::IfThenElse(mm, vp, b0); q0 = hn::IfThenElse(mm, qp, q0); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q1); const MU mm = hn::Xor(mJ1A, hn::Lt(b1, vp)); b1 = hn::IfThenElse(mm, vp, b1); q1 = hn::IfThenElse(mm, qp, q1); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q2); const MU mm = hn::Xor(mJ1A, hn::Lt(b2, vp)); b2 = hn::IfThenElse(mm, vp, b2); q2 = hn::IfThenElse(mm, qp, q2); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q3); const MU mm = hn::Xor(mJ1A, hn::Lt(b3, vp)); b3 = hn::IfThenElse(mm, vp, b3); q3 = hn::IfThenElse(mm, qp, q3); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b4), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q4); const MU mm = hn::Xor(mJ1A, hn::Lt(b4, vp)); b4 = hn::IfThenElse(mm, vp, b4); q4 = hn::IfThenElse(mm, qp, q4); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b5), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q5); const MU mm = hn::Xor(mJ1A, hn::Lt(b5, vp)); b5 = hn::IfThenElse(mm, vp, b5); q5 = hn::IfThenElse(mm, qp, q5); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b6), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q6); const MU mm = hn::Xor(mJ1A, hn::Lt(b6, vp)); b6 = hn::IfThenElse(mm, vp, b6); q6 = hn::IfThenElse(mm, qp, q6); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b7), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q7); const MU mm = hn::Xor(mJ1A, hn::Lt(b7, vp)); b7 = hn::IfThenElse(mm, vp, b7); q7 = hn::IfThenElse(mm, qp, q7); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b8), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q8); const MU mm = hn::Xor(mJ1D, hn::Lt(b8, vp)); b8 = hn::IfThenElse(mm, vp, b8); q8 = hn::IfThenElse(mm, qp, q8); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b9), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q9); const MU mm = hn::Xor(mJ1D, hn::Lt(b9, vp)); b9 = hn::IfThenElse(mm, vp, b9); q9 = hn::IfThenElse(mm, qp, q9); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b10), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q10); const MU mm = hn::Xor(mJ1D, hn::Lt(b10, vp)); b10 = hn::IfThenElse(mm, vp, b10); q10 = hn::IfThenElse(mm, qp, q10); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b11), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q11); const MU mm = hn::Xor(mJ1D, hn::Lt(b11, vp)); b11 = hn::IfThenElse(mm, vp, b11); q11 = hn::IfThenElse(mm, qp, q11); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b12), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q12); const MU mm = hn::Xor(mJ1D, hn::Lt(b12, vp)); b12 = hn::IfThenElse(mm, vp, b12); q12 = hn::IfThenElse(mm, qp, q12); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b13), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q13); const MU mm = hn::Xor(mJ1D, hn::Lt(b13, vp)); b13 = hn::IfThenElse(mm, vp, b13); q13 = hn::IfThenElse(mm, qp, q13); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b14), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q14); const MU mm = hn::Xor(mJ1D, hn::Lt(b14, vp)); b14 = hn::IfThenElse(mm, vp, b14); q14 = hn::IfThenElse(mm, qp, q14); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b15), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q15); const MU mm = hn::Xor(mJ1D, hn::Lt(b15, vp)); b15 = hn::IfThenElse(mm, vp, b15); q15 = hn::IfThenElse(mm, qp, q15); }
    // Stage k=64 j=32: vector pairs (m, m+8).
    { const MU lt = hn::Lt(b0, b8); const VU mn = hn::Min(b0, b8); const VU mx = hn::Max(b0, b8); const VU qmn = hn::IfThenElse(lt, q0, q8); const VU qmx = hn::IfThenElse(lt, q8, q0); b0 = mn; b8 = mx; q0 = qmn; q8 = qmx; }
    { const MU lt = hn::Lt(b1, b9); const VU mn = hn::Min(b1, b9); const VU mx = hn::Max(b1, b9); const VU qmn = hn::IfThenElse(lt, q1, q9); const VU qmx = hn::IfThenElse(lt, q9, q1); b1 = mn; b9 = mx; q1 = qmn; q9 = qmx; }
    { const MU lt = hn::Lt(b2, b10); const VU mn = hn::Min(b2, b10); const VU mx = hn::Max(b2, b10); const VU qmn = hn::IfThenElse(lt, q2, q10); const VU qmx = hn::IfThenElse(lt, q10, q2); b2 = mn; b10 = mx; q2 = qmn; q10 = qmx; }
    { const MU lt = hn::Lt(b3, b11); const VU mn = hn::Min(b3, b11); const VU mx = hn::Max(b3, b11); const VU qmn = hn::IfThenElse(lt, q3, q11); const VU qmx = hn::IfThenElse(lt, q11, q3); b3 = mn; b11 = mx; q3 = qmn; q11 = qmx; }
    { const MU lt = hn::Lt(b4, b12); const VU mn = hn::Min(b4, b12); const VU mx = hn::Max(b4, b12); const VU qmn = hn::IfThenElse(lt, q4, q12); const VU qmx = hn::IfThenElse(lt, q12, q4); b4 = mn; b12 = mx; q4 = qmn; q12 = qmx; }
    { const MU lt = hn::Lt(b5, b13); const VU mn = hn::Min(b5, b13); const VU mx = hn::Max(b5, b13); const VU qmn = hn::IfThenElse(lt, q5, q13); const VU qmx = hn::IfThenElse(lt, q13, q5); b5 = mn; b13 = mx; q5 = qmn; q13 = qmx; }
    { const MU lt = hn::Lt(b6, b14); const VU mn = hn::Min(b6, b14); const VU mx = hn::Max(b6, b14); const VU qmn = hn::IfThenElse(lt, q6, q14); const VU qmx = hn::IfThenElse(lt, q14, q6); b6 = mn; b14 = mx; q6 = qmn; q14 = qmx; }
    { const MU lt = hn::Lt(b7, b15); const VU mn = hn::Min(b7, b15); const VU mx = hn::Max(b7, b15); const VU qmn = hn::IfThenElse(lt, q7, q15); const VU qmx = hn::IfThenElse(lt, q15, q7); b7 = mn; b15 = mx; q7 = qmn; q15 = qmx; }
    // Stage k=64 j=16: vector pairs (m, m+4).
    { const MU lt = hn::Lt(b0, b4); const VU mn = hn::Min(b0, b4); const VU mx = hn::Max(b0, b4); const VU qmn = hn::IfThenElse(lt, q0, q4); const VU qmx = hn::IfThenElse(lt, q4, q0); b0 = mn; b4 = mx; q0 = qmn; q4 = qmx; }
    { const MU lt = hn::Lt(b1, b5); const VU mn = hn::Min(b1, b5); const VU mx = hn::Max(b1, b5); const VU qmn = hn::IfThenElse(lt, q1, q5); const VU qmx = hn::IfThenElse(lt, q5, q1); b1 = mn; b5 = mx; q1 = qmn; q5 = qmx; }
    { const MU lt = hn::Lt(b2, b6); const VU mn = hn::Min(b2, b6); const VU mx = hn::Max(b2, b6); const VU qmn = hn::IfThenElse(lt, q2, q6); const VU qmx = hn::IfThenElse(lt, q6, q2); b2 = mn; b6 = mx; q2 = qmn; q6 = qmx; }
    { const MU lt = hn::Lt(b3, b7); const VU mn = hn::Min(b3, b7); const VU mx = hn::Max(b3, b7); const VU qmn = hn::IfThenElse(lt, q3, q7); const VU qmx = hn::IfThenElse(lt, q7, q3); b3 = mn; b7 = mx; q3 = qmn; q7 = qmx; }
    { const MU lt = hn::Lt(b8, b12); const VU mn = hn::Min(b8, b12); const VU mx = hn::Max(b8, b12); const VU qmn = hn::IfThenElse(lt, q8, q12); const VU qmx = hn::IfThenElse(lt, q12, q8); b8 = mn; b12 = mx; q8 = qmn; q12 = qmx; }
    { const MU lt = hn::Lt(b9, b13); const VU mn = hn::Min(b9, b13); const VU mx = hn::Max(b9, b13); const VU qmn = hn::IfThenElse(lt, q9, q13); const VU qmx = hn::IfThenElse(lt, q13, q9); b9 = mn; b13 = mx; q9 = qmn; q13 = qmx; }
    { const MU lt = hn::Lt(b10, b14); const VU mn = hn::Min(b10, b14); const VU mx = hn::Max(b10, b14); const VU qmn = hn::IfThenElse(lt, q10, q14); const VU qmx = hn::IfThenElse(lt, q14, q10); b10 = mn; b14 = mx; q10 = qmn; q14 = qmx; }
    { const MU lt = hn::Lt(b11, b15); const VU mn = hn::Min(b11, b15); const VU mx = hn::Max(b11, b15); const VU qmn = hn::IfThenElse(lt, q11, q15); const VU qmx = hn::IfThenElse(lt, q15, q11); b11 = mn; b15 = mx; q11 = qmn; q15 = qmx; }
    // Stage k=64 j=8: vector pairs (m, m+2).
    { const MU lt = hn::Lt(b0, b2); const VU mn = hn::Min(b0, b2); const VU mx = hn::Max(b0, b2); const VU qmn = hn::IfThenElse(lt, q0, q2); const VU qmx = hn::IfThenElse(lt, q2, q0); b0 = mn; b2 = mx; q0 = qmn; q2 = qmx; }
    { const MU lt = hn::Lt(b1, b3); const VU mn = hn::Min(b1, b3); const VU mx = hn::Max(b1, b3); const VU qmn = hn::IfThenElse(lt, q1, q3); const VU qmx = hn::IfThenElse(lt, q3, q1); b1 = mn; b3 = mx; q1 = qmn; q3 = qmx; }
    { const MU lt = hn::Lt(b4, b6); const VU mn = hn::Min(b4, b6); const VU mx = hn::Max(b4, b6); const VU qmn = hn::IfThenElse(lt, q4, q6); const VU qmx = hn::IfThenElse(lt, q6, q4); b4 = mn; b6 = mx; q4 = qmn; q6 = qmx; }
    { const MU lt = hn::Lt(b5, b7); const VU mn = hn::Min(b5, b7); const VU mx = hn::Max(b5, b7); const VU qmn = hn::IfThenElse(lt, q5, q7); const VU qmx = hn::IfThenElse(lt, q7, q5); b5 = mn; b7 = mx; q5 = qmn; q7 = qmx; }
    { const MU lt = hn::Lt(b8, b10); const VU mn = hn::Min(b8, b10); const VU mx = hn::Max(b8, b10); const VU qmn = hn::IfThenElse(lt, q8, q10); const VU qmx = hn::IfThenElse(lt, q10, q8); b8 = mn; b10 = mx; q8 = qmn; q10 = qmx; }
    { const MU lt = hn::Lt(b9, b11); const VU mn = hn::Min(b9, b11); const VU mx = hn::Max(b9, b11); const VU qmn = hn::IfThenElse(lt, q9, q11); const VU qmx = hn::IfThenElse(lt, q11, q9); b9 = mn; b11 = mx; q9 = qmn; q11 = qmx; }
    { const MU lt = hn::Lt(b12, b14); const VU mn = hn::Min(b12, b14); const VU mx = hn::Max(b12, b14); const VU qmn = hn::IfThenElse(lt, q12, q14); const VU qmx = hn::IfThenElse(lt, q14, q12); b12 = mn; b14 = mx; q12 = qmn; q14 = qmx; }
    { const MU lt = hn::Lt(b13, b15); const VU mn = hn::Min(b13, b15); const VU mx = hn::Max(b13, b15); const VU qmn = hn::IfThenElse(lt, q13, q15); const VU qmx = hn::IfThenElse(lt, q15, q13); b13 = mn; b15 = mx; q13 = qmn; q15 = qmx; }
    // Stage k=64 j=4: vector pairs (m, m+1).
    { const MU lt = hn::Lt(b0, b1); const VU mn = hn::Min(b0, b1); const VU mx = hn::Max(b0, b1); const VU qmn = hn::IfThenElse(lt, q0, q1); const VU qmx = hn::IfThenElse(lt, q1, q0); b0 = mn; b1 = mx; q0 = qmn; q1 = qmx; }
    { const MU lt = hn::Lt(b2, b3); const VU mn = hn::Min(b2, b3); const VU mx = hn::Max(b2, b3); const VU qmn = hn::IfThenElse(lt, q2, q3); const VU qmx = hn::IfThenElse(lt, q3, q2); b2 = mn; b3 = mx; q2 = qmn; q3 = qmx; }
    { const MU lt = hn::Lt(b4, b5); const VU mn = hn::Min(b4, b5); const VU mx = hn::Max(b4, b5); const VU qmn = hn::IfThenElse(lt, q4, q5); const VU qmx = hn::IfThenElse(lt, q5, q4); b4 = mn; b5 = mx; q4 = qmn; q5 = qmx; }
    { const MU lt = hn::Lt(b6, b7); const VU mn = hn::Min(b6, b7); const VU mx = hn::Max(b6, b7); const VU qmn = hn::IfThenElse(lt, q6, q7); const VU qmx = hn::IfThenElse(lt, q7, q6); b6 = mn; b7 = mx; q6 = qmn; q7 = qmx; }
    { const MU lt = hn::Lt(b8, b9); const VU mn = hn::Min(b8, b9); const VU mx = hn::Max(b8, b9); const VU qmn = hn::IfThenElse(lt, q8, q9); const VU qmx = hn::IfThenElse(lt, q9, q8); b8 = mn; b9 = mx; q8 = qmn; q9 = qmx; }
    { const MU lt = hn::Lt(b10, b11); const VU mn = hn::Min(b10, b11); const VU mx = hn::Max(b10, b11); const VU qmn = hn::IfThenElse(lt, q10, q11); const VU qmx = hn::IfThenElse(lt, q11, q10); b10 = mn; b11 = mx; q10 = qmn; q11 = qmx; }
    { const MU lt = hn::Lt(b12, b13); const VU mn = hn::Min(b12, b13); const VU mx = hn::Max(b12, b13); const VU qmn = hn::IfThenElse(lt, q12, q13); const VU qmx = hn::IfThenElse(lt, q13, q12); b12 = mn; b13 = mx; q12 = qmn; q13 = qmx; }
    { const MU lt = hn::Lt(b14, b15); const VU mn = hn::Min(b14, b15); const VU mx = hn::Max(b14, b15); const VU qmn = hn::IfThenElse(lt, q14, q15); const VU qmx = hn::IfThenElse(lt, q15, q14); b14 = mn; b15 = mx; q14 = qmn; q15 = qmx; }
    // Stage k=64 j=2: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b0), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q0); const MU mm = hn::Xor(mJ2A, hn::Lt(b0, vp)); b0 = hn::IfThenElse(mm, vp, b0); q0 = hn::IfThenElse(mm, qp, q0); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b1), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q1); const MU mm = hn::Xor(mJ2A, hn::Lt(b1, vp)); b1 = hn::IfThenElse(mm, vp, b1); q1 = hn::IfThenElse(mm, qp, q1); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b2), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q2); const MU mm = hn::Xor(mJ2A, hn::Lt(b2, vp)); b2 = hn::IfThenElse(mm, vp, b2); q2 = hn::IfThenElse(mm, qp, q2); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b3), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q3); const MU mm = hn::Xor(mJ2A, hn::Lt(b3, vp)); b3 = hn::IfThenElse(mm, vp, b3); q3 = hn::IfThenElse(mm, qp, q3); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b4), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q4); const MU mm = hn::Xor(mJ2A, hn::Lt(b4, vp)); b4 = hn::IfThenElse(mm, vp, b4); q4 = hn::IfThenElse(mm, qp, q4); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b5), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q5); const MU mm = hn::Xor(mJ2A, hn::Lt(b5, vp)); b5 = hn::IfThenElse(mm, vp, b5); q5 = hn::IfThenElse(mm, qp, q5); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b6), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q6); const MU mm = hn::Xor(mJ2A, hn::Lt(b6, vp)); b6 = hn::IfThenElse(mm, vp, b6); q6 = hn::IfThenElse(mm, qp, q6); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b7), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q7); const MU mm = hn::Xor(mJ2A, hn::Lt(b7, vp)); b7 = hn::IfThenElse(mm, vp, b7); q7 = hn::IfThenElse(mm, qp, q7); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b8), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q8); const MU mm = hn::Xor(mJ2A, hn::Lt(b8, vp)); b8 = hn::IfThenElse(mm, vp, b8); q8 = hn::IfThenElse(mm, qp, q8); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b9), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q9); const MU mm = hn::Xor(mJ2A, hn::Lt(b9, vp)); b9 = hn::IfThenElse(mm, vp, b9); q9 = hn::IfThenElse(mm, qp, q9); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b10), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q10); const MU mm = hn::Xor(mJ2A, hn::Lt(b10, vp)); b10 = hn::IfThenElse(mm, vp, b10); q10 = hn::IfThenElse(mm, qp, q10); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b11), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q11); const MU mm = hn::Xor(mJ2A, hn::Lt(b11, vp)); b11 = hn::IfThenElse(mm, vp, b11); q11 = hn::IfThenElse(mm, qp, q11); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b12), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q12); const MU mm = hn::Xor(mJ2A, hn::Lt(b12, vp)); b12 = hn::IfThenElse(mm, vp, b12); q12 = hn::IfThenElse(mm, qp, q12); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b13), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q13); const MU mm = hn::Xor(mJ2A, hn::Lt(b13, vp)); b13 = hn::IfThenElse(mm, vp, b13); q13 = hn::IfThenElse(mm, qp, q13); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b14), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q14); const MU mm = hn::Xor(mJ2A, hn::Lt(b14, vp)); b14 = hn::IfThenElse(mm, vp, b14); q14 = hn::IfThenElse(mm, qp, q14); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b15), qp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(q15); const MU mm = hn::Xor(mJ2A, hn::Lt(b15, vp)); b15 = hn::IfThenElse(mm, vp, b15); q15 = hn::IfThenElse(mm, qp, q15); }
    // Stage k=64 j=1: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q0); const MU mm = hn::Xor(mJ1A, hn::Lt(b0, vp)); b0 = hn::IfThenElse(mm, vp, b0); q0 = hn::IfThenElse(mm, qp, q0); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q1); const MU mm = hn::Xor(mJ1A, hn::Lt(b1, vp)); b1 = hn::IfThenElse(mm, vp, b1); q1 = hn::IfThenElse(mm, qp, q1); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q2); const MU mm = hn::Xor(mJ1A, hn::Lt(b2, vp)); b2 = hn::IfThenElse(mm, vp, b2); q2 = hn::IfThenElse(mm, qp, q2); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q3); const MU mm = hn::Xor(mJ1A, hn::Lt(b3, vp)); b3 = hn::IfThenElse(mm, vp, b3); q3 = hn::IfThenElse(mm, qp, q3); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b4), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q4); const MU mm = hn::Xor(mJ1A, hn::Lt(b4, vp)); b4 = hn::IfThenElse(mm, vp, b4); q4 = hn::IfThenElse(mm, qp, q4); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b5), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q5); const MU mm = hn::Xor(mJ1A, hn::Lt(b5, vp)); b5 = hn::IfThenElse(mm, vp, b5); q5 = hn::IfThenElse(mm, qp, q5); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b6), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q6); const MU mm = hn::Xor(mJ1A, hn::Lt(b6, vp)); b6 = hn::IfThenElse(mm, vp, b6); q6 = hn::IfThenElse(mm, qp, q6); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b7), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q7); const MU mm = hn::Xor(mJ1A, hn::Lt(b7, vp)); b7 = hn::IfThenElse(mm, vp, b7); q7 = hn::IfThenElse(mm, qp, q7); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b8), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q8); const MU mm = hn::Xor(mJ1A, hn::Lt(b8, vp)); b8 = hn::IfThenElse(mm, vp, b8); q8 = hn::IfThenElse(mm, qp, q8); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b9), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q9); const MU mm = hn::Xor(mJ1A, hn::Lt(b9, vp)); b9 = hn::IfThenElse(mm, vp, b9); q9 = hn::IfThenElse(mm, qp, q9); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b10), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q10); const MU mm = hn::Xor(mJ1A, hn::Lt(b10, vp)); b10 = hn::IfThenElse(mm, vp, b10); q10 = hn::IfThenElse(mm, qp, q10); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b11), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q11); const MU mm = hn::Xor(mJ1A, hn::Lt(b11, vp)); b11 = hn::IfThenElse(mm, vp, b11); q11 = hn::IfThenElse(mm, qp, q11); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b12), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q12); const MU mm = hn::Xor(mJ1A, hn::Lt(b12, vp)); b12 = hn::IfThenElse(mm, vp, b12); q12 = hn::IfThenElse(mm, qp, q12); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b13), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q13); const MU mm = hn::Xor(mJ1A, hn::Lt(b13, vp)); b13 = hn::IfThenElse(mm, vp, b13); q13 = hn::IfThenElse(mm, qp, q13); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b14), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q14); const MU mm = hn::Xor(mJ1A, hn::Lt(b14, vp)); b14 = hn::IfThenElse(mm, vp, b14); q14 = hn::IfThenElse(mm, qp, q14); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b15), qp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(q15); const MU mm = hn::Xor(mJ1A, hn::Lt(b15, vp)); b15 = hn::IfThenElse(mm, vp, b15); q15 = hn::IfThenElse(mm, qp, q15); }
#ifdef V4_SORT_STORE_COST
    hn::Store(b1, du, &costBuf[4]);
#endif
#ifdef V4_SORT_STORE_COST
    hn::Store(b2, du, &costBuf[8]);
#endif
#ifdef V4_SORT_STORE_COST
    hn::Store(b3, du, &costBuf[12]);
#endif
#ifdef V4_SORT_STORE_COST
    hn::Store(b4, du, &costBuf[16]);
#endif
#ifdef V4_SORT_STORE_COST
    hn::Store(b5, du, &costBuf[20]);
#endif
#ifdef V4_SORT_STORE_COST
    hn::Store(b6, du, &costBuf[24]);
#endif
#ifdef V4_SORT_STORE_COST
    hn::Store(b7, du, &costBuf[28]);
#endif
#ifdef V4_SORT_STORE_COST
    hn::Store(b8, du, &costBuf[32]);
#endif
#ifdef V4_SORT_STORE_COST
    hn::Store(b9, du, &costBuf[36]);
#endif
#ifdef V4_SORT_STORE_COST
    hn::Store(b10, du, &costBuf[40]);
#endif
#ifdef V4_SORT_STORE_COST
    hn::Store(b11, du, &costBuf[44]);
#endif
#ifdef V4_SORT_STORE_COST
    hn::Store(b12, du, &costBuf[48]);
#endif
#ifdef V4_SORT_STORE_COST
    hn::Store(b13, du, &costBuf[52]);
#endif
#ifdef V4_SORT_STORE_COST
    hn::Store(b14, du, &costBuf[56]);
#endif
#ifdef V4_SORT_STORE_COST
    hn::Store(b15, du, &costBuf[60]);
#endif
    hn::Store(q0, du, &payBuf[0]);
    hn::Store(q1, du, &payBuf[4]);
    hn::Store(q2, du, &payBuf[8]);
    hn::Store(q3, du, &payBuf[12]);
    hn::Store(q4, du, &payBuf[16]);
    hn::Store(q5, du, &payBuf[20]);
    hn::Store(q6, du, &payBuf[24]);
    hn::Store(q7, du, &payBuf[28]);
    hn::Store(q8, du, &payBuf[32]);
    hn::Store(q9, du, &payBuf[36]);
    hn::Store(q10, du, &payBuf[40]);
    hn::Store(q11, du, &payBuf[44]);
    hn::Store(q12, du, &payBuf[48]);
    hn::Store(q13, du, &payBuf[52]);
    hn::Store(q14, du, &payBuf[56]);
    hn::Store(q15, du, &payBuf[60]);

    // E3. The walk in ascending cost order: payBuf[p] is the slot of the p-th cheapest
    // survivor, the order the base's insertion sort produces. The first candidate per
    // next state (the inherited hash table) is kept until maxNoPaths survivors are
    // found.
    int n = 0;
    for(int p = 0; p < written; p++)
    {
        const uint32_t i = payBuf[p];
        const uint32_t state = stateBuf[i];
        if(stateHashTable[state] >= 0)
        {
            // A cheaper candidate with the same next state was already kept.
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
// V5 Viberti step (SDMTrellisBlock_V2_SPEC.md): the V4 kernel with the sorting network
// run on packed keys instead of (cost, slot) pairs. E1 packs each survivor's cost bits
// and its slot into one uint32 (the six stolen mantissa bits carry the slot), so E2
// sorts 16 uint32 vectors with no payload vectors: 16 live vectors instead of 32 (the
// V4 network was spill-bound: 32 live vectors against 16 XMM registers) and three-op
// cross comparators. Quantisation can only reorder costs inside one 64-ULP bucket; E3a
// restores the exact order inside every such bucket with a stable insertion sort, so
// the walk runs in exact (cost, slot) ascending order. The rest of the kernel is the
// V4 kernel unchanged.
bool sdmTrellisVibertiStep_V5_Impl(SDMTrellisStates_Float *src, SDMTrellisStates_Float *dest,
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

    // E. Selection by sorting on packed keys. E1: pad the slots past the survivors
    // with the +inf bit pattern (it sorts above every finite cost: the costs are sums
    // of squares minus the running minimum, hence never negative and never NaN), then
    // pack each survivor's cost bits and its slot into one uint32 key:
    //     keyBuf[s] = (costBuf[s] & 0xFFFFFFC0) | s
    // The six stolen mantissa bits carry the slot, so the sort needs no payload
    // vectors (half the live vectors and three-op comparators instead of five to six)
    // and the walk reads the slot straight from the key. Quantisation can only reorder
    // costs inside one 64-ULP bucket: a strictly smaller bucket of raw bits is always
    // a strictly smaller cost. E3a restores the exact order inside every such bucket,
    // so the walked order is exactly (cost, slot) ascending. The base's list holds
    // equal costs in descending slot order (its insertIndex puts an equal cost before
    // the existing entries); the sets are the same, the order inside equal-cost runs
    // is not, which the spec allows.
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
    const VU laneI = hn::Iota(du, 0u);
    // The lane masks the minimum lands in, per stage shape (see above).
    const MU mJ1A = hn::Eq(hn::And(laneI, hn::Set(du, 1u)), hn::Set(du, 0u));
    const MU mJ1D = hn::Eq(hn::And(laneI, hn::Set(du, 1u)), hn::Set(du, 1u));
    const MU mJ2A = hn::Lt(laneI, hn::Set(du, 2u));
    const MU mJ2D = hn::Gt(laneI, hn::Set(du, 1u));
    const MU mK2J1 = hn::Or(hn::Eq(laneI, hn::Set(du, 0u)), hn::Eq(laneI, hn::Set(du, 3u)));
    // Stage k=2 j=1: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0); const MU mm = hn::Xor(mK2J1, hn::Lt(b0, vp)); b0 = hn::IfThenElse(mm, vp, b0); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1); const MU mm = hn::Xor(mK2J1, hn::Lt(b1, vp)); b1 = hn::IfThenElse(mm, vp, b1); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const MU mm = hn::Xor(mK2J1, hn::Lt(b2, vp)); b2 = hn::IfThenElse(mm, vp, b2); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const MU mm = hn::Xor(mK2J1, hn::Lt(b3, vp)); b3 = hn::IfThenElse(mm, vp, b3); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b4); const MU mm = hn::Xor(mK2J1, hn::Lt(b4, vp)); b4 = hn::IfThenElse(mm, vp, b4); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b5); const MU mm = hn::Xor(mK2J1, hn::Lt(b5, vp)); b5 = hn::IfThenElse(mm, vp, b5); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b6); const MU mm = hn::Xor(mK2J1, hn::Lt(b6, vp)); b6 = hn::IfThenElse(mm, vp, b6); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b7); const MU mm = hn::Xor(mK2J1, hn::Lt(b7, vp)); b7 = hn::IfThenElse(mm, vp, b7); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b8); const MU mm = hn::Xor(mK2J1, hn::Lt(b8, vp)); b8 = hn::IfThenElse(mm, vp, b8); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b9); const MU mm = hn::Xor(mK2J1, hn::Lt(b9, vp)); b9 = hn::IfThenElse(mm, vp, b9); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b10); const MU mm = hn::Xor(mK2J1, hn::Lt(b10, vp)); b10 = hn::IfThenElse(mm, vp, b10); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b11); const MU mm = hn::Xor(mK2J1, hn::Lt(b11, vp)); b11 = hn::IfThenElse(mm, vp, b11); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b12); const MU mm = hn::Xor(mK2J1, hn::Lt(b12, vp)); b12 = hn::IfThenElse(mm, vp, b12); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b13); const MU mm = hn::Xor(mK2J1, hn::Lt(b13, vp)); b13 = hn::IfThenElse(mm, vp, b13); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b14); const MU mm = hn::Xor(mK2J1, hn::Lt(b14, vp)); b14 = hn::IfThenElse(mm, vp, b14); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b15); const MU mm = hn::Xor(mK2J1, hn::Lt(b15, vp)); b15 = hn::IfThenElse(mm, vp, b15); }
    // Stage k=4 j=2: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b0); const MU mm = hn::Xor(mJ2A, hn::Lt(b0, vp)); b0 = hn::IfThenElse(mm, vp, b0); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b1); const MU mm = hn::Xor(mJ2D, hn::Lt(b1, vp)); b1 = hn::IfThenElse(mm, vp, b1); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b2); const MU mm = hn::Xor(mJ2A, hn::Lt(b2, vp)); b2 = hn::IfThenElse(mm, vp, b2); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b3); const MU mm = hn::Xor(mJ2D, hn::Lt(b3, vp)); b3 = hn::IfThenElse(mm, vp, b3); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b4); const MU mm = hn::Xor(mJ2A, hn::Lt(b4, vp)); b4 = hn::IfThenElse(mm, vp, b4); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b5); const MU mm = hn::Xor(mJ2D, hn::Lt(b5, vp)); b5 = hn::IfThenElse(mm, vp, b5); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b6); const MU mm = hn::Xor(mJ2A, hn::Lt(b6, vp)); b6 = hn::IfThenElse(mm, vp, b6); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b7); const MU mm = hn::Xor(mJ2D, hn::Lt(b7, vp)); b7 = hn::IfThenElse(mm, vp, b7); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b8); const MU mm = hn::Xor(mJ2A, hn::Lt(b8, vp)); b8 = hn::IfThenElse(mm, vp, b8); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b9); const MU mm = hn::Xor(mJ2D, hn::Lt(b9, vp)); b9 = hn::IfThenElse(mm, vp, b9); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b10); const MU mm = hn::Xor(mJ2A, hn::Lt(b10, vp)); b10 = hn::IfThenElse(mm, vp, b10); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b11); const MU mm = hn::Xor(mJ2D, hn::Lt(b11, vp)); b11 = hn::IfThenElse(mm, vp, b11); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b12); const MU mm = hn::Xor(mJ2A, hn::Lt(b12, vp)); b12 = hn::IfThenElse(mm, vp, b12); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b13); const MU mm = hn::Xor(mJ2D, hn::Lt(b13, vp)); b13 = hn::IfThenElse(mm, vp, b13); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b14); const MU mm = hn::Xor(mJ2A, hn::Lt(b14, vp)); b14 = hn::IfThenElse(mm, vp, b14); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b15); const MU mm = hn::Xor(mJ2D, hn::Lt(b15, vp)); b15 = hn::IfThenElse(mm, vp, b15); }
    // Stage k=4 j=1: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0); const MU mm = hn::Xor(mJ1A, hn::Lt(b0, vp)); b0 = hn::IfThenElse(mm, vp, b0); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1); const MU mm = hn::Xor(mJ1D, hn::Lt(b1, vp)); b1 = hn::IfThenElse(mm, vp, b1); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const MU mm = hn::Xor(mJ1A, hn::Lt(b2, vp)); b2 = hn::IfThenElse(mm, vp, b2); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const MU mm = hn::Xor(mJ1D, hn::Lt(b3, vp)); b3 = hn::IfThenElse(mm, vp, b3); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b4); const MU mm = hn::Xor(mJ1A, hn::Lt(b4, vp)); b4 = hn::IfThenElse(mm, vp, b4); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b5); const MU mm = hn::Xor(mJ1D, hn::Lt(b5, vp)); b5 = hn::IfThenElse(mm, vp, b5); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b6); const MU mm = hn::Xor(mJ1A, hn::Lt(b6, vp)); b6 = hn::IfThenElse(mm, vp, b6); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b7); const MU mm = hn::Xor(mJ1D, hn::Lt(b7, vp)); b7 = hn::IfThenElse(mm, vp, b7); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b8); const MU mm = hn::Xor(mJ1A, hn::Lt(b8, vp)); b8 = hn::IfThenElse(mm, vp, b8); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b9); const MU mm = hn::Xor(mJ1D, hn::Lt(b9, vp)); b9 = hn::IfThenElse(mm, vp, b9); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b10); const MU mm = hn::Xor(mJ1A, hn::Lt(b10, vp)); b10 = hn::IfThenElse(mm, vp, b10); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b11); const MU mm = hn::Xor(mJ1D, hn::Lt(b11, vp)); b11 = hn::IfThenElse(mm, vp, b11); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b12); const MU mm = hn::Xor(mJ1A, hn::Lt(b12, vp)); b12 = hn::IfThenElse(mm, vp, b12); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b13); const MU mm = hn::Xor(mJ1D, hn::Lt(b13, vp)); b13 = hn::IfThenElse(mm, vp, b13); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b14); const MU mm = hn::Xor(mJ1A, hn::Lt(b14, vp)); b14 = hn::IfThenElse(mm, vp, b14); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b15); const MU mm = hn::Xor(mJ1D, hn::Lt(b15, vp)); b15 = hn::IfThenElse(mm, vp, b15); }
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
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b0); const MU mm = hn::Xor(mJ2A, hn::Lt(b0, vp)); b0 = hn::IfThenElse(mm, vp, b0); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b1); const MU mm = hn::Xor(mJ2A, hn::Lt(b1, vp)); b1 = hn::IfThenElse(mm, vp, b1); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b2); const MU mm = hn::Xor(mJ2D, hn::Lt(b2, vp)); b2 = hn::IfThenElse(mm, vp, b2); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b3); const MU mm = hn::Xor(mJ2D, hn::Lt(b3, vp)); b3 = hn::IfThenElse(mm, vp, b3); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b4); const MU mm = hn::Xor(mJ2A, hn::Lt(b4, vp)); b4 = hn::IfThenElse(mm, vp, b4); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b5); const MU mm = hn::Xor(mJ2A, hn::Lt(b5, vp)); b5 = hn::IfThenElse(mm, vp, b5); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b6); const MU mm = hn::Xor(mJ2D, hn::Lt(b6, vp)); b6 = hn::IfThenElse(mm, vp, b6); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b7); const MU mm = hn::Xor(mJ2D, hn::Lt(b7, vp)); b7 = hn::IfThenElse(mm, vp, b7); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b8); const MU mm = hn::Xor(mJ2A, hn::Lt(b8, vp)); b8 = hn::IfThenElse(mm, vp, b8); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b9); const MU mm = hn::Xor(mJ2A, hn::Lt(b9, vp)); b9 = hn::IfThenElse(mm, vp, b9); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b10); const MU mm = hn::Xor(mJ2D, hn::Lt(b10, vp)); b10 = hn::IfThenElse(mm, vp, b10); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b11); const MU mm = hn::Xor(mJ2D, hn::Lt(b11, vp)); b11 = hn::IfThenElse(mm, vp, b11); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b12); const MU mm = hn::Xor(mJ2A, hn::Lt(b12, vp)); b12 = hn::IfThenElse(mm, vp, b12); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b13); const MU mm = hn::Xor(mJ2A, hn::Lt(b13, vp)); b13 = hn::IfThenElse(mm, vp, b13); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b14); const MU mm = hn::Xor(mJ2D, hn::Lt(b14, vp)); b14 = hn::IfThenElse(mm, vp, b14); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b15); const MU mm = hn::Xor(mJ2D, hn::Lt(b15, vp)); b15 = hn::IfThenElse(mm, vp, b15); }
    // Stage k=8 j=1: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0); const MU mm = hn::Xor(mJ1A, hn::Lt(b0, vp)); b0 = hn::IfThenElse(mm, vp, b0); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1); const MU mm = hn::Xor(mJ1A, hn::Lt(b1, vp)); b1 = hn::IfThenElse(mm, vp, b1); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const MU mm = hn::Xor(mJ1D, hn::Lt(b2, vp)); b2 = hn::IfThenElse(mm, vp, b2); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const MU mm = hn::Xor(mJ1D, hn::Lt(b3, vp)); b3 = hn::IfThenElse(mm, vp, b3); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b4); const MU mm = hn::Xor(mJ1A, hn::Lt(b4, vp)); b4 = hn::IfThenElse(mm, vp, b4); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b5); const MU mm = hn::Xor(mJ1A, hn::Lt(b5, vp)); b5 = hn::IfThenElse(mm, vp, b5); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b6); const MU mm = hn::Xor(mJ1D, hn::Lt(b6, vp)); b6 = hn::IfThenElse(mm, vp, b6); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b7); const MU mm = hn::Xor(mJ1D, hn::Lt(b7, vp)); b7 = hn::IfThenElse(mm, vp, b7); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b8); const MU mm = hn::Xor(mJ1A, hn::Lt(b8, vp)); b8 = hn::IfThenElse(mm, vp, b8); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b9); const MU mm = hn::Xor(mJ1A, hn::Lt(b9, vp)); b9 = hn::IfThenElse(mm, vp, b9); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b10); const MU mm = hn::Xor(mJ1D, hn::Lt(b10, vp)); b10 = hn::IfThenElse(mm, vp, b10); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b11); const MU mm = hn::Xor(mJ1D, hn::Lt(b11, vp)); b11 = hn::IfThenElse(mm, vp, b11); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b12); const MU mm = hn::Xor(mJ1A, hn::Lt(b12, vp)); b12 = hn::IfThenElse(mm, vp, b12); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b13); const MU mm = hn::Xor(mJ1A, hn::Lt(b13, vp)); b13 = hn::IfThenElse(mm, vp, b13); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b14); const MU mm = hn::Xor(mJ1D, hn::Lt(b14, vp)); b14 = hn::IfThenElse(mm, vp, b14); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b15); const MU mm = hn::Xor(mJ1D, hn::Lt(b15, vp)); b15 = hn::IfThenElse(mm, vp, b15); }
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
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b0); const MU mm = hn::Xor(mJ2A, hn::Lt(b0, vp)); b0 = hn::IfThenElse(mm, vp, b0); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b1); const MU mm = hn::Xor(mJ2A, hn::Lt(b1, vp)); b1 = hn::IfThenElse(mm, vp, b1); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b2); const MU mm = hn::Xor(mJ2A, hn::Lt(b2, vp)); b2 = hn::IfThenElse(mm, vp, b2); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b3); const MU mm = hn::Xor(mJ2A, hn::Lt(b3, vp)); b3 = hn::IfThenElse(mm, vp, b3); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b4); const MU mm = hn::Xor(mJ2D, hn::Lt(b4, vp)); b4 = hn::IfThenElse(mm, vp, b4); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b5); const MU mm = hn::Xor(mJ2D, hn::Lt(b5, vp)); b5 = hn::IfThenElse(mm, vp, b5); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b6); const MU mm = hn::Xor(mJ2D, hn::Lt(b6, vp)); b6 = hn::IfThenElse(mm, vp, b6); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b7); const MU mm = hn::Xor(mJ2D, hn::Lt(b7, vp)); b7 = hn::IfThenElse(mm, vp, b7); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b8); const MU mm = hn::Xor(mJ2A, hn::Lt(b8, vp)); b8 = hn::IfThenElse(mm, vp, b8); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b9); const MU mm = hn::Xor(mJ2A, hn::Lt(b9, vp)); b9 = hn::IfThenElse(mm, vp, b9); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b10); const MU mm = hn::Xor(mJ2A, hn::Lt(b10, vp)); b10 = hn::IfThenElse(mm, vp, b10); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b11); const MU mm = hn::Xor(mJ2A, hn::Lt(b11, vp)); b11 = hn::IfThenElse(mm, vp, b11); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b12); const MU mm = hn::Xor(mJ2D, hn::Lt(b12, vp)); b12 = hn::IfThenElse(mm, vp, b12); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b13); const MU mm = hn::Xor(mJ2D, hn::Lt(b13, vp)); b13 = hn::IfThenElse(mm, vp, b13); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b14); const MU mm = hn::Xor(mJ2D, hn::Lt(b14, vp)); b14 = hn::IfThenElse(mm, vp, b14); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b15); const MU mm = hn::Xor(mJ2D, hn::Lt(b15, vp)); b15 = hn::IfThenElse(mm, vp, b15); }
    // Stage k=16 j=1: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0); const MU mm = hn::Xor(mJ1A, hn::Lt(b0, vp)); b0 = hn::IfThenElse(mm, vp, b0); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1); const MU mm = hn::Xor(mJ1A, hn::Lt(b1, vp)); b1 = hn::IfThenElse(mm, vp, b1); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const MU mm = hn::Xor(mJ1A, hn::Lt(b2, vp)); b2 = hn::IfThenElse(mm, vp, b2); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const MU mm = hn::Xor(mJ1A, hn::Lt(b3, vp)); b3 = hn::IfThenElse(mm, vp, b3); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b4); const MU mm = hn::Xor(mJ1D, hn::Lt(b4, vp)); b4 = hn::IfThenElse(mm, vp, b4); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b5); const MU mm = hn::Xor(mJ1D, hn::Lt(b5, vp)); b5 = hn::IfThenElse(mm, vp, b5); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b6); const MU mm = hn::Xor(mJ1D, hn::Lt(b6, vp)); b6 = hn::IfThenElse(mm, vp, b6); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b7); const MU mm = hn::Xor(mJ1D, hn::Lt(b7, vp)); b7 = hn::IfThenElse(mm, vp, b7); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b8); const MU mm = hn::Xor(mJ1A, hn::Lt(b8, vp)); b8 = hn::IfThenElse(mm, vp, b8); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b9); const MU mm = hn::Xor(mJ1A, hn::Lt(b9, vp)); b9 = hn::IfThenElse(mm, vp, b9); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b10); const MU mm = hn::Xor(mJ1A, hn::Lt(b10, vp)); b10 = hn::IfThenElse(mm, vp, b10); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b11); const MU mm = hn::Xor(mJ1A, hn::Lt(b11, vp)); b11 = hn::IfThenElse(mm, vp, b11); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b12); const MU mm = hn::Xor(mJ1D, hn::Lt(b12, vp)); b12 = hn::IfThenElse(mm, vp, b12); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b13); const MU mm = hn::Xor(mJ1D, hn::Lt(b13, vp)); b13 = hn::IfThenElse(mm, vp, b13); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b14); const MU mm = hn::Xor(mJ1D, hn::Lt(b14, vp)); b14 = hn::IfThenElse(mm, vp, b14); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b15); const MU mm = hn::Xor(mJ1D, hn::Lt(b15, vp)); b15 = hn::IfThenElse(mm, vp, b15); }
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
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b0); const MU mm = hn::Xor(mJ2A, hn::Lt(b0, vp)); b0 = hn::IfThenElse(mm, vp, b0); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b1); const MU mm = hn::Xor(mJ2A, hn::Lt(b1, vp)); b1 = hn::IfThenElse(mm, vp, b1); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b2); const MU mm = hn::Xor(mJ2A, hn::Lt(b2, vp)); b2 = hn::IfThenElse(mm, vp, b2); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b3); const MU mm = hn::Xor(mJ2A, hn::Lt(b3, vp)); b3 = hn::IfThenElse(mm, vp, b3); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b4); const MU mm = hn::Xor(mJ2A, hn::Lt(b4, vp)); b4 = hn::IfThenElse(mm, vp, b4); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b5); const MU mm = hn::Xor(mJ2A, hn::Lt(b5, vp)); b5 = hn::IfThenElse(mm, vp, b5); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b6); const MU mm = hn::Xor(mJ2A, hn::Lt(b6, vp)); b6 = hn::IfThenElse(mm, vp, b6); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b7); const MU mm = hn::Xor(mJ2A, hn::Lt(b7, vp)); b7 = hn::IfThenElse(mm, vp, b7); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b8); const MU mm = hn::Xor(mJ2D, hn::Lt(b8, vp)); b8 = hn::IfThenElse(mm, vp, b8); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b9); const MU mm = hn::Xor(mJ2D, hn::Lt(b9, vp)); b9 = hn::IfThenElse(mm, vp, b9); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b10); const MU mm = hn::Xor(mJ2D, hn::Lt(b10, vp)); b10 = hn::IfThenElse(mm, vp, b10); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b11); const MU mm = hn::Xor(mJ2D, hn::Lt(b11, vp)); b11 = hn::IfThenElse(mm, vp, b11); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b12); const MU mm = hn::Xor(mJ2D, hn::Lt(b12, vp)); b12 = hn::IfThenElse(mm, vp, b12); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b13); const MU mm = hn::Xor(mJ2D, hn::Lt(b13, vp)); b13 = hn::IfThenElse(mm, vp, b13); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b14); const MU mm = hn::Xor(mJ2D, hn::Lt(b14, vp)); b14 = hn::IfThenElse(mm, vp, b14); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b15); const MU mm = hn::Xor(mJ2D, hn::Lt(b15, vp)); b15 = hn::IfThenElse(mm, vp, b15); }
    // Stage k=32 j=1: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0); const MU mm = hn::Xor(mJ1A, hn::Lt(b0, vp)); b0 = hn::IfThenElse(mm, vp, b0); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1); const MU mm = hn::Xor(mJ1A, hn::Lt(b1, vp)); b1 = hn::IfThenElse(mm, vp, b1); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const MU mm = hn::Xor(mJ1A, hn::Lt(b2, vp)); b2 = hn::IfThenElse(mm, vp, b2); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const MU mm = hn::Xor(mJ1A, hn::Lt(b3, vp)); b3 = hn::IfThenElse(mm, vp, b3); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b4); const MU mm = hn::Xor(mJ1A, hn::Lt(b4, vp)); b4 = hn::IfThenElse(mm, vp, b4); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b5); const MU mm = hn::Xor(mJ1A, hn::Lt(b5, vp)); b5 = hn::IfThenElse(mm, vp, b5); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b6); const MU mm = hn::Xor(mJ1A, hn::Lt(b6, vp)); b6 = hn::IfThenElse(mm, vp, b6); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b7); const MU mm = hn::Xor(mJ1A, hn::Lt(b7, vp)); b7 = hn::IfThenElse(mm, vp, b7); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b8); const MU mm = hn::Xor(mJ1D, hn::Lt(b8, vp)); b8 = hn::IfThenElse(mm, vp, b8); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b9); const MU mm = hn::Xor(mJ1D, hn::Lt(b9, vp)); b9 = hn::IfThenElse(mm, vp, b9); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b10); const MU mm = hn::Xor(mJ1D, hn::Lt(b10, vp)); b10 = hn::IfThenElse(mm, vp, b10); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b11); const MU mm = hn::Xor(mJ1D, hn::Lt(b11, vp)); b11 = hn::IfThenElse(mm, vp, b11); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b12); const MU mm = hn::Xor(mJ1D, hn::Lt(b12, vp)); b12 = hn::IfThenElse(mm, vp, b12); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b13); const MU mm = hn::Xor(mJ1D, hn::Lt(b13, vp)); b13 = hn::IfThenElse(mm, vp, b13); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b14); const MU mm = hn::Xor(mJ1D, hn::Lt(b14, vp)); b14 = hn::IfThenElse(mm, vp, b14); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b15); const MU mm = hn::Xor(mJ1D, hn::Lt(b15, vp)); b15 = hn::IfThenElse(mm, vp, b15); }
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
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b0); const MU mm = hn::Xor(mJ2A, hn::Lt(b0, vp)); b0 = hn::IfThenElse(mm, vp, b0); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b1); const MU mm = hn::Xor(mJ2A, hn::Lt(b1, vp)); b1 = hn::IfThenElse(mm, vp, b1); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b2); const MU mm = hn::Xor(mJ2A, hn::Lt(b2, vp)); b2 = hn::IfThenElse(mm, vp, b2); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b3); const MU mm = hn::Xor(mJ2A, hn::Lt(b3, vp)); b3 = hn::IfThenElse(mm, vp, b3); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b4); const MU mm = hn::Xor(mJ2A, hn::Lt(b4, vp)); b4 = hn::IfThenElse(mm, vp, b4); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b5); const MU mm = hn::Xor(mJ2A, hn::Lt(b5, vp)); b5 = hn::IfThenElse(mm, vp, b5); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b6); const MU mm = hn::Xor(mJ2A, hn::Lt(b6, vp)); b6 = hn::IfThenElse(mm, vp, b6); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b7); const MU mm = hn::Xor(mJ2A, hn::Lt(b7, vp)); b7 = hn::IfThenElse(mm, vp, b7); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b8); const MU mm = hn::Xor(mJ2A, hn::Lt(b8, vp)); b8 = hn::IfThenElse(mm, vp, b8); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b9); const MU mm = hn::Xor(mJ2A, hn::Lt(b9, vp)); b9 = hn::IfThenElse(mm, vp, b9); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b10); const MU mm = hn::Xor(mJ2A, hn::Lt(b10, vp)); b10 = hn::IfThenElse(mm, vp, b10); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b11); const MU mm = hn::Xor(mJ2A, hn::Lt(b11, vp)); b11 = hn::IfThenElse(mm, vp, b11); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b12); const MU mm = hn::Xor(mJ2A, hn::Lt(b12, vp)); b12 = hn::IfThenElse(mm, vp, b12); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b13); const MU mm = hn::Xor(mJ2A, hn::Lt(b13, vp)); b13 = hn::IfThenElse(mm, vp, b13); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b14); const MU mm = hn::Xor(mJ2A, hn::Lt(b14, vp)); b14 = hn::IfThenElse(mm, vp, b14); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b15); const MU mm = hn::Xor(mJ2A, hn::Lt(b15, vp)); b15 = hn::IfThenElse(mm, vp, b15); }
    // Stage k=64 j=1: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0); const MU mm = hn::Xor(mJ1A, hn::Lt(b0, vp)); b0 = hn::IfThenElse(mm, vp, b0); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1); const MU mm = hn::Xor(mJ1A, hn::Lt(b1, vp)); b1 = hn::IfThenElse(mm, vp, b1); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const MU mm = hn::Xor(mJ1A, hn::Lt(b2, vp)); b2 = hn::IfThenElse(mm, vp, b2); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const MU mm = hn::Xor(mJ1A, hn::Lt(b3, vp)); b3 = hn::IfThenElse(mm, vp, b3); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b4); const MU mm = hn::Xor(mJ1A, hn::Lt(b4, vp)); b4 = hn::IfThenElse(mm, vp, b4); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b5); const MU mm = hn::Xor(mJ1A, hn::Lt(b5, vp)); b5 = hn::IfThenElse(mm, vp, b5); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b6); const MU mm = hn::Xor(mJ1A, hn::Lt(b6, vp)); b6 = hn::IfThenElse(mm, vp, b6); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b7); const MU mm = hn::Xor(mJ1A, hn::Lt(b7, vp)); b7 = hn::IfThenElse(mm, vp, b7); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b8); const MU mm = hn::Xor(mJ1A, hn::Lt(b8, vp)); b8 = hn::IfThenElse(mm, vp, b8); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b9); const MU mm = hn::Xor(mJ1A, hn::Lt(b9, vp)); b9 = hn::IfThenElse(mm, vp, b9); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b10); const MU mm = hn::Xor(mJ1A, hn::Lt(b10, vp)); b10 = hn::IfThenElse(mm, vp, b10); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b11); const MU mm = hn::Xor(mJ1A, hn::Lt(b11, vp)); b11 = hn::IfThenElse(mm, vp, b11); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b12); const MU mm = hn::Xor(mJ1A, hn::Lt(b12, vp)); b12 = hn::IfThenElse(mm, vp, b12); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b13); const MU mm = hn::Xor(mJ1A, hn::Lt(b13, vp)); b13 = hn::IfThenElse(mm, vp, b13); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b14); const MU mm = hn::Xor(mJ1A, hn::Lt(b14, vp)); b14 = hn::IfThenElse(mm, vp, b14); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b15); const MU mm = hn::Xor(mJ1A, hn::Lt(b15, vp)); b15 = hn::IfThenElse(mm, vp, b15); }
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

    // E3a. Exact-order fixup: the network sorted by (bucket, slot); inside a maximal run
    // of equal buckets the true costs may still differ (they can only differ inside a
    // bucket). Insertion-sort each run by the raw cost bits (a never-negative float
    // compares like its bits); the insertion is stable, so exactly equal costs keep the
    // ascending slot order.
    {
        int p = 0;
        while(p < written)
        {
            int q = p + 1;
            while(q < written && (keyBuf[q] >> 6) == (keyBuf[p] >> 6))
            {
                q++;
            }
            if(q - p > 1)
            {
                for(int i = p + 1; i < q; i++)
                {
                    const uint32_t key = keyBuf[i];
                    const uint32_t c = costBuf[key & 63u];
                    int j = i - 1;
                    while(j >= p && costBuf[keyBuf[j] & 63u] > c)
                    {
                        keyBuf[j + 1] = keyBuf[j];
                        j--;
                    }
                    keyBuf[j + 1] = key;
                }
            }
            p = q;
        }
    }

    // E3b. The walk in ascending cost order: keyBuf[p] & 63 is the slot of the p-th
    // cheapest survivor. The first candidate per next state (the inherited hash table)
    // is kept until maxNoPaths survivors are found - the set the base's hash logic
    // produces (cheapest per state, the lowest slot on exact ties).
    int n = 0;
    for(int p = 0; p < written; p++)
    {
        const uint32_t i = keyBuf[p] & 63u;
        const uint32_t state = stateBuf[i];
        if(stateHashTable[state] >= 0)
        {
            // A cheaper candidate with the same next state was already kept.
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
// V8 Viberti step (SDMTrellisBlock_V2_SPEC.md): the V5 kernel without the same-bucket
// fixup. E1 packs each survivor's cost bits and its slot into one uint32 (the six stolen
// mantissa bits carry the slot), E2 sorts the 16 packed uint32 vectors with the bitonic
// network (21 stages, 672 compare-exchanges), and one walk in ascending (bucket, slot)
// order keeps the first candidate per state until maxNoPaths survivors are found. V5's
// fixup re-sorted every equal-bucket run with a branchy 64-iteration scan; rdtsc
// measurements showed the scan is pure overhead on real signals (bucket runs of length
// > 1 are rare), so V8 drops it and lets the keys keep their ascending slot order
// inside a bucket run - a tie handling the spec allows. The rest of the kernel is the
// V5 kernel unchanged.
bool sdmTrellisVibertiStep_V8_Impl(SDMTrellisStates_Float *src, SDMTrellisStates_Float *dest,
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
    const VU laneI = hn::Iota(du, 0u);
    // The lane masks the minimum lands in, per stage shape (see above).
    const MU mJ1A = hn::Eq(hn::And(laneI, hn::Set(du, 1u)), hn::Set(du, 0u));
    const MU mJ1D = hn::Eq(hn::And(laneI, hn::Set(du, 1u)), hn::Set(du, 1u));
    const MU mJ2A = hn::Lt(laneI, hn::Set(du, 2u));
    const MU mJ2D = hn::Gt(laneI, hn::Set(du, 1u));
    const MU mK2J1 = hn::Or(hn::Eq(laneI, hn::Set(du, 0u)), hn::Eq(laneI, hn::Set(du, 3u)));
    // Stage k=2 j=1: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0); const MU mm = hn::Xor(mK2J1, hn::Lt(b0, vp)); b0 = hn::IfThenElse(mm, vp, b0); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1); const MU mm = hn::Xor(mK2J1, hn::Lt(b1, vp)); b1 = hn::IfThenElse(mm, vp, b1); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const MU mm = hn::Xor(mK2J1, hn::Lt(b2, vp)); b2 = hn::IfThenElse(mm, vp, b2); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const MU mm = hn::Xor(mK2J1, hn::Lt(b3, vp)); b3 = hn::IfThenElse(mm, vp, b3); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b4); const MU mm = hn::Xor(mK2J1, hn::Lt(b4, vp)); b4 = hn::IfThenElse(mm, vp, b4); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b5); const MU mm = hn::Xor(mK2J1, hn::Lt(b5, vp)); b5 = hn::IfThenElse(mm, vp, b5); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b6); const MU mm = hn::Xor(mK2J1, hn::Lt(b6, vp)); b6 = hn::IfThenElse(mm, vp, b6); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b7); const MU mm = hn::Xor(mK2J1, hn::Lt(b7, vp)); b7 = hn::IfThenElse(mm, vp, b7); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b8); const MU mm = hn::Xor(mK2J1, hn::Lt(b8, vp)); b8 = hn::IfThenElse(mm, vp, b8); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b9); const MU mm = hn::Xor(mK2J1, hn::Lt(b9, vp)); b9 = hn::IfThenElse(mm, vp, b9); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b10); const MU mm = hn::Xor(mK2J1, hn::Lt(b10, vp)); b10 = hn::IfThenElse(mm, vp, b10); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b11); const MU mm = hn::Xor(mK2J1, hn::Lt(b11, vp)); b11 = hn::IfThenElse(mm, vp, b11); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b12); const MU mm = hn::Xor(mK2J1, hn::Lt(b12, vp)); b12 = hn::IfThenElse(mm, vp, b12); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b13); const MU mm = hn::Xor(mK2J1, hn::Lt(b13, vp)); b13 = hn::IfThenElse(mm, vp, b13); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b14); const MU mm = hn::Xor(mK2J1, hn::Lt(b14, vp)); b14 = hn::IfThenElse(mm, vp, b14); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b15); const MU mm = hn::Xor(mK2J1, hn::Lt(b15, vp)); b15 = hn::IfThenElse(mm, vp, b15); }
    // Stage k=4 j=2: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b0); const MU mm = hn::Xor(mJ2A, hn::Lt(b0, vp)); b0 = hn::IfThenElse(mm, vp, b0); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b1); const MU mm = hn::Xor(mJ2D, hn::Lt(b1, vp)); b1 = hn::IfThenElse(mm, vp, b1); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b2); const MU mm = hn::Xor(mJ2A, hn::Lt(b2, vp)); b2 = hn::IfThenElse(mm, vp, b2); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b3); const MU mm = hn::Xor(mJ2D, hn::Lt(b3, vp)); b3 = hn::IfThenElse(mm, vp, b3); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b4); const MU mm = hn::Xor(mJ2A, hn::Lt(b4, vp)); b4 = hn::IfThenElse(mm, vp, b4); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b5); const MU mm = hn::Xor(mJ2D, hn::Lt(b5, vp)); b5 = hn::IfThenElse(mm, vp, b5); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b6); const MU mm = hn::Xor(mJ2A, hn::Lt(b6, vp)); b6 = hn::IfThenElse(mm, vp, b6); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b7); const MU mm = hn::Xor(mJ2D, hn::Lt(b7, vp)); b7 = hn::IfThenElse(mm, vp, b7); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b8); const MU mm = hn::Xor(mJ2A, hn::Lt(b8, vp)); b8 = hn::IfThenElse(mm, vp, b8); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b9); const MU mm = hn::Xor(mJ2D, hn::Lt(b9, vp)); b9 = hn::IfThenElse(mm, vp, b9); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b10); const MU mm = hn::Xor(mJ2A, hn::Lt(b10, vp)); b10 = hn::IfThenElse(mm, vp, b10); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b11); const MU mm = hn::Xor(mJ2D, hn::Lt(b11, vp)); b11 = hn::IfThenElse(mm, vp, b11); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b12); const MU mm = hn::Xor(mJ2A, hn::Lt(b12, vp)); b12 = hn::IfThenElse(mm, vp, b12); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b13); const MU mm = hn::Xor(mJ2D, hn::Lt(b13, vp)); b13 = hn::IfThenElse(mm, vp, b13); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b14); const MU mm = hn::Xor(mJ2A, hn::Lt(b14, vp)); b14 = hn::IfThenElse(mm, vp, b14); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b15); const MU mm = hn::Xor(mJ2D, hn::Lt(b15, vp)); b15 = hn::IfThenElse(mm, vp, b15); }
    // Stage k=4 j=1: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0); const MU mm = hn::Xor(mJ1A, hn::Lt(b0, vp)); b0 = hn::IfThenElse(mm, vp, b0); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1); const MU mm = hn::Xor(mJ1D, hn::Lt(b1, vp)); b1 = hn::IfThenElse(mm, vp, b1); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const MU mm = hn::Xor(mJ1A, hn::Lt(b2, vp)); b2 = hn::IfThenElse(mm, vp, b2); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const MU mm = hn::Xor(mJ1D, hn::Lt(b3, vp)); b3 = hn::IfThenElse(mm, vp, b3); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b4); const MU mm = hn::Xor(mJ1A, hn::Lt(b4, vp)); b4 = hn::IfThenElse(mm, vp, b4); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b5); const MU mm = hn::Xor(mJ1D, hn::Lt(b5, vp)); b5 = hn::IfThenElse(mm, vp, b5); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b6); const MU mm = hn::Xor(mJ1A, hn::Lt(b6, vp)); b6 = hn::IfThenElse(mm, vp, b6); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b7); const MU mm = hn::Xor(mJ1D, hn::Lt(b7, vp)); b7 = hn::IfThenElse(mm, vp, b7); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b8); const MU mm = hn::Xor(mJ1A, hn::Lt(b8, vp)); b8 = hn::IfThenElse(mm, vp, b8); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b9); const MU mm = hn::Xor(mJ1D, hn::Lt(b9, vp)); b9 = hn::IfThenElse(mm, vp, b9); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b10); const MU mm = hn::Xor(mJ1A, hn::Lt(b10, vp)); b10 = hn::IfThenElse(mm, vp, b10); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b11); const MU mm = hn::Xor(mJ1D, hn::Lt(b11, vp)); b11 = hn::IfThenElse(mm, vp, b11); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b12); const MU mm = hn::Xor(mJ1A, hn::Lt(b12, vp)); b12 = hn::IfThenElse(mm, vp, b12); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b13); const MU mm = hn::Xor(mJ1D, hn::Lt(b13, vp)); b13 = hn::IfThenElse(mm, vp, b13); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b14); const MU mm = hn::Xor(mJ1A, hn::Lt(b14, vp)); b14 = hn::IfThenElse(mm, vp, b14); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b15); const MU mm = hn::Xor(mJ1D, hn::Lt(b15, vp)); b15 = hn::IfThenElse(mm, vp, b15); }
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
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b0); const MU mm = hn::Xor(mJ2A, hn::Lt(b0, vp)); b0 = hn::IfThenElse(mm, vp, b0); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b1); const MU mm = hn::Xor(mJ2A, hn::Lt(b1, vp)); b1 = hn::IfThenElse(mm, vp, b1); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b2); const MU mm = hn::Xor(mJ2D, hn::Lt(b2, vp)); b2 = hn::IfThenElse(mm, vp, b2); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b3); const MU mm = hn::Xor(mJ2D, hn::Lt(b3, vp)); b3 = hn::IfThenElse(mm, vp, b3); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b4); const MU mm = hn::Xor(mJ2A, hn::Lt(b4, vp)); b4 = hn::IfThenElse(mm, vp, b4); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b5); const MU mm = hn::Xor(mJ2A, hn::Lt(b5, vp)); b5 = hn::IfThenElse(mm, vp, b5); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b6); const MU mm = hn::Xor(mJ2D, hn::Lt(b6, vp)); b6 = hn::IfThenElse(mm, vp, b6); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b7); const MU mm = hn::Xor(mJ2D, hn::Lt(b7, vp)); b7 = hn::IfThenElse(mm, vp, b7); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b8); const MU mm = hn::Xor(mJ2A, hn::Lt(b8, vp)); b8 = hn::IfThenElse(mm, vp, b8); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b9); const MU mm = hn::Xor(mJ2A, hn::Lt(b9, vp)); b9 = hn::IfThenElse(mm, vp, b9); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b10); const MU mm = hn::Xor(mJ2D, hn::Lt(b10, vp)); b10 = hn::IfThenElse(mm, vp, b10); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b11); const MU mm = hn::Xor(mJ2D, hn::Lt(b11, vp)); b11 = hn::IfThenElse(mm, vp, b11); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b12); const MU mm = hn::Xor(mJ2A, hn::Lt(b12, vp)); b12 = hn::IfThenElse(mm, vp, b12); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b13); const MU mm = hn::Xor(mJ2A, hn::Lt(b13, vp)); b13 = hn::IfThenElse(mm, vp, b13); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b14); const MU mm = hn::Xor(mJ2D, hn::Lt(b14, vp)); b14 = hn::IfThenElse(mm, vp, b14); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b15); const MU mm = hn::Xor(mJ2D, hn::Lt(b15, vp)); b15 = hn::IfThenElse(mm, vp, b15); }
    // Stage k=8 j=1: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0); const MU mm = hn::Xor(mJ1A, hn::Lt(b0, vp)); b0 = hn::IfThenElse(mm, vp, b0); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1); const MU mm = hn::Xor(mJ1A, hn::Lt(b1, vp)); b1 = hn::IfThenElse(mm, vp, b1); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const MU mm = hn::Xor(mJ1D, hn::Lt(b2, vp)); b2 = hn::IfThenElse(mm, vp, b2); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const MU mm = hn::Xor(mJ1D, hn::Lt(b3, vp)); b3 = hn::IfThenElse(mm, vp, b3); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b4); const MU mm = hn::Xor(mJ1A, hn::Lt(b4, vp)); b4 = hn::IfThenElse(mm, vp, b4); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b5); const MU mm = hn::Xor(mJ1A, hn::Lt(b5, vp)); b5 = hn::IfThenElse(mm, vp, b5); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b6); const MU mm = hn::Xor(mJ1D, hn::Lt(b6, vp)); b6 = hn::IfThenElse(mm, vp, b6); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b7); const MU mm = hn::Xor(mJ1D, hn::Lt(b7, vp)); b7 = hn::IfThenElse(mm, vp, b7); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b8); const MU mm = hn::Xor(mJ1A, hn::Lt(b8, vp)); b8 = hn::IfThenElse(mm, vp, b8); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b9); const MU mm = hn::Xor(mJ1A, hn::Lt(b9, vp)); b9 = hn::IfThenElse(mm, vp, b9); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b10); const MU mm = hn::Xor(mJ1D, hn::Lt(b10, vp)); b10 = hn::IfThenElse(mm, vp, b10); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b11); const MU mm = hn::Xor(mJ1D, hn::Lt(b11, vp)); b11 = hn::IfThenElse(mm, vp, b11); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b12); const MU mm = hn::Xor(mJ1A, hn::Lt(b12, vp)); b12 = hn::IfThenElse(mm, vp, b12); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b13); const MU mm = hn::Xor(mJ1A, hn::Lt(b13, vp)); b13 = hn::IfThenElse(mm, vp, b13); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b14); const MU mm = hn::Xor(mJ1D, hn::Lt(b14, vp)); b14 = hn::IfThenElse(mm, vp, b14); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b15); const MU mm = hn::Xor(mJ1D, hn::Lt(b15, vp)); b15 = hn::IfThenElse(mm, vp, b15); }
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
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b0); const MU mm = hn::Xor(mJ2A, hn::Lt(b0, vp)); b0 = hn::IfThenElse(mm, vp, b0); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b1); const MU mm = hn::Xor(mJ2A, hn::Lt(b1, vp)); b1 = hn::IfThenElse(mm, vp, b1); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b2); const MU mm = hn::Xor(mJ2A, hn::Lt(b2, vp)); b2 = hn::IfThenElse(mm, vp, b2); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b3); const MU mm = hn::Xor(mJ2A, hn::Lt(b3, vp)); b3 = hn::IfThenElse(mm, vp, b3); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b4); const MU mm = hn::Xor(mJ2D, hn::Lt(b4, vp)); b4 = hn::IfThenElse(mm, vp, b4); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b5); const MU mm = hn::Xor(mJ2D, hn::Lt(b5, vp)); b5 = hn::IfThenElse(mm, vp, b5); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b6); const MU mm = hn::Xor(mJ2D, hn::Lt(b6, vp)); b6 = hn::IfThenElse(mm, vp, b6); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b7); const MU mm = hn::Xor(mJ2D, hn::Lt(b7, vp)); b7 = hn::IfThenElse(mm, vp, b7); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b8); const MU mm = hn::Xor(mJ2A, hn::Lt(b8, vp)); b8 = hn::IfThenElse(mm, vp, b8); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b9); const MU mm = hn::Xor(mJ2A, hn::Lt(b9, vp)); b9 = hn::IfThenElse(mm, vp, b9); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b10); const MU mm = hn::Xor(mJ2A, hn::Lt(b10, vp)); b10 = hn::IfThenElse(mm, vp, b10); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b11); const MU mm = hn::Xor(mJ2A, hn::Lt(b11, vp)); b11 = hn::IfThenElse(mm, vp, b11); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b12); const MU mm = hn::Xor(mJ2D, hn::Lt(b12, vp)); b12 = hn::IfThenElse(mm, vp, b12); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b13); const MU mm = hn::Xor(mJ2D, hn::Lt(b13, vp)); b13 = hn::IfThenElse(mm, vp, b13); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b14); const MU mm = hn::Xor(mJ2D, hn::Lt(b14, vp)); b14 = hn::IfThenElse(mm, vp, b14); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b15); const MU mm = hn::Xor(mJ2D, hn::Lt(b15, vp)); b15 = hn::IfThenElse(mm, vp, b15); }
    // Stage k=16 j=1: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0); const MU mm = hn::Xor(mJ1A, hn::Lt(b0, vp)); b0 = hn::IfThenElse(mm, vp, b0); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1); const MU mm = hn::Xor(mJ1A, hn::Lt(b1, vp)); b1 = hn::IfThenElse(mm, vp, b1); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const MU mm = hn::Xor(mJ1A, hn::Lt(b2, vp)); b2 = hn::IfThenElse(mm, vp, b2); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const MU mm = hn::Xor(mJ1A, hn::Lt(b3, vp)); b3 = hn::IfThenElse(mm, vp, b3); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b4); const MU mm = hn::Xor(mJ1D, hn::Lt(b4, vp)); b4 = hn::IfThenElse(mm, vp, b4); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b5); const MU mm = hn::Xor(mJ1D, hn::Lt(b5, vp)); b5 = hn::IfThenElse(mm, vp, b5); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b6); const MU mm = hn::Xor(mJ1D, hn::Lt(b6, vp)); b6 = hn::IfThenElse(mm, vp, b6); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b7); const MU mm = hn::Xor(mJ1D, hn::Lt(b7, vp)); b7 = hn::IfThenElse(mm, vp, b7); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b8); const MU mm = hn::Xor(mJ1A, hn::Lt(b8, vp)); b8 = hn::IfThenElse(mm, vp, b8); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b9); const MU mm = hn::Xor(mJ1A, hn::Lt(b9, vp)); b9 = hn::IfThenElse(mm, vp, b9); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b10); const MU mm = hn::Xor(mJ1A, hn::Lt(b10, vp)); b10 = hn::IfThenElse(mm, vp, b10); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b11); const MU mm = hn::Xor(mJ1A, hn::Lt(b11, vp)); b11 = hn::IfThenElse(mm, vp, b11); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b12); const MU mm = hn::Xor(mJ1D, hn::Lt(b12, vp)); b12 = hn::IfThenElse(mm, vp, b12); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b13); const MU mm = hn::Xor(mJ1D, hn::Lt(b13, vp)); b13 = hn::IfThenElse(mm, vp, b13); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b14); const MU mm = hn::Xor(mJ1D, hn::Lt(b14, vp)); b14 = hn::IfThenElse(mm, vp, b14); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b15); const MU mm = hn::Xor(mJ1D, hn::Lt(b15, vp)); b15 = hn::IfThenElse(mm, vp, b15); }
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
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b0); const MU mm = hn::Xor(mJ2A, hn::Lt(b0, vp)); b0 = hn::IfThenElse(mm, vp, b0); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b1); const MU mm = hn::Xor(mJ2A, hn::Lt(b1, vp)); b1 = hn::IfThenElse(mm, vp, b1); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b2); const MU mm = hn::Xor(mJ2A, hn::Lt(b2, vp)); b2 = hn::IfThenElse(mm, vp, b2); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b3); const MU mm = hn::Xor(mJ2A, hn::Lt(b3, vp)); b3 = hn::IfThenElse(mm, vp, b3); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b4); const MU mm = hn::Xor(mJ2A, hn::Lt(b4, vp)); b4 = hn::IfThenElse(mm, vp, b4); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b5); const MU mm = hn::Xor(mJ2A, hn::Lt(b5, vp)); b5 = hn::IfThenElse(mm, vp, b5); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b6); const MU mm = hn::Xor(mJ2A, hn::Lt(b6, vp)); b6 = hn::IfThenElse(mm, vp, b6); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b7); const MU mm = hn::Xor(mJ2A, hn::Lt(b7, vp)); b7 = hn::IfThenElse(mm, vp, b7); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b8); const MU mm = hn::Xor(mJ2D, hn::Lt(b8, vp)); b8 = hn::IfThenElse(mm, vp, b8); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b9); const MU mm = hn::Xor(mJ2D, hn::Lt(b9, vp)); b9 = hn::IfThenElse(mm, vp, b9); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b10); const MU mm = hn::Xor(mJ2D, hn::Lt(b10, vp)); b10 = hn::IfThenElse(mm, vp, b10); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b11); const MU mm = hn::Xor(mJ2D, hn::Lt(b11, vp)); b11 = hn::IfThenElse(mm, vp, b11); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b12); const MU mm = hn::Xor(mJ2D, hn::Lt(b12, vp)); b12 = hn::IfThenElse(mm, vp, b12); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b13); const MU mm = hn::Xor(mJ2D, hn::Lt(b13, vp)); b13 = hn::IfThenElse(mm, vp, b13); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b14); const MU mm = hn::Xor(mJ2D, hn::Lt(b14, vp)); b14 = hn::IfThenElse(mm, vp, b14); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b15); const MU mm = hn::Xor(mJ2D, hn::Lt(b15, vp)); b15 = hn::IfThenElse(mm, vp, b15); }
    // Stage k=32 j=1: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0); const MU mm = hn::Xor(mJ1A, hn::Lt(b0, vp)); b0 = hn::IfThenElse(mm, vp, b0); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1); const MU mm = hn::Xor(mJ1A, hn::Lt(b1, vp)); b1 = hn::IfThenElse(mm, vp, b1); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const MU mm = hn::Xor(mJ1A, hn::Lt(b2, vp)); b2 = hn::IfThenElse(mm, vp, b2); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const MU mm = hn::Xor(mJ1A, hn::Lt(b3, vp)); b3 = hn::IfThenElse(mm, vp, b3); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b4); const MU mm = hn::Xor(mJ1A, hn::Lt(b4, vp)); b4 = hn::IfThenElse(mm, vp, b4); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b5); const MU mm = hn::Xor(mJ1A, hn::Lt(b5, vp)); b5 = hn::IfThenElse(mm, vp, b5); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b6); const MU mm = hn::Xor(mJ1A, hn::Lt(b6, vp)); b6 = hn::IfThenElse(mm, vp, b6); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b7); const MU mm = hn::Xor(mJ1A, hn::Lt(b7, vp)); b7 = hn::IfThenElse(mm, vp, b7); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b8); const MU mm = hn::Xor(mJ1D, hn::Lt(b8, vp)); b8 = hn::IfThenElse(mm, vp, b8); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b9); const MU mm = hn::Xor(mJ1D, hn::Lt(b9, vp)); b9 = hn::IfThenElse(mm, vp, b9); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b10); const MU mm = hn::Xor(mJ1D, hn::Lt(b10, vp)); b10 = hn::IfThenElse(mm, vp, b10); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b11); const MU mm = hn::Xor(mJ1D, hn::Lt(b11, vp)); b11 = hn::IfThenElse(mm, vp, b11); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b12); const MU mm = hn::Xor(mJ1D, hn::Lt(b12, vp)); b12 = hn::IfThenElse(mm, vp, b12); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b13); const MU mm = hn::Xor(mJ1D, hn::Lt(b13, vp)); b13 = hn::IfThenElse(mm, vp, b13); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b14); const MU mm = hn::Xor(mJ1D, hn::Lt(b14, vp)); b14 = hn::IfThenElse(mm, vp, b14); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b15); const MU mm = hn::Xor(mJ1D, hn::Lt(b15, vp)); b15 = hn::IfThenElse(mm, vp, b15); }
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
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b0); const MU mm = hn::Xor(mJ2A, hn::Lt(b0, vp)); b0 = hn::IfThenElse(mm, vp, b0); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b1); const MU mm = hn::Xor(mJ2A, hn::Lt(b1, vp)); b1 = hn::IfThenElse(mm, vp, b1); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b2); const MU mm = hn::Xor(mJ2A, hn::Lt(b2, vp)); b2 = hn::IfThenElse(mm, vp, b2); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b3); const MU mm = hn::Xor(mJ2A, hn::Lt(b3, vp)); b3 = hn::IfThenElse(mm, vp, b3); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b4); const MU mm = hn::Xor(mJ2A, hn::Lt(b4, vp)); b4 = hn::IfThenElse(mm, vp, b4); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b5); const MU mm = hn::Xor(mJ2A, hn::Lt(b5, vp)); b5 = hn::IfThenElse(mm, vp, b5); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b6); const MU mm = hn::Xor(mJ2A, hn::Lt(b6, vp)); b6 = hn::IfThenElse(mm, vp, b6); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b7); const MU mm = hn::Xor(mJ2A, hn::Lt(b7, vp)); b7 = hn::IfThenElse(mm, vp, b7); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b8); const MU mm = hn::Xor(mJ2A, hn::Lt(b8, vp)); b8 = hn::IfThenElse(mm, vp, b8); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b9); const MU mm = hn::Xor(mJ2A, hn::Lt(b9, vp)); b9 = hn::IfThenElse(mm, vp, b9); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b10); const MU mm = hn::Xor(mJ2A, hn::Lt(b10, vp)); b10 = hn::IfThenElse(mm, vp, b10); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b11); const MU mm = hn::Xor(mJ2A, hn::Lt(b11, vp)); b11 = hn::IfThenElse(mm, vp, b11); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b12); const MU mm = hn::Xor(mJ2A, hn::Lt(b12, vp)); b12 = hn::IfThenElse(mm, vp, b12); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b13); const MU mm = hn::Xor(mJ2A, hn::Lt(b13, vp)); b13 = hn::IfThenElse(mm, vp, b13); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b14); const MU mm = hn::Xor(mJ2A, hn::Lt(b14, vp)); b14 = hn::IfThenElse(mm, vp, b14); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b15); const MU mm = hn::Xor(mJ2A, hn::Lt(b15, vp)); b15 = hn::IfThenElse(mm, vp, b15); }
    // Stage k=64 j=1: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0); const MU mm = hn::Xor(mJ1A, hn::Lt(b0, vp)); b0 = hn::IfThenElse(mm, vp, b0); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1); const MU mm = hn::Xor(mJ1A, hn::Lt(b1, vp)); b1 = hn::IfThenElse(mm, vp, b1); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const MU mm = hn::Xor(mJ1A, hn::Lt(b2, vp)); b2 = hn::IfThenElse(mm, vp, b2); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const MU mm = hn::Xor(mJ1A, hn::Lt(b3, vp)); b3 = hn::IfThenElse(mm, vp, b3); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b4); const MU mm = hn::Xor(mJ1A, hn::Lt(b4, vp)); b4 = hn::IfThenElse(mm, vp, b4); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b5); const MU mm = hn::Xor(mJ1A, hn::Lt(b5, vp)); b5 = hn::IfThenElse(mm, vp, b5); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b6); const MU mm = hn::Xor(mJ1A, hn::Lt(b6, vp)); b6 = hn::IfThenElse(mm, vp, b6); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b7); const MU mm = hn::Xor(mJ1A, hn::Lt(b7, vp)); b7 = hn::IfThenElse(mm, vp, b7); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b8); const MU mm = hn::Xor(mJ1A, hn::Lt(b8, vp)); b8 = hn::IfThenElse(mm, vp, b8); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b9); const MU mm = hn::Xor(mJ1A, hn::Lt(b9, vp)); b9 = hn::IfThenElse(mm, vp, b9); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b10); const MU mm = hn::Xor(mJ1A, hn::Lt(b10, vp)); b10 = hn::IfThenElse(mm, vp, b10); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b11); const MU mm = hn::Xor(mJ1A, hn::Lt(b11, vp)); b11 = hn::IfThenElse(mm, vp, b11); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b12); const MU mm = hn::Xor(mJ1A, hn::Lt(b12, vp)); b12 = hn::IfThenElse(mm, vp, b12); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b13); const MU mm = hn::Xor(mJ1A, hn::Lt(b13, vp)); b13 = hn::IfThenElse(mm, vp, b13); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b14); const MU mm = hn::Xor(mJ1A, hn::Lt(b14, vp)); b14 = hn::IfThenElse(mm, vp, b14); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b15); const MU mm = hn::Xor(mJ1A, hn::Lt(b15, vp)); b15 = hn::IfThenElse(mm, vp, b15); }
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
    // state (the inherited hash table)
    // is kept until maxNoPaths survivors are found - the set the base's hash logic
    // produces (cheapest per state, the lowest slot on exact ties).
    int n = 0;
    for(int p = 0; p < written; p++)
    {
        const uint32_t i = keyBuf[p] & 63u;
        const uint32_t state = stateBuf[i];
        if(stateHashTable[state] >= 0)
        {
            // A cheaper candidate with the same next state was already kept.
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
// V10 Viberti step (SDMTrellisBlock_V2_SPEC.md): the V8 kernel with the hash reset
// (B2) removed and the hash table generation-tagged. V8 reset the table for every
// next state the step can reach with ~2 * noCandidates random scalar stores before
// the walk marked the kept states. V10 encodes each mark as (gen << 6) | slot, gen
// being the step's generation, so a mark belongs to this step when its high bits
// equal gen and marks from earlier steps are stale without a reset: B2 disappears.
// The caller keeps gen, zeroes the table when gen wraps (never on realistic runs),
// and the walk gains one compare and one shift-or per kept candidate. The rest of
// the kernel is the V8 kernel unchanged.
bool sdmTrellisVibertiStep_V10_Impl(SDMTrellisStates_Float *src, SDMTrellisStates_Float *dest,
    const SDMTrellisBlockFilter_Float *filter, float x, int noCandidates, int maxNoPaths,
    uint32_t pathMask, uint32_t trellisMask, uint32_t latencyMask, int *stateHashTable, int gen,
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
    const VU laneI = hn::Iota(du, 0u);
    // The lane masks the minimum lands in, per stage shape (see above).
    const MU mJ1A = hn::Eq(hn::And(laneI, hn::Set(du, 1u)), hn::Set(du, 0u));
    const MU mJ1D = hn::Eq(hn::And(laneI, hn::Set(du, 1u)), hn::Set(du, 1u));
    const MU mJ2A = hn::Lt(laneI, hn::Set(du, 2u));
    const MU mJ2D = hn::Gt(laneI, hn::Set(du, 1u));
    const MU mK2J1 = hn::Or(hn::Eq(laneI, hn::Set(du, 0u)), hn::Eq(laneI, hn::Set(du, 3u)));
    // Stage k=2 j=1: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0); const MU mm = hn::Xor(mK2J1, hn::Lt(b0, vp)); b0 = hn::IfThenElse(mm, vp, b0); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1); const MU mm = hn::Xor(mK2J1, hn::Lt(b1, vp)); b1 = hn::IfThenElse(mm, vp, b1); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const MU mm = hn::Xor(mK2J1, hn::Lt(b2, vp)); b2 = hn::IfThenElse(mm, vp, b2); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const MU mm = hn::Xor(mK2J1, hn::Lt(b3, vp)); b3 = hn::IfThenElse(mm, vp, b3); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b4); const MU mm = hn::Xor(mK2J1, hn::Lt(b4, vp)); b4 = hn::IfThenElse(mm, vp, b4); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b5); const MU mm = hn::Xor(mK2J1, hn::Lt(b5, vp)); b5 = hn::IfThenElse(mm, vp, b5); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b6); const MU mm = hn::Xor(mK2J1, hn::Lt(b6, vp)); b6 = hn::IfThenElse(mm, vp, b6); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b7); const MU mm = hn::Xor(mK2J1, hn::Lt(b7, vp)); b7 = hn::IfThenElse(mm, vp, b7); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b8); const MU mm = hn::Xor(mK2J1, hn::Lt(b8, vp)); b8 = hn::IfThenElse(mm, vp, b8); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b9); const MU mm = hn::Xor(mK2J1, hn::Lt(b9, vp)); b9 = hn::IfThenElse(mm, vp, b9); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b10); const MU mm = hn::Xor(mK2J1, hn::Lt(b10, vp)); b10 = hn::IfThenElse(mm, vp, b10); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b11); const MU mm = hn::Xor(mK2J1, hn::Lt(b11, vp)); b11 = hn::IfThenElse(mm, vp, b11); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b12); const MU mm = hn::Xor(mK2J1, hn::Lt(b12, vp)); b12 = hn::IfThenElse(mm, vp, b12); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b13); const MU mm = hn::Xor(mK2J1, hn::Lt(b13, vp)); b13 = hn::IfThenElse(mm, vp, b13); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b14); const MU mm = hn::Xor(mK2J1, hn::Lt(b14, vp)); b14 = hn::IfThenElse(mm, vp, b14); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b15); const MU mm = hn::Xor(mK2J1, hn::Lt(b15, vp)); b15 = hn::IfThenElse(mm, vp, b15); }
    // Stage k=4 j=2: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b0); const MU mm = hn::Xor(mJ2A, hn::Lt(b0, vp)); b0 = hn::IfThenElse(mm, vp, b0); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b1); const MU mm = hn::Xor(mJ2D, hn::Lt(b1, vp)); b1 = hn::IfThenElse(mm, vp, b1); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b2); const MU mm = hn::Xor(mJ2A, hn::Lt(b2, vp)); b2 = hn::IfThenElse(mm, vp, b2); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b3); const MU mm = hn::Xor(mJ2D, hn::Lt(b3, vp)); b3 = hn::IfThenElse(mm, vp, b3); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b4); const MU mm = hn::Xor(mJ2A, hn::Lt(b4, vp)); b4 = hn::IfThenElse(mm, vp, b4); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b5); const MU mm = hn::Xor(mJ2D, hn::Lt(b5, vp)); b5 = hn::IfThenElse(mm, vp, b5); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b6); const MU mm = hn::Xor(mJ2A, hn::Lt(b6, vp)); b6 = hn::IfThenElse(mm, vp, b6); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b7); const MU mm = hn::Xor(mJ2D, hn::Lt(b7, vp)); b7 = hn::IfThenElse(mm, vp, b7); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b8); const MU mm = hn::Xor(mJ2A, hn::Lt(b8, vp)); b8 = hn::IfThenElse(mm, vp, b8); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b9); const MU mm = hn::Xor(mJ2D, hn::Lt(b9, vp)); b9 = hn::IfThenElse(mm, vp, b9); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b10); const MU mm = hn::Xor(mJ2A, hn::Lt(b10, vp)); b10 = hn::IfThenElse(mm, vp, b10); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b11); const MU mm = hn::Xor(mJ2D, hn::Lt(b11, vp)); b11 = hn::IfThenElse(mm, vp, b11); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b12); const MU mm = hn::Xor(mJ2A, hn::Lt(b12, vp)); b12 = hn::IfThenElse(mm, vp, b12); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b13); const MU mm = hn::Xor(mJ2D, hn::Lt(b13, vp)); b13 = hn::IfThenElse(mm, vp, b13); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b14); const MU mm = hn::Xor(mJ2A, hn::Lt(b14, vp)); b14 = hn::IfThenElse(mm, vp, b14); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b15); const MU mm = hn::Xor(mJ2D, hn::Lt(b15, vp)); b15 = hn::IfThenElse(mm, vp, b15); }
    // Stage k=4 j=1: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0); const MU mm = hn::Xor(mJ1A, hn::Lt(b0, vp)); b0 = hn::IfThenElse(mm, vp, b0); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1); const MU mm = hn::Xor(mJ1D, hn::Lt(b1, vp)); b1 = hn::IfThenElse(mm, vp, b1); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const MU mm = hn::Xor(mJ1A, hn::Lt(b2, vp)); b2 = hn::IfThenElse(mm, vp, b2); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const MU mm = hn::Xor(mJ1D, hn::Lt(b3, vp)); b3 = hn::IfThenElse(mm, vp, b3); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b4); const MU mm = hn::Xor(mJ1A, hn::Lt(b4, vp)); b4 = hn::IfThenElse(mm, vp, b4); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b5); const MU mm = hn::Xor(mJ1D, hn::Lt(b5, vp)); b5 = hn::IfThenElse(mm, vp, b5); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b6); const MU mm = hn::Xor(mJ1A, hn::Lt(b6, vp)); b6 = hn::IfThenElse(mm, vp, b6); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b7); const MU mm = hn::Xor(mJ1D, hn::Lt(b7, vp)); b7 = hn::IfThenElse(mm, vp, b7); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b8); const MU mm = hn::Xor(mJ1A, hn::Lt(b8, vp)); b8 = hn::IfThenElse(mm, vp, b8); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b9); const MU mm = hn::Xor(mJ1D, hn::Lt(b9, vp)); b9 = hn::IfThenElse(mm, vp, b9); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b10); const MU mm = hn::Xor(mJ1A, hn::Lt(b10, vp)); b10 = hn::IfThenElse(mm, vp, b10); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b11); const MU mm = hn::Xor(mJ1D, hn::Lt(b11, vp)); b11 = hn::IfThenElse(mm, vp, b11); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b12); const MU mm = hn::Xor(mJ1A, hn::Lt(b12, vp)); b12 = hn::IfThenElse(mm, vp, b12); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b13); const MU mm = hn::Xor(mJ1D, hn::Lt(b13, vp)); b13 = hn::IfThenElse(mm, vp, b13); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b14); const MU mm = hn::Xor(mJ1A, hn::Lt(b14, vp)); b14 = hn::IfThenElse(mm, vp, b14); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b15); const MU mm = hn::Xor(mJ1D, hn::Lt(b15, vp)); b15 = hn::IfThenElse(mm, vp, b15); }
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
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b0); const MU mm = hn::Xor(mJ2A, hn::Lt(b0, vp)); b0 = hn::IfThenElse(mm, vp, b0); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b1); const MU mm = hn::Xor(mJ2A, hn::Lt(b1, vp)); b1 = hn::IfThenElse(mm, vp, b1); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b2); const MU mm = hn::Xor(mJ2D, hn::Lt(b2, vp)); b2 = hn::IfThenElse(mm, vp, b2); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b3); const MU mm = hn::Xor(mJ2D, hn::Lt(b3, vp)); b3 = hn::IfThenElse(mm, vp, b3); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b4); const MU mm = hn::Xor(mJ2A, hn::Lt(b4, vp)); b4 = hn::IfThenElse(mm, vp, b4); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b5); const MU mm = hn::Xor(mJ2A, hn::Lt(b5, vp)); b5 = hn::IfThenElse(mm, vp, b5); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b6); const MU mm = hn::Xor(mJ2D, hn::Lt(b6, vp)); b6 = hn::IfThenElse(mm, vp, b6); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b7); const MU mm = hn::Xor(mJ2D, hn::Lt(b7, vp)); b7 = hn::IfThenElse(mm, vp, b7); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b8); const MU mm = hn::Xor(mJ2A, hn::Lt(b8, vp)); b8 = hn::IfThenElse(mm, vp, b8); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b9); const MU mm = hn::Xor(mJ2A, hn::Lt(b9, vp)); b9 = hn::IfThenElse(mm, vp, b9); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b10); const MU mm = hn::Xor(mJ2D, hn::Lt(b10, vp)); b10 = hn::IfThenElse(mm, vp, b10); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b11); const MU mm = hn::Xor(mJ2D, hn::Lt(b11, vp)); b11 = hn::IfThenElse(mm, vp, b11); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b12); const MU mm = hn::Xor(mJ2A, hn::Lt(b12, vp)); b12 = hn::IfThenElse(mm, vp, b12); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b13); const MU mm = hn::Xor(mJ2A, hn::Lt(b13, vp)); b13 = hn::IfThenElse(mm, vp, b13); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b14); const MU mm = hn::Xor(mJ2D, hn::Lt(b14, vp)); b14 = hn::IfThenElse(mm, vp, b14); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b15); const MU mm = hn::Xor(mJ2D, hn::Lt(b15, vp)); b15 = hn::IfThenElse(mm, vp, b15); }
    // Stage k=8 j=1: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0); const MU mm = hn::Xor(mJ1A, hn::Lt(b0, vp)); b0 = hn::IfThenElse(mm, vp, b0); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1); const MU mm = hn::Xor(mJ1A, hn::Lt(b1, vp)); b1 = hn::IfThenElse(mm, vp, b1); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const MU mm = hn::Xor(mJ1D, hn::Lt(b2, vp)); b2 = hn::IfThenElse(mm, vp, b2); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const MU mm = hn::Xor(mJ1D, hn::Lt(b3, vp)); b3 = hn::IfThenElse(mm, vp, b3); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b4); const MU mm = hn::Xor(mJ1A, hn::Lt(b4, vp)); b4 = hn::IfThenElse(mm, vp, b4); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b5); const MU mm = hn::Xor(mJ1A, hn::Lt(b5, vp)); b5 = hn::IfThenElse(mm, vp, b5); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b6); const MU mm = hn::Xor(mJ1D, hn::Lt(b6, vp)); b6 = hn::IfThenElse(mm, vp, b6); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b7); const MU mm = hn::Xor(mJ1D, hn::Lt(b7, vp)); b7 = hn::IfThenElse(mm, vp, b7); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b8); const MU mm = hn::Xor(mJ1A, hn::Lt(b8, vp)); b8 = hn::IfThenElse(mm, vp, b8); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b9); const MU mm = hn::Xor(mJ1A, hn::Lt(b9, vp)); b9 = hn::IfThenElse(mm, vp, b9); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b10); const MU mm = hn::Xor(mJ1D, hn::Lt(b10, vp)); b10 = hn::IfThenElse(mm, vp, b10); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b11); const MU mm = hn::Xor(mJ1D, hn::Lt(b11, vp)); b11 = hn::IfThenElse(mm, vp, b11); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b12); const MU mm = hn::Xor(mJ1A, hn::Lt(b12, vp)); b12 = hn::IfThenElse(mm, vp, b12); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b13); const MU mm = hn::Xor(mJ1A, hn::Lt(b13, vp)); b13 = hn::IfThenElse(mm, vp, b13); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b14); const MU mm = hn::Xor(mJ1D, hn::Lt(b14, vp)); b14 = hn::IfThenElse(mm, vp, b14); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b15); const MU mm = hn::Xor(mJ1D, hn::Lt(b15, vp)); b15 = hn::IfThenElse(mm, vp, b15); }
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
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b0); const MU mm = hn::Xor(mJ2A, hn::Lt(b0, vp)); b0 = hn::IfThenElse(mm, vp, b0); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b1); const MU mm = hn::Xor(mJ2A, hn::Lt(b1, vp)); b1 = hn::IfThenElse(mm, vp, b1); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b2); const MU mm = hn::Xor(mJ2A, hn::Lt(b2, vp)); b2 = hn::IfThenElse(mm, vp, b2); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b3); const MU mm = hn::Xor(mJ2A, hn::Lt(b3, vp)); b3 = hn::IfThenElse(mm, vp, b3); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b4); const MU mm = hn::Xor(mJ2D, hn::Lt(b4, vp)); b4 = hn::IfThenElse(mm, vp, b4); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b5); const MU mm = hn::Xor(mJ2D, hn::Lt(b5, vp)); b5 = hn::IfThenElse(mm, vp, b5); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b6); const MU mm = hn::Xor(mJ2D, hn::Lt(b6, vp)); b6 = hn::IfThenElse(mm, vp, b6); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b7); const MU mm = hn::Xor(mJ2D, hn::Lt(b7, vp)); b7 = hn::IfThenElse(mm, vp, b7); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b8); const MU mm = hn::Xor(mJ2A, hn::Lt(b8, vp)); b8 = hn::IfThenElse(mm, vp, b8); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b9); const MU mm = hn::Xor(mJ2A, hn::Lt(b9, vp)); b9 = hn::IfThenElse(mm, vp, b9); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b10); const MU mm = hn::Xor(mJ2A, hn::Lt(b10, vp)); b10 = hn::IfThenElse(mm, vp, b10); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b11); const MU mm = hn::Xor(mJ2A, hn::Lt(b11, vp)); b11 = hn::IfThenElse(mm, vp, b11); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b12); const MU mm = hn::Xor(mJ2D, hn::Lt(b12, vp)); b12 = hn::IfThenElse(mm, vp, b12); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b13); const MU mm = hn::Xor(mJ2D, hn::Lt(b13, vp)); b13 = hn::IfThenElse(mm, vp, b13); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b14); const MU mm = hn::Xor(mJ2D, hn::Lt(b14, vp)); b14 = hn::IfThenElse(mm, vp, b14); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b15); const MU mm = hn::Xor(mJ2D, hn::Lt(b15, vp)); b15 = hn::IfThenElse(mm, vp, b15); }
    // Stage k=16 j=1: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0); const MU mm = hn::Xor(mJ1A, hn::Lt(b0, vp)); b0 = hn::IfThenElse(mm, vp, b0); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1); const MU mm = hn::Xor(mJ1A, hn::Lt(b1, vp)); b1 = hn::IfThenElse(mm, vp, b1); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const MU mm = hn::Xor(mJ1A, hn::Lt(b2, vp)); b2 = hn::IfThenElse(mm, vp, b2); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const MU mm = hn::Xor(mJ1A, hn::Lt(b3, vp)); b3 = hn::IfThenElse(mm, vp, b3); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b4); const MU mm = hn::Xor(mJ1D, hn::Lt(b4, vp)); b4 = hn::IfThenElse(mm, vp, b4); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b5); const MU mm = hn::Xor(mJ1D, hn::Lt(b5, vp)); b5 = hn::IfThenElse(mm, vp, b5); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b6); const MU mm = hn::Xor(mJ1D, hn::Lt(b6, vp)); b6 = hn::IfThenElse(mm, vp, b6); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b7); const MU mm = hn::Xor(mJ1D, hn::Lt(b7, vp)); b7 = hn::IfThenElse(mm, vp, b7); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b8); const MU mm = hn::Xor(mJ1A, hn::Lt(b8, vp)); b8 = hn::IfThenElse(mm, vp, b8); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b9); const MU mm = hn::Xor(mJ1A, hn::Lt(b9, vp)); b9 = hn::IfThenElse(mm, vp, b9); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b10); const MU mm = hn::Xor(mJ1A, hn::Lt(b10, vp)); b10 = hn::IfThenElse(mm, vp, b10); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b11); const MU mm = hn::Xor(mJ1A, hn::Lt(b11, vp)); b11 = hn::IfThenElse(mm, vp, b11); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b12); const MU mm = hn::Xor(mJ1D, hn::Lt(b12, vp)); b12 = hn::IfThenElse(mm, vp, b12); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b13); const MU mm = hn::Xor(mJ1D, hn::Lt(b13, vp)); b13 = hn::IfThenElse(mm, vp, b13); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b14); const MU mm = hn::Xor(mJ1D, hn::Lt(b14, vp)); b14 = hn::IfThenElse(mm, vp, b14); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b15); const MU mm = hn::Xor(mJ1D, hn::Lt(b15, vp)); b15 = hn::IfThenElse(mm, vp, b15); }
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
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b0); const MU mm = hn::Xor(mJ2A, hn::Lt(b0, vp)); b0 = hn::IfThenElse(mm, vp, b0); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b1); const MU mm = hn::Xor(mJ2A, hn::Lt(b1, vp)); b1 = hn::IfThenElse(mm, vp, b1); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b2); const MU mm = hn::Xor(mJ2A, hn::Lt(b2, vp)); b2 = hn::IfThenElse(mm, vp, b2); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b3); const MU mm = hn::Xor(mJ2A, hn::Lt(b3, vp)); b3 = hn::IfThenElse(mm, vp, b3); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b4); const MU mm = hn::Xor(mJ2A, hn::Lt(b4, vp)); b4 = hn::IfThenElse(mm, vp, b4); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b5); const MU mm = hn::Xor(mJ2A, hn::Lt(b5, vp)); b5 = hn::IfThenElse(mm, vp, b5); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b6); const MU mm = hn::Xor(mJ2A, hn::Lt(b6, vp)); b6 = hn::IfThenElse(mm, vp, b6); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b7); const MU mm = hn::Xor(mJ2A, hn::Lt(b7, vp)); b7 = hn::IfThenElse(mm, vp, b7); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b8); const MU mm = hn::Xor(mJ2D, hn::Lt(b8, vp)); b8 = hn::IfThenElse(mm, vp, b8); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b9); const MU mm = hn::Xor(mJ2D, hn::Lt(b9, vp)); b9 = hn::IfThenElse(mm, vp, b9); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b10); const MU mm = hn::Xor(mJ2D, hn::Lt(b10, vp)); b10 = hn::IfThenElse(mm, vp, b10); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b11); const MU mm = hn::Xor(mJ2D, hn::Lt(b11, vp)); b11 = hn::IfThenElse(mm, vp, b11); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b12); const MU mm = hn::Xor(mJ2D, hn::Lt(b12, vp)); b12 = hn::IfThenElse(mm, vp, b12); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b13); const MU mm = hn::Xor(mJ2D, hn::Lt(b13, vp)); b13 = hn::IfThenElse(mm, vp, b13); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b14); const MU mm = hn::Xor(mJ2D, hn::Lt(b14, vp)); b14 = hn::IfThenElse(mm, vp, b14); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b15); const MU mm = hn::Xor(mJ2D, hn::Lt(b15, vp)); b15 = hn::IfThenElse(mm, vp, b15); }
    // Stage k=32 j=1: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0); const MU mm = hn::Xor(mJ1A, hn::Lt(b0, vp)); b0 = hn::IfThenElse(mm, vp, b0); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1); const MU mm = hn::Xor(mJ1A, hn::Lt(b1, vp)); b1 = hn::IfThenElse(mm, vp, b1); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const MU mm = hn::Xor(mJ1A, hn::Lt(b2, vp)); b2 = hn::IfThenElse(mm, vp, b2); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const MU mm = hn::Xor(mJ1A, hn::Lt(b3, vp)); b3 = hn::IfThenElse(mm, vp, b3); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b4); const MU mm = hn::Xor(mJ1A, hn::Lt(b4, vp)); b4 = hn::IfThenElse(mm, vp, b4); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b5); const MU mm = hn::Xor(mJ1A, hn::Lt(b5, vp)); b5 = hn::IfThenElse(mm, vp, b5); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b6); const MU mm = hn::Xor(mJ1A, hn::Lt(b6, vp)); b6 = hn::IfThenElse(mm, vp, b6); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b7); const MU mm = hn::Xor(mJ1A, hn::Lt(b7, vp)); b7 = hn::IfThenElse(mm, vp, b7); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b8); const MU mm = hn::Xor(mJ1D, hn::Lt(b8, vp)); b8 = hn::IfThenElse(mm, vp, b8); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b9); const MU mm = hn::Xor(mJ1D, hn::Lt(b9, vp)); b9 = hn::IfThenElse(mm, vp, b9); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b10); const MU mm = hn::Xor(mJ1D, hn::Lt(b10, vp)); b10 = hn::IfThenElse(mm, vp, b10); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b11); const MU mm = hn::Xor(mJ1D, hn::Lt(b11, vp)); b11 = hn::IfThenElse(mm, vp, b11); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b12); const MU mm = hn::Xor(mJ1D, hn::Lt(b12, vp)); b12 = hn::IfThenElse(mm, vp, b12); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b13); const MU mm = hn::Xor(mJ1D, hn::Lt(b13, vp)); b13 = hn::IfThenElse(mm, vp, b13); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b14); const MU mm = hn::Xor(mJ1D, hn::Lt(b14, vp)); b14 = hn::IfThenElse(mm, vp, b14); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b15); const MU mm = hn::Xor(mJ1D, hn::Lt(b15, vp)); b15 = hn::IfThenElse(mm, vp, b15); }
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
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b0); const MU mm = hn::Xor(mJ2A, hn::Lt(b0, vp)); b0 = hn::IfThenElse(mm, vp, b0); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b1); const MU mm = hn::Xor(mJ2A, hn::Lt(b1, vp)); b1 = hn::IfThenElse(mm, vp, b1); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b2); const MU mm = hn::Xor(mJ2A, hn::Lt(b2, vp)); b2 = hn::IfThenElse(mm, vp, b2); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b3); const MU mm = hn::Xor(mJ2A, hn::Lt(b3, vp)); b3 = hn::IfThenElse(mm, vp, b3); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b4); const MU mm = hn::Xor(mJ2A, hn::Lt(b4, vp)); b4 = hn::IfThenElse(mm, vp, b4); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b5); const MU mm = hn::Xor(mJ2A, hn::Lt(b5, vp)); b5 = hn::IfThenElse(mm, vp, b5); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b6); const MU mm = hn::Xor(mJ2A, hn::Lt(b6, vp)); b6 = hn::IfThenElse(mm, vp, b6); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b7); const MU mm = hn::Xor(mJ2A, hn::Lt(b7, vp)); b7 = hn::IfThenElse(mm, vp, b7); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b8); const MU mm = hn::Xor(mJ2A, hn::Lt(b8, vp)); b8 = hn::IfThenElse(mm, vp, b8); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b9); const MU mm = hn::Xor(mJ2A, hn::Lt(b9, vp)); b9 = hn::IfThenElse(mm, vp, b9); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b10); const MU mm = hn::Xor(mJ2A, hn::Lt(b10, vp)); b10 = hn::IfThenElse(mm, vp, b10); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b11); const MU mm = hn::Xor(mJ2A, hn::Lt(b11, vp)); b11 = hn::IfThenElse(mm, vp, b11); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b12); const MU mm = hn::Xor(mJ2A, hn::Lt(b12, vp)); b12 = hn::IfThenElse(mm, vp, b12); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b13); const MU mm = hn::Xor(mJ2A, hn::Lt(b13, vp)); b13 = hn::IfThenElse(mm, vp, b13); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b14); const MU mm = hn::Xor(mJ2A, hn::Lt(b14, vp)); b14 = hn::IfThenElse(mm, vp, b14); }
    { const VU vp = hn::Per4LaneBlockShuffle<1, 0, 3, 2>(b15); const MU mm = hn::Xor(mJ2A, hn::Lt(b15, vp)); b15 = hn::IfThenElse(mm, vp, b15); }
    // Stage k=64 j=1: intra-vector, partner shuffle.
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b0); const MU mm = hn::Xor(mJ1A, hn::Lt(b0, vp)); b0 = hn::IfThenElse(mm, vp, b0); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b1); const MU mm = hn::Xor(mJ1A, hn::Lt(b1, vp)); b1 = hn::IfThenElse(mm, vp, b1); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b2); const MU mm = hn::Xor(mJ1A, hn::Lt(b2, vp)); b2 = hn::IfThenElse(mm, vp, b2); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b3); const MU mm = hn::Xor(mJ1A, hn::Lt(b3, vp)); b3 = hn::IfThenElse(mm, vp, b3); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b4); const MU mm = hn::Xor(mJ1A, hn::Lt(b4, vp)); b4 = hn::IfThenElse(mm, vp, b4); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b5); const MU mm = hn::Xor(mJ1A, hn::Lt(b5, vp)); b5 = hn::IfThenElse(mm, vp, b5); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b6); const MU mm = hn::Xor(mJ1A, hn::Lt(b6, vp)); b6 = hn::IfThenElse(mm, vp, b6); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b7); const MU mm = hn::Xor(mJ1A, hn::Lt(b7, vp)); b7 = hn::IfThenElse(mm, vp, b7); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b8); const MU mm = hn::Xor(mJ1A, hn::Lt(b8, vp)); b8 = hn::IfThenElse(mm, vp, b8); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b9); const MU mm = hn::Xor(mJ1A, hn::Lt(b9, vp)); b9 = hn::IfThenElse(mm, vp, b9); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b10); const MU mm = hn::Xor(mJ1A, hn::Lt(b10, vp)); b10 = hn::IfThenElse(mm, vp, b10); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b11); const MU mm = hn::Xor(mJ1A, hn::Lt(b11, vp)); b11 = hn::IfThenElse(mm, vp, b11); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b12); const MU mm = hn::Xor(mJ1A, hn::Lt(b12, vp)); b12 = hn::IfThenElse(mm, vp, b12); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b13); const MU mm = hn::Xor(mJ1A, hn::Lt(b13, vp)); b13 = hn::IfThenElse(mm, vp, b13); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b14); const MU mm = hn::Xor(mJ1A, hn::Lt(b14, vp)); b14 = hn::IfThenElse(mm, vp, b14); }
    { const VU vp = hn::Per4LaneBlockShuffle<2, 3, 0, 1>(b15); const MU mm = hn::Xor(mJ1A, hn::Lt(b15, vp)); b15 = hn::IfThenElse(mm, vp, b15); }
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

HWY_EXPORT(sdmTrellisVibertiStep_V4_Impl);

  //-------------------------------------------------------------------------------------------

bool sdmTrellisVibertiStep_V4(SDMTrellisStates_Float *src, SDMTrellisStates_Float *dest,
    const SDMTrellisBlockFilter_Float *filter, float x, int noCandidates, int maxNoPaths,
    uint32_t pathMask, uint32_t trellisMask, uint32_t latencyMask, int *stateHashTable,
    int *oBitOut, float *minCostOut, int *noCandidatesOut)
{
    return HWY_DYNAMIC_DISPATCH(sdmTrellisVibertiStep_V4_Impl)(src, dest, filter, x, noCandidates,
        maxNoPaths, pathMask, trellisMask, latencyMask, stateHashTable, oBitOut, minCostOut,
        noCandidatesOut);
}

  //-------------------------------------------------------------------------------------------

HWY_EXPORT(sdmTrellisVibertiStep_V5_Impl);

  //-------------------------------------------------------------------------------------------

bool sdmTrellisVibertiStep_V5(SDMTrellisStates_Float *src, SDMTrellisStates_Float *dest,
    const SDMTrellisBlockFilter_Float *filter, float x, int noCandidates, int maxNoPaths,
    uint32_t pathMask, uint32_t trellisMask, uint32_t latencyMask, int *stateHashTable,
    int *oBitOut, float *minCostOut, int *noCandidatesOut)
{
    return HWY_DYNAMIC_DISPATCH(sdmTrellisVibertiStep_V5_Impl)(src, dest, filter, x, noCandidates,
        maxNoPaths, pathMask, trellisMask, latencyMask, stateHashTable, oBitOut, minCostOut,
        noCandidatesOut);
}

  //-------------------------------------------------------------------------------------------

HWY_EXPORT(sdmTrellisVibertiStep_V8_Impl);

  //-------------------------------------------------------------------------------------------

bool sdmTrellisVibertiStep_V8(SDMTrellisStates_Float *src, SDMTrellisStates_Float *dest,
    const SDMTrellisBlockFilter_Float *filter, float x, int noCandidates, int maxNoPaths,
    uint32_t pathMask, uint32_t trellisMask, uint32_t latencyMask, int *stateHashTable,
    int *oBitOut, float *minCostOut, int *noCandidatesOut)
{
    return HWY_DYNAMIC_DISPATCH(sdmTrellisVibertiStep_V8_Impl)(src, dest, filter, x, noCandidates,
        maxNoPaths, pathMask, trellisMask, latencyMask, stateHashTable, oBitOut, minCostOut,
        noCandidatesOut);
}

  //-------------------------------------------------------------------------------------------

HWY_EXPORT(sdmTrellisVibertiStep_V10_Impl);

  //-------------------------------------------------------------------------------------------

bool sdmTrellisVibertiStep_V10(SDMTrellisStates_Float *src, SDMTrellisStates_Float *dest,
    const SDMTrellisBlockFilter_Float *filter, float x, int noCandidates, int maxNoPaths,
    uint32_t pathMask, uint32_t trellisMask, uint32_t latencyMask, int *stateHashTable,
    int gen, int *oBitOut, float *minCostOut, int *noCandidatesOut)
{
    return HWY_DYNAMIC_DISPATCH(sdmTrellisVibertiStep_V10_Impl)(src, dest, filter, x, noCandidates,
        maxNoPaths, pathMask, trellisMask, latencyMask, stateHashTable, gen, oBitOut, minCostOut,
        noCandidatesOut);
}

//-------------------------------------------------------------------------------------------
} // namespace engine
} // namespace omega
//-------------------------------------------------------------------------------------------
#endif
//-------------------------------------------------------------------------------------------
