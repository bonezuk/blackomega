#include "engine/inc/FIRConvolutionAddOverlapFFTW.h"

#include <mutex>

//-------------------------------------------------------------------------------------------
namespace omega
{
namespace engine
{
//-------------------------------------------------------------------------------------------

// The FFTW planner is not thread safe: instances may be created from several threads at
// once, so every fftw_plan_* and fftw_destroy_plan call goes through this mutex. Execution
// (fftw_execute_dft_r2c / fftw_execute_dft_c2r) needs no lock: it only touches the
// per-block buffers of the calling thread.
static std::mutex s_plannerMutex;

// Planner flags for every plan of this file. FFTW_ESTIMATE picks a plan from a heuristic
// without running trial transforms, so planning takes a millisecond or less. FFTW_MEASURE
// times candidate plans: at the large DSD sizes (N up to 2^18 and beyond) that took seconds
// per stream start, far too long for playback. The cost: estimated plans execute slower,
// about 1.4x at N = 8192 and 6x at N = 262144 (Windows, Zen 2, one thread). A wisdom file
// would give measured plans at estimate planning speed. fftw_set_timelimit is no middle
// ground: once the limit runs out FFTW falls back to estimate-quality plans.
static const unsigned int c_plannerFlags = FFTW_ESTIMATE;

//-------------------------------------------------------------------------------------------
// FIRConvolutionAddOverlapFFTW
//-------------------------------------------------------------------------------------------

FIRConvolutionAddOverlapFFTW::FIRConvolutionAddOverlapFFTW() :
	m_maxBlocks(0),
	m_planR2C(NULL),
	m_planC2R(NULL),
	m_in(NULL),
	m_X(NULL),
	m_y(NULL)
{}

//-------------------------------------------------------------------------------------------

FIRConvolutionAddOverlapFFTW::~FIRConvolutionAddOverlapFFTW()
{
	FIRConvolutionAddOverlapFFTW::done();
}

//-------------------------------------------------------------------------------------------

bool FIRConvolutionAddOverlapFFTW::init(const tfloat64 *firFilter, int firSize, int outputSize, int maxBlocks)
{
	int b;
	bool res;

	if(maxBlocks < 1)
	{
		return false;
	}

	if(!FIRConvolutionAddOverlapBase::init(firFilter, firSize, outputSize))
	{
		return false;
	}

	if(!checkSizes())
	{
		return false;
	}

	m_maxBlocks = maxBlocks;

	m_in = new tfloat64 *[m_maxBlocks];
	m_X = new tfloat64 *[m_maxBlocks];
	m_y = new tfloat64 *[m_maxBlocks];
	if(m_in == NULL || m_X == NULL || m_y == NULL)
	{
		return false;
	}
	for(b = 0; b < m_maxBlocks; b++)
	{
		m_in[b] = NULL;
		m_X[b] = NULL;
		m_y[b] = NULL;
	}

	// Every buffer of every block is its own fftw_alloc_* allocation, so all blocks have
	// the alignment the plans are made with.
	res = true;
	for(b = 0; b < m_maxBlocks; b++)
	{
		m_in[b] = (tfloat64 *)fftw_alloc_real(forwardTransformSize());
		m_X[b] = (tfloat64 *)fftw_alloc_complex(m_Nout);
		m_y[b] = (tfloat64 *)fftw_alloc_real(m_N);
		res = res && (m_in[b] != NULL && m_X[b] != NULL && m_y[b] != NULL);
	}
	if(!res)
	{
		return false;
	}

	// Plans, once, on block 0's buffers.
	{
		std::lock_guard<std::mutex> lock(s_plannerMutex);
		m_planR2C = fftw_plan_dft_r2c_1d(forwardTransformSize(), (double *)m_in[0], (fftw_complex *)m_X[0], c_plannerFlags);
		m_planC2R = fftw_plan_dft_c2r_1d(m_N, (fftw_complex *)m_X[0], (double *)m_y[0], c_plannerFlags);
	}
	if(m_planR2C == NULL || m_planC2R == NULL)
	{
		return false;
	}

	if(!computeFilterSpectrum(firFilter))
	{
		return false;
	}

	return true;
}

//-------------------------------------------------------------------------------------------

bool FIRConvolutionAddOverlapFFTW::init(const tfloat64 *firFilter, int firSize, int outputSize)
{
	return init(firFilter, firSize, outputSize, 1);
}

//-------------------------------------------------------------------------------------------

int FIRConvolutionAddOverlapFFTW::maxBlocks() const
{
	return m_maxBlocks;
}

//-------------------------------------------------------------------------------------------

int FIRConvolutionAddOverlapFFTW::inputBlockSize() const
{
	return m_L;
}

//-------------------------------------------------------------------------------------------

void FIRConvolutionAddOverlapFFTW::transformBlock(int blockIdx, const tfloat64 *in)
{
	copyInputKernel(in, m_in[blockIdx]);
	forwardTransform(m_in[blockIdx], m_X[blockIdx]);
	multiplyKernel(m_X[blockIdx], m_H);
	inverseTransform(m_X[blockIdx], m_y[blockIdx]);
}

//-------------------------------------------------------------------------------------------

void FIRConvolutionAddOverlapFFTW::overlapAdd(tfloat64 *out, int noBlocks)
{
	int b;

	// Serial: block b takes its tail from block b - 1 (m_tail), the tail of the last
	// block is kept for the next call.
	for(b = 0; b < noBlocks; b++)
	{
		overlapStageKernel(m_y[b], m_tail, out + b * m_L);
	}
}

//-------------------------------------------------------------------------------------------

void FIRConvolutionAddOverlapFFTW::processBatch(const tfloat64 *in, tfloat64 *out, int noBlocks)
{
	int b;

	for(b = 0; b < noBlocks; b++)
	{
		transformBlock(b, in + b * inputBlockSize());
	}
	overlapAdd(out, noBlocks);
}

//-------------------------------------------------------------------------------------------

void FIRConvolutionAddOverlapFFTW::process(const tfloat64 *in, tfloat64 *out)
{
	processBatch(in, out, 1);
}

//-------------------------------------------------------------------------------------------

void FIRConvolutionAddOverlapFFTW::forwardTransform(const tfloat64 *in, tfloat64 *X)
{
	fftw_execute_dft_r2c(m_planR2C, (tfloat64 *)in, (fftw_complex *)X);
}

//-------------------------------------------------------------------------------------------

void FIRConvolutionAddOverlapFFTW::inverseTransform(const tfloat64 *X, tfloat64 *y)
{
	// c2r destroys its input (FFTW default); X is recomputed for every block.
	fftw_execute_dft_c2r(m_planC2R, (fftw_complex *)X, (tfloat64 *)y);
}

//-------------------------------------------------------------------------------------------

int FIRConvolutionAddOverlapFFTW::forwardTransformSize() const
{
	return m_N;
}

//-------------------------------------------------------------------------------------------

bool FIRConvolutionAddOverlapFFTW::checkSizes() const
{
	// N need not be a power of 2 for FFTW.
	return m_N >= 16;
}

//-------------------------------------------------------------------------------------------

bool FIRConvolutionAddOverlapFFTW::computeFilterSpectrum(const tfloat64 *firFilter)
{
	// FFTW's inverse is unscaled: fold 1 / N into H, H = DFT_N(padded filter) / N.
	padFilter(firFilter, m_in[0]);
	fftw_execute_dft_r2c(m_planR2C, (tfloat64 *)m_in[0], (fftw_complex *)m_X[0]);
	scaleCopySpectrum(m_X[0], m_H, 1.0 / m_N);

	return true;
}

//-------------------------------------------------------------------------------------------

void FIRConvolutionAddOverlapFFTW::scaleCopySpectrum(const tfloat64 *src, tfloat64 *dst, tfloat64 scale)
{
	int i;

	for(i = 0; i < m_Nout; i++)
	{
		dst[2 * i] = src[2 * i] * scale;
		dst[2 * i + 1] = src[2 * i + 1] * scale;
	}
}

//-------------------------------------------------------------------------------------------

void FIRConvolutionAddOverlapFFTW::done()
{
	int b;

	if(m_planR2C != NULL)
	{
		std::lock_guard<std::mutex> lock(s_plannerMutex);
		fftw_destroy_plan(m_planR2C);
		m_planR2C = NULL;
	}
	if(m_planC2R != NULL)
	{
		std::lock_guard<std::mutex> lock(s_plannerMutex);
		fftw_destroy_plan(m_planC2R);
		m_planC2R = NULL;
	}
	if(m_in != NULL)
	{
		for(b = 0; b < m_maxBlocks; b++)
		{
			if(m_in[b] != NULL)
			{
				fftw_free(m_in[b]);
			}
			if(m_X[b] != NULL)
			{
				fftw_free(m_X[b]);
			}
			if(m_y[b] != NULL)
			{
				fftw_free(m_y[b]);
			}
		}
		delete [] m_in;
		m_in = NULL;
		delete [] m_X;
		m_X = NULL;
		delete [] m_y;
		m_y = NULL;
	}
	m_maxBlocks = 0;

	FIRConvolutionAddOverlapBase::done();
}

//-------------------------------------------------------------------------------------------
// FIRConvolutionAddOverlapFFTWOctaveUpscale
//-------------------------------------------------------------------------------------------

FIRConvolutionAddOverlapFFTWOctaveUpscale::FIRConvolutionAddOverlapFFTWOctaveUpscale()
{}

//-------------------------------------------------------------------------------------------

FIRConvolutionAddOverlapFFTWOctaveUpscale::~FIRConvolutionAddOverlapFFTWOctaveUpscale()
{}

//-------------------------------------------------------------------------------------------

int FIRConvolutionAddOverlapFFTWOctaveUpscale::inputBlockSize() const
{
	return m_L / 2;
}

//-------------------------------------------------------------------------------------------

int FIRConvolutionAddOverlapFFTWOctaveUpscale::forwardTransformSize() const
{
	return m_N / 2;
}

//-------------------------------------------------------------------------------------------

bool FIRConvolutionAddOverlapFFTWOctaveUpscale::checkSizes() const
{
	return (m_N >= 16) && ((m_N % 2) == 0);
}

//-------------------------------------------------------------------------------------------

void FIRConvolutionAddOverlapFFTWOctaveUpscale::transformBlock(int blockIdx, const tfloat64 *in)
{
	copyInputKernel(in, m_in[blockIdx]);
	forwardTransform(m_in[blockIdx], m_X[blockIdx]);
	expandSpectrumKernel(m_X[blockIdx]);
	multiplyKernel(m_X[blockIdx], m_H);
	inverseTransform(m_X[blockIdx], m_y[blockIdx]);
}

//-------------------------------------------------------------------------------------------

void FIRConvolutionAddOverlapFFTWOctaveUpscale::copyInputKernel(const tfloat64 *in, tfloat64 *dst)
{
	int i;

	// The input block is m_L / 2 samples, zero padded up to m_N / 2.
	for(i = 0; i < m_L / 2; i++)
	{
		dst[i] = in[i];
	}
	for(; i < m_N / 2; i++)
	{
		dst[i] = 0.0;
	}
}

//-------------------------------------------------------------------------------------------

void FIRConvolutionAddOverlapFFTWOctaveUpscale::expandSpectrumKernel(tfloat64 *X)
{
	int i;

	// The N point DFT of the zero stuffed input equals the N / 2 point DFT repeated:
	// X[k] = Xh[k mod N / 2]. The r2c of size N / 2 gave Xh[0 .. N / 4]; for
	// N / 4 < k <= N / 2 use X[k] = conj(X[N / 2 - k]), which includes X[N / 2] =
	// conj(X[0]) = Xh[0]. Reads bins <= N / 4 - 1, writes start at bin N / 4 + 1:
	// safe in place.
	for(i = (m_N / 2) / 2 + 1; i <= m_N / 2; i++)
	{
		tfloat64 re = X[m_N - 2 * i];
		tfloat64 im = X[m_N - 2 * i + 1];
		X[2 * i] = re;
		X[2 * i + 1] = -im;
	}
}

//-------------------------------------------------------------------------------------------

bool FIRConvolutionAddOverlapFFTWOctaveUpscale::computeFilterSpectrum(const tfloat64 *firFilter)
{
	// The filter is NOT zero stuffed: H = 2 / N * DFT_N(padded filter), replacing the
	// run time out *= 2.0 of the radix-2 class. m_in[0] holds only N / 2 samples, so
	// this needs a temporary N point plan on temporary buffers.
	tfloat64 *tempIn;
	tfloat64 *tempX;
	fftw_plan tempPlan;

	tempIn = (tfloat64 *)fftw_alloc_real(m_N);
	tempX = (tfloat64 *)fftw_alloc_complex(m_Nout);
	if(tempIn == NULL || tempX == NULL)
	{
		if(tempIn != NULL)
		{
			fftw_free(tempIn);
		}
		if(tempX != NULL)
		{
			fftw_free(tempX);
		}
		return false;
	}

	padFilter(firFilter, tempIn);

	{
		std::lock_guard<std::mutex> lock(s_plannerMutex);
		tempPlan = fftw_plan_dft_r2c_1d(m_N, (double *)tempIn, (fftw_complex *)tempX, c_plannerFlags);
	}
	if(tempPlan == NULL)
	{
		fftw_free(tempIn);
		fftw_free(tempX);
		return false;
	}

	fftw_execute_dft_r2c(tempPlan, (tfloat64 *)tempIn, (fftw_complex *)tempX);

	{
		std::lock_guard<std::mutex> lock(s_plannerMutex);
		fftw_destroy_plan(tempPlan);
	}

	scaleCopySpectrum(tempX, m_H, 2.0 / m_N);

	fftw_free(tempIn);
	fftw_free(tempX);

	return true;
}

//-------------------------------------------------------------------------------------------
} // namespace engine
} // namespace omega
//-------------------------------------------------------------------------------------------