#include <cuda_runtime.h>
#include <cufft.h>

#include <stdlib.h>

#include "common/inc/CommonTypes.h"
#include "engine/inc/FFTRadix2Cuda.h"

//-------------------------------------------------------------------------------------------
/* The transforms are performed by cuFFT (cufftExecD2Z and cufftExecZ2D), which replaced the
   hand written radix-2 kernels this module used to carry. What remains here is the plan and
   buffer management, the 1 / N normalisation of the inverse (cuFFT is unnormalised) and the
   spectrum expansion behind the octave upscale. */
//-------------------------------------------------------------------------------------------

constexpr int c_fftCudaThreads = 256;

constexpr unsigned int c_fftCudaPlanR2C = 0x1;
constexpr unsigned int c_fftCudaPlanC2R = 0x2;
constexpr unsigned int c_fftCudaPlanR2CHalf = 0x4;

//-------------------------------------------------------------------------------------------

static inline unsigned int fftCudaGrid(int n)
{
	return static_cast<unsigned int>((n + c_fftCudaThreads - 1) / c_fftCudaThreads);
}

//-------------------------------------------------------------------------------------------
/* Zero-stuffing a real signal by two repeats its spectrum: bin k of the N-point transform of
   the stuffed signal is bin (k mod N/2) of the N/2-point transform of the original. cuFFT's
   real transform of the N/2 samples gives bins 0..N/4; the rest follow from the Hermitian
   symmetry of a real signal's spectrum, X[k] = conj(X[N/2 - k]) for N/4 < k < N/2, and bin
   N/2 is bin 0 again. */
//-------------------------------------------------------------------------------------------

__global__ void kFFTRadix2Cuda_ExpandHalfSpectrum(const double2 *Xh, double2 *X, int N)
{
	const int k = threadIdx.x + (blockIdx.x * blockDim.x);
	const int halfN = N >> 1;
	const int quarterN = N >> 2;

	if(k <= halfN)
	{
		double2 v;
		if(k <= quarterN)
		{
			v = Xh[k];
		}
		else if(k < halfN)
		{
			v = Xh[halfN - k];
			v.y = -v.y;
		}
		else
		{
			v = Xh[0];
		}
		X[k] = v;
	}
}

//-------------------------------------------------------------------------------------------

__global__ void kFFTRadix2Cuda_Scale(double *x, double scale, int N)
{
	const int i = threadIdx.x + (blockIdx.x * blockDim.x);
	if(i < N)
	{
		x[i] *= scale;
	}
}

//-------------------------------------------------------------------------------------------

int FFTRadix2Cuda_noBits(int N)
{
	int count = 0;

	while(N > 1)
	{
		N >>= 1;
		count++;
	}
	return count;
}

//-------------------------------------------------------------------------------------------

static bool fftCudaCreatePlan(int& plan, unsigned int& mask, unsigned int bit, int n, cufftType type)
{
	cufftHandle handle;
	if(cufftPlan1d(&handle, n, type, 1) != CUFFT_SUCCESS)
	{
		return false;
	}
	plan = static_cast<int>(handle);
	mask |= bit;
	return true;
}

//-------------------------------------------------------------------------------------------

void FFTRadix2Cuda_Free(FFTRadix2Cuda_Data *data)
{
	if(data != NULL)
	{
		if(data->planMask & c_fftCudaPlanR2C)
		{
			cufftDestroy(static_cast<cufftHandle>(data->planR2C));
		}
		if(data->planMask & c_fftCudaPlanC2R)
		{
			cufftDestroy(static_cast<cufftHandle>(data->planC2R));
		}
		if(data->planMask & c_fftCudaPlanR2CHalf)
		{
			cufftDestroy(static_cast<cufftHandle>(data->planR2CHalf));
		}
		data->planMask = 0;
		if(data->xA != NULL)
			cudaFree(data->xA);
		if(data->xB != NULL)
			cudaFree(data->xB);
		if(data->X != NULL)
			cudaFree(data->X);
		free(data);
	}
}

//-------------------------------------------------------------------------------------------

FFTRadix2Cuda_Data *FFTRadix2Cuda_Init(int N)
{
	int nBits;
	FFTRadix2Cuda_Data *data;

	if(N < 16)
	{
		return NULL;
	}
	nBits = FFTRadix2Cuda_noBits(N);
	if(N != (1 << nBits))
	{
		return NULL;
	}

	data = static_cast<FFTRadix2Cuda_Data *>(calloc(1, sizeof(FFTRadix2Cuda_Data)));
	if(data == NULL)
	{
		return NULL;
	}

	data->N = N;
	data->noBits = nBits;

	// The extra entry beyond N keeps room for the N / 2 + 1 complex bins of an inverse input
	// when a caller stages them through xA.
	if(cudaMalloc(&(data->xA), 2 * (N + 1) * sizeof(double)) != cudaSuccess ||
	   cudaMalloc(&(data->xB), 2 * (N + 1) * sizeof(double)) != cudaSuccess ||
	   cudaMalloc(&(data->X), 2 * ((N / 2) + 1) * sizeof(double)) != cudaSuccess)
	{
		FFTRadix2Cuda_Free(data);
		return NULL;
	}

	if(!fftCudaCreatePlan(data->planR2C, data->planMask, c_fftCudaPlanR2C, N, CUFFT_D2Z) ||
	   !fftCudaCreatePlan(data->planC2R, data->planMask, c_fftCudaPlanC2R, N, CUFFT_Z2D) ||
	   !fftCudaCreatePlan(data->planR2CHalf, data->planMask, c_fftCudaPlanR2CHalf, N / 2, CUFFT_D2Z))
	{
		FFTRadix2Cuda_Free(data);
		return NULL;
	}
	return data;
}

//-------------------------------------------------------------------------------------------

bool FFTRadix2Cuda_R2C_DFT_OnDevice(const double *in, FFTRadix2Cuda_Data *data)
{
	if(in == NULL || data == NULL)
		return false;

	// A real to complex transform leaves its input untouched.
	cufftDoubleReal *x = const_cast<cufftDoubleReal *>(reinterpret_cast<const cufftDoubleReal *>(in));
	cufftDoubleComplex *X = reinterpret_cast<cufftDoubleComplex *>(data->X);
	return (cufftExecD2Z(static_cast<cufftHandle>(data->planR2C), x, X) == CUFFT_SUCCESS);
}

//-------------------------------------------------------------------------------------------

bool FFTRadix2Cuda_R2C_DFT(const double *x, double *X, FFTRadix2Cuda_Data *data)
{
	if(x == NULL || X == NULL || data == NULL)
		return false;

	if(cudaMemcpy(data->xA, x, data->N * sizeof(double), cudaMemcpyHostToDevice) != cudaSuccess)
		return false;

	if(!FFTRadix2Cuda_R2C_DFT_OnDevice(data->xA, data))
		return false;

	if(cudaMemcpy(X, data->X, ((data->N / 2) + 1) * 2 * sizeof(double), cudaMemcpyDeviceToHost) != cudaSuccess)
		return false;

	return true;
}

//-------------------------------------------------------------------------------------------

bool FFTRadix2Cuda_C2R_iDFT_OnDevice(const double *in, FFTRadix2Cuda_Data *data)
{
	if(in == NULL || data == NULL)
		return false;

	const int nOut = (data->N / 2) + 1;

	// cuFFT may overwrite the input of a complex to real transform, so work on a copy
	// unless the caller handed over the module's own bin buffer.
	if(in != data->X)
	{
		if(cudaMemcpy(data->X, in, 2 * nOut * sizeof(double), cudaMemcpyDeviceToDevice) != cudaSuccess)
			return false;
	}
	cufftDoubleComplex *X = reinterpret_cast<cufftDoubleComplex *>(data->X);
	if(cufftExecZ2D(static_cast<cufftHandle>(data->planC2R), X, data->xB) != CUFFT_SUCCESS)
		return false;

	kFFTRadix2Cuda_Scale<<<fftCudaGrid(data->N), c_fftCudaThreads>>>(data->xB, 1.0 / static_cast<double>(data->N), data->N);
	return (cudaGetLastError() == cudaSuccess);
}

//-------------------------------------------------------------------------------------------

bool FFTRadix2Cuda_C2R_iDFT(const double *x, double *X, FFTRadix2Cuda_Data *data)
{
	int inSize;

	if(x == NULL || X == NULL || data == NULL)
		return false;

	inSize = (data->N / 2) + 1;
	if(cudaMemcpy(data->X, x, 2 * inSize * sizeof(double), cudaMemcpyHostToDevice) != cudaSuccess)
		return false;

	if(!FFTRadix2Cuda_C2R_iDFT_OnDevice(data->X, data))
		return false;

	if(cudaMemcpy(X, data->xB, data->N * sizeof(double), cudaMemcpyDeviceToHost) != cudaSuccess)
		return false;

	return true;
}

//-------------------------------------------------------------------------------------------

bool FFTRadix2Cuda_R2C_OctaveUpscale_DFT_OnDevice(const double *x, FFTRadix2Cuda_Data *data)
{
	if(x == NULL || data == NULL)
		return false;

	// N / 2-point transform of the N / 2 samples, N / 4 + 1 bins, staged in xA.
	cufftDoubleReal *in = const_cast<cufftDoubleReal *>(reinterpret_cast<const cufftDoubleReal *>(x));
	cufftDoubleComplex *Xh = reinterpret_cast<cufftDoubleComplex *>(data->xA);
	if(cufftExecD2Z(static_cast<cufftHandle>(data->planR2CHalf), in, Xh) != CUFFT_SUCCESS)
		return false;

	const int nOut = (data->N / 2) + 1;
	kFFTRadix2Cuda_ExpandHalfSpectrum<<<fftCudaGrid(nOut), c_fftCudaThreads>>>(reinterpret_cast<const double2 *>(data->xA),
		reinterpret_cast<double2 *>(data->X), data->N);
	return (cudaGetLastError() == cudaSuccess);
}

//-------------------------------------------------------------------------------------------

bool FFTRadix2Cuda_R2C_OctaveUpscale_DFT(const double *x, double *X, FFTRadix2Cuda_Data *data)
{
	if(x == NULL || X == NULL || data == NULL)
		return false;

	if(cudaMemcpy(data->xB, x, (data->N >> 1) * sizeof(double), cudaMemcpyHostToDevice) != cudaSuccess)
		return false;

	if(!FFTRadix2Cuda_R2C_OctaveUpscale_DFT_OnDevice(data->xB, data))
		return false;

	if(cudaMemcpy(X, data->X, ((data->N / 2) + 1) * 2 * sizeof(double), cudaMemcpyDeviceToHost) != cudaSuccess)
		return false;

	return true;
}

//-------------------------------------------------------------------------------------------
