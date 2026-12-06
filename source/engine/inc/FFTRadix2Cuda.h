//-------------------------------------------------------------------------------------------
#ifndef __OMEGA_ENGINE_FFTRADIX2CUDA_H
#define __OMEGA_ENGINE_FFTRADIX2CUDA_H
//-------------------------------------------------------------------------------------------

#include "engine/inc/EngineDLL.h"
#include "engine/inc/OmegaCUDACommon.h"

//-------------------------------------------------------------------------------------------
/* Double precision real FFTs of a power of two length N on the GPU, computed by cuFFT.
   Complex values are stored as pairs of doubles (re, im); a real to complex transform of N
   samples gives the N/2 + 1 non-negative frequency bins. The plans are cuFFT handles (an int)
   so that this header does not depend on cufft.h. */
//-------------------------------------------------------------------------------------------

typedef struct s_FFTRadix2Cuda_Data
{
	int N;
	int noBits;
	/* cuFFT plans: N-point real to complex, N-point complex to real and the N/2-point real
	   to complex used by the octave upscale. planMask records which have been created. */
	int planR2C;
	int planC2R;
	int planR2CHalf;
	unsigned int planMask;
	/* Device buffers. xA and xB hold 2 * (N + 1) doubles each: real signals of N samples or
	   scratch; X holds the (N / 2 + 1) complex bins of a transform, 2 * (N / 2 + 1) doubles. */
	double *xA;
	double *xB;
	double *X;
} FFTRadix2Cuda_Data;

//-------------------------------------------------------------------------------------------

ENGINE_EXPORT void FFTRadix2Cuda_Free(FFTRadix2Cuda_Data *data);

ENGINE_EXPORT FFTRadix2Cuda_Data *FFTRadix2Cuda_Init(int N);

/* Forward transform of N real samples in device memory. The N / 2 + 1 complex bins are
   left in data->X. */
ENGINE_EXPORT bool FFTRadix2Cuda_R2C_DFT_OnDevice(const double *in, FFTRadix2Cuda_Data *data);

/* Host to host: x has N samples, X receives 2 * (N / 2 + 1) doubles. */
ENGINE_EXPORT bool FFTRadix2Cuda_R2C_DFT(const double *x, double *X, FFTRadix2Cuda_Data *data);

/* The N-point spectrum of the N / 2 real samples at x (device memory) zero-stuffed by two,
   computed from the N / 2-point transform. The N / 2 + 1 complex bins are left in data->X. */
ENGINE_EXPORT bool FFTRadix2Cuda_R2C_OctaveUpscale_DFT_OnDevice(const double *x, FFTRadix2Cuda_Data *data);

/* Host to host: x has N / 2 samples, X receives 2 * (N / 2 + 1) doubles. */
ENGINE_EXPORT bool FFTRadix2Cuda_R2C_OctaveUpscale_DFT(const double *x, double *X, FFTRadix2Cuda_Data *data);

/* Inverse transform of the N / 2 + 1 complex bins at in (device memory) to N real samples,
   normalised by 1 / N, left in data->xB. The bins at in are preserved unless in == data->X,
   which cuFFT may overwrite. */
ENGINE_EXPORT bool FFTRadix2Cuda_C2R_iDFT_OnDevice(const double *in, FFTRadix2Cuda_Data *data);

/* Host to host: x has 2 * (N / 2 + 1) doubles, X receives N samples. */
ENGINE_EXPORT bool FFTRadix2Cuda_C2R_iDFT(const double *x, double *X, FFTRadix2Cuda_Data *data);

//-------------------------------------------------------------------------------------------
#endif
//-------------------------------------------------------------------------------------------
