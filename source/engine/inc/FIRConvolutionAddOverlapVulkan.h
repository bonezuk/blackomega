//-------------------------------------------------------------------------------------------
#ifndef __OMEGA_ENGINE_FIRCONVOLUTIONADDOVERLAPVULKAN_H
#define __OMEGA_ENGINE_FIRCONVOLUTIONADDOVERLAPVULKAN_H
#if defined(OMEGA_VULKAN)
//-------------------------------------------------------------------------------------------

#include <stddef.h>

#include "engine/inc/EngineDLL.h"

//-------------------------------------------------------------------------------------------
/* FIR filtering by FFT overlap-add on the GPU, with VkFFT doing the transforms and our own
   shaders the rest, like FIRConvolutionAddOverlapCUDA.h does with cuFFT.

   A filter instance is sized for batches of up to maxBatch consecutive blocks: one call
   transforms, multiplies and inverse transforms all the blocks of a batch at once, and the
   overlap-add of block b takes its carry from the inverse transform of block b - 1 in the
   same batch, so the blocks of a batch never wait on each other. Only the tail of the last
   block is carried over to the next call. The blocks of a batch are contiguous in memory:
   input block b at in + b * (input block length), output block b at out + b * L.

   Differences from the CUDA version:
   - Samples are float in and out, filter coefficients stay double.
   - "Device memory" is an opaque handle (FIRConvVulkanBuffer), not a pointer to samples.
     The calls return before the GPU has finished; FIRConvAddOverlapVulkan_CopyToHost waits
     and copies, like cudaMemcpy.
   - Without a suitable GPU (Vulkan 1.3, subgroups of 32) FIRConvAddOverlapVulkan_IsAvailable()
     is false and Init returns NULL, so a caller can use the CPU.
   - firSize > outputSize + 1 is refused; the CUDA code accepts it and loses part of the
     overlap.

   Different filters may be used on different threads at once, one filter by one thread at a
   time. InitBatch makes the FFTs of an octave upscale of a full batch. Plain mode and other
   batch sizes make theirs on first use: fast if their shaders are kept on disk (see
   OmegaVulkanShaders.h), 0.1 to 0.4 s if not, which must not happen on the audio path. */
//-------------------------------------------------------------------------------------------

// Samples in GPU memory: the output of one filter, and the input of the next. Belongs to the
// filter that returned it. Valid until the next call on that filter, or until it is freed.
typedef struct s_FIRConvVulkanBuffer FIRConvVulkanBuffer;

typedef struct s_FIRConvAddOverlapVulkan_Data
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
} FIRConvAddOverlapVulkan_Data;

//-------------------------------------------------------------------------------------------

/* True if there is a GPU that can run the shaders. Takes the place of initCUDAOmega. */
ENGINE_EXPORT bool FIRConvAddOverlapVulkan_IsAvailable();

/* For measuring: the GPU's time in ms for the 5 parts of the last run of this filter: pack,
   forward FFT, multiply, inverse FFT, overlap-add. The first call only turns it on. */
ENGINE_EXPORT bool FIRConvAddOverlapVulkan_GPUTimes(FIRConvAddOverlapVulkan_Data *data, double *ms);

ENGINE_EXPORT void FIRConvAddOverlapVulkan_Free(FIRConvAddOverlapVulkan_Data *data);

/* A filter for one block per call. */
ENGINE_EXPORT FIRConvAddOverlapVulkan_Data *FIRConvAddOverlapVulkan_Init(const double *firCoeff, int firSize, int outputSize);

/* A filter for up to maxBatch blocks per call. Returns NULL, and says why on stderr, for:
   firCoeff NULL, firSize < 2, outputSize < 2 or odd, maxBatch < 1, firSize > outputSize + 1,
   N = L + M - 1 not f * 2^n with f = 1, 3, 5 or 15 and n >= 3, no suitable GPU, or not enough
   memory on it. */
ENGINE_EXPORT FIRConvAddOverlapVulkan_Data *FIRConvAddOverlapVulkan_InitBatch(const double *firCoeff, int firSize, int outputSize, int maxBatch);

ENGINE_EXPORT int FIRConvAddOverlapVulkan_MaxBatch(const FIRConvAddOverlapVulkan_Data *data);

/* Device memory a filter of these dimensions needs for each block of its batch, buffers and the
   work areas of VkFFT included, for sizing a batch to a memory budget. A filter needs about as
   much once more, whatever its batch, for its spectrum, its tail and the tables of VkFFT. */
ENGINE_EXPORT size_t FIRConvAddOverlapVulkan_BytesPerBlock(int firSize, int outputSize);

/* The batch, 1 to wanted, for a chain of noFilters filters of these sizes to process wanted
   blocks within budgetBytes of device memory in as few runs as possible, the runs evened
   out: 32 blocks that fit 31 at a time go as two runs of 16, not 31 and 1. */
ENGINE_EXPORT int FIRConvAddOverlapVulkan_BatchForBudget(const int *firSizes, const int *outputSizes, int noFilters, int wanted, size_t budgetBytes);

// host to host
ENGINE_EXPORT bool FIRConvAddOverlapVulkan_Process(const float *in, float *out, FIRConvAddOverlapVulkan_Data *data);

/* Octave upscale: one block of L / 2 samples in, L samples out, host to host. */
ENGINE_EXPORT bool FIRConvAddOverlapVulkan_OctaveUpscale_Process(const float *in, float *out, FIRConvAddOverlapVulkan_Data *data);

/* Octave upscale of noBlocks (1 to maxBatch) consecutive blocks of L / 2 samples, contiguous
   in host memory. */
ENGINE_EXPORT bool FIRConvAddOverlapVulkan_OctaveUpscale_ProcessBatch(const float *in, float *out, int noBlocks, FIRConvAddOverlapVulkan_Data *data);

// These return before the GPU has finished; NULL on failure. In CUDA they are one function
// with an isInputHost argument.
ENGINE_EXPORT const FIRConvVulkanBuffer *FIRConvAddOverlapVulkan_OctaveUpscale_Process_HostToDevice(const float *in, FIRConvAddOverlapVulkan_Data *data);

ENGINE_EXPORT const FIRConvVulkanBuffer *FIRConvAddOverlapVulkan_OctaveUpscale_ProcessBatch_HostToDevice(const float *in, int noBlocks, FIRConvAddOverlapVulkan_Data *data);

/* Octave upscale of noBlocks (1 to maxBatch) consecutive blocks of L / 2 samples in another
   filter's output. A handle with fewer than noBlocks * (L / 2) samples, and the filter's own
   output handle, are refused. */
ENGINE_EXPORT const FIRConvVulkanBuffer *FIRConvAddOverlapVulkan_OctaveUpscale_Process_Device(const FIRConvVulkanBuffer *in, FIRConvAddOverlapVulkan_Data *data);

ENGINE_EXPORT const FIRConvVulkanBuffer *FIRConvAddOverlapVulkan_OctaveUpscale_ProcessBatch_Device(const FIRConvVulkanBuffer *in, int noBlocks, FIRConvAddOverlapVulkan_Data *data);

/* Waits for the GPU, then copies the first noSamples samples. false if the work, or the work
   of any filter before it in the chain, failed, or if the buffer holds fewer samples. */
ENGINE_EXPORT bool FIRConvAddOverlapVulkan_CopyToHost(const FIRConvVulkanBuffer *buffer, float *out, size_t noSamples);

//-------------------------------------------------------------------------------------------
#endif
//-------------------------------------------------------------------------------------------
#endif
