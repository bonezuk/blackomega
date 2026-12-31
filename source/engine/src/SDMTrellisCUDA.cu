#include <cuda_runtime.h>
#include <math_constants.h>
#include <cstddef>
#include <cute/tensor.hpp>
#include <cute/layout.hpp>
#include <cute/atom/mma_traits_sm80.hpp>

#include "cutlass/util/GPU_Clock.hpp"

#include "common/inc/CommonTypes.h"
#include "engine/inc/FFTRadix2Cuda.h"
#include "engine/inc/SDMTrellisCUDA.h"

using namespace cute;

//-------------------------------------------------------------------------------------------
#if defined(__CUDA_ARCH__) && (__CUDA_ARCH__ >= 800)
#define __OMEGA_CUDA_SM80
#endif
//-------------------------------------------------------------------------------------------
namespace omega
{
namespace engine
{
//-------------------------------------------------------------------------------------------

typedef int sdm_statebin_t;

using Traits_16x8x8 = MMA_Traits<SM80_16x8x8_F32TF32TF32F32_TN>;

//-------------------------------------------------------------------------------------------
#ifdef __SDMTRELLIS_DEBUG_PRINT_OUT
//-------------------------------------------------------------------------------------------

__device__ void kSDMTrellisPrintDebugCurrent(int stageIdx, const uint32_t *path, const float *cCost, const float *cState, int N, float xSample)
{
	if(threadIdx.x == 0)
	{
		printf("=======================================,\n");
		printf("GPU Current, Stage=%d,Candidates=%d, Sample=%.8f,\n", stageIdx, N, xSample);
		printf("=======================================\n");
		printf("index, path, cost, d[0], d[1], d[2], d[3], d[4], d[5], d[6], d[7],\n");
		for(int i = 0; i < N; i++)
		{
			int idx = i << 3;
			printf("%d, %08x, %.8f, %.8f, %.8f, %.8f, %.8f, %.8f, %.8f, %.8f, %.8f,\n", i, path[i], cCost[i],
				cState[idx + 0], cState[idx + 1], cState[idx + 2], cState[idx + 3],
				cState[idx + 4], cState[idx + 5], cState[idx + 6], cState[idx + 7]);
		}
	}
	__syncthreads();
}

//-------------------------------------------------------------------------------------------

__device__ void kSDMTrellisPrintDebugNext(int stageIdx, const uint32_t *path, const float *nCost, const float *nState, const float *dMatrix, int N, float xSample)
{
	if(threadIdx.x == 0)
	{
		printf("=======================================,\n");
		printf("GPU Next, Stage=%d,Candidates=%d, Sample=%.8f,\n", stageIdx, N, xSample);
		printf("=======================================,\n");
		printf("index, path, cost, d[0], d[1], d[2], d[3], d[4], d[5], d[6], d[7],\n");
		for(int i = 0; i < N; i++)
		{
			int idx = (i & 0xfffffffe) << 2;
			printf("%d, %08x, %.8f, %.8f, %.8f, %.8f, %.8f, %.8f, %.8f, %.8f, %.8f,\n", i, path[i], nCost[i],
				nState[i], dMatrix[idx + 1], dMatrix[idx + 2], dMatrix[idx + 3],
				dMatrix[idx + 4], dMatrix[idx + 5], dMatrix[idx + 6], dMatrix[idx + 7]);
		}
	}
	__syncthreads();
}

//-------------------------------------------------------------------------------------------
#endif
//-------------------------------------------------------------------------------------------

__device__ void kSDMTrellisInitPaths(uint32_t* __restrict__ path)
{
    if((blockDim.x == 64 && threadIdx.x < 32) || (blockDim.x == 32 && threadIdx.x < 16))
    {
        path[threadIdx.x] = 0x55555555;
    }
}

__device__ void kSDMTrellisLoadPaths(SDMTrellisDataCUDA *pTrellis, uint32_t* __restrict__ path)
{
    if((blockDim.x == 64 && threadIdx.x < 32) || (blockDim.x == 32 && threadIdx.x < 16))
    {
        path[threadIdx.x] = pTrellis->path[threadIdx.x];
    }
}

__device__ void kSDMTrellisSavePaths(SDMTrellisDataCUDA *pTrellis, uint32_t* __restrict__ path)
{
    if((blockDim.x == 64 && threadIdx.x < 32) || (blockDim.x == 32 && threadIdx.x < 16))
    {
        pTrellis->path[threadIdx.x] = path[threadIdx.x];
    }
}

//-------------------------------------------------------------------------------------------

__device__ void kSDMTrellisInitCosts(float* __restrict__ cost)
{
    if((blockDim.x == 64 && threadIdx.x < 32) || (blockDim.x == 32 && threadIdx.x < 16))
    {
        cost[threadIdx.x] = 0.0f;
    }
}

__device__ void kSDMTrellisSaveCosts(SDMTrellisDataCUDA *pTrellis, float* __restrict__ cost)
{
    if((blockDim.x == 64 && threadIdx.x < 32) || (blockDim.x == 32 && threadIdx.x < 16))
    {
        pTrellis->cost[threadIdx.x] = cost[threadIdx.x];
    }
}

__device__ void kSDMTrellisLoadCosts(SDMTrellisDataCUDA *pTrellis, float* __restrict__ cost)
{
    if((blockDim.x == 64 && threadIdx.x < 32) || (blockDim.x == 32 && threadIdx.x < 16))
    {
        cost[threadIdx.x] = pTrellis->cost[threadIdx.x];
    }
}

//-------------------------------------------------------------------------------------------

__device__ void kSMDTrellisInitStates(float* __restrict__ states, double firstIntegrator)
{
    int idxS = threadIdx.x << 2;
    states[idxS] = (!(threadIdx.x & 0x1)) ? static_cast<float>(firstIntegrator) : 0.0f;
    #pragma unroll
    for(int i = 1; i < 4; i++)
    {
        states[idxS + i] = 0.0f;
    }   
}

//-------------------------------------------------------------------------------------------

__device__ void kSMDTrellisSaveStates(SDMTrellisDataCUDA *pTrellis, float* __restrict__ states)
{
    float *pMatStateCurr = &(pTrellis->states[0][0][0]);
    int idxS = threadIdx.x << 2;
    #pragma unroll
    for(int i = 0; i < 4; i++)
    {
        pMatStateCurr[idxS + i] = states[idxS + i];
    }   
}

//-------------------------------------------------------------------------------------------

__device__ void kSMDTrellisLoadStates(SDMTrellisDataCUDA *pTrellis, float* __restrict__ states)
{
    float *pMatStateCurr = &(pTrellis->states[0][0][0]);
    int idxS = threadIdx.x << 2;
    #pragma unroll
    for(int i = 0; i < 4; i++)
    {
        states[idxS + i] = pMatStateCurr[idxS + i];
    }   
}

//-------------------------------------------------------------------------------------------
#if defined(__OMEGA_CUDA_SM80)
//-------------------------------------------------------------------------------------------

__device__ __forceinline__ uint32_t kFloatToTF32(float x)
{
    uint32_t r;
    asm("cvt.rna.tf32.f32 %0, %1;\n" : "=r"(r) : "f"(x));
    return r;
}

//-------------------------------------------------------------------------------------------

__device__ __forceinline__ void kSplitTF32(float x, uint32_t& hi, uint32_t& lo)
{
    hi = kFloatToTF32(x);
    lo = kFloatToTF32(x - __uint_as_float(hi));
}

//-------------------------------------------------------------------------------------------

__device__  __forceinline__ void kMatrixMultiplyTF32_16x8x8(
    float& d0, float& d1, float& d2, float& d3,
    uint32_t const& a0, uint32_t const& a1, uint32_t const& a2, uint32_t const& a3,
    uint32_t const& b0, uint32_t const& b1,
    float const& c0, float const& c1, float const& c2, float const& c3)
{
    asm volatile("mma.sync.aligned.m16n8k8.row.col.f32.tf32.tf32.f32 "
        "{%0, %1, %2, %3}, "
        "{%4, %5, %6, %7}, "
        "{%8, %9}, "
        "{%10, %11, %12, %13};\n"
        : "=f"(d0), "=f"(d1), "=f"(d2), "=f"(d3)
        :  "r"(a0),  "r"(a1),  "r"(a2),  "r"(a3),
           "r"(b0),  "r"(b1),
           "f"(c0),  "f"(c1),  "f"(c2),  "f"(c3)
    );
}

//-------------------------------------------------------------------------------------------

/* The B operand (the 8x8 filter matrix) is constant for the whole block, so each lane
   splits the two TF32 values of its own B fragment once, straight from global memory,
   and keeps them in registers: no shared-memory copy of the split matrix and no
   per-step reload. */
//-------------------------------------------------------------------------------------------

__device__ __forceinline__ void kSDMTrellisLoadBFragments(const float* __restrict__ filterB, const int* __restrict__ idxB,
                                                          uint32_t* __restrict__ bHi, uint32_t* __restrict__ bLo)
{
    #pragma unroll
    for(int i = 0; i < 2; i++)
    {
        kSplitTF32(filterB[idxB[i]], bHi[i], bLo[i]);
    }
}

//-------------------------------------------------------------------------------------------

__device__ __forceinline__ void kSDMTrellisMatrixCalcFP32_16x8x8(const float* __restrict__ A,
                                                 const uint32_t* __restrict__ bHi, const uint32_t* __restrict__ bLo,
                                                 float* __restrict__ D,
                                                 const int* __restrict__ idxA, const int* __restrict__ idxC,
                                                 const float xSample,
                                                 float* __restrict__ dFrag)
{
    uint32_t hiA[4], loA[4];

    float acc[4];
    float cor[4] = {0.0f, 0.0f, 0.0f, 0.0f};

    #pragma unroll
    for(int i = 0; i < 4; i++)
    {
        acc[i] = (!(idxC[i] & 0x7)) ? xSample : 0.0f;
        kSplitTF32(A[idxA[i]], hiA[i], loA[i]);
    }

    kMatrixMultiplyTF32_16x8x8(cor[0], cor[1], cor[2], cor[3],
                        loA[0], loA[1], loA[2], loA[3],
                        bHi[0], bHi[1],
                        cor[0], cor[1], cor[2], cor[3]);

    kMatrixMultiplyTF32_16x8x8(cor[0], cor[1], cor[2], cor[3],
                        hiA[0], hiA[1], hiA[2], hiA[3],
                        bLo[0], bLo[1],
                        cor[0], cor[1], cor[2], cor[3]);

    kMatrixMultiplyTF32_16x8x8(acc[0], acc[1], acc[2], acc[3],
                        hiA[0], hiA[1], hiA[2], hiA[3],
                        bHi[0], bHi[1],
                        acc[0], acc[1], acc[2], acc[3]);

    // D is written to shared for the consumers that need the full matrix, and the
    // same fp32 values are handed back in registers (C-fragment layout) so a caller
    // can keep working on them without a shared-memory round trip.
    #pragma unroll
    for(int i = 0; i < 4; i++)
    {
        dFrag[i] = acc[i] + cor[i];
        D[idxC[i]] = dFrag[i];
    }
}

//-------------------------------------------------------------------------------------------

__device__ void kSDMTrellisMMALayout_16x8x8(int* __restrict__ idxA, int* __restrict__ idxB, int* __restrict__ idxC)
{
    const int tIdx = threadIdx.x & 0x1f;

    // A: M X K
    auto layoutRowA = Layout<Shape<_16, _8>, Stride<_8, _1>>{};
    auto tvA = composition(layoutRowA, Traits_16x8x8::ALayout{});
    // B: N x K
    auto layoutRowB = Layout<Shape<_8, _8>, Stride<_1, _8>>{}; // (n, k) : N x K
    auto tvB = composition(layoutRowB, Traits_16x8x8::BLayout{});
    // C and D : M x N
    auto layoutRowC = Layout<Shape<_16, _8>, Stride<_8, _1>>{};
    auto tvC = composition(layoutRowC, Traits_16x8x8::CLayout{});

    for(int i = 0; i < 4; i++)
    {
        idxA[i] = tvA(tIdx, i);
        idxC[i] = tvC(tIdx, i);
    }
    for(int i = 0; i < 2; i++)
    {
        idxB[i] = tvB(tIdx, i);
    }
}

//-------------------------------------------------------------------------------------------

/* One warp's worth of the state and cost step: D = cState * filterG + x.e0 for the 16
   candidate rows this warp owns, then the cost input v = (D * filterA)[row][0] + x.

   Only column 0 of V feeds the cost, so instead of a second MMA stage (split D, 3 x mma,
   store V, reload) the 16 dot products are computed straight from the D fragments still
   in registers.

   m16n8k8 C-fragment layout (PTX ISA): lane = 4g + q holds
     dFrag[0], dFrag[1] -> row g,     columns 2q, 2q+1
     dFrag[2], dFrag[3] -> row g + 8, columns 2q, 2q+1
   aC0/aC1 are filterA[2q][0] and filterA[2q+1][0] for this lane, so a 4-lane xor-reduce
   over the quad completes the length-8 dot product for both rows.

   Lane i then scores candidate i, which sits on row (i >> 1). Row r lives in quad (r & 7):
   lanes 4g+0/4g+1 publish row g, lanes 4g+2/4g+3 publish row g+8, so one shuffle delivers
   the right value to every lane. Returns v for this lane's candidate; dMatrix holds D. */
//-------------------------------------------------------------------------------------------

__device__ __forceinline__ float kSDMTrellisCalcStateWarp(const float* __restrict__ cState,
                 const uint32_t* __restrict__ bHiG, const uint32_t* __restrict__ bLoG,
                 const int* __restrict__ idxA, const int* __restrict__ idxC,
                 float* __restrict__ dMatrix,
                 const float aC0, const float aC1, float xSample)
{
    const int lane = threadIdx.x & 0x1f;

    float dFrag[4];
    kSDMTrellisMatrixCalcFP32_16x8x8(cState,
            bHiG, bLoG,
            dMatrix,
            idxA, idxC,
            xSample, dFrag);

    float vLo = fmaf(dFrag[0], aC0, dFrag[1] * aC1);
    float vHi = fmaf(dFrag[2], aC0, dFrag[3] * aC1);
    vLo += __shfl_xor_sync(0xffffffff, vLo, 1);
    vLo += __shfl_xor_sync(0xffffffff, vLo, 2);
    vHi += __shfl_xor_sync(0xffffffff, vHi, 1);
    vHi += __shfl_xor_sync(0xffffffff, vHi, 2);

    const int row = lane >> 1;
    const float pub = (lane & 0x2) ? vHi : vLo;
    const int src = ((row & 0x7) << 2) | ((row >> 3) << 1);
    const float v = xSample + __shfl_sync(0xffffffff, pub, src);
    __syncwarp();
    return v;
}

//-------------------------------------------------------------------------------------------
#else
//-------------------------------------------------------------------------------------------

/* Compute capability 7.5 (Turing). Its tensor cores do not take TF32, so D = cState * filterG
   and the cost input are worked out with ordinary arithmetic, from the few terms of filterG that
   are not zero (see initSDMTrellisFilterG_CUDA). Each lane does half a row, lane = 2r + h:

     h = 0: columns 0 to 3 of row r,    h = 1: columns 4 to 7

   so all it reads and writes in shared memory is one float4 each way. The only state it needs
   from the other half is s[3], for column 4. Lanes 2r and 2r + 1 score the two candidates of
   row r, so after the halves of the dot product are added each lane has its own value.

   What the callers carry from the set-up functions to the step, per lane:
     idxA[0]          where its half row starts, in cState and in dMatrix
     bHi[0], bHi[1]   filterG[c + 1][c] and filterG[c + 3][c + 2], c = 4h, as the bits of a float
     bLo[0], bLo[1]   filterA[c][0] and filterA[c + 1][0], as the bits of a float
     aC0, aC1         filterA[c + 2][0] and filterA[c + 3][0]; idxC[0] and [1] choose them */
//-------------------------------------------------------------------------------------------

static_assert(offsetof(SDMTrellisDataCUDA, filterA) == offsetof(SDMTrellisDataCUDA, filterG) + (64 * sizeof(float)),
              "kSDMTrellisLoadBFragments finds filterA behind filterG");

__device__ __forceinline__ void kSDMTrellisLoadBFragments(const float* __restrict__ filterB, const int* __restrict__ idxB,
                                                          uint32_t* __restrict__ bHi, uint32_t* __restrict__ bLo)
{
    const float* __restrict__ filterA = filterB + 64;
    const int c = idxB[0] & 0x7;
    bHi[0] = __float_as_uint(filterB[idxB[0]]);
    bHi[1] = __float_as_uint(filterB[idxB[1]]);
    bLo[0] = __float_as_uint(filterA[c << 3]);
    bLo[1] = __float_as_uint(filterA[(c + 1) << 3]);
}

//-------------------------------------------------------------------------------------------

__device__ void kSDMTrellisMMALayout_16x8x8(int* __restrict__ idxA, int* __restrict__ idxB, int* __restrict__ idxC)
{
    const int tIdx = threadIdx.x & 0x1f;
    const int c = (tIdx & 0x1) << 2;

    for(int i = 0; i < 4; i++)
    {
        idxA[i] = tIdx << 2;
        idxC[i] = c + 2 + (i & 0x1);
    }
    idxB[0] = ((c + 1) << 3) + c;
    idxB[1] = ((c + 3) << 3) + c + 2;
}

//-------------------------------------------------------------------------------------------

/* The same as the tensor core version: D for the 16 rows this warp owns goes to dMatrix, and the
   result is v = (D * filterA)[row][0] + x for this lane's candidate. */
//-------------------------------------------------------------------------------------------

__device__ __forceinline__ float kSDMTrellisCalcStateWarp(const float* __restrict__ cState,
                 const uint32_t* __restrict__ bHiG, const uint32_t* __restrict__ bLoG,
                 const int* __restrict__ idxA, const int* __restrict__ idxC,
                 float* __restrict__ dMatrix,
                 const float aC0, const float aC1, float xSample)
{
    const float4 s = *reinterpret_cast<const float4*>(&cState[idxA[0]]);
    const float other = __shfl_xor_sync(0xffffffff, s.w, 1);
    const float before = (threadIdx.x & 0x1) ? other : xSample;

    float4 d;
    d.x = fmaf(__uint_as_float(bHiG[0]), s.y, before + s.x);
    d.y = s.x + s.y;
    d.z = fmaf(__uint_as_float(bHiG[1]), s.w, s.y + s.z);
    d.w = s.z + s.w;
    *reinterpret_cast<float4*>(&dMatrix[idxA[0]]) = d;

    float v = d.x * __uint_as_float(bLoG[0]);
    v = fmaf(d.y, __uint_as_float(bLoG[1]), v);
    v = fmaf(d.z, aC0, v);
    v = fmaf(d.w, aC1, v);
    v += __shfl_xor_sync(0xffffffff, v, 1);
    __syncwarp();
    return xSample + v;
}

//-------------------------------------------------------------------------------------------
#endif

//-------------------------------------------------------------------------------------------
/* Column 0 of filterA, picked out per lane for the two columns this lane's C fragment
   covers. With V = D * filterA, column 0 of V is the only part the cost needs, so each
   lane only needs filterA[col][0] for its own fragment columns. Called once per block. */
//-------------------------------------------------------------------------------------------

__device__ __forceinline__ void kSDMTrellisFilterAColumn0(const float* __restrict__ filterA, const int* __restrict__ idxC,
                                                          float& aC0, float& aC1)
{
    aC0 = filterA[(idxC[0] & 0x7) << 3];
    aC1 = filterA[(idxC[1] & 0x7) << 3];
}

//-------------------------------------------------------------------------------------------

__device__ __forceinline__ void kSDMTrellisCalcStateAndCostFP32_32Lane(const float* __restrict__ cState,
                 const uint32_t* __restrict__ bHiG, const uint32_t* __restrict__ bLoG,
                 const int* __restrict__ idxA, const int* __restrict__ idxC,
                 float* __restrict__ dMatrix, float* __restrict__ nStateA,
                 const float* __restrict__  cCost, float* __restrict__ nCost,
                 const float aC0, const float aC1, float xSample)
{
    const int lane = threadIdx.x & 0x1f;
    const bool isLower = (!(lane & 0x1));
    const int row = lane >> 1;

    float v = kSDMTrellisCalcStateWarp(cState, bHiG, bLoG, idxA, idxC, dMatrix, aC0, aC1, xSample);

    nStateA[lane] = dMatrix[row << 3] + ((isLower) ? 1.0f : -1.0f);

    // Cost is the squared quantisation error (v - y)^2, matching SDMTrellisSIMD.cxx.
    v += ((isLower) ? 1.0f : -1.0f);
    nCost[lane] = cCost[row] + (v * v);

    __syncwarp();
}

//-------------------------------------------------------------------------------------------
/* Two warps, each owning 16 candidate rows: the same per-warp step as the 32-lane version
   on its own half of cState / dMatrix. The NoSync form returns the thread's own cost (also
   written to nCost[]) and leaves the first state of each candidate, dMatrix[row * 8] +/- 1,
   and the block barrier that publishes nCost / dMatrix to the caller. */
//-------------------------------------------------------------------------------------------

__device__ __forceinline__ float kSDMTrellisCalcStateAndCostNoSyncFP32_64Lane(const float* __restrict__ cState,
                 const uint32_t* __restrict__ bHiG, const uint32_t* __restrict__ bLoG,
                 const int* __restrict__ idxA, const int* __restrict__ idxC,
                 float* __restrict__ dMatrix,
                 const float* __restrict__  cCost, float* __restrict__ nCost,
                 const float aC0, const float aC1, float xSample)
{
    const int lane = threadIdx.x & 0x1f;
    const bool isLower = (!(lane & 0x1));
    const bool isNWarp = (threadIdx.x >> 5);

    const float* __restrict__ pCMatState = (!isNWarp) ? cState : &cState[16 * 8];
    float* __restrict__ pDMatrix = (!isNWarp) ? dMatrix : &dMatrix[16 * 8];

    float v = kSDMTrellisCalcStateWarp(pCMatState, bHiG, bLoG, idxA, idxC, pDMatrix, aC0, aC1, xSample);

    // Cost is the squared quantisation error (v - y)^2, matching SDMTrellisSIMD.cxx.
    v += ((isLower) ? 1.0f : -1.0f);
    const float cost = cCost[threadIdx.x >> 1] + (v * v);
    nCost[threadIdx.x] = cost;
    return cost;
}

//-------------------------------------------------------------------------------------------

__device__ __forceinline__ void kSDMTrellisCalcStateAndCostFP32_64Lane(const float* __restrict__ cState,
                 const uint32_t* __restrict__ bHiG, const uint32_t* __restrict__ bLoG,
                 const int* __restrict__ idxA, const int* __restrict__ idxC,
                 float* __restrict__ dMatrix, float* __restrict__ nStateA,
                 const float* __restrict__  cCost, float* __restrict__ nCost,
                 const float aC0, const float aC1, float xSample)
{
    kSDMTrellisCalcStateAndCostNoSyncFP32_64Lane(cState, bHiG, bLoG, idxA, idxC, dMatrix, cCost, nCost, aC0, aC1, xSample);
    nStateA[threadIdx.x] = dMatrix[(threadIdx.x >> 1) << 3] + ((threadIdx.x & 0x1) ? -1.0f : 1.0f);
    __syncthreads();
}

//-------------------------------------------------------------------------------------------

__device__ __forceinline__ uint32_t kOrderedIntegerFloat(float f)
{
    uint32_t u = __float_as_uint(f);
    return (u & 0x80000000) ? ~u : (u | 0x80000000);
}

//-------------------------------------------------------------------------------------------

__device__ __forceinline__ float kOrderedFloatFromInteger(uint32_t u)
{
    u = (u & 0x80000000) ? (u & 0x7fffffff) : ~u;
    return __uint_as_float(u);
}

//-------------------------------------------------------------------------------------------

__device__ __forceinline__ void kSDMTrellisRankSortCosts_32Lane(const float c, int N, uint32_t* __restrict__ order)
{
    const int i = threadIdx.x;

    __shared__ __align__(16) uint32_t keys[32];
    const uint32_t ki = (i < N && order[i] != 0xffffffff) ? kOrderedIntegerFloat(c) : 0xffffffff;
    keys[i] = ki;
    __syncwarp();

    const uint4 *k4 = reinterpret_cast<const uint4 *>(keys);
    int rank = 0;
    #pragma unroll
    for(int q = 0; q < 8; q++)
    {
        const uint4 k = k4[q];
        const int j = q << 2;
        rank += (k.x < ki) | ((k.x == ki) & (j + 0 < i));
        rank += (k.y < ki) | ((k.y == ki) & (j + 1 < i));
        rank += (k.z < ki) | ((k.z == ki) & (j + 2 < i));
        rank += (k.w < ki) | ((k.w == ki) & (j + 3 < i));
    }

    order[rank] = (i < N && ki != 0xffffffff) ? i : 0xffffffff;
    __syncwarp();
}

//-------------------------------------------------------------------------------------------

__device__ __forceinline__ int kSDMTrellisRankSortCosts_V2_32Lane(const float c, int N, 
    const uint32_t* __restrict__ cPath,
    uint32_t* __restrict__ indices)
{
    const int i = threadIdx.x;

    __shared__ __align__(16) uint32_t keys[32];
    const uint32_t ki = (i < N && indices[i] != 0xffffffff) ? kOrderedIntegerFloat(c) : 0xffffffff;
    keys[i] = ki;

    const bool valid = (ki != 0xffffffff);
    const uint32_t bit = cPath[i >> 1] >> 31;

    const uint32_t maskA = __ballot_sync(0xffffffff, valid && !bit);
    const uint32_t maskB = __ballot_sync(0xffffffff, valid && bit);
     __syncwarp();

    const uint32_t grp = bit ? maskB : maskA;

    uint32_t rank = 0;
    uint32_t minA = 0xffffffff;
    uint32_t minB = 0xffffffff;

    auto acc = [&](const uint32_t k, const int j)
    {
        const uint32_t bj = (maskB >> j) & 1u;
        minA = min(minA, k | (0u - bj));
        minB = min(minB, k | (bj - 1u));
        rank += ((grp >> j) & 1u) & ((k < ki) | ((k == ki) & (j < i)));
    };

    const uint4 *k4 = reinterpret_cast<const uint4 *>(keys);
    #pragma unroll
    for(int q = 0; q < 8; q++)
    {
        const uint4 k = k4[q];
        const int j = q << 2;
        acc(k.x, j + 0);
        acc(k.y, j + 1);
        acc(k.z, j + 2);
        acc(k.w, j + 3);
    }

    const uint32_t win = (minA < minB) ? maskA : maskB;
    int n = __popc(win);

    if((win >> i) & 1u)
    {
        indices[rank] = i;
    }
    if(i >= n)
    {
        indices[i] = 0xffffffff;
    }
    __syncwarp();

    if(n > 16)
    {
        n = 16;
    }
    return n;
}

//-------------------------------------------------------------------------------------------

__device__ __forceinline__ void kSDMTrellisRankSortCosts_64Lane(const float c, int N, uint32_t* __restrict__ order)
{
    const int i = threadIdx.x;

    __shared__ __align__(16) uint32_t keys[64];
    const uint32_t ki = (i < N && order[i] != 0xffffffff) ? kOrderedIntegerFloat(c) : 0xffffffff;
    keys[i] = ki;
    __syncthreads();

    const uint4 *k4 = reinterpret_cast<const uint4 *>(keys);
    int rank = 0;
    #pragma unroll
    for(int q = 0; q < 16; q++)
    {
        const uint4 k = k4[q];
        const int j = q << 2;
        rank += (k.x < ki) | ((k.x == ki) & (j + 0 < i));
        rank += (k.y < ki) | ((k.y == ki) & (j + 1 < i));
        rank += (k.z < ki) | ((k.z == ki) & (j + 2 < i));
        rank += (k.w < ki) | ((k.w == ki) & (j + 3 < i));
    }

    order[rank] = (i < N && ki != 0xffffffff) ? i : 0xffffffff;
    __syncthreads();
}

//-------------------------------------------------------------------------------------------

__device__ __forceinline__ void kSDMTrellisRankSortPath_32Lane(const uint32_t nState, int N, uint32_t* __restrict__ order)
{
    const int i = threadIdx.x;

    __shared__ __align__(16) uint32_t keys[32];
    const uint32_t ki = (i < N) ? nState : 0xffffffff;
    keys[i] = ki;
    __syncwarp();

    const uint4 *k4 = reinterpret_cast<const uint4 *>(keys);
    int rank = 0;
    #pragma unroll
    for(int q = 0; q < 8; q++)
    {
        const uint4 k = k4[q];
        const int j = q << 2;
        rank += (k.x < ki) | ((k.x == ki) & (j + 0 < i));
        rank += (k.y < ki) | ((k.y == ki) & (j + 1 < i));
        rank += (k.z < ki) | ((k.z == ki) & (j + 2 < i));
        rank += (k.w < ki) | ((k.w == ki) & (j + 3 < i));
    }

    if(i < N)
    {
        order[rank] = i;
    }
    __syncwarp();
}

//-------------------------------------------------------------------------------------------

__device__ __forceinline__ void kSDMTrellisRankSortPath_64Lane(const uint32_t nState, int N, uint32_t* __restrict__ order)
{
    const int i = threadIdx.x;

    __shared__ __align__(16) uint32_t keys[64];
    const uint32_t ki = (i < N) ? nState : 0xffffffff;
    keys[i] = ki;
    __syncthreads();

    const uint4 *k4 = reinterpret_cast<const uint4 *>(keys);
    int rank = 0;
    #pragma unroll
    for(int q = 0; q < 16; q++)
    {
        const uint4 k = k4[q];
        const int j = q << 2;
        rank += (k.x < ki) | ((k.x == ki) & (j + 0 < i));
        rank += (k.y < ki) | ((k.y == ki) & (j + 1 < i));
        rank += (k.z < ki) | ((k.z == ki) & (j + 2 < i));
        rank += (k.w < ki) | ((k.w == ki) & (j + 3 < i));
    }

    if(i < N)
    {
        order[rank] = i;
    }
    __syncthreads();
}

//-------------------------------------------------------------------------------------------

__device__ __forceinline__ int kSDMTrellisFindNoCandidates(const uint32_t *indices, int N)
{
    int lo = 0;
    int hi = N;

    while(lo < hi)
    {
        int mid = lo + ((hi - lo) >> 1);
        if(indices[mid] != 0xffffffff)
        {
            lo = mid + 1;
        }
        else
        {
            hi = mid;
        }
    }
    const int max = (blockDim.x <= 32) ? 16 : 32;
    if(lo > max)
    {
        lo = max;
    }
    return lo;
}

//-------------------------------------------------------------------------------------------

__device__ __forceinline__ void kSDMTrellisPruneStatePairs_32Lane(uint32_t* __restrict__ nStates, uint32_t* __restrict__ indices,
										const float* __restrict__ nCost, int N)
{
    const int i = threadIdx.x;

    // create ordered index of states
    __shared__ __align__(16) uint32_t order[32];
    kSDMTrellisRankSortPath_32Lane(nStates[i], N, order);

    // populate indices
    indices[threadIdx.x] = (i < N) ? i : 0xffffffff;
        
    // compare for state pairs
    if(i < (N - 1))
    {
        int idxL = order[i];
        int idxR = order[i + 1];
        if(nStates[idxL] == nStates[idxR])
        {
            // remove the state with the highest cost
            int idxDel = (nCost[idxL] <= nCost[idxR]) ? idxR : idxL;
            indices[idxDel] = 0xffffffff;
        }
    }
    __syncwarp();
}

//-------------------------------------------------------------------------------------------

__device__ __forceinline__ void kSDMTrellisPruneStatePairs_V2_32Lane(uint32_t* __restrict__ nStates, uint32_t* __restrict__ indices,
										const float* __restrict__ nCost, int N, sdm_statebin_t *statesBin)
{
    const int i = threadIdx.x;

    if(i < N)
    {
        statesBin[nStates[i]] = 0;
    }
    __syncwarp();

    if(i < N)
    {
        atomicAdd(&statesBin[nStates[i]], i + 1);
    }
    __syncwarp();
    
    if(i < N)
    {
        uint32_t v = statesBin[nStates[i]];
        if(v != (i + 1))
        {
            uint32_t dupIndex = v - (i + 2);
            indices[i] = (nCost[i] >= nCost[dupIndex]) ? 0xffffffff : i;
        }
        else
        {
            indices[i] = i;
        }
    }
    else
    {
        indices[i] = 0xffffffff;
    }
    __syncwarp();
}

//-------------------------------------------------------------------------------------------

__device__ __forceinline__ void kSDMTrellisPruneStatePairs_64Lane(uint32_t* __restrict__ nStates, uint32_t* __restrict__ indices,
										const float* __restrict__ nCost, int N)
{
    const int i = threadIdx.x;

    // create ordered index of states
    __shared__ __align__(16) uint32_t order[64];
    kSDMTrellisRankSortPath_64Lane(nStates[i], N, order);

    // populate indices
    indices[threadIdx.x] = (i < N) ? i : 0xffffffff;
        
    // compare for state pairs
    if(i < (N - 1))
    {
        int idxL = order[i];
        int idxR = order[i + 1];
        if(nStates[idxL] == nStates[idxR])
        {
            // remove the state with the highest cost
            int idxDel = (nCost[idxL] <= nCost[idxR]) ? idxR : idxL;
            indices[idxDel] = 0xffffffff;
        }
    }
    __syncthreads();
}

//-------------------------------------------------------------------------------------------

__device__ __forceinline__ int kSDMTrellisViterbiStep_32Lane(uint32_t* __restrict__ nPath, int N, const uint32_t* __restrict__ cPath, 
                                       const float* __restrict__ nCost, uint32_t* __restrict__ indices, 
                                       uint32_t trellisMask, int outputBit)
{
    const int i = threadIdx.x;

    // step path to next from current
    nPath[i] = (cPath[i >> 1] << 1) | ((i & 0x1) ? 1 : 0);
        
    // populate nStates array with next trellis state
    __shared__ __align__(16) uint32_t nStates[32];
    nStates[i] = nPath[i] & trellisMask;
    
    // prune state pairs
    kSDMTrellisPruneStatePairs_32Lane(nStates, indices, nCost, N);

    // remove indices whose output bit does not corrispond to this stage's output bit.
    int prevIdx = i >> 1;
    int bit = (cPath[prevIdx] & 0x80000000) ? 1 : 0;
    if(bit != outputBit)
    {
        indices[i] = 0xffffffff;
    }
    __syncwarp();
    
    // sort remaining candidates by cost
    kSDMTrellisRankSortCosts_32Lane(nCost[i], N, indices);

    // return number of new candidates after Viterbi step
    return kSDMTrellisFindNoCandidates(indices, N);
}

//-------------------------------------------------------------------------------------------

__device__ __forceinline__ int kSDMTrellisViterbiStep_V2_32Lane(uint32_t* __restrict__ nPath, int N, const uint32_t* __restrict__ cPath, 
                                       const float* __restrict__ nCost, uint32_t* __restrict__ indices, 
                                       uint32_t trellisMask, sdm_statebin_t *statesBin)
{
    const int i = threadIdx.x;

    // step path to next from current
    nPath[i] = (cPath[i >> 1] << 1) | ((i & 0x1) ? 1 : 0);
        
    // populate nStates array with next trellis state
    __shared__ __align__(16) uint32_t nStates[32];
    nStates[i] = nPath[i] & trellisMask;
    
    kSDMTrellisPruneStatePairs_V2_32Lane(nStates, indices, nCost, N, statesBin);

    return kSDMTrellisRankSortCosts_V2_32Lane(nCost[i], N, cPath, indices);
}

//-------------------------------------------------------------------------------------------
/* Ascending bitonic sort of one 64-bit key per lane across the warp: 15 compare-exchange
   stages, each a shuffle, a compare and a select. Lane r ends up holding the key of rank r. */
//-------------------------------------------------------------------------------------------

__device__ __forceinline__ unsigned long long kSDMTrellisBitonicSort32(unsigned long long key)
{
    const int lane = threadIdx.x & 0x1f;

    #pragma unroll
    for(int k = 2; k <= 32; k <<= 1)
    {
        #pragma unroll
        for(int j = k >> 1; j > 0; j >>= 1)
        {
            const unsigned long long other = __shfl_xor_sync(0xffffffff, key, j);
            const bool ascending = !(lane & k);
            const bool lower = !(lane & j);
            key = (ascending == lower) ? min(key, other) : max(key, other);
        }
    }
    return key;
}

//-------------------------------------------------------------------------------------------
/* V3 Viterbi step: prune, output-bit selection and cost ranking done in registers.

   Each lane builds one 64-bit sort key for candidate i:
       hi = ordered-integer form of nCost[i]  (0xffffffff for lanes >= N)
       lo = (i << 27) | (outputBit << 26) | nextState
   so one bitonic sort orders the candidates by cost (lower index first on an exact tie)
   and carries each candidate's state and output bit along with it. After the sort:
     - a candidate is a duplicate iff a lane of lower rank, i.e. a cheaper candidate,
       holds the same state: one __match_any_sync and a mask test, which replaces the
       shared-memory state bins, atomics and three __syncwarp()s of V2;
     - the winning output bit is that of rank 0, because the cheapest candidate always
       survives pruning and the winning group is the one holding the overall minimum;
     - the survivors carrying the winning bit are compacted into indices[] by a ballot,
       so indices[] comes out sorted by cost exactly as V2 produced it.
   outputBit receives the winning bit in every lane, so the caller need not read it back
   out of cPath / indices. */
//-------------------------------------------------------------------------------------------

__device__ __forceinline__ int kSDMTrellisViterbiStep_V3_32Lane(uint32_t* __restrict__ nPath, int N, const uint32_t* __restrict__ cPath,
                                       const float* __restrict__ nCost, uint32_t* __restrict__ indices,
                                       uint32_t trellisMask, uint32_t& outputBit)
{
    const int i = threadIdx.x & 0x1f;
    const uint32_t lanesBelow = (1u << i) - 1u;

    // step path to next from current
    const uint32_t parent = cPath[i >> 1];
    const uint32_t path = (parent << 1) | (i & 0x1);
    nPath[i] = path;

    const uint32_t hi = (i < N) ? kOrderedIntegerFloat(nCost[i]) : 0xffffffffu;
    const uint32_t lo = (static_cast<uint32_t>(i) << 27) | ((parent >> 31) << 26) | (path & trellisMask);
    unsigned long long key = (static_cast<unsigned long long>(hi) << 32) | lo;

    key = kSDMTrellisBitonicSort32(key);

    // From here on lane i holds the candidate of rank i.
    const bool valid = (static_cast<uint32_t>(key >> 32) != 0xffffffffu);
    const uint32_t sortedLo = static_cast<uint32_t>(key);
    const uint32_t idx = sortedLo >> 27;
    const uint32_t bit = (sortedLo >> 26) & 0x1;
    const uint32_t state = sortedLo & 0x03ffffff;

    // Prune: a cheaper candidate with the same next state already exists.
    const uint32_t stateKey = (valid) ? state : (0x80000000u | static_cast<uint32_t>(i));
    const uint32_t peers = __match_any_sync(0xffffffff, stateKey);
    const bool dup = (peers & lanesBelow) != 0;

    const uint32_t winBit = __shfl_sync(0xffffffff, bit, 0);
    outputBit = winBit;
    const bool keep = valid && !dup && (bit == winBit);

    const uint32_t keepMask = __ballot_sync(0xffffffff, keep);
    const int n = __popc(keepMask);
    if(keep)
    {
        indices[__popc(keepMask & lanesBelow)] = idx;
    }
    if(i >= n)
    {
        indices[i] = 0xffffffff;
    }
    __syncwarp();

    return (n > 16) ? 16 : n;
}

//-------------------------------------------------------------------------------------------
/* Ascending bitonic sort of one 64-bit key per thread across a 64-thread block (two warps).
   Stages k = 2..32 are the 32-lane shuffle network, but with the sort direction taken from
   the block thread index, so warp 0 comes out ascending and warp 1 descending: together the
   two halves form a bitonic sequence. The k = 64 stage then needs one cross-warp
   compare-exchange at distance 32, which is the only round that cannot be a shuffle: it goes
   through shared memory and costs the sort's one __syncthreads(). The remaining five rounds
   (distance 16..1) are back inside each warp. 21 compare rounds in all; thread r ends up
   holding the key of rank r. sortBuf must hold 64 keys and must not be touched by the
   caller until the next block barrier. */
//-------------------------------------------------------------------------------------------

__device__ __forceinline__ unsigned long long kSDMTrellisBitonicSort64(unsigned long long key, unsigned long long* __restrict__ sortBuf)
{
    const int tid = threadIdx.x & 0x3f;
    const int lane = tid & 0x1f;

    // Stages k = 2..32: intra-warp. For k = 32 the direction bit is the warp index.
    #pragma unroll
    for(int k = 2; k <= 32; k <<= 1)
    {
        #pragma unroll
        for(int j = k >> 1; j > 0; j >>= 1)
        {
            const unsigned long long other = __shfl_xor_sync(0xffffffff, key, j);
            const bool ascending = !(tid & k);
            const bool lower = !(lane & j);
            key = (ascending == lower) ? min(key, other) : max(key, other);
        }
    }

    // Stage k = 64, j = 32: the cross-warp round. Warp 0 keeps the minima, warp 1 the maxima.
    // Each warp reads 32 consecutive 64-bit slots, so the load is bank-conflict free.
    sortBuf[tid] = key;
    __syncthreads();
    {
        const unsigned long long other = sortBuf[tid ^ 32];
        key = (tid < 32) ? min(key, other) : max(key, other);
    }

    // Stage k = 64, j = 16..1: each warp now holds a bitonic half; everything ascends.
    #pragma unroll
    for(int j = 16; j > 0; j >>= 1)
    {
        const unsigned long long other = __shfl_xor_sync(0xffffffff, key, j);
        const bool lower = !(lane & j);
        key = lower ? min(key, other) : max(key, other);
    }
    return key;
}

//-------------------------------------------------------------------------------------------
/* V3 Viterbi step for a 64-thread block (two warps).

   The 32-lane V3 step sorts first and then prunes and picks the output bit from the ranking,
   which works because the whole ranking sits in one warp. Across two warps each of those
   lookups needs its own trip through shared memory and its own block barrier, and a 64-key
   bitonic sort is 21 rounds of shuffle latency, 20 of them on one warp's critical path. So
   here the order is turned round: pruning and the output bit are settled first, and each
   surviving candidate then finds its own rank by counting.

   Before the first barrier, in registers:
     - parent pairing (warp 0 only): two candidates share a next state exactly when their
       parents' states agree once shifted and masked and they add the same new bit, so one
       __match_any_sync over the 32 parents gives each parent the mask of the parents it
       collides with (sPeers).
     - each warp's cheapest candidate and that candidate's output bit, by a 32-bit min
       reduction over the ordered-integer costs.
   The barrier that publishes those also publishes the caller's nCost / dMatrix, so the cost
   calculation needs no barrier of its own.

   After it every thread knows:
     - the winning output bit and the minimum cost: the cheaper of the two warp minima,
       warp 0 on a tie because it holds the lower candidate indices;
     - whether its candidate is a duplicate: a colliding parent's candidate with the same
       new bit is cheaper (lower index on an exact tie). Parents normally collide in pairs,
       so that is one cost load; the loop only runs on for wider collisions.
   A candidate survives if it is in range, not a duplicate and carries the winning bit.

   Each thread then publishes its key (the ordered-integer cost if it survives, 0xffffffff
   if not) and, after the second barrier, counts the keys below its own: 16 four-word loads
   that every lane of a warp makes at the same address, so there are no bank conflicts and
   no dependency chain between them. Equal costs rank in candidate order. The count is the
   survivor's rank, so the survivors come out as ranks 0..n-1 in cost order with nothing to
   compact, and both warps do the same amount of work.

   Three block barriers per step: the two here and the caller's at the end of the step,
   which also separates this call's last reads of the shared buffers from the next call's
   writes.

   On return every thread holds the path of its own candidate and relCost, its cost less the
   minimum cost; rank is its place among the survivors, or 0xffffffff if it did not survive.
   outputBit receives the winning bit in the threads that pass storeBit (the others' value
   is left alone, so a caller can collect one bit per step in a chosen thread). noSurvivors
   is the full survivor count; the result is that capped at 32, matching
   kSDMTrellisFindNoCandidates for a 64-thread block.
   The kernel is limited by registers per thread, so as little as possible is held across
   the rank count: the winning bit and the minimum cost are consumed straight after the
   first barrier, and the survivor counts are read after the count rather than before. */
//-------------------------------------------------------------------------------------------

__device__ __forceinline__ int kSDMTrellisViterbiStepCore_V3_64Lane(int N, const uint32_t* __restrict__ cPath,
                                       const float* __restrict__ nCost, const float cost, uint32_t trellisMask,
                                       bool storeBit, uint32_t& outputBit, float& relCost,
                                       uint32_t& path, uint32_t& rank, int& noSurvivors)
{
    const int i = threadIdx.x;
    const int lane = i & 0x1f;
    const bool warp1 = (i >= 32);

    __shared__ __align__(16) uint32_t keys[64];
    __shared__ __align__(16) uint32_t sPeers[32];
    // [0] warp 0 minimum cost, [1] its output bit, [2] / [3] the same for warp 1,
    // [4] / [5] survivor count of warp 0 / warp 1.
    __shared__ __align__(16) uint32_t sExchange[8];

    // step path to next from current
    const uint32_t parent = cPath[i >> 1];
    const uint32_t bit = parent >> 31;
    path = (parent << 1) | (i & 0x1);

    const uint32_t hi = (i < N) ? kOrderedIntegerFloat(cost) : 0xffffffffu;

    // Pair up the parents whose candidates land on the same next state. Lanes past the last
    // parent get a key no state can equal (a state fits in the trellis mask), unique per lane.
    if(!warp1)
    {
        const uint32_t pKey = (lane < (N >> 1)) ? ((cPath[lane] << 1) & trellisMask) : (0x80000000u | static_cast<uint32_t>(lane));
        sPeers[lane] = __match_any_sync(0xffffffff, pKey) & ~(1u << lane);
    }

    // This warp's cheapest candidate, lowest index first, and its output bit.
    uint32_t warpMin = hi;
    #pragma unroll
    for(int j = 16; j > 0; j >>= 1)
    {
        warpMin = min(warpMin, __shfl_xor_sync(0xffffffff, warpMin, j));
    }
    const uint32_t atMin = __ballot_sync(0xffffffff, hi == warpMin);
    const uint32_t bits = __ballot_sync(0xffffffff, bit != 0);
    if(lane == 0)
    {
        const int w = warp1 ? 2 : 0;
        sExchange[w] = warpMin;
        sExchange[w + 1] = (bits >> (__ffs(atMin) - 1)) & 0x1;
    }
    __syncthreads();                                                   // barrier 1

    const uint32_t min0 = sExchange[0];
    const uint32_t min1 = sExchange[2];
    const bool fromWarp1 = (min1 < min0);
    const uint32_t winBit = fromWarp1 ? sExchange[3] : sExchange[1];
    if(storeBit)
    {
        outputBit = winBit;
    }
    relCost = cost - kOrderedFloatFromInteger(fromWarp1 ? min1 : min0);

    // Prune: a colliding parent's candidate with the same new bit is cheaper. The first
    // comparison always runs, against the thread's own candidate when there is no collision
    // (never a duplicate of itself), so the usual case is branch free.
    uint32_t peers = sPeers[i >> 1];
    bool dup;
    {
        const int q = (peers != 0) ? (__ffs(peers) - 1) : (i >> 1);
        const int j = (q << 1) | (i & 0x1);
        const uint32_t hj = kOrderedIntegerFloat(nCost[j]);
        dup = (hj < hi) || (hj == hi && j < i);
        peers &= peers - 1;
    }
    while(peers != 0)
    {
        const int j = ((__ffs(peers) - 1) << 1) | (i & 0x1);
        const uint32_t hj = kOrderedIntegerFloat(nCost[j]);
        dup = dup || (hj < hi) || (hj == hi && j < i);
        peers &= peers - 1;
    }

    const bool valid = (hi != 0xffffffffu) && !dup && (bit == winBit);
    const uint32_t validMask = __ballot_sync(0xffffffff, valid);
    if(lane == 0)
    {
        sExchange[warp1 ? 5 : 4] = __popc(validMask);
    }
    const uint32_t ki = valid ? hi : 0xffffffffu;
    keys[i] = ki;
    __syncthreads();                                                   // barrier 2

    // Rank = the number of keys that order before this one: a lower cost, or the same cost
    // at a lower candidate index. "Same cost counts" is a strict compare against ki + 1 (a
    // survivor's key is below 0xffffffff, so that cannot wrap). For the other warp the tie
    // rule is the same for all 32 of its keys; only this warp's keys need it per lane.
    // (One __match_any_sync for the in-warp ties was measured: fewer instructions, 7% faster
    // with every SM full, but 10% slower at the converter's block counts, so not used.)
    const uint4 *k4 = reinterpret_cast<const uint4 *>(keys);
    const uint32_t kTie = ki + 1u;
    const uint32_t kOther = warp1 ? kTie : ki;
    const int otherBase = warp1 ? 0 : 8;
    const int ownBase = warp1 ? 8 : 0;
    uint32_t r = 0;
    #pragma unroll
    for(int q = 0; q < 8; q++)
    {
        const uint4 k = k4[otherBase + q];
        r += (k.x < kOther);
        r += (k.y < kOther);
        r += (k.z < kOther);
        r += (k.w < kOther);
    }
    #pragma unroll
    for(int q = 0; q < 8; q++)
    {
        const uint4 k = k4[ownBase + q];
        const int j = q << 2;
        r += (k.x < ((j + 0 < lane) ? kTie : ki));
        r += (k.y < ((j + 1 < lane) ? kTie : ki));
        r += (k.z < ((j + 2 < lane) ? kTie : ki));
        r += (k.w < ((j + 3 < lane) ? kTie : ki));
    }
    rank = (ki != 0xffffffffu) ? r : 0xffffffffu;

    noSurvivors = static_cast<int>(sExchange[4] + sExchange[5]);
    return (noSurvivors > 32) ? 32 : noSurvivors;
}

//-------------------------------------------------------------------------------------------
/* The step with its result written out: nPath[] receives every candidate's path and
   indices[] the survivors' candidate indices in cost order, 0xffffffff past the last one,
   both readable by every thread on return. nCost[] must hold each thread's own cost; no
   barrier is needed between writing it and this call. This is the form the unit tests
   drive; the run loop calls the core directly and keeps everything in registers. */
//-------------------------------------------------------------------------------------------

__device__ __forceinline__ int kSDMTrellisViterbiStep_V3_64Lane(uint32_t* __restrict__ nPath, int N, const uint32_t* __restrict__ cPath,
                                       const float* __restrict__ nCost, uint32_t* __restrict__ indices,
                                       uint32_t trellisMask, uint32_t& outputBit)
{
    const int i = threadIdx.x;
    float relCost;
    uint32_t path, rank;
    int noSurvivors;
    const int n = kSDMTrellisViterbiStepCore_V3_64Lane(N, cPath, nCost, nCost[i], trellisMask,
                                                       true, outputBit, relCost, path, rank, noSurvivors);
    nPath[i] = path;
    if(rank != 0xffffffffu)
    {
        indices[rank] = static_cast<uint32_t>(i);
    }
    if(i >= noSurvivors)
    {
        indices[i] = 0xffffffff;
    }
    __syncthreads();
    return n;
}

//-------------------------------------------------------------------------------------------

__device__ __forceinline__ int kSDMTrellisViterbiStep_64Lane(uint32_t* __restrict__ nPath, int N, const uint32_t* __restrict__ cPath, 
                                       const float* __restrict__ nCost, uint32_t* __restrict__ indices, 
                                       uint32_t trellisMask, int outputBit)
{
    const int i = threadIdx.x;

    // step path to next from current
    nPath[i] = (cPath[i >> 1] << 1) | ((i & 0x1) ? 1 : 0);
        
    // populate nStates array with next trellis state
    __shared__ __align__(16) uint32_t nStates[64];
    nStates[i] = nPath[i] & trellisMask;
    
    // prune state pairs
    kSDMTrellisPruneStatePairs_64Lane(nStates, indices, nCost, N);

    // remove indices whose output bit does not corrispond to this stage's output bit.
    int prevIdx = i >> 1;
    int bit = (cPath[prevIdx] & 0x80000000) ? 1 : 0;
    if(bit != outputBit)
    {
        indices[i] = 0xffffffff;
    }
    __syncthreads();
    
    // sort remaining candidates by cost
    kSDMTrellisRankSortCosts_64Lane(nCost[i], N, indices);

    // return number of new candidates after Viterbi step
    return kSDMTrellisFindNoCandidates(indices, N);
}

//-------------------------------------------------------------------------------------------
/* The min index is searched across (32 thread) 2 warps. The first part compares values 
   across the two warps before using the warp level instruction __shfl_xor_sync to sort
   across each warp separately. */
//-------------------------------------------------------------------------------------------

__device__ __forceinline__ int kSDMTrellisMinIndex_32Lane(const float*  __restrict__ vals, int N)
{
    const int lane = threadIdx.x;
    float best = (lane < N) ? vals[lane] : CUDART_INF_F;
    int idx = lane;

    #pragma unroll
    for(int mask = 16; mask > 0; mask >>= 1)
    {
        float oV = __shfl_xor_sync(0xffffffff, best, mask);
        int   oI = __shfl_xor_sync(0xffffffff,  idx, mask);
        if(oV < best || (oV == best && oI < idx))
        {
            best = oV;
            idx = oI;
        }
    }
    return idx;
}

//-------------------------------------------------------------------------------------------

__device__ __forceinline__ int kSDMTrellisMinIndex_64Lane(const float*  __restrict__ vals, int N)
{
    const int lane = threadIdx.x & 0x1f;
    const int iA = lane;
    const int iB = iA + 32;
    float vA = (iA < N) ? vals[iA] : CUDART_INF_F;
    float vB = (iB < N) ? vals[iB] : CUDART_INF_F;
    float best;
    int idx;

    if(vA < vB)
    {
        best = vA;
        idx = iA;
    }
    else
    {
        best = vB;
        idx = iB;
    }

    #pragma unroll
    for(int mask = 16; mask > 0; mask >>= 1)
    {
        float oV = __shfl_xor_sync(0xffffffff, best, mask);
        int   oI = __shfl_xor_sync(0xffffffff,  idx, mask);
        if(oV < best || (oV == best && oI < idx))
        {
            best = oV;
            idx = oI;
        }
    }
    return idx;
}

//-------------------------------------------------------------------------------------------

__global__ void kSDMTrellisRunOld(SDMTrellisDataCUDA *pTrellis, const float *inSamples, uint8_t *outData, int noSamples, bool isLSB, bool isLatencyOutput)
{
	int noBlockSamples = noSamples / gridDim.x;
	int startIdx = noBlockSamples * blockIdx.x;
	uint8_t *output = &outData[startIdx / 8];
	int endIdx = startIdx + noBlockSamples + 32;
	if(blockIdx.x > 0)
	{
		startIdx -= 32;
	}
	if(endIdx > noSamples)
	{
		endIdx = noSamples;
	}

    // 32 * 4 = 128 : S 128
    __shared__ __align__(16) uint32_t cPath[32];
    // 64 * 4 = 256 : S 384
    __shared__ __align__(16) uint32_t nPath[64];
    // 32 * 8 * 4 = 1024 : S 1408
    __shared__ __align__(16) float dMatrix[32 * 8];
    // 32 * 8 * 4 = 1024 : S 2432
    __shared__ __align__(16) float cState[32 * 8];
    // 32 * 4 = 256 : S 2688
    __shared__ __align__(16) float nStateA[64];
    // 32 * 4 = 128 : S 2816
    __shared__ __align__(16) float cCost[32];
    // 64 * 4 = 256 : S 3072
    __shared__ __align__(16) float nCost[64];
    // 64 * 4 = 256 : S 3328
    __shared__ __align__(16) uint32_t indices[64];

    float *pAFilter = &(pTrellis->filterA[0][0]);
    float *pGFilter = &(pTrellis->filterG[0][0]);

    int idxA[4], idxB[2], idxC[4];
    kSDMTrellisMMALayout_16x8x8(idxA, idxB, idxC);

    uint32_t bHiG[2], bLoG[2];
    kSDMTrellisLoadBFragments(pGFilter, idxB, bHiG, bLoG);

    float aC0, aC1;
    kSDMTrellisFilterAColumn0(pAFilter, idxC, aC0, aC1);

    kSDMTrellisLoadPaths(pTrellis, cPath);
    kSMDTrellisLoadStates(pTrellis, cState);
    kSDMTrellisLoadCosts(pTrellis, cCost);

    uint32_t trellisMask = (1 << pTrellis->order) - 1;
    int noCandidates = pTrellis->noCandidates;
    __syncthreads();

	const uint8_t maskMSB[8] = { 0x80, 0x40, 0x20, 0x10, 0x08, 0x04, 0x02, 0x01 };
	const uint8_t maskLSB[8] = { 0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80 };
    const uint8_t *mask = (isLSB) ? maskLSB : maskMSB;
    int noOutSamples = 0;
    int minCostIndex = 0;
    uint8_t dsd = 0;
    const float gain = pTrellis->gain;

    const int i = threadIdx.x;

#ifdef __SDMTRELLIS_DEBUG_PRINT_OUT
    for(int sampleIdx = 0; sampleIdx < __SDMTRELLIS_DEBUG_PRINT_NOSAMPLES; sampleIdx++)
#else
    for(int sampleIdx = startIdx; sampleIdx < endIdx; sampleIdx++)
#endif
    {
        float sample = inSamples[sampleIdx] * gain;

#ifdef __SDMTRELLIS_DEBUG_PRINT_OUT
		kSDMTrellisPrintDebugCurrent(sampleIdx, cPath, cCost, cState, noCandidates, sample);
#endif

        kSDMTrellisCalcStateAndCostFP32_64Lane(cState,
            bHiG, bLoG,
            idxA, idxC,
            dMatrix, nStateA,
            cCost, nCost,
            aC0, aC1, sample);

        // Each candidate from the current step produces 2 potential candidates
        noCandidates <<= 1;

        // Find the potential candiate with the least cost
        minCostIndex = kSDMTrellisMinIndex_64Lane(nCost, noCandidates);
        float minCost = nCost[minCostIndex];

        // Find the output bit for this step at latency=32 based upon the minimum cost
        int iA = minCostIndex >> 1;
        int outputBit = (cPath[iA] & 0x80000000) ? 1 : 0;

        // Perform Viterbi and get new candidates.
        noCandidates = kSDMTrellisViterbiStep_64Lane(nPath, noCandidates, cPath, nCost, indices, trellisMask, outputBit);

#ifdef __SDMTRELLIS_DEBUG_PRINT_OUT
		kSDMTrellisPrintDebugNext(sampleIdx, nPath, nCost, nStateA, dMatrix, noCandidates, sample);
#endif

        // Copy state and cost of next into current for next step
        if(i < noCandidates)
        {
            int sIdx = indices[i];
            int dIdx = i << 3;
            cCost[i] = nCost[sIdx] - minCost;
            cPath[i] = nPath[sIdx];
            cState[dIdx] = nStateA[sIdx];
            sIdx = (sIdx & 0xfffffffe) << 2;
            for(int j = 1; j < 8; j++)
            {
                cState[dIdx + j] = dMatrix[sIdx + j];
            }
        }

        if(i == 32 && (isLatencyOutput || sampleIdx >= 32))
        {
            if(outputBit)
            {
                dsd |= mask[noOutSamples & 0x7];
            }
            noOutSamples++;
            if(!(noOutSamples & 0x7))
            {
                output[(noOutSamples >> 3) - 1] = dsd;
                dsd = 0;
            }
        }
        __syncthreads();
    }
    
    if(i == 32 && blockIdx.x == (gridDim.x - 1))
    {
    	uint32_t lPath = cPath[0];
    	for(int j = 31; j >= 0; j--)
    	{
    		uint32_t lMask = 1 << j;
    		if(lPath & lMask)
    		{
    			dsd |= mask[noOutSamples & 0x7];
    		}
    		noOutSamples++;
            if(!(noOutSamples & 0x7))
            {
                output[(noOutSamples >> 3) - 1] = dsd;
                dsd = 0;
            }
    	}
    }
}

//-------------------------------------------------------------------------------------------

__device__ void kSDMTrellisRunOnBlock_32Lane(SDMTrellisDataCUDA *pTrellis, const float *in, uint8_t *out, int start, int to,
                                    uint32_t* __restrict__ cPath, float* __restrict__ cState, float* __restrict__ cCost,
                                    int& noCandidates)
{
    // 32
    __shared__ __align__(16) uint32_t nPath[32];
    // 16 * 8
    __shared__ __align__(16) float dMatrix[16 * 8];
    // 32
    __shared__ __align__(16) float nStateA[32];
    // 32
    __shared__ __align__(16) float nCost[32];
    // 32
    __shared__ __align__(16) uint32_t indices[32];

    float *pAFilter = &(pTrellis->filterA[0][0]);
    float *pGFilter = &(pTrellis->filterG[0][0]);

    int idxA[4], idxB[2], idxC[4];
    kSDMTrellisMMALayout_16x8x8(idxA, idxB, idxC);

    uint32_t bHiG[2], bLoG[2];
    kSDMTrellisLoadBFragments(pGFilter, idxB, bHiG, bLoG);

    float aC0, aC1;
    kSDMTrellisFilterAColumn0(pAFilter, idxC, aC0, aC1);

    uint32_t trellisMask = (1 << pTrellis->order) - 1;
    __syncwarp();

    int noOutSamples = 0;
    int minCostIndex = 0;
    const float gain = pTrellis->gain;

    const int i = threadIdx.x;

    for(int sampleIdx = start; sampleIdx < to; sampleIdx++)
    {
        float sample = in[sampleIdx] * gain;

        kSDMTrellisCalcStateAndCostFP32_32Lane(cState,
            bHiG, bLoG,
            idxA, idxC,
            dMatrix, nStateA,
            cCost, nCost,
            aC0, aC1, sample);

        // Each candidate from the current step produces 2 potential candidates
        noCandidates <<= 1;

        // Find the potential candiate with the least cost
        minCostIndex = kSDMTrellisMinIndex_32Lane(nCost, noCandidates);
        float minCost = nCost[minCostIndex];

        // Find the output bit for this step at latency=32 based upon the minimum cost
        int iA = minCostIndex >> 1;
        int outputBit = (cPath[iA] & 0x80000000) ? 1 : 0;

        // Perform Viterbi and get new candidates.
        noCandidates = kSDMTrellisViterbiStep_32Lane(nPath, noCandidates, cPath, nCost, indices, trellisMask, outputBit);

        // Copy state and cost of next into current for next step
        if(i < noCandidates)
        {
            int sIdx = indices[i];
            int dIdx = i << 3;
            cCost[i] = nCost[sIdx] - minCost;
            cPath[i] = nPath[sIdx];
            cState[dIdx] = nStateA[sIdx];
            sIdx = (sIdx & 0xfffffffe) << 2;
#pragma unroll
            for(int j = 1; j < 8; j++)
            {
                cState[dIdx + j] = dMatrix[sIdx + j];
            }
        }

        if(i == 0)
        {
            out[noOutSamples] = (outputBit) ? 0x01 : 0x00;
            noOutSamples++;
        }
        __syncwarp();
    }
}

//-------------------------------------------------------------------------------------------

__device__ void kSDMTrellisRunOnBlock_V2_32Lane(SDMTrellisDataCUDA *pTrellis, const float *in, uint8_t *out, int start, int to,
                                    uint32_t* __restrict__ cPath, float* __restrict__ cState, float* __restrict__ cCost,
                                    int& noCandidates)
{
    // 32
    __shared__ __align__(16) uint32_t nPath[32];
    // 16 * 8
    __shared__ __align__(16) float dMatrix[16 * 8];
    // 32
    __shared__ __align__(16) float nStateA[32];
    // 32
    __shared__ __align__(16) float nCost[32];
    // 32
    __shared__ __align__(16) uint32_t indices[32];

    float *pAFilter = &(pTrellis->filterA[0][0]);
    float *pGFilter = &(pTrellis->filterG[0][0]);

    int idxA[4], idxB[2], idxC[4];
    kSDMTrellisMMALayout_16x8x8(idxA, idxB, idxC);

    uint32_t bHiG[2], bLoG[2];
    kSDMTrellisLoadBFragments(pGFilter, idxB, bHiG, bLoG);

    float aC0, aC1;
    kSDMTrellisFilterAColumn0(pAFilter, idxC, aC0, aC1);

    uint32_t trellisMask = (1 << pTrellis->order) - 1;
    __syncwarp();

    int noOutSamples = 0;
    const float gain = pTrellis->gain;

    const int i = threadIdx.x;

    // The input is consumed 32 samples at a time: one coalesced load per chunk, with the
    // sample for each step broadcast from the owning lane by a shuffle. The output bit of
    // step k is parked in lane k and the chunk's 32 bytes are stored in one go, so the
    // per-step loop body has no global memory traffic at all.
    for(int base = start; base < to; base += 32)
    {
        const int count = min(32, to - base);
        const float inChunk = (i < count) ? in[base + i] * gain : 0.0f;
        uint8_t outBit = 0;

        for(int k = 0; k < count; k++)
        {
            const float sample = __shfl_sync(0xffffffff, inChunk, k);

            kSDMTrellisCalcStateAndCostFP32_32Lane(cState,
                bHiG, bLoG,
                idxA, idxC,
                dMatrix, nStateA,
                cCost, nCost,
                aC0, aC1, sample);

            // Each candidate from the current step produces 2 potential candidates
            noCandidates <<= 1;

            // Perform Viterbi and get new candidates.
            uint32_t outputBit;
            noCandidates = kSDMTrellisViterbiStep_V3_32Lane(nPath, noCandidates, cPath, nCost, indices, trellisMask, outputBit);
            if(i == k)
            {
                outBit = static_cast<uint8_t>(outputBit);
            }

            // Copy state and cost of next into current for next step.
            // (Measured 2026-12-06: a cooperative 4 x 32-word copy and a two-lanes-per-row
            // copy both reduce the stride-8 bank conflicts here but cost more issued
            // instructions / registers and were 7-14% slower than this per-lane row copy.)
            if(i < noCandidates)
            {
                int sIdx = indices[i];
                int dIdx = i << 3;
                float minCost = nCost[indices[0]];
                cCost[i] = nCost[sIdx] - minCost;
                cPath[i] = nPath[sIdx];
                cState[dIdx] = nStateA[sIdx];
                sIdx = (sIdx & 0xfffffffe) << 2;
#pragma unroll
                for(int j = 1; j < 8; j++)
                {
                    cState[dIdx + j] = dMatrix[sIdx + j];
                }
            }
            __syncwarp();
        }

        if(i < count)
        {
            out[noOutSamples + i] = outBit;
        }
        noOutSamples += count;
    }
}

//-------------------------------------------------------------------------------------------

__device__ void kSDMTrellisRunOnBlock_64Lane(SDMTrellisDataCUDA *pTrellis, const float *in, uint8_t *out, int start, int to,
                                    uint32_t* __restrict__ cPath, float* __restrict__ cState, float* __restrict__ cCost,
                                    int& noCandidates)
{
    // 64 * 4 = 256 : S 256
    __shared__ __align__(16) uint32_t nPath[64];
    // 32 * 8 * 4 = 1024 : S 1280
    __shared__ __align__(16) float dMatrix[32 * 8];
    // 32 * 4 = 256 : S 1536
    __shared__ __align__(16) float nStateA[64];
    // 64 * 4 = 256 : S 1792
    __shared__ __align__(16) float nCost[64];
    // 64 * 4 = 256 : S 2048
    __shared__ __align__(16) uint32_t indices[64];

    float *pAFilter = &(pTrellis->filterA[0][0]);
    float *pGFilter = &(pTrellis->filterG[0][0]);

    int idxA[4], idxB[2], idxC[4];
    kSDMTrellisMMALayout_16x8x8(idxA, idxB, idxC);

    uint32_t bHiG[2], bLoG[2];
    kSDMTrellisLoadBFragments(pGFilter, idxB, bHiG, bLoG);

    float aC0, aC1;
    kSDMTrellisFilterAColumn0(pAFilter, idxC, aC0, aC1);

    uint32_t trellisMask = (1 << pTrellis->order) - 1;
    __syncthreads();

    int noOutSamples = 0;
    int minCostIndex = 0;
    const float gain = pTrellis->gain;

    const int i = threadIdx.x;

    for(int sampleIdx = start; sampleIdx < to; sampleIdx++)
    {
        float sample = in[sampleIdx] * gain;

        kSDMTrellisCalcStateAndCostFP32_64Lane(cState,
            bHiG, bLoG,
            idxA, idxC,
            dMatrix, nStateA,
            cCost, nCost,
            aC0, aC1, sample);

        // Each candidate from the current step produces 2 potential candidates
        noCandidates <<= 1;

        // Find the potential candiate with the least cost
        minCostIndex = kSDMTrellisMinIndex_64Lane(nCost, noCandidates);
        float minCost = nCost[minCostIndex];

        // Find the output bit for this step at latency=32 based upon the minimum cost
        int iA = minCostIndex >> 1;
        int outputBit = (cPath[iA] & 0x80000000) ? 1 : 0;

        // Perform Viterbi and get new candidates.
        noCandidates = kSDMTrellisViterbiStep_64Lane(nPath, noCandidates, cPath, nCost, indices, trellisMask, outputBit);

        // Copy state and cost of next into current for next step
        if(i < noCandidates)
        {
            int sIdx = indices[i];
            int dIdx = i << 3;
            cCost[i] = nCost[sIdx] - minCost;
            cPath[i] = nPath[sIdx];
            cState[dIdx] = nStateA[sIdx];
            sIdx = (sIdx & 0xfffffffe) << 2;

#pragma unroll
            for(int j = 1; j < 8; j++)
            {
                cState[dIdx + j] = dMatrix[sIdx + j];
            }
        }

        if(i == 32)
        {
            out[noOutSamples] = (outputBit) ? 0x01 : 0x00;
            noOutSamples++;
        }
        __syncthreads();
    }
}

//-------------------------------------------------------------------------------------------
/* The 64-thread (two warp) form of kSDMTrellisRunOnBlock_V2_32Lane: the V3 Viterbi step in
   place of the min-index search, prune and rank sort, and the same 32-sample chunked input
   and output. Both warps load the same 32 input samples, so each can broadcast the step's
   sample to its own lanes by a shuffle; the output bit of step k is parked in thread k of
   warp 0, which stores the chunk's 32 bytes.
   The step core is called directly and everything a thread needs for the copy into the
   next step stays in its registers: its candidate's cost, path, first state and rank. A
   surviving thread writes its own row straight to its rank, so there is no index list, no
   gather through one, and the copy is shared by both warps. The core's first barrier
   doubles as the one after the cost calculation: three block barriers per sample step. */
//-------------------------------------------------------------------------------------------

__device__ void kSDMTrellisRunOnBlock_V2_64Lane(SDMTrellisDataCUDA *pTrellis, const float *in, uint8_t *out, int start, int to,
                                    uint32_t* __restrict__ cPath, float* __restrict__ cState, float* __restrict__ cCost,
                                    int& noCandidates)
{
    // 32 * 8
    __shared__ __align__(16) float dMatrix[32 * 8];
    // 64
    __shared__ __align__(16) float nCost[64];

    float *pAFilter = &(pTrellis->filterA[0][0]);
    float *pGFilter = &(pTrellis->filterG[0][0]);

    int idxA[4], idxB[2], idxC[4];
    kSDMTrellisMMALayout_16x8x8(idxA, idxB, idxC);

    uint32_t bHiG[2], bLoG[2];
    kSDMTrellisLoadBFragments(pGFilter, idxB, bHiG, bLoG);

    float aC0, aC1;
    kSDMTrellisFilterAColumn0(pAFilter, idxC, aC0, aC1);

    uint32_t trellisMask = (1 << pTrellis->order) - 1;
    __syncthreads();

    int noOutSamples = 0;
    const float gain = pTrellis->gain;

    const int i = threadIdx.x;
    const int lane = i & 0x1f;
    // This thread's candidate row in dMatrix (candidates 2r and 2r + 1 share row r).
    const int mIdx = (i >> 1) << 3;

    for(int base = start; base < to; base += 32)
    {
        const int count = min(32, to - base);
        const float inChunk = (lane < count) ? in[base + lane] * gain : 0.0f;
        uint32_t outBit = 0;

        for(int k = 0; k < count; k++)
        {
            const float sample = __shfl_sync(0xffffffff, inChunk, k);

            // No barrier here: the Viterbi step's first one publishes nCost / dMatrix.
            const float cost = kSDMTrellisCalcStateAndCostNoSyncFP32_64Lane(cState,
                bHiG, bLoG,
                idxA, idxC,
                dMatrix,
                cCost, nCost,
                aC0, aC1, sample);

            // Each candidate from the current step produces 2 potential candidates
            noCandidates <<= 1;

            // Perform Viterbi and get new candidates. Thread k of warp 0 keeps step k's output bit.
            uint32_t path, rank;
            float relCost;
            int noSurvivors;
            noCandidates = kSDMTrellisViterbiStepCore_V3_64Lane(noCandidates, cPath, nCost, cost, trellisMask,
                                                                (i == k), outBit, relCost, path, rank, noSurvivors);

            // Copy state and cost of next into current for next step: each of the (at most 32)
            // kept survivors writes its own candidate to the slot of its rank. A thread that
            // did not survive has rank 0xffffffff and fails the unsigned compare. The first
            // state is the row's first element with this candidate's +/- 1 added.
            if(rank < static_cast<uint32_t>(noCandidates))
            {
                const int dIdx = rank << 3;
                cCost[rank] = relCost;
                cPath[rank] = path;
                cState[dIdx] = dMatrix[mIdx] + ((i & 0x1) ? -1.0f : 1.0f);
#pragma unroll
                for(int j = 1; j < 8; j++)
                {
                    cState[dIdx + j] = dMatrix[mIdx + j];
                }
            }
            __syncthreads();
        }

        if(i < count)
        {
            out[noOutSamples + i] = static_cast<uint8_t>(outBit);
        }
        noOutSamples += count;
    }
}

//-------------------------------------------------------------------------------------------

__device__ double kSDMTrellisIntegratorInvariant(const SDMTrellisDataCUDA *pTrellis)
{
    const double g0 = 0.0 - static_cast<double>(pTrellis->filterG[1][0]);
    const double g2 = 0.0 - static_cast<double>(pTrellis->filterG[3][2]);
    const double g4 = 0.0 - static_cast<double>(pTrellis->filterG[5][4]);
    const double sA = static_cast<double>(pTrellis->states[0][0][0]);
    const double sB = static_cast<double>(pTrellis->states[0][0][2]);
    const double sC = static_cast<double>(pTrellis->states[0][0][4]);
    const double sD = static_cast<double>(pTrellis->states[0][0][8]);
    double val = sA + (g0 * sB) + (g0 * g2 * sC) + (g0 * g2 * g4 * sD);
    return val;
}

//-------------------------------------------------------------------------------------------

__device__ __forceinline__ float kSDMTrellisWarpSum(float v)
{
    #pragma unroll
    for(int offset = 16; offset > 0; offset >>= 1)
    {
        v += __shfl_xor_sync(0xffffffff, v, offset);
    }
    return v;
}

//-------------------------------------------------------------------------------------------

__device__ __forceinline__ double kSDMTrellisWarpSumDouble(double v)
{
    #pragma unroll
    for(int offset = 16; offset > 0; offset >>= 1)
    {
        v += __shfl_xor_sync(0xffffffff, v, offset);
    }
    return v;
}

//-------------------------------------------------------------------------------------------
/* One partial sum of the gained input per trellis block, covering [block[b].start,
   block[b+1].start). Launched with c_SDMTrellisPartialSumThreads threads per block ahead of
   the trellis kernel; it streams the input exactly once across the grid.

   The first integrator of block b used to be computed inside the trellis kernel by summing
   the input from sample 0 to block[b].start one warp-load at a time. That is O(start) serial
   work per block, so the last block walked the whole input at one L2 round trip per 32
   samples and set the kernel's run time on its own; the trellis loop was hidden under it. */
//-------------------------------------------------------------------------------------------

constexpr int c_SDMTrellisPartialSumThreads = 256;

__global__ void kSDMTrellisBlockPartialSums(SDMTrellisBlockDataCUDA *pBlock, const float *in)
{
    __shared__ double warpSums[c_SDMTrellisPartialSumThreads >> 5];

    const int b = blockIdx.x;
    const int noBlocks = pBlock->noBlocks;
    double acc = 0.0;

    if(b < noBlocks)
    {
        const double gain = static_cast<double>(pBlock->trellis.gain);
        const int from = pBlock->block[b].start;
        const int to = (b + 1 < noBlocks) ? pBlock->block[b + 1].start : from;
        for(int pos = from + threadIdx.x; pos < to; pos += blockDim.x)
        {
            acc += static_cast<double>(in[pos]) * gain;
        }
    }

    acc = kSDMTrellisWarpSumDouble(acc);
    if((threadIdx.x & 0x1f) == 0)
    {
        warpSums[threadIdx.x >> 5] = acc;
    }
    __syncthreads();

    if(threadIdx.x < 32)
    {
        acc = (threadIdx.x < (blockDim.x >> 5)) ? warpSums[threadIdx.x] : 0.0;
        acc = kSDMTrellisWarpSumDouble(acc);
        if(threadIdx.x == 0 && b < noBlocks)
        {
            pBlock->partialSum[b] = acc;
        }
    }
}

//-------------------------------------------------------------------------------------------

static bool sdmTrellisLaunchPartialSums(SDMTrellisBlockDataCUDA *pBlock, const float *in, int noBlocks)
{
    // Discard any non-sticky error left behind by earlier, unrelated calls so that only
    // this launch is judged.
    (void)cudaGetLastError();
    kSDMTrellisBlockPartialSums<<<noBlocks, c_SDMTrellisPartialSumThreads>>>(pBlock, in);
    return (cudaGetLastError() == cudaSuccess);
}

//-------------------------------------------------------------------------------------------
/* First integrator value for this block from the per-block partial sums: at most
   c_SDMTrellisMaxNoBlocks doubles, 32 lanes wide. Every warp of the block computes the same
   value, so the 32 and 64 lane kernels share it. */
//-------------------------------------------------------------------------------------------

__device__ double kSDMTrellisFirstIntegrator(const SDMTrellisBlockDataCUDA *pTrellis)
{
    const int i = threadIdx.x & 0x1f;
    double w = 0.0;

    if(blockIdx.x > 0 && blockIdx.x < pTrellis->noBlocks)
    {
        const int start = pTrellis->block[blockIdx.x].start;
        double prefix = 0.0;
        for(int b = i; b < blockIdx.x; b += 32)
        {
            prefix += pTrellis->partialSum[b];
        }
        prefix = kSDMTrellisWarpSumDouble(prefix);

        const double J0 = kSDMTrellisIntegratorInvariant(&pTrellis->trellis);
        w = fmod(J0 + prefix - static_cast<double>(start & 1), 2.0);
        if(w >= 1.0)
        {
            w -= 2.0;
        }
        else if(w < -1.0)
        {
            w += 2.0;
        }
    }
    return w;
}

//-------------------------------------------------------------------------------------------

__device__ double kSDMTrellisFirstIntegrator_32Lane(const SDMTrellisBlockDataCUDA *pTrellis, const float *in)
{
    (void)in;
    return kSDMTrellisFirstIntegrator(pTrellis);
}

//-------------------------------------------------------------------------------------------

__device__ double kSDMTrellisFirstIntegrator_64Lane(const SDMTrellisBlockDataCUDA *pTrellis, const float *in)
{
    (void)in;
    return kSDMTrellisFirstIntegrator(pTrellis);
}

//-------------------------------------------------------------------------------------------

__device__ void kSDMTrellisRun_Device_32Lane(SDMTrellisBlockDataCUDA *pBlock,  const float *in, SDMTrellisBlockOutputCUDA *pOutput,
    bool isV2)
{
    SDMTrellisDataCUDA *pTrellis = &pBlock->trellis;

    // 16
    __shared__ __align__(16) uint32_t cPath[16];
    // 16 * 8 
    __shared__ __align__(16) float cState[16 * 8];
    // 16
    __shared__ __align__(16) float cCost[16];

    int noCandidates;
    if(blockIdx.x == 0)
    {
        kSDMTrellisLoadPaths(pTrellis, cPath);
        kSMDTrellisLoadStates(pTrellis, cState);
        kSDMTrellisLoadCosts(pTrellis, cCost);
        noCandidates = pTrellis->noCandidates;
    }
    else
    {
        double firstIntegrator = kSDMTrellisFirstIntegrator_32Lane(pBlock, in);
        kSDMTrellisInitPaths(cPath);
        kSMDTrellisInitStates(cState, firstIntegrator);
        kSDMTrellisInitCosts(cCost);
        noCandidates = 1;
    }
    __syncthreads();

    int start = pBlock->block[blockIdx.x].start;
    int to = pBlock->block[blockIdx.x].to;
    uint8_t *out = pOutput->data[blockIdx.x];
    assert(pOutput->allocated >= (to - start));

    if(isV2)
    {
        kSDMTrellisRunOnBlock_V2_32Lane(&pBlock->trellis, in, out, start, to,
            cPath, cState, cCost, noCandidates);
    }
    else
    {
        kSDMTrellisRunOnBlock_32Lane(&pBlock->trellis, in, out, start, to,
            cPath, cState, cCost, noCandidates);
    }
    
    if(blockIdx.x == (pBlock->noBlocks - 1))
    {
        pTrellis = &pBlock->lastTrellis;
        kSDMTrellisSavePaths(pTrellis, cPath);
        kSMDTrellisSaveStates(pTrellis, cState);
        kSDMTrellisSaveCosts(pTrellis, cCost);
        if(threadIdx.x == 0)
        {
            pTrellis->noCandidates = noCandidates;
        }
    }
}

//-------------------------------------------------------------------------------------------

__global__ void kSDMTrellisRun_32Lane(SDMTrellisBlockDataCUDA *pBlock,  const float *in, SDMTrellisBlockOutputCUDA *pOutput)
{
    kSDMTrellisRun_Device_32Lane(pBlock, in, pOutput, false);
}

//-------------------------------------------------------------------------------------------

__global__ void kSDMTrellisRun_V2_32Lane(SDMTrellisBlockDataCUDA *pBlock,  const float *in, SDMTrellisBlockOutputCUDA *pOutput)
{
    kSDMTrellisRun_Device_32Lane(pBlock, in, pOutput, true);
}

//-------------------------------------------------------------------------------------------

__device__ void kSDMTrellisRun_Device_64Lane(SDMTrellisBlockDataCUDA *pBlock,  const float *in, SDMTrellisBlockOutputCUDA *pOutput,
    bool isV2)
{
    SDMTrellisDataCUDA *pTrellis = &pBlock->trellis;

    // 32 * 4 = 128 : S 1152
    __shared__ __align__(16) uint32_t cPath[32];
    // 32 * 8 * 4 = 1024 : S 4480
    __shared__ __align__(16) float cState[32 * 8];
    // 32 * 4 = 128 : S 4864
    __shared__ __align__(16) float cCost[32];

    int noCandidates;
    if(blockIdx.x == 0)
    {
        kSDMTrellisLoadPaths(pTrellis, cPath);
        kSMDTrellisLoadStates(pTrellis, cState);
        kSDMTrellisLoadCosts(pTrellis, cCost);
        noCandidates = pTrellis->noCandidates;
    }
    else
    {
        double firstIntegrator = kSDMTrellisFirstIntegrator_64Lane(pBlock, in);
        kSDMTrellisInitPaths(cPath);
        kSMDTrellisInitStates(cState, firstIntegrator);
        kSDMTrellisInitCosts(cCost);
        noCandidates = 1;
    }
    __syncthreads();

    int start = pBlock->block[blockIdx.x].start;
    int to = pBlock->block[blockIdx.x].to;
    uint8_t *out = pOutput->data[blockIdx.x];
    assert(pOutput->allocated >= (to - start));

    if(isV2)
    {
        kSDMTrellisRunOnBlock_V2_64Lane(&pBlock->trellis, in, out, start, to,
            cPath, cState, cCost, noCandidates);
    }
    else
    {
        kSDMTrellisRunOnBlock_64Lane(&pBlock->trellis, in, out, start, to,
            cPath, cState, cCost, noCandidates);
    }

    if(blockIdx.x == (pBlock->noBlocks - 1))
    {
        pTrellis = &pBlock->lastTrellis;
        kSDMTrellisSavePaths(pTrellis, cPath);
        kSMDTrellisSaveStates(pTrellis, cState);
        kSDMTrellisSaveCosts(pTrellis, cCost);
        if(threadIdx.x == 0)
        {
            pTrellis->noCandidates = noCandidates;
        }
    }
}

//-------------------------------------------------------------------------------------------

__global__ void kSDMTrellisRun_64Lane(SDMTrellisBlockDataCUDA *pBlock,  const float *in, SDMTrellisBlockOutputCUDA *pOutput)
{
    kSDMTrellisRun_Device_64Lane(pBlock, in, pOutput, false);
}

//-------------------------------------------------------------------------------------------

__global__ void kSDMTrellisRun_V2_64Lane(SDMTrellisBlockDataCUDA *pBlock,  const float *in, SDMTrellisBlockOutputCUDA *pOutput)
{
    kSDMTrellisRun_Device_64Lane(pBlock, in, pOutput, true);
}

//-------------------------------------------------------------------------------------------

__device__ __forceinline__ void kSDMTrellisStepSpliceFilter(float* __restrict__ z, const float xSample, 
    const float4 matrixB0[4],
    const float coeffA[2][4], const float coeffB[2][4])
{
    const int bIdx = threadIdx.x >> 3;
    const int zIdx = bIdx << 3;
    const int vIdx = (threadIdx.x >> 1) & 0x3;
    float b, c, d; 

    switch(vIdx)
    {
        case 0:
            b = 0.0f;
            c = 0.0f;
            d = 0.0f;
            break;
        case 1:
            b = z[zIdx + 0];
            c = 0.0f;
            d = 0.0f;
            break;
        case 2:
            b = z[zIdx + 0];
            c = z[zIdx + 2];
            d = 0.0f;
            break;
        case 3:
            b = z[zIdx + 0];
            c = z[zIdx + 2];
            d = z[zIdx + 4];
            break;
    }
    float y = z[zIdx + (vIdx << 1)];
    y = fmaf(xSample, matrixB0[vIdx].x, y);
    y = fmaf(b, matrixB0[vIdx].y, y);
    y = fmaf(c, matrixB0[vIdx].z, y);
    y = fmaf(d, matrixB0[vIdx].w, y);

    float yDown = __shfl_up_sync(0xffffffff, y, 2);
    float in = (vIdx > 0) ? yDown : xSample;

    const int cIdx = threadIdx.x & 0x1;
    float zN = coeffB[cIdx][vIdx] * in;
    zN = fmaf(coeffA[cIdx][vIdx], y, zN);
    if(!cIdx)
    {
        zN += z[zIdx + (2 * vIdx) + 1];
    }
    __syncwarp();

    z[threadIdx.x] = zN;
    __syncwarp();
}

//-------------------------------------------------------------------------------------------

__device__ __forceinline__ float kSDMTrellisSpliceEnergy(const float*__restrict__ z, const float gramian[8][8])
{
    const int bIdx = threadIdx.x >> 3;
    const int iIdx = threadIdx.x & 0x7;
    const int zIdx = bIdx << 3;

    float t = gramian[iIdx][0] * z[zIdx + 0];
    #pragma unroll
    for(int i = 1; i < 8; i++)
    {
        t = fmaf(gramian[iIdx][i], z[zIdx + i], t);
    }
    t *= z[zIdx + iIdx];
    
    float e = t;
    e += __shfl_xor_sync(0xffffffff, e, 4);
    e += __shfl_xor_sync(0xffffffff, e, 2);
    e += __shfl_xor_sync(0xffffffff, e, 1);
    return e;
}

//-------------------------------------------------------------------------------------------

__device__ void kSDMTrellisLoadSpliceFilterCoefficients(const SDMTrellisSpliceFilterCUDA *filter, float4 matrixB0[4], 
    float coeffA[2][4], float coeffB[2][4], float gramian[8][8])
{
    if(threadIdx.x < 4)
    {
        matrixB0[threadIdx.x].x = filter->b0Matrix[0][threadIdx.x];
        matrixB0[threadIdx.x].y = filter->b0Matrix[1][threadIdx.x];
        matrixB0[threadIdx.x].z = filter->b0Matrix[2][threadIdx.x];
        matrixB0[threadIdx.x].w = filter->b0Matrix[3][threadIdx.x];
        coeffA[0][threadIdx.x] = 0.0f - filter->a1[threadIdx.x];
        coeffA[1][threadIdx.x] = 0.0f - filter->a2[threadIdx.x];
        coeffB[0][threadIdx.x] = filter->b1[threadIdx.x];
        coeffB[1][threadIdx.x] = filter->b2[threadIdx.x];
    }
    float *gD = reinterpret_cast<float *>(&gramian[0][0]);
    const float *gS = reinterpret_cast<const float *>(&filter->gramian[0][0]);
    const int gIdx = threadIdx.x << 1;
    gD[gIdx + 0] = gS[gIdx + 0];
    gD[gIdx + 1] = gS[gIdx + 1];
}

//-------------------------------------------------------------------------------------------

__device__ int kSDMTrellisFindMaxRange(int start, int to, int blk, int noSplices)
{
    const int i = threadIdx.x;
    __shared__ __align__(16) int range[4];
    if(!(i & 0x7))
    {
        range[(i >> 3) & 0x3] = (blk < noSplices) ? to - start : 0;
    }
    __syncwarp();

    int rangeMax = range[0];
    for(int pos = 1; pos < 4; pos++)
    {
        if(range[pos] > rangeMax)
        {
            rangeMax = range[pos];
        }
    }
    return rangeMax;
}

//-------------------------------------------------------------------------------------------

__global__ void kSDMTrellisFindSplices(SDMTrellisBlockDataCUDA *pBlock, SDMTrellisBlockOutputCUDA *pOutput)
{
    __shared__ __align__(16) float4 matrixB0[4];
    __shared__ __align__(16) float coeffA[2][4], coeffB[2][4];
    __shared__ __align__(16) float gramian[8][8];
    kSDMTrellisLoadSpliceFilterCoefficients(&pBlock->spliceFilter, matrixB0, coeffA, coeffB, gramian);

    const int noBlocks = pBlock->noBlocks;
    const int noSplices = noBlocks - 1;
    const int i = threadIdx.x;
    const int blk = (blockIdx.x << 2) + (i >> 3);

    // bitsA and bitsB pointer addresses are adjusted such that absolute sample postion can be used.
    const int startA = (blk < noSplices) ? pBlock->block[blk + 0].start : 0;
    const int startB = (blk < noSplices) ? pBlock->block[blk + 1].start : 0;
    const uint8_t *bitsA = pOutput->data[blk + 0] - startA;
    const uint8_t *bitsB = pOutput->data[blk + 1] - startB;
    int from = pBlock->block[blk].to - pBlock->overlay;
    int to = pBlock->block[blk].to;

    int start = from - pBlock->preroll;
    if(start < startA)
        start = startA;
    if(start < startB)
        start = startB;

    // As each of the 4 of the (8-block threads) in the warp all need to process the
    // filter step together because of the __syncwarp()
    int rangeMax = kSDMTrellisFindMaxRange(start, to, blk, noSplices);

    __shared__ __align__(16) float z[32];
    z[i] = 0.0f;
    __syncwarp();

    float minEnergy = CUDART_INF_F;
    int best = (from + to) >> 1;

    for(int idx = 0; idx < rangeMax; idx++)
    {
        float d;
        int n = idx + start;
        // The energy reduction uses __shfl_xor_sync with a full warp mask, so it must be executed
        // by all 32 threads together and cannot sit inside a branch that only some 8-thread
        // groups take (e.g. the last CUDA block where blk >= noSplices for some groups).
        float e = kSDMTrellisSpliceEnergy(z, gramian);
        if(n < to && blk < noSplices)
        {
            if(n >= from && e < minEnergy)
            {
                minEnergy = e;
                best = n;
            }
            d = 2.0f * static_cast<float>(static_cast<int>(bitsB[n]) - static_cast<int>(bitsA[n]));
        }
        else
        {
            d = 0.0f;
        }
        kSDMTrellisStepSpliceFilter(z, d, matrixB0, coeffA, coeffB);
    }

    if((i & 0x7) == 0 && blk < noSplices)
    {
        pBlock->block[blk].splice = best;
        pBlock->block[blk].minEnergy = minEnergy;
    }
}

//-------------------------------------------------------------------------------------------

__global__ void kSDMTrellisPack(const SDMTrellisBlockDataCUDA *pBlock, const SDMTrellisBlockOutputCUDA *pOutput,
    uint8_t *out, int noOutSamples, bool isLSB)
{
    const uint8_t maskMSB[8] = { 0x80, 0x40, 0x20, 0x10, 0x08, 0x04, 0x02, 0x01 };
    const uint8_t maskLSB[8] = { 0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80 };
    const uint8_t *mask = (isLSB) ? maskLSB : maskMSB;
    const int noBlocks = pBlock->noBlocks;
    const int idx = threadIdx.x + (blockIdx.x * blockDim.x);
    
    if(idx < noOutSamples)
    {
        int from = idx << 3;
        int end = -1;
        int blk = 0;
        uint8_t val = 0;
        const uint8_t *bits = nullptr;
        for(int oPos = 0; oPos < 8; oPos++)
        {
            int iPos = from + oPos;
            
            if(end < 0 || iPos >= end)
            {
                while(blk < noBlocks)
                {
                    end = (blk < (noBlocks - 1)) ? pBlock->block[blk].splice : pBlock->block[blk].to;
                    if(iPos >= end)
                    {
                        blk++;
                    }
                    else
                    {
                        break;
                    }
                }
                if(blk < noBlocks)
                {
                    bits = pOutput->data[blk] - pBlock->block[blk].start;
                }
                else
                {
                    bits = nullptr;
                }
            }

            if(bits != nullptr)
            {
                if(bits[iPos])
                {
                    val |= mask[oPos];
                }
            }
        }
        out[idx] = val;
    }
}

//-------------------------------------------------------------------------------------------
// Supporting kernels for unit testing
//-------------------------------------------------------------------------------------------

__global__ void kSDMTrellisTestCalcStateAndCostFP32_32Lane(SDMTrellisDataCUDA *pTrellis, float xSample)
{
    float *pAFilter = &(pTrellis->filterA[0][0]);
    float *pGFilter = &(pTrellis->filterG[0][0]);

    int idxA[4], idxB[2], idxC[4];
    kSDMTrellisMMALayout_16x8x8(idxA, idxB, idxC);

    uint32_t bHiG[2], bLoG[2];
    kSDMTrellisLoadBFragments(pGFilter, idxB, bHiG, bLoG);

    float aC0, aC1;
    kSDMTrellisFilterAColumn0(pAFilter, idxC, aC0, aC1);

    __shared__ __align__(16) float dMatrix[16 * 8];
    __shared__ __align__(16) float cState[16 * 8];
    __shared__ __align__(16) float nStateA[32];
    __shared__ __align__(16) float cCost[16];
    __shared__ __align__(16) float nCost[32];

    kSMDTrellisLoadStates(pTrellis, cState);
    kSDMTrellisLoadCosts(pTrellis, cCost);
    __syncwarp();

    kSDMTrellisCalcStateAndCostFP32_32Lane(cState,
        bHiG, bLoG,
        idxA, idxC,
        dMatrix, nStateA,
        cCost, nCost,
        aC0, aC1, xSample);
    
    int dIdx = (threadIdx.x & 0xfffffffe) << 2;
    pTrellis->states[1][threadIdx.x][0] = nStateA[threadIdx.x];
    for(int i = 1; i < 8; i++)
    {
        pTrellis->states[1][threadIdx.x][i] = dMatrix[dIdx + i];
    }

    pTrellis->cost[threadIdx.x] = nCost[threadIdx.x];
}

//-------------------------------------------------------------------------------------------

__global__ void kSDMTrellisTestCalcStateAndCostFP32_64Lane(SDMTrellisDataCUDA *pTrellis, float xSample)
{
    float *pAFilter = &(pTrellis->filterA[0][0]);
    float *pGFilter = &(pTrellis->filterG[0][0]);

    int idxA[4], idxB[2], idxC[4];
    kSDMTrellisMMALayout_16x8x8(idxA, idxB, idxC);

    uint32_t bHiG[2], bLoG[2];
    kSDMTrellisLoadBFragments(pGFilter, idxB, bHiG, bLoG);

    float aC0, aC1;
    kSDMTrellisFilterAColumn0(pAFilter, idxC, aC0, aC1);

    __shared__ __align__(16) float dMatrix[32 * 8];
    __shared__ __align__(16) float cState[32 * 8];
    __shared__ __align__(16) float nStateA[64];
    __shared__ __align__(16) float cCost[32];
    __shared__ __align__(16) float nCost[64];

    kSMDTrellisLoadStates(pTrellis, cState);
    kSDMTrellisLoadCosts(pTrellis, cCost);
    __syncthreads();

    kSDMTrellisCalcStateAndCostFP32_64Lane(cState,
        bHiG, bLoG,
        idxA, idxC,
        dMatrix, nStateA,
        cCost, nCost,
        aC0, aC1, xSample);
    
    int dIdx = (threadIdx.x & 0xfffffffe) << 2;
    pTrellis->states[1][threadIdx.x][0] = nStateA[threadIdx.x];
    for(int i = 1; i < 8; i++)
    {
        pTrellis->states[1][threadIdx.x][i] = dMatrix[dIdx + i];
    }

    pTrellis->cost[threadIdx.x] = nCost[threadIdx.x];
}

//-------------------------------------------------------------------------------------------

__global__ void kSDMTrellisTestRankSortPath(SDMTrellisDataCUDA *pTrellis, bool is32Lane)
{
    const int i = threadIdx.x;
    uint32_t state = pTrellis->path[i];
    int N = pTrellis->noCandidates;
    __shared__ __align__(16) uint32_t order[64];
    if(is32Lane)
    {
        kSDMTrellisRankSortPath_32Lane(state, N, order);
    }
    else
    {
        kSDMTrellisRankSortPath_64Lane(state, N, order);
    }
    if(i < N)
    {
        pTrellis->path[i] = pTrellis->path[order[i]];
    }
}

//-------------------------------------------------------------------------------------------

__global__ void kSDMTrellisTestFindNoCandidates(SDMTrellisDataCUDA *pTrellis)
{
	const int i = threadIdx.x;
	__shared__ __align__(16) uint32_t indices[64];
	indices[i] = pTrellis->path[i];
	pTrellis->path[i] = kSDMTrellisFindNoCandidates(indices, pTrellis->noCandidates);
}

//-------------------------------------------------------------------------------------------

__global__ void kSDMTrellisTestPruneStatePairs(SDMTrellisDataCUDA *pTrellis, bool is32Lane)
{
    __shared__ float cost[64];
    __shared__ uint32_t states[64];
    __shared__ uint32_t indices[64];
    int N = pTrellis->noCandidates;

    if(threadIdx.x < N)
    {
        cost[threadIdx.x] = pTrellis->cost[threadIdx.x];
        states[threadIdx.x] = pTrellis->path[threadIdx.x];
    }
    __syncthreads();
    
    if(is32Lane)
    {
        kSDMTrellisPruneStatePairs_32Lane(states, indices, cost, N);
    }
    else
    {
        kSDMTrellisPruneStatePairs_64Lane(states, indices, cost, N);
    }
    
    if(threadIdx.x < N)
    {
        pTrellis->path[threadIdx.x] = indices[threadIdx.x];
    }
}

//-------------------------------------------------------------------------------------------

__global__ void kSDMTrellisTestPruneStatePairs_V2(SDMTrellisDataCUDA *pTrellis)
{
    extern __shared__ sdm_statebin_t stateBin[];

    __shared__ float cost[64];
    __shared__ uint32_t states[64];
    __shared__ uint32_t indices[64];
    int N = pTrellis->noCandidates;

    if(threadIdx.x < N)
    {
        cost[threadIdx.x] = pTrellis->cost[threadIdx.x];
        states[threadIdx.x] = pTrellis->path[threadIdx.x];
    }
    __syncthreads();
    
    kSDMTrellisPruneStatePairs_V2_32Lane(states, indices, cost, N, stateBin);
    
    if(threadIdx.x < N)
    {
        pTrellis->path[threadIdx.x] = indices[threadIdx.x];
    }
}

//-------------------------------------------------------------------------------------------

__global__ void kTestSDMTrellisRankSortCosts(SDMTrellisDataCUDA *pTrellis, bool is32Lane)
{
    __shared__ float cost[64];
    __shared__ uint32_t order[64];
    int N = pTrellis->noCandidates;

    if(threadIdx.x < N)
    {
        cost[threadIdx.x] = pTrellis->cost[threadIdx.x];
        order[threadIdx.x] = threadIdx.x;
    }
    __syncthreads();

    if(is32Lane)
    {
        kSDMTrellisRankSortCosts_32Lane(cost[threadIdx.x], N, order);
    }
    else
    {
        kSDMTrellisRankSortCosts_64Lane(cost[threadIdx.x], N, order);
    }
    pTrellis->path[threadIdx.x] = order[threadIdx.x];
}

//-------------------------------------------------------------------------------------------

__global__ void kTestSDMTrellisRankSortCostsWithBlanks(SDMTrellisDataCUDA *pTrellis, bool is32Lane)
{
    __shared__ float cost[64];
    __shared__ uint32_t order[64];
    int N = pTrellis->noCandidates;

    if(threadIdx.x < N)
    {
        cost[threadIdx.x] = pTrellis->cost[threadIdx.x];
        order[threadIdx.x] = pTrellis->path[threadIdx.x];
    }
    __syncthreads();

    if(is32Lane)
    {
        kSDMTrellisRankSortCosts_32Lane(cost[threadIdx.x], N, order);
    }
    else
    {
        kSDMTrellisRankSortCosts_64Lane(cost[threadIdx.x], N, order);
    }
    pTrellis->path[threadIdx.x] = order[threadIdx.x];
}

//-------------------------------------------------------------------------------------------

__global__ void kSDMTrellisTestMinIndex_32Lane(SDMTrellisDataCUDA *pTrellis)
{
    int N = pTrellis->noCandidates;
    __shared__ __align__(16) float cost[32];
    cost[threadIdx.x] = pTrellis->cost[threadIdx.x];
    __syncwarp();
    int minIdx = kSDMTrellisMinIndex_32Lane(cost, N);
    pTrellis->path[threadIdx.x] = static_cast<uint32_t>(minIdx);
}

//-------------------------------------------------------------------------------------------

__global__ void kSDMTrellisTestMinIndex_64Lane(SDMTrellisDataCUDA *pTrellis)
{
    int N = pTrellis->noCandidates;
    __shared__ __align__(16) float cost[64];
    cost[threadIdx.x] = pTrellis->cost[threadIdx.x];
    __syncthreads();
    int minIdx = kSDMTrellisMinIndex_64Lane(cost, N);
    pTrellis->path[threadIdx.x] = static_cast<uint32_t>(minIdx);
}

//-------------------------------------------------------------------------------------------

__global__ void kSDMTrellisTestViterbiStep_32Lane(SDMTrellisDataCUDA *pTrellis)
{
    const int i = threadIdx.x;
    __shared__ uint32_t cPath[16], nPath[32];
    __shared__ float nCost[32];
    __shared__ uint32_t indices[32];
    if(i < 16)
    {
        cPath[i] = pTrellis->path[i];
    }
    nCost[i] = pTrellis->cost[i];
    int N = pTrellis->noCandidates << 1;
    int trellisMask = (1 << pTrellis->order) - 1;
    __syncwarp();

    N = kSDMTrellisViterbiStep_32Lane(nPath, N, cPath, nCost, indices, trellisMask, 0);
    if(i < N)
    {
        int sIdx = indices[i];
        pTrellis->cost[i] = nCost[sIdx];
        pTrellis->path[i] = nPath[sIdx] & trellisMask;
    }
    if(!i)
    {
        pTrellis->noCandidates = N;
    }
}

//-------------------------------------------------------------------------------------------

__global__ void kSDMTrellisTestViterbiStep_V2_32Lane(SDMTrellisDataCUDA *pTrellis)
{
    const int i = threadIdx.x;
    extern __shared__ sdm_statebin_t statesBin[];
    __shared__ uint32_t cPath[16], nPath[32];
    __shared__ float nCost[32];
    __shared__ uint32_t indices[32];
    if(i < 16)
    {
        cPath[i] = pTrellis->path[i];
    }
    nCost[i] = pTrellis->cost[i];
    int N = pTrellis->noCandidates << 1;
    int trellisMask = (1 << pTrellis->order) - 1;
    __syncwarp();

    N = kSDMTrellisViterbiStep_V2_32Lane(nPath, N, cPath, nCost, indices, trellisMask, statesBin);
    if(i < N)
    {
        int sIdx = indices[i];
        pTrellis->cost[i] = nCost[sIdx];
        pTrellis->path[i] = nPath[sIdx] & trellisMask;
    }
    if(!i)
    {
        pTrellis->noCandidates = N;
    }
}

//-------------------------------------------------------------------------------------------

__global__ void kSDMTrellisTestViterbiStep_V3_32Lane(SDMTrellisDataCUDA *pTrellis, uint32_t *ind)
{
    const int i = threadIdx.x;
    __shared__ uint32_t cPath[16], nPath[32];
    __shared__ float nCost[32];
    __shared__ uint32_t indices[32];
    if(i < 16)
    {
        cPath[i] = pTrellis->path[i];
    }
    nCost[i] = pTrellis->cost[i];
    int N = pTrellis->noCandidates << 1;
    uint32_t trellisMask = (1 << pTrellis->order) - 1;
    __syncwarp();

    uint32_t outputBit;
    N = kSDMTrellisViterbiStep_V3_32Lane(nPath, N, cPath, nCost, indices, trellisMask, outputBit);
    if(ind != nullptr)
    {
        ind[i] = indices[i];
    }
    if(i < N)
    {
        int sIdx = indices[i];
        pTrellis->cost[i] = nCost[sIdx];
        pTrellis->path[i] = nPath[sIdx] & trellisMask;
    }
    if(!i)
    {
        pTrellis->noCandidates = N;
    }
}

//-------------------------------------------------------------------------------------------

__global__ void kSDMTrellisTestViterbiStep_64Lane(SDMTrellisDataCUDA *pTrellis)
{
    const int i = threadIdx.x;
    __shared__ uint32_t cPath[32], nPath[64];
    __shared__ float nCost[64];
    __shared__ uint32_t indices[64];
    if(i < 32)
    {
        cPath[i] = pTrellis->path[i];
    }
    nCost[i] = pTrellis->cost[i];
    int N = pTrellis->noCandidates << 1;
    int trellisMask = (1 << pTrellis->order) - 1;
    __syncthreads();

    N = kSDMTrellisViterbiStep_64Lane(nPath, N, cPath, nCost, indices, trellisMask, 0);
    if(i < N)
    {
        int sIdx = indices[i];
        pTrellis->cost[i] = nCost[sIdx];
        pTrellis->path[i] = nPath[sIdx] & trellisMask;
    }
    if(!i)
    {
        pTrellis->noCandidates = N;
    }
}

//-------------------------------------------------------------------------------------------

__global__ void kSDMTrellisTestViterbiStep_V3_64Lane(SDMTrellisDataCUDA *pTrellis, uint32_t *ind)
{
    const int i = threadIdx.x;
    __shared__ uint32_t cPath[32], nPath[64];
    __shared__ float nCost[64];
    __shared__ uint32_t indices[64];
    if(i < 32)
    {
        cPath[i] = pTrellis->path[i];
    }
    nCost[i] = pTrellis->cost[i];
    int N = pTrellis->noCandidates << 1;
    uint32_t trellisMask = (1 << pTrellis->order) - 1;
    __syncthreads();

    uint32_t outputBit;
    N = kSDMTrellisViterbiStep_V3_64Lane(nPath, N, cPath, nCost, indices, trellisMask, outputBit);
    if(ind != nullptr)
    {
        ind[i] = indices[i];
    }
    if(i < N)
    {
        int sIdx = indices[i];
        pTrellis->cost[i] = nCost[sIdx];
        pTrellis->path[i] = nPath[sIdx] & trellisMask;
    }
    if(!i)
    {
        pTrellis->noCandidates = N;
    }
}

//-------------------------------------------------------------------------------------------

__global__ void kSDMTrellisTestIntegratorInvariant(SDMTrellisDataCUDA *pTrellis)
{
    pTrellis->cost[threadIdx.x] = kSDMTrellisIntegratorInvariant(pTrellis);
}

//-------------------------------------------------------------------------------------------

__global__ void kSDMTrellisTestFirstIntegrator(const SDMTrellisBlockDataCUDA *pTrellis, const float *in, double *integrator, bool is32Lane)
{
    double v;
    if(is32Lane)
    {
        v = kSDMTrellisFirstIntegrator_32Lane(pTrellis, in);
    }
    else
    {
        v = kSDMTrellisFirstIntegrator_64Lane(pTrellis, in);
    }
    if(threadIdx.x == 0)
    {
        integrator[blockIdx.x] = v;
    }
}

//-------------------------------------------------------------------------------------------

__global__ void kSDMTrellisTestStepSliceFilter(const SDMTrellisSpliceFilterCUDA *filter, const float **pcm, 
    int noSamples, float *zOutput)
{
    __shared__ __align__(16) float4 matrixB0[4];
    __shared__ __align__(16) float coeffA[2][4], coeffB[2][4];
    __shared__ __align__(16) float gramian[8][8];
    kSDMTrellisLoadSpliceFilterCoefficients(filter, matrixB0, coeffA, coeffB, gramian);

    const int i = threadIdx.x;
    const int zIdx = threadIdx.x >> 3;
    __shared__ __align__(16) float z[32];
    z[i] = 0.0f;
    __syncwarp();
    for(int sIdx = 0; sIdx < noSamples; sIdx++)
    {
        float x = pcm[zIdx][sIdx];
        kSDMTrellisStepSpliceFilter(z, x, matrixB0, coeffA, coeffB);
    }
    
    zOutput[i] = z[i];
}

//-------------------------------------------------------------------------------------------

__global__ void kSDMTrellisTestSpliceEnergy(const SDMTrellisSpliceFilterCUDA *filter, const float **pcm, 
    int noSamples, float *eOutput)
{
    __shared__ __align__(16) float4 matrixB0[4];
    __shared__ __align__(16) float coeffA[2][4], coeffB[2][4];
    __shared__ __align__(16) float gramian[8][8];
    kSDMTrellisLoadSpliceFilterCoefficients(filter, matrixB0, coeffA, coeffB, gramian);

    const int i = threadIdx.x;
    const int zIdx = threadIdx.x >> 3;
    __shared__ __align__(16) float z[32];
    z[i] = 0.0f;
    __syncwarp();
    for(int sIdx = 0; sIdx < noSamples; sIdx++)
    {
        float x = pcm[zIdx][sIdx];
        kSDMTrellisStepSpliceFilter(z, x, matrixB0, coeffA, coeffB);
        float e = kSDMTrellisSpliceEnergy(z, gramian);
        if((i % 8) == 0)
        {
            eOutput[(sIdx << 2) + zIdx] = e;
        }
    }   
}

//-------------------------------------------------------------------------------------------

__global__ void kSDMTrellisTestRankSortCosts_V2_32Lane(SDMTrellisDataCUDA *pTrellis, uint32_t *ind)
{
    const int i = threadIdx.x;

    int N = pTrellis->noCandidates;
    __shared__ __align__(16) float nCost[32];
    nCost[i] = pTrellis->cost[i];
    __shared__ __align__(16) uint32_t cPath[16];
    if(i < 16)
        cPath[i] = pTrellis->path[i];
    __shared__ __align__(16) uint32_t indices[32];
    indices[i] = ind[i];
    __syncwarp();
    
    N = kSDMTrellisRankSortCosts_V2_32Lane(nCost[i], N, cPath, indices);

    ind[i] = indices[i];
    if(!i)
    {
        pTrellis->noCandidates = N;
    }
}

//-------------------------------------------------------------------------------------------

bool testSMDTrellisRankSortCosts_V2_32Lane(SDMTrellisDataCUDA *pTrellis, uint32_t *indices)
{
    uint32_t *indGPU;
    if(cudaMalloc(&indGPU, 32 * sizeof(uint32_t)) != cudaSuccess)
        return false;
    bool res = false;
    if(cudaMemcpy(indGPU, indices, 32 * sizeof(uint32_t), cudaMemcpyHostToDevice) == cudaSuccess)
    {
        kSDMTrellisTestRankSortCosts_V2_32Lane<<<1, 32>>>(pTrellis, indGPU);
        if(cudaDeviceSynchronize() == cudaSuccess)
        {
            if(cudaMemcpy(indices, indGPU, 32 * sizeof(uint32_t), cudaMemcpyDeviceToHost) == cudaSuccess)
            {
                res = true;
            }
        }
    }
    cudaFree(indGPU);
    return res;
}

//-------------------------------------------------------------------------------------------

// Bitonic sort test kernels: one independent sort per block. Block b sorts the 32 (or 64)
// keys starting at keys[b * noThreads] in place, thread r writing back the key of rank r.
//-------------------------------------------------------------------------------------------

__global__ void kSDMTrellisTestBitonicSort32(unsigned long long *keys)
{
    unsigned long long *pKey = &keys[(blockIdx.x << 5) + threadIdx.x];
    *pKey = kSDMTrellisBitonicSort32(*pKey);
}

//-------------------------------------------------------------------------------------------

__global__ void kSDMTrellisTestBitonicSort64(unsigned long long *keys)
{
    __shared__ __align__(16) unsigned long long sortBuf[64];
    unsigned long long *pKey = &keys[(blockIdx.x << 6) + threadIdx.x];
    *pKey = kSDMTrellisBitonicSort64(*pKey, sortBuf);
}

//-------------------------------------------------------------------------------------------

bool testSDMTrellisBitonicSort(uint64_t *keys, int noSets, bool is32Lane)
{
    if(keys == nullptr || noSets <= 0)
        return false;

    const int noThreads = (is32Lane) ? 32 : 64;
    const size_t noBytes = static_cast<size_t>(noSets) * noThreads * sizeof(unsigned long long);

    unsigned long long *keysGPU = nullptr;
    if(cudaMalloc(&keysGPU, noBytes) != cudaSuccess)
        return false;
    bool res = false;
    if(cudaMemcpy(keysGPU, keys, noBytes, cudaMemcpyHostToDevice) == cudaSuccess)
    {
        if(is32Lane)
        {
            kSDMTrellisTestBitonicSort32<<<noSets, noThreads>>>(keysGPU);
        }
        else
        {
            kSDMTrellisTestBitonicSort64<<<noSets, noThreads>>>(keysGPU);
        }
        if(cudaDeviceSynchronize() == cudaSuccess)
        {
            if(cudaMemcpy(keys, keysGPU, noBytes, cudaMemcpyDeviceToHost) == cudaSuccess)
            {
                res = true;
            }
        }
    }
    cudaFree(keysGPU);
    return res;
}

//-------------------------------------------------------------------------------------------

void testSDMTrellisCalcStateAndCostCUDAFP32(SDMTrellisDataCUDA *pTrellis, float xSample, bool is32Lane)
{
    if(is32Lane)
    {
        kSDMTrellisTestCalcStateAndCostFP32_32Lane<<<1, 32>>>(pTrellis, xSample);
    }
    else
    {
        kSDMTrellisTestCalcStateAndCostFP32_64Lane<<<1, 64>>>(pTrellis, xSample);
    }
}

//-------------------------------------------------------------------------------------------

void testSDMTrellisRankSortCosts(SDMTrellisDataCUDA *pTrellis, bool is32Lane)
{
    int noThreads = (is32Lane) ? 32 : 64;
    kTestSDMTrellisRankSortCosts<<<1, noThreads>>>(pTrellis, is32Lane);
}

//-------------------------------------------------------------------------------------------

void testSDMTrellisRankSortCostsWithBlanks(SDMTrellisDataCUDA *pTrellis, bool is32Lane)
{
    int noThreads = (is32Lane) ? 32 : 64;
    kTestSDMTrellisRankSortCostsWithBlanks<<<1, noThreads>>>(pTrellis, is32Lane);
}

//-------------------------------------------------------------------------------------------

void testSDMTrellisMinIndex(SDMTrellisDataCUDA *pTrellis, bool is32Lane)
{
    if(is32Lane)
    {
        kSDMTrellisTestMinIndex_32Lane<<<1, 32>>>(pTrellis);
    }
    else
    {
        kSDMTrellisTestMinIndex_64Lane<<<1, 64>>>(pTrellis);
    }
}

//-------------------------------------------------------------------------------------------

void testSDMTrellisRankSortPath(SDMTrellisDataCUDA *pTrellis, bool is32Lane)
{
    int noThreads = (is32Lane) ? 32 : 64;
    kSDMTrellisTestRankSortPath<<<1, noThreads>>>(pTrellis, is32Lane);
}

//-------------------------------------------------------------------------------------------

void testSDMTrellisViterbiStep(SDMTrellisDataCUDA *pTrellis, bool is32Lane)
{
    if(is32Lane)
    {
        kSDMTrellisTestViterbiStep_32Lane<<<1, 32>>>(pTrellis);
    }
    else
    {
        kSDMTrellisTestViterbiStep_64Lane<<<1, 64>>>(pTrellis);
    }
}

//-------------------------------------------------------------------------------------------

bool testSDMTrellisViterbiStep_V2(SDMTrellisDataCUDA *pTrellis, int order)
{
    int sMemSize = (1 << order) * static_cast<int>(sizeof(sdm_statebin_t));
    kSDMTrellisTestViterbiStep_V2_32Lane<<<1, 32, sMemSize>>>(pTrellis);
    return (cudaDeviceSynchronize() == cudaSuccess);
}

//-------------------------------------------------------------------------------------------

bool testSDMTrellisViterbiStep_V3(SDMTrellisDataCUDA *pTrellis, uint32_t *indices)
{
    uint32_t *indGPU = nullptr;
    if(indices != nullptr && cudaMalloc(&indGPU, 32 * sizeof(uint32_t)) != cudaSuccess)
        return false;

    kSDMTrellisTestViterbiStep_V3_32Lane<<<1, 32>>>(pTrellis, indGPU);
    bool res = (cudaDeviceSynchronize() == cudaSuccess);
    if(res && indices != nullptr)
    {
        res = (cudaMemcpy(indices, indGPU, 32 * sizeof(uint32_t), cudaMemcpyDeviceToHost) == cudaSuccess);
    }
    if(indGPU != nullptr)
    {
        cudaFree(indGPU);
    }
    return res;
}

//-------------------------------------------------------------------------------------------

bool testSDMTrellisViterbiStep_V3_64Lane(SDMTrellisDataCUDA *pTrellis, uint32_t *indices)
{
    uint32_t *indGPU = nullptr;
    if(indices != nullptr && cudaMalloc(&indGPU, 64 * sizeof(uint32_t)) != cudaSuccess)
        return false;

    kSDMTrellisTestViterbiStep_V3_64Lane<<<1, 64>>>(pTrellis, indGPU);
    bool res = (cudaDeviceSynchronize() == cudaSuccess);
    if(res && indices != nullptr)
    {
        res = (cudaMemcpy(indices, indGPU, 64 * sizeof(uint32_t), cudaMemcpyDeviceToHost) == cudaSuccess);
    }
    if(indGPU != nullptr)
    {
        cudaFree(indGPU);
    }
    return res;
}

//-------------------------------------------------------------------------------------------

void testSDMTrellisPruneStatePairs(SDMTrellisDataCUDA *pTrellis, bool is32Lane)
{
    int noThreads = (is32Lane) ? 32 : 64;
	kSDMTrellisTestPruneStatePairs<<<1, noThreads>>>(pTrellis, is32Lane);
}

//-------------------------------------------------------------------------------------------

bool testSDMTrellisPruneStatePairs_V2(SDMTrellisDataCUDA *pTrellis, int order)
{
    int sMemSize = (1 << order) * static_cast<int>(sizeof(sdm_statebin_t));
	kSDMTrellisTestPruneStatePairs_V2<<<1, 32, sMemSize>>>(pTrellis);
    return (cudaDeviceSynchronize() == cudaSuccess);
}

//-------------------------------------------------------------------------------------------

void testSDMTrellisFindNoCandidates(SDMTrellisDataCUDA *pTrellis, bool is32Lane)
{
    if(is32Lane)
    {
        kSDMTrellisTestFindNoCandidates<<<1, 32>>>(pTrellis);
    }
    else
    {
        kSDMTrellisTestFindNoCandidates<<<1, 64>>>(pTrellis);
    }
}

//-------------------------------------------------------------------------------------------

void testSDMTrellisIntegratorInvariant(SDMTrellisDataCUDA *pTrellis)
{
    kSDMTrellisTestIntegratorInvariant<<<1, 64>>>(pTrellis);
}

//-------------------------------------------------------------------------------------------

double *testSDMTrellisFirstIntegrator(SDMTrellisBlockDataCUDA *pTrellis, const float *pcm, int noSamples, int noBlocks, bool is32Lane)
{
    // Note: CUDA calls must not be placed inside assert() as they are compiled out in release (NDEBUG).
    double *integratorCPU = nullptr;
    double *integratorGPU = nullptr;
    float *pcmGPU = nullptr;
    cudaError_t err;

    if((err = cudaMalloc(&integratorGPU, sizeof(double) * noBlocks)) != cudaSuccess)
    {
        std::cerr << "Error: cudaMalloc integrator failed with error code " << err << std::endl;
    }
    else if((err = cudaMalloc(&pcmGPU, sizeof(float) * noSamples)) != cudaSuccess)
    {
        std::cerr << "Error: cudaMalloc pcm failed with error code " << err << std::endl;
    }
    else if((err = cudaMemcpy(pcmGPU, pcm, sizeof(float) * noSamples, cudaMemcpyHostToDevice)) != cudaSuccess)
    {
        std::cerr << "Error: cudaMemcpy pcm to device failed with error code " << err << std::endl;
    }
    else
    {
        const int noThreads = (is32Lane) ? 32 : 64;
        sdmTrellisLaunchPartialSums(pTrellis, pcmGPU, noBlocks);
        kSDMTrellisTestFirstIntegrator<<<noBlocks, noThreads>>>(pTrellis, pcmGPU, integratorGPU, is32Lane);
        if((err = cudaDeviceSynchronize()) != cudaSuccess)
        {
            std::cerr << "Error: cudaDeviceSynchronize returned error code " << err << " after launching kSDMTrellisTestFirstIntegrator!" << std::endl;
        }
        else
        {
            integratorCPU = new double [noBlocks];
            if((err = cudaMemcpy(integratorCPU, integratorGPU, sizeof(double) * noBlocks, cudaMemcpyDeviceToHost)) != cudaSuccess)
            {
                std::cerr << "Error: cudaMemcpy integrator to host failed with error code " << err << std::endl;
                delete [] integratorCPU;
                integratorCPU = nullptr;
            }
        }
    }
    if(integratorGPU != nullptr)
    {
        cudaFree(integratorGPU);
    }
    if(pcmGPU != nullptr)
    {
        cudaFree(pcmGPU);
    }
    return integratorCPU;
}

//-------------------------------------------------------------------------------------------

bool testSDMTrellisSpliceFilterCUDA(const SDMTrellisSpliceFilterCUDA *filterCPU, const float **pcmCPU, 
    int noSamples, float *zCPU)
{
    SDMTrellisSpliceFilterCUDA *filterGPU = NULL;
    if(cudaMalloc(&filterGPU, sizeof(SDMTrellisSpliceFilterCUDA)) != cudaSuccess)
        return false;
    if(cudaMemcpy(filterGPU, filterCPU, sizeof(SDMTrellisSpliceFilterCUDA), cudaMemcpyHostToDevice) != cudaSuccess)
        return false;
    
    float *pcmGPUArray[4];
    for(int idx = 0; idx < 4; idx++)
    {
        if(cudaMalloc(&pcmGPUArray[idx],noSamples * sizeof(float)) != cudaSuccess)
            return false;
        if(cudaMemcpy(pcmGPUArray[idx], pcmCPU[idx], noSamples * sizeof(float), cudaMemcpyHostToDevice) != cudaSuccess)
            return false;
    }
    float **pcmGPU = NULL;
    if(cudaMalloc(&pcmGPU, 4 * sizeof(float *)) != cudaSuccess)
        return false;
    if(cudaMemcpy(pcmGPU, pcmGPUArray, 4 * sizeof(float *), cudaMemcpyHostToDevice) != cudaSuccess)
        return false;

    float *zGPU = NULL;
    if(cudaMalloc(&zGPU,  4 * c_SDMTrellisBlockSpliceOrder * sizeof(float)) != cudaSuccess)
        return false;

    kSDMTrellisTestStepSliceFilter<<<1, 32>>>(filterGPU, (const float **)pcmGPU, noSamples, zGPU);
    if(cudaDeviceSynchronize() != cudaSuccess)
        return false;
    if(cudaMemcpy(zCPU, zGPU, 4 * c_SDMTrellisBlockSpliceOrder * sizeof(float), cudaMemcpyDeviceToHost) != cudaSuccess)
        return false;

    cudaFree(zGPU);
    cudaFree(pcmGPU);
    for(int idx = 0; idx < 4; idx++)
    {
        cudaFree(pcmGPUArray[idx]);
    }
    cudaFree(filterGPU);
    return true;
}

//-------------------------------------------------------------------------------------------

bool testSDMTrellisSpliceEnergyCUDA(const SDMTrellisSpliceFilterCUDA *filterCPU, const float **pcmCPU, 
    int noSamples, float *eCPU)
{
    SDMTrellisSpliceFilterCUDA *filterGPU = NULL;
    if(cudaMalloc(&filterGPU, sizeof(SDMTrellisSpliceFilterCUDA)) != cudaSuccess)
        return false;
    if(cudaMemcpy(filterGPU, filterCPU, sizeof(SDMTrellisSpliceFilterCUDA), cudaMemcpyHostToDevice) != cudaSuccess)
        return false;
    
    float *pcmGPUArray[4];
    for(int idx = 0; idx < 4; idx++)
    {
        if(cudaMalloc(&pcmGPUArray[idx],noSamples * sizeof(float)) != cudaSuccess)
            return false;
        if(cudaMemcpy(pcmGPUArray[idx], pcmCPU[idx], noSamples * sizeof(float), cudaMemcpyHostToDevice) != cudaSuccess)
            return false;
    }
    float **pcmGPU = NULL;
    if(cudaMalloc(&pcmGPU, 4 * sizeof(float *)) != cudaSuccess)
        return false;
    if(cudaMemcpy(pcmGPU, pcmGPUArray, 4 * sizeof(float *), cudaMemcpyHostToDevice) != cudaSuccess)
        return false;

    float *eGPU = NULL;
    if(cudaMalloc(&eGPU,  4 * noSamples * sizeof(float)) != cudaSuccess)
        return false;

    kSDMTrellisTestSpliceEnergy<<<1, 32>>>(filterGPU, (const float **)pcmGPU, noSamples, eGPU);
    if(cudaDeviceSynchronize() != cudaSuccess)
        return false;
    if(cudaMemcpy(eCPU, eGPU, 4 * noSamples * sizeof(float), cudaMemcpyDeviceToHost) != cudaSuccess)
        return false;

    cudaFree(eGPU);
    cudaFree(pcmGPU);
    for(int idx = 0; idx < 4; idx++)
    {
        cudaFree(pcmGPUArray[idx]);
    }
    cudaFree(filterGPU);
    return true;
}

//-------------------------------------------------------------------------------------------
// SDMTrellisCUDA API
//-------------------------------------------------------------------------------------------

bool runSDMTrellis(SDMTrellisBlockDataCUDA *pBlock,  const float *in, SDMTrellisBlockOutputCUDA *pOutput, int noBlocks, bool is32Lane)
{
    bool res;
    if(!sdmTrellisLaunchPartialSums(pBlock, in, noBlocks))
    {
        return false;
    }
    if(is32Lane)
    {
        kSDMTrellisRun_32Lane<<<noBlocks, 32>>>(pBlock, in, pOutput);
    }
    else
    {
        kSDMTrellisRun_64Lane<<<noBlocks, 64>>>(pBlock, in, pOutput);
    }
    res = (cudaDeviceSynchronize() == cudaSuccess) ? true : false;
    if(res)
    {
        cudaMemcpy(&pBlock->trellis, &pBlock->lastTrellis, sizeof(SDMTrellisDataCUDA), cudaMemcpyDeviceToDevice);
    }
    return res;
}

//-------------------------------------------------------------------------------------------

bool runSDMTrellis_V2(SDMTrellisBlockDataCUDA *pBlock,  const float *in, SDMTrellisBlockOutputCUDA *pOutput, int noBlocks, bool is32Lane)
{
    bool res;
    if(!sdmTrellisLaunchPartialSums(pBlock, in, noBlocks))
    {
        return false;
    }
    if(is32Lane)
    {
        kSDMTrellisRun_V2_32Lane<<<noBlocks, 32>>>(pBlock, in, pOutput);
    }
    else
    {
        kSDMTrellisRun_V2_64Lane<<<noBlocks, 64>>>(pBlock, in, pOutput);
    }
    res = (cudaDeviceSynchronize() == cudaSuccess) ? true : false;
    if(res)
    {
        cudaMemcpy(&pBlock->trellis, &pBlock->lastTrellis, sizeof(SDMTrellisDataCUDA), cudaMemcpyDeviceToDevice);
    }
    return res;
}

//-------------------------------------------------------------------------------------------

void sdmTrellisFreeStatesCUDA(SDMTrellisDataCUDA *states)
{
    if(states != nullptr)
    {
        cudaFree(states);
    }
}

//-------------------------------------------------------------------------------------------

SDMTrellisDataCUDA *sdmTrellisAllocateCUDA()
{
    SDMTrellisDataCUDA *states = nullptr;

    if(cudaMalloc(&states, sizeof(SDMTrellisDataCUDA)) == cudaSuccess)
    {
        cudaMemset(states, 0, sizeof(SDMTrellisDataCUDA));
    }
    return states;
}

//-------------------------------------------------------------------------------------------

bool sdmTrellisCopyDataCUDA(SDMTrellisDataCUDA *pSrc, SDMTrellisDataCUDA *pDest)
{
    cudaMemcpyKind type = memoryCopyKind(pSrc, pDest);
    return (cudaMemcpy(pDest, pSrc, sizeof(SDMTrellisDataCUDA), type) == cudaSuccess) ? true : false;
}

//-------------------------------------------------------------------------------------------

void initSDMTrellisFilterG_CUDA(const double *g, SDMTrellisDataCUDA *pData)
{
    for(int cIdx = 0; cIdx < 8; cIdx++)
    {
        for(int rIdx = 0; rIdx < 8; rIdx++)
        {
            pData->filterG[cIdx][rIdx] = (rIdx == cIdx || (rIdx - 1) == cIdx) ? 1.0f : 0.0f;
        }
    }
    pData->filterG[1][0] = static_cast<float>(0.0 - g[0]);
    pData->filterG[3][2] = static_cast<float>(0.0 - g[2]);
    pData->filterG[5][4] = static_cast<float>(0.0 - g[4]);
    pData->filterG[7][6] = static_cast<float>(0.0 - g[6]);
}

//-------------------------------------------------------------------------------------------

void initSDMTrellisFilterA_CUDA(const double *a, SDMTrellisDataCUDA *pData)
{
    for(int cIdx = 0; cIdx < 8; cIdx++)
    {
        pData->filterA[cIdx][0] = static_cast<float>(a[cIdx]);
        for(int rIdx = 1; rIdx < 8; rIdx++)
        {
            pData->filterA[cIdx][rIdx] = 0.0f;
        }
    }
}

//-------------------------------------------------------------------------------------------

bool initSDMTrellisCUDA(int dsdRate, int order, bool isClans, SDMTrellisDataCUDA *pData)
{
    if(pData == nullptr)
        return false;
    // Ensure the structure is CPU host memory
    if(isPointerForCUDADevice(pData))
    {
        SDMTrellisDataCUDA trellisCPU;
        bool res = initSDMTrellisCUDA(dsdRate, order, isClans, &trellisCPU);
        if(res)
        {
            res = sdmTrellisCopyDataCUDA(&trellisCPU, pData);
        }
        return res;
    }

	if(!(order > 0 && order < 31))
	{
		return false;
	}

    memset(pData, 0, sizeof(SDMTrellisDataCUDA));

    const SDMTrellisFilterBase *filter = getTrellisBaseFilter(dsdRate, isClans);
    if(filter == nullptr)
        return false;
    
    initSDMTrellisFilterA_CUDA(filter->a, pData);
    initSDMTrellisFilterG_CUDA(filter->g, pData);

    for(int i = 0; i < 32; i++)
    {
        pData->path[i] = 0x55555555;
    }
    pData->order = order;
	pData->noCandidates = 1;
	pData->rate = dsdRate;
    pData->gain = static_cast<float>(filter->gain);
    return true;
}

//-------------------------------------------------------------------------------------------

bool initSDMTrellisSpliceFilterCUDA(int rate, int baseFrequency, SDMTrellisSpliceFilterCUDA *filter)
{
    if(filter == NULL)
        return false;
    if(isPointerForCUDADevice(filter))
        return false;

    struct SDMTrellisSpliceFilter orgFilter;
    initSDMTrellisSpliceFilter(rate, baseFrequency, &orgFilter);

    memset(filter, 0, sizeof(SDMTrellisSpliceFilterCUDA));
    float A = static_cast<float>(orgFilter.lpB0[0]);
    float B = static_cast<float>(orgFilter.lpB0[1] * orgFilter.lpB0[0]);
    float C = static_cast<float>(orgFilter.lpB0[2] * orgFilter.lpB0[1] * orgFilter.lpB0[0]);
    float D = static_cast<float>(orgFilter.lpB0[3] * orgFilter.lpB0[2] * orgFilter.lpB0[1] * orgFilter.lpB0[0]);
    filter->b0Matrix[0][0] = A;
    filter->b0Matrix[0][1] = B;
    filter->b0Matrix[0][2] = C;
    filter->b0Matrix[0][3] = D;
    float E = static_cast<float>(orgFilter.lpB0[1]);
    float F = static_cast<float>(orgFilter.lpB0[2] * orgFilter.lpB0[1]);
    float G = static_cast<float>(orgFilter.lpB0[3] * orgFilter.lpB0[2] * orgFilter.lpB0[1]);
    filter->b0Matrix[1][1] = E;
    filter->b0Matrix[1][2] = F;
    filter->b0Matrix[1][3] = G;
    float H = static_cast<float>(orgFilter.lpB0[2]);
    float I = static_cast<float>(orgFilter.lpB0[3] * orgFilter.lpB0[2]);
    filter->b0Matrix[2][2] = H;
    filter->b0Matrix[2][3] = I;
    float J = static_cast<float>(orgFilter.lpB0[3]);
    filter->b0Matrix[3][3] = J;

    for(int idx = 0; idx < 4; idx++)
    {
        filter->a1[idx] = static_cast<float>(orgFilter.lpA1[idx]);
        filter->a2[idx] = static_cast<float>(orgFilter.lpA2[idx]);
        filter->b1[idx] = static_cast<float>(orgFilter.lpB1[idx]);
        filter->b2[idx] = static_cast<float>(orgFilter.lpB2[idx]);
    }
    for(int i = 0; i < 8; i++)
    {
        for(int j = 0; j < 8; j++)
        {
            filter->gramian[i][j] = static_cast<float>(orgFilter.gramian[i][j]);
        }
    }

    return true;
}

//-------------------------------------------------------------------------------------------

bool initSDMTrellisBlockCUDA(int dsdRate, int order, bool isClans, SDMTrellisBlockDataCUDA *pData, int baseFrequency)
{
    if(pData == nullptr)
        return false;

    if(isPointerForCUDADevice(pData))
    {
        SDMTrellisBlockDataCUDA blockCPU;
        bool res = initSDMTrellisBlockCUDA(dsdRate, order, isClans, &blockCPU, baseFrequency);
        if(res)
        {
            copySDMTrellisCUDABlockData(&blockCPU, pData);
        }
        return res;
    }
    
    memset(pData, 0, sizeof(SDMTrellisBlockDataCUDA));
    if(!initSDMTrellisCUDA(dsdRate, order, isClans, &pData->trellis) || !initSDMTrellisCUDA(dsdRate, order, isClans, &pData->lastTrellis))
        return false;
    if(!initSDMTrellisSpliceFilterCUDA(dsdRate, baseFrequency, &pData->spliceFilter))
        return false;
    pData->warmup = c_SDMTrellisBlockWarmUpPerRate * dsdRate;
    pData->overlay = c_SDMTrellisBlockOverlapPerRate * dsdRate;
    pData->preroll = c_SDMTrellisBlockPreRollPerRate * dsdRate;
    return true;
}

//-------------------------------------------------------------------------------------------

bool sdmCUDATrellisRunSingle(SDMTrellisDataCUDA *pTrellis, const float *inSamples, uint8_t *out, int noSamples, bool isLSB, bool isLatencyOutput)
{
    float *inSamplesGPU;
    bool res = false;
    if(cudaMalloc(&inSamplesGPU, noSamples * sizeof(float)) == cudaSuccess)
    {
        if(cudaMemcpy(inSamplesGPU, inSamples, noSamples * sizeof(float), cudaMemcpyHostToDevice) == cudaSuccess)
        {
            uint8_t *outGPU;
            if(cudaMalloc(&outGPU, noSamples / 8) == cudaSuccess)
            {
                kSDMTrellisRunOld<<<1, 64>>>(pTrellis, inSamplesGPU, outGPU, noSamples, isLSB, isLatencyOutput);
                
				if(cudaDeviceSynchronize() == cudaSuccess)
				{
					if(cudaMemcpy(out, outGPU, noSamples / 8, cudaMemcpyDeviceToHost) == cudaSuccess)
					{
						res = true;
					}
				}
                cudaFree(outGPU);
            }
        }
        cudaFree(inSamplesGPU);
    }
    return res;
}

//-------------------------------------------------------------------------------------------

bool sdmCUDATrellisRun(SDMTrellisDataCUDA *pTrellis, const float *inSamples, uint8_t *out, int noSamples, bool isLSB, int noTrellisStreams)
{
	int noOutputSamples = noSamples / 8;
	uint8_t *outGPU;
	bool res = false;
	
	if(isPointerForCUDADevice(inSamples) > 0)
	{
		if(isPointerForCUDADevice(out) < 1)
		{
			if(cudaMalloc(&outGPU, noOutputSamples * sizeof(uint8_t)) != cudaSuccess)
			{
				return false;
			}
		}
		else
		{
			outGPU = out;
		}
		
		kSDMTrellisRunOld<<<noTrellisStreams, 64>>>(pTrellis, inSamples, outGPU, noSamples, isLSB, false);
		
		if(isPointerForCUDADevice(out) < 1)
		{
			if(cudaMemcpy(out, outGPU, noOutputSamples * sizeof(uint8_t), cudaMemcpyDeviceToHost) == cudaSuccess)
			{
				res = true;
			}
			cudaFree(outGPU);
		}
	}
	return res;
}

//-------------------------------------------------------------------------------------------

/* Number of blocks that make exactly one full wave of the given kernel: the most blocks
   that can be resident on one SM, times the SM count, shared between the channels. Every
   block runs the same serial per-sample loop, so a grid that is not a whole number of
   waves leaves the last partial wave running on its own for as long again.

   The occupancy calculator sizes the shared-memory carveout from the kernel's preference
   attribute, and with the default preference it assumes a smaller configuration than the
   SM supports (64 KB on the RTX 5090: 18 blocks of 2.5 KB + 1 KB driver reserve), while
   the driver picks the largest carveout at launch (100 KB: 24 blocks, the SM's block
   limit). Asking for the maximum carveout up front makes the calculator agree with what
   the launch gets, so the 32 lane kernels report 24 blocks per SM. */
//-------------------------------------------------------------------------------------------

template <typename Kernel>
static int sdmTrellisCUDAQueryFullWave(Kernel kernel, int blockSize, int noChannels)
{
    int devID, perSM, noBlocks;
    cudaDeviceProp deviceProp;

    noBlocks = -1;
    devID = initCUDAOmega();
    if(devID >= 0 && noChannels > 0)
    {
        if(cudaGetDeviceProperties(&deviceProp, devID) == cudaSuccess)
        {
            cudaFuncSetAttribute(kernel, cudaFuncAttributePreferredSharedMemoryCarveout, cudaSharedmemCarveoutMaxShared);
            if(cudaOccupancyMaxActiveBlocksPerMultiprocessor(&perSM, kernel, blockSize, 0) == cudaSuccess)
            {
                noBlocks = (deviceProp.multiProcessorCount * perSM) / noChannels;
            }
        }
    }
    return noBlocks;
}

//-------------------------------------------------------------------------------------------

int sdmTrellisCUDAQueryBlockDimensions(int noChannels, bool is32Lane)
{
    if(is32Lane)
    {
        return sdmTrellisCUDAQueryFullWave(kSDMTrellisRun_32Lane, 32, noChannels);
    }
    return sdmTrellisCUDAQueryFullWave(kSDMTrellisRun_64Lane, 64, noChannels);
}

//-------------------------------------------------------------------------------------------

int sdmTrellisCUDAQueryBlockDimensions_V2(int noChannels, bool is32Lane)
{
    if(is32Lane)
    {
        return sdmTrellisCUDAQueryFullWave(kSDMTrellisRun_V2_32Lane, 32, noChannels);
    }
    return sdmTrellisCUDAQueryFullWave(kSDMTrellisRun_V2_64Lane, 64, noChannels);
}

//-------------------------------------------------------------------------------------------

bool sdmTrellisCUDACarryOverLastTrellisToNextBlock(SDMTrellisBlockDataCUDA *pBlockTrellis)
{
    return (cudaMemcpy(&pBlockTrellis->trellis, &pBlockTrellis->lastTrellis, sizeof(SDMTrellisDataCUDA), memoryCopyKind(&pBlockTrellis->lastTrellis, &pBlockTrellis->trellis)) == cudaSuccess) ? true : false;
}

//-------------------------------------------------------------------------------------------

int sdmTrellisCUDACalcBlockSize(SDMTrellisBlockDataCUDA *pBTrellis, int noSamples)
{
    int noBlocks, blockSize, halfOverlay;

    if(pBTrellis == nullptr)
    {
        return -1;
    }

    if(isPointerForCUDADevice(pBTrellis) > 0)
    {
        SDMTrellisBlockDataCUDA trellisCPU;
        copySDMTrellisCUDABlockData(pBTrellis, &trellisCPU);
        int nBlk = sdmTrellisCUDACalcBlockSize(&trellisCPU, noSamples);
        copySDMTrellisCUDABlockData(&trellisCPU, pBTrellis);
        return nBlk;
    }

    noBlocks = noSamples / pBTrellis->prefBlockSamples;
    if((noSamples % pBTrellis->prefBlockSamples) != 0)
    {
        noBlocks++;
    }
    if(noBlocks > c_SDMTrellisMaxNoBlocks)
    {
        noBlocks = c_SDMTrellisMaxNoBlocks;
    }
    blockSize = noSamples / noBlocks;
    halfOverlay = pBTrellis->overlay >> 1;

    for(int i = 0; i < noBlocks; i++)
    {
        int posS = blockSize * i;
        int posE = blockSize * (i + 1);
        int from = posS - halfOverlay;
        int start = from - pBTrellis->warmup;
        if(from < 0)
            from = 0;
        if(start < 0)
            start = 0;
        int to;
        if(i < (noBlocks - 1))
        {
            to = posE + halfOverlay;
            if(to > noSamples)
                to = noSamples;
        }
        else
        {
            to = noSamples;
        }
        pBTrellis->block[i].start = start;
        pBTrellis->block[i].from = from;
        pBTrellis->block[i].to = to;
    }
    pBTrellis->noBlocks = noBlocks;
    return noBlocks;
}

//-------------------------------------------------------------------------------------------

int sdmTrellisCUDABlockOutputSize(SDMTrellisBlockDataCUDA *pBTrellis, int idx)
{
    return pBTrellis->block[idx].to - pBTrellis->block[idx].from;
}

//-------------------------------------------------------------------------------------------

int sdmTrellisCUDABlockOuputSize(SDMTrellisBlockDataCUDA *pBTrellis)
{
    const int margin = (2 * pBTrellis->overlay) + pBTrellis->warmup;
    int pref = pBTrellis->prefBlockSamples + margin;
    for(int blk = 0; blk < pBTrellis->noBlocks; blk++)
    {
        int req = pBTrellis->block[blk].to - pBTrellis->block[blk].start;
        if(req > pref)
        {
            pref = req + margin;
        }
    }
    return pref;
}

//-------------------------------------------------------------------------------------------

void freeSDMTrellisCUDABlockOutputInArray(SDMTrellisBlockOutputCUDA *pOutput)
{
    if(isPointerForCUDADevice(pOutput) < 1)
    {
        for(int i = 0; i < c_SDMTrellisMaxNoBlocks; i++)
        {
            if(pOutput->data[i] != nullptr)
            {
                if(isPointerForCUDADevice(pOutput->data[i]) > 0)
                {
                    cudaFree(pOutput->data[i]);
                }
                else
                {
                    free(pOutput->data[i]);
                }
            }
            pOutput->data[i] = nullptr;
        }
    }
}

//-------------------------------------------------------------------------------------------

void freeSDMTrellisCUDABlockOutput(SDMTrellisBlockOutputCUDA *pOutput)
{
    if(pOutput != NULL)
    {
        // isPointerForCUDADevice is tri-state: > 0 device, 0 host, < 0 unknown (plain malloc).
        // Testing it as a bool treated host output as device, so the cudaMemcpy/cudaFree
        // failed, the host block leaked and the error was left pending for the next call.
        if(isPointerForCUDADevice(pOutput) > 0)
        {
            SDMTrellisBlockOutputCUDA block;
            // memoryCopyKind takes (src, dest); passing them the other way round made this a
            // host-to-device copy of a device struct, which failed and skipped freeing data[].
            if(cudaMemcpy(&block, pOutput, sizeof(SDMTrellisBlockOutputCUDA), memoryCopyKind(pOutput, &block)) == cudaSuccess)
            {
                freeSDMTrellisCUDABlockOutputInArray(&block);
            }
            cudaFree(pOutput);
        }
        else
        {
            freeSDMTrellisCUDABlockOutputInArray(pOutput);
            free(pOutput);
        }
    }
}

//-------------------------------------------------------------------------------------------

bool allocateSDMTrellisCUDAOutputForBlocks(SDMTrellisBlockOutputCUDA *pOutput, bool isDevice)
{
    bool res = true;

    if(isPointerForCUDADevice(pOutput) > 0)
        return false;
    
    if(isDevice)
    {
        res = true;
        for(int i = 0; i < c_SDMTrellisMaxNoBlocks && res; i++)
        {
            if(cudaMalloc(&pOutput->data[i], pOutput->allocated) != cudaSuccess)
            {
                res = false;
            }
        }   
    }
    else
    {
        res = true;
        for(int i = 0; i < c_SDMTrellisMaxNoBlocks && res; i++)
        {
            pOutput->data[i] = reinterpret_cast<uint8_t *>(calloc(pOutput->allocated, sizeof(uint8_t)));
            if(pOutput->data[i] == NULL)
            {
                res = false;
            }
        }
    }
    return res;
}

//-------------------------------------------------------------------------------------------

SDMTrellisBlockOutputCUDA *allocateSDMTrellisCUDABlockOuput(SDMTrellisBlockDataCUDA *pBTrellis, bool isDevice)
{
    SDMTrellisBlockOutputCUDA *pOutput = NULL;
    bool res = false;

    if(isDevice)
    {
        if(cudaMalloc(&pOutput, sizeof(SDMTrellisBlockOutputCUDA)) == cudaSuccess)
        {
            
            SDMTrellisBlockOutputCUDA block;

            cudaMemset(pOutput, 0, sizeof(SDMTrellisBlockOutputCUDA));
            block.allocated = sdmTrellisCUDABlockOuputSize(pBTrellis);
            res = allocateSDMTrellisCUDAOutputForBlocks(&block, isDevice);
            if(res)
            {
                if(cudaMemcpy(pOutput, &block, sizeof(SDMTrellisBlockOutputCUDA), cudaMemcpyHostToDevice) != cudaSuccess)
                {
                    res = false;
                }
            }
        }
    }
    else
    {
        pOutput = reinterpret_cast<SDMTrellisBlockOutputCUDA *>(calloc(1, sizeof(SDMTrellisBlockOutputCUDA)));
        if(pOutput != NULL)
        {
            pOutput->allocated = sdmTrellisCUDABlockOuputSize(pBTrellis);
            res = allocateSDMTrellisCUDAOutputForBlocks(pOutput, isDevice);
        }
    }
    if(!res)
    {
        freeSDMTrellisCUDABlockOutput(pOutput);
        pOutput = NULL;
    }
    return pOutput;
}

//-------------------------------------------------------------------------------------------

bool reallocIfRequiredSDMTrellisCUDABlockOuput(SDMTrellisBlockDataCUDA *pBTrellis, SDMTrellisBlockOutputCUDA *pOutput)
{
    bool res = false;

    if(isPointerForCUDADevice(pBTrellis) > 0)
    {
        SDMTrellisBlockDataCUDA blkTrellis;
        if(cudaMemcpy(&blkTrellis, pBTrellis, sizeof(SDMTrellisBlockDataCUDA), cudaMemcpyDeviceToHost) == cudaSuccess)
        {
            res = reallocIfRequiredSDMTrellisCUDABlockOuput(&blkTrellis, pOutput);
        }
    }
    else
    {
        int req = sdmTrellisCUDABlockOuputSize(pBTrellis);
        bool isDevice = (isPointerForCUDADevice(pOutput) > 0) ? true : false;
        SDMTrellisBlockOutputCUDA outCPU, outGPU;
        if(isDevice)
        {
            if(cudaMemcpy(&outGPU, pOutput, sizeof(SDMTrellisBlockOutputCUDA), cudaMemcpyDeviceToHost) != cudaSuccess)
                return false;
            memcpy(&outCPU, &outGPU, sizeof(SDMTrellisBlockOutputCUDA));
        }
        else
        {
            memcpy(&outCPU, pOutput, sizeof(SDMTrellisBlockOutputCUDA));
        }
        if(req > outCPU.allocated)
        {
            outCPU.allocated = req;
            res = allocateSDMTrellisCUDAOutputForBlocks(&outCPU, isDevice);
            if(res)
            {
                if(isDevice)
                {
                    freeSDMTrellisCUDABlockOutputInArray(&outGPU);
                    if(cudaMemcpy(pOutput, &outCPU, sizeof(SDMTrellisBlockOutputCUDA), cudaMemcpyDeviceToHost) != cudaSuccess)
                        res = false;
                }
                else
                {
                    freeSDMTrellisCUDABlockOutputInArray(pOutput);
                    memcpy(pOutput, &outCPU, sizeof(SDMTrellisBlockOutputCUDA));
                }
            }
            else
            {
                freeSDMTrellisCUDABlockOutputInArray(&outCPU);
            }
        }
        else
        {
            res = true;
        }
    }
    return res;
}

//-------------------------------------------------------------------------------------------

bool copySDMTrellisCUDABlockOutput(SDMTrellisBlockOutputCUDA *src, SDMTrellisBlockOutputCUDA *dest, int noBlocks)
{
    SDMTrellisBlockOutputCUDA sBlock, dBlock;
    bool res = false;

    if(cudaMemcpy(&sBlock, src, sizeof(SDMTrellisBlockOutputCUDA), memoryCopyKind(src, &sBlock)) == cudaSuccess)
    {
        if(cudaMemcpy(&dBlock, dest, sizeof(SDMTrellisBlockOutputCUDA), memoryCopyKind(dest, &dBlock)) == cudaSuccess)
        {
            if(sBlock.allocated == dBlock.allocated)
            {
                res = true;
                for(int i = 0; i < noBlocks && res; i++)
                {
                    if(cudaMemcpy(dBlock.data[i], sBlock.data[i], sBlock.allocated, memoryCopyKind(sBlock.data[i], dBlock.data[i])) != cudaSuccess)
                    {
                        res = false;
                    }
                }
            }
        }
    }
    return res;
}

//-------------------------------------------------------------------------------------------

void freeSDMTrellisCUDABlockData(SDMTrellisBlockDataCUDA *pBTrellis)
{
    if(pBTrellis != NULL)
    {
        cudaFree(pBTrellis);
    }
}

//-------------------------------------------------------------------------------------------

SDMTrellisBlockDataCUDA *allocateSDMTrellisCUDABlockData()
{
    SDMTrellisBlockDataCUDA *pBTrellis = NULL;
    if(cudaMalloc(&pBTrellis, sizeof(SDMTrellisBlockDataCUDA)) != cudaSuccess)
    {
        freeSDMTrellisCUDABlockData(pBTrellis);
        pBTrellis = NULL;
    }
    return pBTrellis;
}

//-------------------------------------------------------------------------------------------

void copySDMTrellisCUDABlockData(const SDMTrellisBlockDataCUDA *src, SDMTrellisBlockDataCUDA *dest)
{
    cudaMemcpy(dest, src, sizeof(SDMTrellisBlockDataCUDA), memoryCopyKind(src, dest));
}

//-------------------------------------------------------------------------------------------

bool sdmTrellisCUDAFindSplices(SDMTrellisBlockDataCUDA *pBlock, SDMTrellisBlockOutputCUDA *pOutput, int noBlocks)
{
    // Each CUDA block (one warp) handles 4 splices, and there are noBlocks - 1 splices.
    int nB = ((noBlocks - 1) + 3) / 4;
    if(nB < 1)
    {
        return true;
    }
    kSDMTrellisFindSplices<<<nB, 32>>>(pBlock, pOutput);
    return (cudaDeviceSynchronize() == cudaSuccess) ? true : false;
}

//-------------------------------------------------------------------------------------------

bool sdmTrellisCUDAPack(const SDMTrellisBlockDataCUDA *pBlock, const SDMTrellisBlockOutputCUDA *pOutput,
    uint8_t *out, int noOutSamples, bool isLSB)
{
    int nB = noOutSamples / 32;
    if((noOutSamples % 32) != 0)
    {
        nB++;
    }

    uint8_t *outGPU;

    if(isPointerForCUDADevice(out) > 0)
    {
        outGPU = out;
    }
    else
    {
        if(cudaMalloc(&outGPU, noOutSamples) != cudaSuccess)
            return false;
    }

    kSDMTrellisPack<<<nB, 32>>>(pBlock, pOutput, outGPU, noOutSamples, isLSB);
    bool res = (cudaDeviceSynchronize() == cudaSuccess) ? true : false;

    if(out != outGPU)
    {
        if(res)
        {
            if(cudaMemcpy(out, outGPU, noOutSamples, cudaMemcpyDeviceToHost) != cudaSuccess)
                res = false;
        }
        cudaFree(outGPU);
    }
    return res;
}

//-------------------------------------------------------------------------------------------

bool sdmTrellisCUDAPackByBlock(const SDMTrellisBlockDataCUDA *pBlock, const SDMTrellisBlockOutputCUDA *pOutput,
    uint8_t *outGPU, const int noDSDBytes, bool isLSB,
    std::vector<uint8_t *>& outBlocks, const int blkSize, uint8_t *cpuOutput)
{
    int nB = noDSDBytes / 32;
    if((noDSDBytes % 32) != 0)
    {
        nB++;
    }

    if(isPointerForCUDADevice(outGPU) <= 0)
        return false;
    
    bool res = false;
    kSDMTrellisPack<<<nB, 32>>>(pBlock, pOutput, outGPU, noDSDBytes, isLSB);
    if(cudaDeviceSynchronize() == cudaSuccess)
    {
        if(cpuOutput != nullptr)
        {
            cudaMemcpy(cpuOutput, outGPU, noDSDBytes, cudaMemcpyDeviceToHost);
        }
        res = true;
        for(int pos = 0, idx = 0; idx < outBlocks.size() && pos < noDSDBytes && res; idx++, pos += blkSize)
        {
            int amount = noDSDBytes - pos;
            if(amount > blkSize)
            {
                amount = blkSize;
            }
            uint8_t *o = outBlocks[idx];
            if(cudaMemcpy(o, &outGPU[pos], amount, cudaMemcpyDeviceToHost) != cudaSuccess)
            {
                res = false;
            }
        }
    }
    return res;
}

//-------------------------------------------------------------------------------------------
} // namespace engine
} // namespace omege
//-------------------------------------------------------------------------------------------
