//-------------------------------------------------------------------------------------------
#ifndef __OMEGA_ENGINE_FIRCONVOLUTIONADDOVERLAPMETAL_H
#define __OMEGA_ENGINE_FIRCONVOLUTIONADDOVERLAPMETAL_H
#if defined(OMEGA_MACOSX)
//-------------------------------------------------------------------------------------------

#include <stddef.h>

#include "engine/inc/EngineDLL.h"

//-------------------------------------------------------------------------------------------
/* FIR filtering by FFT overlap-add on the GPU, with Apple's MPSGraph doing the transforms
   and our own kernels the rest, like FIRConvolutionAddOverlapCUDA.h does with cuFFT.

   A filter instance is sized for batches of up to maxBatch consecutive blocks: one call
   transforms, multiplies and inverse transforms all the blocks of a batch at once, and the
   overlap-add of block b takes its carry from the inverse transform of block b - 1 in the
   same batch, so the blocks of a batch never wait on each other. Only the tail of the last
   block is carried over to the next call. The blocks of a batch are contiguous in memory:
   input block b at in + b * (input block length), output block b at out + b * L.

   Differences from the CUDA version:
   - Metal has no double: samples are float in and out, filter coefficients stay double.
   - "Device memory" is an opaque handle (FIRConvMetalBuffer), not a pointer to samples.
     The calls return before the GPU has finished; FIRConvAddOverlapMetal_CopyToHost waits
     and copies, like cudaMemcpy.
   - It runs only on Apple GPUs. Elsewhere FIRConvAddOverlapMetal_IsAvailable() is false and
     Init returns NULL, so a caller can use the CPU.
   - firSize > outputSize + 1 is refused; the CUDA code accepts it and loses part of the
     overlap.

   The first run of a batch size compiles Apple's shaders and can take 0.1 to 0.8 s, which
   must not happen on the audio path: InitBatch warms up the octave upscale of a full batch,
   and plain mode, and the other batch sizes, still compile on their first use. */
//-------------------------------------------------------------------------------------------

// Samples in GPU memory: the output of one filter, and the input of the next. Belongs to the
// filter that returned it. Valid until the next call on that filter, or until it is freed.
typedef struct s_FIRConvMetalBuffer FIRConvMetalBuffer;

typedef struct s_FIRConvAddOverlapMetal_Data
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
	// internal to the implementation
	void *impl;
} FIRConvAddOverlapMetal_Data;

//-------------------------------------------------------------------------------------------

/* True on a machine with an Apple GPU that can run the kernels. Takes the place of
   initCUDAOmega. */
ENGINE_EXPORT bool FIRConvAddOverlapMetal_IsAvailable();

ENGINE_EXPORT void FIRConvAddOverlapMetal_Free(FIRConvAddOverlapMetal_Data *data);

/* A filter for one block per call. */
ENGINE_EXPORT FIRConvAddOverlapMetal_Data *FIRConvAddOverlapMetal_Init(const double *firCoeff, int firSize, int outputSize);

/* A filter for up to maxBatch blocks per call. Returns NULL, and says why on stderr, for:
   firCoeff NULL, firSize < 2, outputSize < 2 or odd, maxBatch < 1, firSize > outputSize + 1,
   N = L + M - 1 not a multiple of 4 or smaller than 8, no Apple GPU, or a size Apple's vDSP
   has no transform for. Ends with a warm-up: one octave upscale of maxBatch blocks of zeros,
   waited for, so the first real run does not pay for compiling Apple's shaders. */
ENGINE_EXPORT FIRConvAddOverlapMetal_Data *FIRConvAddOverlapMetal_InitBatch(const double *firCoeff, int firSize, int outputSize, int maxBatch);

ENGINE_EXPORT int FIRConvAddOverlapMetal_MaxBatch(const FIRConvAddOverlapMetal_Data *data);

/* Approximate device memory a filter of these dimensions needs for each block of its batch,
   buffers and the FFT work areas included, for sizing a batch to a memory budget. */
ENGINE_EXPORT size_t FIRConvAddOverlapMetal_BytesPerBlock(int firSize, int outputSize);

/* The batch, 1 to wanted, for a chain of noFilters filters of these sizes to process wanted
   blocks within budgetBytes of device memory in as few runs as possible, the runs evened
   out: 32 blocks that fit 31 at a time go as two runs of 16, not 31 and 1. */
ENGINE_EXPORT int FIRConvAddOverlapMetal_BatchForBudget(const int *firSizes, const int *outputSizes, int noFilters, int wanted, size_t budgetBytes);

// host to host
ENGINE_EXPORT bool FIRConvAddOverlapMetal_Process(const float *in, float *out, FIRConvAddOverlapMetal_Data *data);

/* Octave upscale: one block of L / 2 samples in, L samples out, host to host. */
ENGINE_EXPORT bool FIRConvAddOverlapMetal_OctaveUpscale_Process(const float *in, float *out, FIRConvAddOverlapMetal_Data *data);

/* Octave upscale of noBlocks (1 to maxBatch) consecutive blocks of L / 2 samples, contiguous
   in host memory. */
ENGINE_EXPORT bool FIRConvAddOverlapMetal_OctaveUpscale_ProcessBatch(const float *in, float *out, int noBlocks, FIRConvAddOverlapMetal_Data *data);

// These return before the GPU has finished; NULL on failure. In CUDA they are one function
// with an isInputHost argument.
ENGINE_EXPORT const FIRConvMetalBuffer *FIRConvAddOverlapMetal_OctaveUpscale_Process_HostToDevice(const float *in, FIRConvAddOverlapMetal_Data *data);

ENGINE_EXPORT const FIRConvMetalBuffer *FIRConvAddOverlapMetal_OctaveUpscale_ProcessBatch_HostToDevice(const float *in, int noBlocks, FIRConvAddOverlapMetal_Data *data);

/* Octave upscale of noBlocks (1 to maxBatch) consecutive blocks of L / 2 samples in another
   filter's output. A handle with fewer than noBlocks * (L / 2) samples, and the filter's own
   output handle, are refused. */
ENGINE_EXPORT const FIRConvMetalBuffer *FIRConvAddOverlapMetal_OctaveUpscale_Process_Device(const FIRConvMetalBuffer *in, FIRConvAddOverlapMetal_Data *data);

ENGINE_EXPORT const FIRConvMetalBuffer *FIRConvAddOverlapMetal_OctaveUpscale_ProcessBatch_Device(const FIRConvMetalBuffer *in, int noBlocks, FIRConvAddOverlapMetal_Data *data);

/* Waits for the GPU, then copies the first noSamples samples. false if the work, or the work
   of any filter before it in the chain, failed, or if the buffer holds fewer samples. */
ENGINE_EXPORT bool FIRConvAddOverlapMetal_CopyToHost(const FIRConvMetalBuffer *buffer, float *out, size_t noSamples);

//-------------------------------------------------------------------------------------------
#endif
//-------------------------------------------------------------------------------------------
#endif
