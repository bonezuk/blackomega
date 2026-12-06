//-------------------------------------------------------------------------------------------
#ifndef __OMEGA_ENGINE_FIRCONVOLUTIONADDOVERLAPCUDA_H
#define __OMEGA_ENGINE_FIRCONVOLUTIONADDOVERLAPCUDA_H
//-------------------------------------------------------------------------------------------

#include <stddef.h>

#include "engine/inc/EngineDLL.h"
#include "engine/inc/FFTRadix2Cuda.h"

//-------------------------------------------------------------------------------------------
/* FIR filtering by FFT overlap-add on the GPU, with cuFFT doing the transforms.

   A filter instance is sized for batches of up to maxBatch consecutive blocks: one call
   transforms, multiplies and inverse transforms all the blocks of a batch at once (batched
   cuFFT plans), and the overlap-add of block b takes its carry from the inverse transform of
   block b - 1 in the same batch, so the blocks of a batch never wait on each other. Only the
   tail of the last block is carried over to the next call. The blocks of a batch are
   contiguous in memory: input block b at in + b * (input block length), output block b at
   out + b * L. The output of one call stays valid until the next call on the same filter. */
//-------------------------------------------------------------------------------------------

typedef struct s_FIRConvAddOverlapCuda_Data
{
    // length of FIR filter = firSize
    int M;
    // length of input/output audio block = outputSize
    int L;
    // length of FFT (N = L + M - 1), a multiple of 4
    int N;
    // number of complex bins of a real transform, N / 2 + 1
    int Nout;
    // most blocks processed by one call
    int maxBatch;
    // Nout complex: the transform of the FIR filter
    double *firH;
    // maxBatch * N reals: the zero padded input blocks
    double *in;
    // maxBatch * (N / 4 + 1) complex: the N / 2-point spectra of the octave upscale input
    double *Xh;
    // maxBatch * Nout complex: the block spectra
    double *X;
    // maxBatch * N reals: the inverse transforms
    double *y;
    // maxBatch * L reals: the output blocks
    double *out;
    // M - 1 reals each: the tail carried to the next call, alternating between the two
    double *olap[2];
    int olapIdx;
    // cuFFT plans for each batch size used so far (internal to the implementation)
    void *plans;
} FIRConvAddOverlapCuda_Data;

//-------------------------------------------------------------------------------------------

ENGINE_EXPORT void FIRConvAddOverlapCUDA_Free(FIRConvAddOverlapCuda_Data *data);

/* A filter for one block per call. */
ENGINE_EXPORT FIRConvAddOverlapCuda_Data *FIRConvAddOverlapCUDA_Init(const double *firCoeff, int firSize, int outputSize);

/* A filter for up to maxBatch blocks per call. */
ENGINE_EXPORT FIRConvAddOverlapCuda_Data *FIRConvAddOverlapCUDA_InitBatch(const double *firCoeff, int firSize, int outputSize, int maxBatch);

ENGINE_EXPORT int FIRConvAddOverlapCUDA_MaxBatch(const FIRConvAddOverlapCuda_Data *data);

/* Approximate device memory a filter of these dimensions needs for each block of its batch,
   buffers and cuFFT work areas included, for sizing a batch to a memory budget. */
ENGINE_EXPORT size_t FIRConvAddOverlapCUDA_BytesPerBlock(int firSize, int outputSize);

/* The batch, 1 to wanted, for a chain of noFilters filters of these sizes to process wanted
   blocks within budgetBytes of device memory in as few runs as possible, the runs evened
   out: 32 blocks that fit 31 at a time go as two runs of 16, not 31 and 1. */
ENGINE_EXPORT int FIRConvAddOverlapCUDA_BatchForBudget(const int *firSizes, const int *outputSizes, int noFilters, int wanted, size_t budgetBytes);

/* One block of L samples, host to host. */
ENGINE_EXPORT bool FIRConvAddOverlapCUDA_Process(const double *in, double *out, FIRConvAddOverlapCuda_Data *data);

/* Octave upscale: one block of L / 2 samples in, L samples out, host to host. */
ENGINE_EXPORT bool FIRConvAddOverlapCUDA_OctaveUpscale_Process(const double *in, double *out, FIRConvAddOverlapCuda_Data *data);

/* Octave upscale of one block of L / 2 samples, in host or device memory. Returns the L
   output samples in device memory, or NULL on failure. */
ENGINE_EXPORT const double *FIRConvAddOverlapCUDA_OctaveUpscale_Process_Device(const double *in, FIRConvAddOverlapCuda_Data *data, bool isInputHost);

/* Octave upscale of noBlocks (1 to maxBatch) consecutive blocks of L / 2 samples, contiguous
   in host or device memory. Returns the noBlocks * L output samples in device memory, or
   NULL on failure. */
ENGINE_EXPORT const double *FIRConvAddOverlapCUDA_OctaveUpscale_ProcessBatch_Device(const double *in, int noBlocks, FIRConvAddOverlapCuda_Data *data, bool isInputHost);

/* As above, host to host: noBlocks * L / 2 samples in, noBlocks * L samples out. */
ENGINE_EXPORT bool FIRConvAddOverlapCUDA_OctaveUpscale_ProcessBatch(const double *in, double *out, int noBlocks, FIRConvAddOverlapCuda_Data *data);

//-------------------------------------------------------------------------------------------
#endif
//-------------------------------------------------------------------------------------------
