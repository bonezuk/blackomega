#include <cuda_runtime.h>
#include <cufft.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common/inc/CommonTypes.h"
#include "engine/inc/FFTRadix2Cuda.h"
#include "engine/inc/FIRConvolutionAddOverlapCUDA.h"

//-------------------------------------------------------------------------------------------

constexpr int c_firCudaThreads = 256;
// Batch sizes for which plans are kept at once: the full batch, the odd tail of a run and
// the single block of the host convenience calls cover the real uses.
constexpr int c_firCudaMaxPlanSets = 8;

//-------------------------------------------------------------------------------------------

typedef struct s_FIRConvCudaPlanSet
{
    int batch;
    cufftHandle r2c;
    cufftHandle c2r;
    cufftHandle r2cHalf;
    bool hasHalf;
} FIRConvCudaPlanSet;

typedef struct s_FIRConvCudaPlanCache
{
    FIRConvCudaPlanSet set[c_firCudaMaxPlanSets];
    int count;
} FIRConvCudaPlanCache;

//-------------------------------------------------------------------------------------------

static inline unsigned int firCudaGrid(size_t n)
{
    return static_cast<unsigned int>((n + c_firCudaThreads - 1) / c_firCudaThreads);
}

//-------------------------------------------------------------------------------------------
/* Each block's input (inLen samples) laid out at padLen samples per block, zero padded. */
//-------------------------------------------------------------------------------------------

__global__ void kFIRPackInput(const double *in, double *packed, int inLen, int padLen, size_t total)
{
    const size_t idx = threadIdx.x + (static_cast<size_t>(blockIdx.x) * blockDim.x);
    if(idx < total)
    {
        const size_t b = idx / padLen;
        const int i = static_cast<int>(idx - (b * padLen));
        packed[idx] = (i < inLen) ? in[(b * inLen) + i] : 0.0;
    }
}

//-------------------------------------------------------------------------------------------

__device__ __forceinline__ double2 firCudaComplexMultiply(double2 x, double2 h)
{
    return make_double2((x.x * h.x) - (x.y * h.y), (x.x * h.y) + (x.y * h.x));
}

//-------------------------------------------------------------------------------------------
/* X[b][k] *= H[k] over the Nout bins of every block. */
//-------------------------------------------------------------------------------------------

__global__ void kFIRMultiply(const double2 *H, double2 *X, int Nout, size_t total)
{
    const size_t idx = threadIdx.x + (static_cast<size_t>(blockIdx.x) * blockDim.x);
    if(idx < total)
    {
        const int k = static_cast<int>(idx % Nout);
        X[idx] = firCudaComplexMultiply(X[idx], H[k]);
    }
}

//-------------------------------------------------------------------------------------------
/* Octave upscale: the N-point spectrum of a block zero-stuffed by two is its N/2-point
   spectrum repeated, and cuFFT's real transform of the N/2 samples gives bins 0..N/4 of
   that. Bins N/4 < k < N/2 are the conjugates of bins N/2 - k and bin N/2 is bin 0 again.
   The expansion is fused with the multiplication by the filter spectrum. */
//-------------------------------------------------------------------------------------------

__global__ void kFIRExpandAndMultiply(const double2 *Xh, const double2 *H, double2 *X, int N, int Nout, size_t total)
{
    const size_t idx = threadIdx.x + (static_cast<size_t>(blockIdx.x) * blockDim.x);
    if(idx < total)
    {
        const size_t b = idx / Nout;
        const int k = static_cast<int>(idx - (b * Nout));
        const int halfN = N >> 1;
        const int quarterN = N >> 2;
        const double2 *xh = &Xh[b * (quarterN + 1)];
        double2 v;

        if(k <= quarterN)
        {
            v = xh[k];
        }
        else if(k < halfN)
        {
            v = xh[halfN - k];
            v.y = -v.y;
        }
        else
        {
            v = xh[0];
        }
        X[idx] = firCudaComplexMultiply(v, H[k]);
    }
}

//-------------------------------------------------------------------------------------------
/* Overlap-add over a batch. Output sample i of block b is its own inverse transform plus,
   for i < M - 1, the tail (samples L..N-1) of the block before it: block b - 1 of this batch,
   or for block 0 the tail carried in from the previous call. The tail of the last block is
   written to the carry for the next call. scale folds the 1/N of the unnormalised inverse
   and the gain of the octave upscale into one multiply. The carry is read from olapIn and
   written to olapOut, two distinct buffers, so there is no ordering between threads. */
//-------------------------------------------------------------------------------------------

__global__ void kFIROverlapAdd(const double *y, const double *olapIn, double *olapOut, double *out,
                               int L, int M, int N, int noBlocks, double scale)
{
    const size_t idx = threadIdx.x + (static_cast<size_t>(blockIdx.x) * blockDim.x);
    const size_t total = static_cast<size_t>(noBlocks) * L;

    if(idx < total)
    {
        const size_t b = idx / L;
        const int i = static_cast<int>(idx - (b * L));
        double v = y[(b * N) + i] * scale;
        if(i < M - 1)
        {
            v += (b == 0) ? olapIn[i] : (y[((b - 1) * N) + L + i] * scale);
        }
        out[idx] = v;
    }
    else
    {
        const size_t j = idx - total;
        if(j < static_cast<size_t>(M - 1))
        {
            olapOut[j] = y[(static_cast<size_t>(noBlocks - 1) * N) + L + j] * scale;
        }
    }
}

//-------------------------------------------------------------------------------------------
// cuFFT plans, created for each batch size on first use.
//-------------------------------------------------------------------------------------------

static void firCudaDestroyPlanSet(FIRConvCudaPlanSet *set)
{
    cufftDestroy(set->r2c);
    cufftDestroy(set->c2r);
    if(set->hasHalf)
    {
        cufftDestroy(set->r2cHalf);
    }
    memset(set, 0, sizeof(FIRConvCudaPlanSet));
}

//-------------------------------------------------------------------------------------------

static FIRConvCudaPlanSet *firCudaPlanSet(FIRConvAddOverlapCuda_Data *data, int batch, bool needHalf)
{
    FIRConvCudaPlanCache *cache = static_cast<FIRConvCudaPlanCache *>(data->plans);
    FIRConvCudaPlanSet *set = NULL;

    if(cache == NULL || batch < 1 || batch > data->maxBatch)
    {
        return NULL;
    }

    for(int i = 0; i < cache->count && set == NULL; i++)
    {
        if(cache->set[i].batch == batch)
        {
            set = &cache->set[i];
        }
    }

    if(set == NULL)
    {
        if(cache->count >= c_firCudaMaxPlanSets)
        {
            // Full: give up the most recently added set.
            set = &cache->set[cache->count - 1];
            firCudaDestroyPlanSet(set);
        }
        else
        {
            set = &cache->set[cache->count];
            cache->count++;
        }
        memset(set, 0, sizeof(FIRConvCudaPlanSet));
        cufftResult r = cufftPlan1d(&set->r2c, data->N, CUFFT_D2Z, batch);
        if(r != CUFFT_SUCCESS)
        {
            fprintf(stderr, "FIRConvAddOverlapCUDA: D2Z plan N=%d batch=%d failed (cufft %d)\n", data->N, batch, static_cast<int>(r));
            cache->count--;
            return NULL;
        }
        r = cufftPlan1d(&set->c2r, data->N, CUFFT_Z2D, batch);
        if(r != CUFFT_SUCCESS)
        {
            fprintf(stderr, "FIRConvAddOverlapCUDA: Z2D plan N=%d batch=%d failed (cufft %d)\n", data->N, batch, static_cast<int>(r));
            cufftDestroy(set->r2c);
            cache->count--;
            return NULL;
        }
        set->batch = batch;
    }

    if(needHalf && !set->hasHalf)
    {
        cufftResult r = cufftPlan1d(&set->r2cHalf, data->N / 2, CUFFT_D2Z, batch);
        if(r != CUFFT_SUCCESS)
        {
            fprintf(stderr, "FIRConvAddOverlapCUDA: D2Z plan N=%d batch=%d failed (cufft %d)\n", data->N / 2, batch, static_cast<int>(r));
            return NULL;
        }
        set->hasHalf = true;
    }
    return set;
}

//-------------------------------------------------------------------------------------------

void FIRConvAddOverlapCUDA_Free(FIRConvAddOverlapCuda_Data *data)
{
    if(data != NULL)
    {
        if(data->plans != NULL)
        {
            FIRConvCudaPlanCache *cache = static_cast<FIRConvCudaPlanCache *>(data->plans);
            for(int i = 0; i < cache->count; i++)
            {
                firCudaDestroyPlanSet(&cache->set[i]);
            }
            free(cache);
        }
        if(data->firH != NULL)
        {
            cudaFree(data->firH);
        }
        if(data->in != NULL)
        {
            cudaFree(data->in);
        }
        if(data->Xh != NULL)
        {
            cudaFree(data->Xh);
        }
        if(data->X != NULL)
        {
            cudaFree(data->X);
        }
        if(data->y != NULL)
        {
            cudaFree(data->y);
        }
        if(data->out != NULL)
        {
            cudaFree(data->out);
        }
        for(int i = 0; i < 2; i++)
        {
            if(data->olap[i] != NULL)
            {
                cudaFree(data->olap[i]);
            }
        }
        free(data);
    }
}

//-------------------------------------------------------------------------------------------

size_t FIRConvAddOverlapCUDA_BytesPerBlock(int firSize, int outputSize)
{
    const size_t N = static_cast<size_t>(outputSize) + static_cast<size_t>(firSize) - 1;
    const size_t Nout = (N / 2) + 1;
    // Buffers: in N and y N reals, Xh (N/4 + 1) and X Nout complex, out L reals.
    size_t bytes = ((2 * N) + static_cast<size_t>(outputSize)) * sizeof(double);
    bytes += (((N / 4) + 1) + Nout) * 2 * sizeof(double);
    // cuFFT's work areas for the three plans of a batch, taken per block.
    const int n = static_cast<int>(N);
    const cufftType types[3] = { CUFFT_D2Z, CUFFT_Z2D, CUFFT_D2Z };
    const int sizes[3] = { n, n, n / 2 };
    for(int i = 0; i < 3; i++)
    {
        size_t work = 0;
        if(cufftEstimate1d(sizes[i], types[i], 1, &work) == CUFFT_SUCCESS)
        {
            bytes += work;
        }
        else
        {
            bytes += static_cast<size_t>(sizes[i]) * 2 * sizeof(double);
        }
    }
    return bytes;
}

//-------------------------------------------------------------------------------------------

int FIRConvAddOverlapCUDA_BatchForBudget(const int *firSizes, const int *outputSizes, int noFilters, int wanted, size_t budgetBytes)
{
    size_t perBlock = 0;

    if(wanted < 1 || firSizes == NULL || outputSizes == NULL || noFilters < 1)
    {
        return 1;
    }
    for(int i = 0; i < noFilters; i++)
    {
        perBlock += FIRConvAddOverlapCUDA_BytesPerBlock(firSizes[i], outputSizes[i]);
    }
    if(perBlock == 0)
    {
        return 1;
    }
    size_t batch = budgetBytes / perBlock;
    if(batch < 1)
    {
        batch = 1;
    }
    if(batch >= static_cast<size_t>(wanted))
    {
        return wanted;
    }
    // The same number of runs with the blocks spread evenly over them.
    const int runs = (wanted + static_cast<int>(batch) - 1) / static_cast<int>(batch);
    return (wanted + runs - 1) / runs;
}

//-------------------------------------------------------------------------------------------

int FIRConvAddOverlapCUDA_MaxBatch(const FIRConvAddOverlapCuda_Data *data)
{
    return (data != NULL) ? data->maxBatch : 0;
}

//-------------------------------------------------------------------------------------------

FIRConvAddOverlapCuda_Data *FIRConvAddOverlapCUDA_InitBatch(const double *firCoeff, int firSize, int outputSize, int maxBatch)
{
    FIRConvAddOverlapCuda_Data *data;
    FIRConvCudaPlanSet *plans;

    if(firCoeff == NULL || firSize < 2 || outputSize < 1 || maxBatch < 1)
    {
        return NULL;
    }

    data = static_cast<FIRConvAddOverlapCuda_Data *>(calloc(1, sizeof(FIRConvAddOverlapCuda_Data)));
    if(data == NULL)
    {
        return NULL;
    }

    data->M = firSize;
    data->L = outputSize;
    data->N = data->L + data->M - 1;
    data->Nout = (data->N / 2) + 1;
    data->maxBatch = maxBatch;

    // The octave upscale needs the N / 2-point transform to have whole bins up to N / 4.
    if(data->N & 0x3)
        goto firinit_error;

    data->plans = calloc(1, sizeof(FIRConvCudaPlanCache));
    if(data->plans == NULL)
        goto firinit_error;

    {
        const size_t batch = static_cast<size_t>(maxBatch);
        const size_t N = static_cast<size_t>(data->N);
        if(cudaMalloc(&data->firH, data->Nout * 2 * sizeof(double)) != cudaSuccess)
            goto firinit_error;
        if(cudaMalloc(&data->in, batch * N * sizeof(double)) != cudaSuccess)
            goto firinit_error;
        if(cudaMalloc(&data->Xh, batch * ((N / 4) + 1) * 2 * sizeof(double)) != cudaSuccess)
            goto firinit_error;
        if(cudaMalloc(&data->X, batch * data->Nout * 2 * sizeof(double)) != cudaSuccess)
            goto firinit_error;
        if(cudaMalloc(&data->y, batch * N * sizeof(double)) != cudaSuccess)
            goto firinit_error;
        if(cudaMalloc(&data->out, batch * data->L * sizeof(double)) != cudaSuccess)
            goto firinit_error;
        for(int i = 0; i < 2; i++)
        {
            if(cudaMalloc(&data->olap[i], (data->M - 1) * sizeof(double)) != cudaSuccess)
                goto firinit_error;
            if(cudaMemset(data->olap[i], 0, (data->M - 1) * sizeof(double)) != cudaSuccess)
                goto firinit_error;
        }
    }

    // The spectrum of the zero padded filter, with the single block plans.
    plans = firCudaPlanSet(data, 1, false);
    if(plans == NULL)
        goto firinit_error;
    if(cudaMemcpy(data->in, firCoeff, data->M * sizeof(double), cudaMemcpyHostToDevice) != cudaSuccess)
        goto firinit_error;
    if(cudaMemset(&(data->in[data->M]), 0, (data->N - data->M) * sizeof(double)) != cudaSuccess)
        goto firinit_error;
    if(cufftExecD2Z(plans->r2c, data->in, reinterpret_cast<cufftDoubleComplex *>(data->X)) != CUFFT_SUCCESS)
        goto firinit_error;
    if(cudaMemcpy(data->firH, data->X, data->Nout * 2 * sizeof(double), cudaMemcpyDeviceToDevice) != cudaSuccess)
        goto firinit_error;

    // The plans for a full batch are made now rather than on the first call: cuFFT plan
    // creation is slow, and the first call is on the audio path.
    if(firCudaPlanSet(data, maxBatch, true) == NULL)
        goto firinit_error;

    return data;

firinit_error:
    FIRConvAddOverlapCUDA_Free(data);
    return NULL;
}

//-------------------------------------------------------------------------------------------

FIRConvAddOverlapCuda_Data *FIRConvAddOverlapCUDA_Init(const double *firCoeff, int firSize, int outputSize)
{
    return FIRConvAddOverlapCUDA_InitBatch(firCoeff, firSize, outputSize, 1);
}

//-------------------------------------------------------------------------------------------
/* The batch: pack, forward transform (half length for the octave upscale), multiply by the
   filter, inverse transform, overlap-add. Everything runs on the default stream in order,
   so the caller can hand data->out straight to the next filter or to a cudaMemcpy. */
//-------------------------------------------------------------------------------------------

static bool firCudaRunBatch(const double *in, int noBlocks, bool isOctave, bool isInputHost, FIRConvAddOverlapCuda_Data *data)
{
    if(in == NULL || data == NULL || noBlocks < 1 || noBlocks > data->maxBatch)
    {
        return false;
    }

    FIRConvCudaPlanSet *plans = firCudaPlanSet(data, noBlocks, isOctave);
    if(plans == NULL)
    {
        return false;
    }

    const int inLen = (isOctave) ? (data->L >> 1) : data->L;
    const int padLen = (isOctave) ? (data->N >> 1) : data->N;
    const size_t noIn = static_cast<size_t>(noBlocks) * inLen;
    const size_t noPacked = static_cast<size_t>(noBlocks) * padLen;
    const size_t noBins = static_cast<size_t>(noBlocks) * data->Nout;

    // Host input is staged through y, which is free until the inverse transform.
    const double *dIn = in;
    if(isInputHost)
    {
        cudaError_t err = cudaMemcpy(data->y, in, noIn * sizeof(double), cudaMemcpyHostToDevice);
        if(err != cudaSuccess)
        {
            fprintf(stderr, "FIRConvAddOverlapCUDA: input copy failed (%s)\n", cudaGetErrorString(err));
            return false;
        }
        dIn = data->y;
    }

    kFIRPackInput<<<firCudaGrid(noPacked), c_firCudaThreads>>>(dIn, data->in, inLen, padLen, noPacked);

    const double2 *H = reinterpret_cast<const double2 *>(data->firH);
    double2 *X = reinterpret_cast<double2 *>(data->X);
    cufftResult r;
    if(isOctave)
    {
        r = cufftExecD2Z(plans->r2cHalf, data->in, reinterpret_cast<cufftDoubleComplex *>(data->Xh));
        if(r != CUFFT_SUCCESS)
        {
            fprintf(stderr, "FIRConvAddOverlapCUDA: D2Z N=%d batch=%d failed (cufft %d)\n", data->N / 2, noBlocks, static_cast<int>(r));
            return false;
        }
        kFIRExpandAndMultiply<<<firCudaGrid(noBins), c_firCudaThreads>>>(reinterpret_cast<const double2 *>(data->Xh), H, X,
            data->N, data->Nout, noBins);
    }
    else
    {
        r = cufftExecD2Z(plans->r2c, data->in, reinterpret_cast<cufftDoubleComplex *>(data->X));
        if(r != CUFFT_SUCCESS)
        {
            fprintf(stderr, "FIRConvAddOverlapCUDA: D2Z N=%d batch=%d failed (cufft %d)\n", data->N, noBlocks, static_cast<int>(r));
            return false;
        }
        kFIRMultiply<<<firCudaGrid(noBins), c_firCudaThreads>>>(H, X, data->Nout, noBins);
    }

    r = cufftExecZ2D(plans->c2r, reinterpret_cast<cufftDoubleComplex *>(data->X), data->y);
    if(r != CUFFT_SUCCESS)
    {
        fprintf(stderr, "FIRConvAddOverlapCUDA: Z2D N=%d batch=%d failed (cufft %d)\n", data->N, noBlocks, static_cast<int>(r));
        return false;
    }

    const double scale = ((isOctave) ? 2.0 : 1.0) / static_cast<double>(data->N);
    const size_t noOut = (static_cast<size_t>(noBlocks) * data->L) + static_cast<size_t>(data->M - 1);
    kFIROverlapAdd<<<firCudaGrid(noOut), c_firCudaThreads>>>(data->y, data->olap[data->olapIdx], data->olap[data->olapIdx ^ 1],
        data->out, data->L, data->M, data->N, noBlocks, scale);
    data->olapIdx ^= 1;

    cudaError_t err = cudaGetLastError();
    if(err != cudaSuccess)
    {
        fprintf(stderr, "FIRConvAddOverlapCUDA: kernel launch failed N=%d batch=%d (%s)\n", data->N, noBlocks, cudaGetErrorString(err));
        return false;
    }
    return true;
}

//-------------------------------------------------------------------------------------------

bool FIRConvAddOverlapCUDA_Process(const double *in, double *out, FIRConvAddOverlapCuda_Data *data)
{
    if(out == NULL || !firCudaRunBatch(in, 1, false, true, data))
        return false;
    return (cudaMemcpy(out, data->out, data->L * sizeof(double), cudaMemcpyDeviceToHost) == cudaSuccess);
}

//-------------------------------------------------------------------------------------------

bool FIRConvAddOverlapCUDA_OctaveUpscale_Process(const double *in, double *out, FIRConvAddOverlapCuda_Data *data)
{
    if(out == NULL || !firCudaRunBatch(in, 1, true, true, data))
        return false;
    return (cudaMemcpy(out, data->out, data->L * sizeof(double), cudaMemcpyDeviceToHost) == cudaSuccess);
}

//-------------------------------------------------------------------------------------------

const double *FIRConvAddOverlapCUDA_OctaveUpscale_Process_Device(const double *in, FIRConvAddOverlapCuda_Data *data, bool isInputHost)
{
    return FIRConvAddOverlapCUDA_OctaveUpscale_ProcessBatch_Device(in, 1, data, isInputHost);
}

//-------------------------------------------------------------------------------------------

const double *FIRConvAddOverlapCUDA_OctaveUpscale_ProcessBatch_Device(const double *in, int noBlocks, FIRConvAddOverlapCuda_Data *data, bool isInputHost)
{
    if(!firCudaRunBatch(in, noBlocks, true, isInputHost, data))
        return NULL;
    return data->out;
}

//-------------------------------------------------------------------------------------------

bool FIRConvAddOverlapCUDA_OctaveUpscale_ProcessBatch(const double *in, double *out, int noBlocks, FIRConvAddOverlapCuda_Data *data)
{
    if(out == NULL || !firCudaRunBatch(in, noBlocks, true, true, data))
        return false;
    return (cudaMemcpy(out, data->out, static_cast<size_t>(noBlocks) * data->L * sizeof(double), cudaMemcpyDeviceToHost) == cudaSuccess);
}

//-------------------------------------------------------------------------------------------
