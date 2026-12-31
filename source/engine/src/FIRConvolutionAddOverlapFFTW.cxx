#include "engine/inc/FIRConvolutionAddOverlapFFTW.h"

#include <algorithm>
#include <atomic>
#include <mutex>
#include <vector>

//-------------------------------------------------------------------------------------------
namespace omega
{
namespace engine
{
//-------------------------------------------------------------------------------------------

// The FFTW planner is not thread safe: instances may be created from several threads at
// once, so every plan and destroy_plan call of FFWTraits<T> goes through this mutex,
// for both precisions. Execution (executeR2C / executeC2R) needs no lock: it only
// touches the per-block buffers of the calling thread.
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
// The FFT library choice: one std::atomic behind plain ENGINE_EXPORT functions, so
// that double and float share one default. This initialiser is the one place that
// sets the default: vDSP on macOS (Apple's DFT, faster there), FFTW everywhere
// else.
//-------------------------------------------------------------------------------------------

#if defined(OMEGA_MACOSX)
static std::atomic<int> s_defaultFFTLibrary(e_fftLibraryVDSP);
#else
static std::atomic<int> s_defaultFFTLibrary(e_fftLibraryFFTW);
#endif

bool isFFTLibraryAvailable(FFTLibrary library)
{
	if(library == e_fftLibraryFFTW)
	{
		return true;
	}
	if(library == e_fftLibraryVDSP)
	{
#if defined(OMEGA_MACOSX)
		return true;
#else
		return false;
#endif
	}
	return false;
}

//-------------------------------------------------------------------------------------------

FFTLibrary defaultFFTLibrary()
{
	return (FFTLibrary)s_defaultFFTLibrary.load();
}

//-------------------------------------------------------------------------------------------

bool setDefaultFFTLibrary(FFTLibrary library)
{
	if(!isFFTLibraryAvailable(library))
	{
		return false;
	}
	s_defaultFFTLibrary.store((int)library);
	return true;
}

//-------------------------------------------------------------------------------------------

const char *fftLibraryName(FFTLibrary library)
{
	if(library == e_fftLibraryFFTW)
	{
		return "fftw";
	}
	if(library == e_fftLibraryVDSP)
	{
		return "vdsp";
	}
	return NULL;
}

//-------------------------------------------------------------------------------------------

// Pads firFilter (noTaps taps) with zeros up to noSamples into dst, in double: the
// filter spectrum is computed in double in both modes, so the padding for the
// temporary double plan must be double too. The base class padFilter pads into a T
// buffer, which is not what the double temporary plan needs when T is float.
static void padFilterDouble(const tfloat64 *firFilter, int noTaps, int noSamples, tfloat64 *dst)
{
	int i;

	for(i = 0; i < noTaps; i++)
	{
		dst[i] = firFilter[i];
	}
	for(; i < noSamples; i++)
	{
		dst[i] = 0.0;
	}
}

//-------------------------------------------------------------------------------------------
// FIRConvolutionAddOverlapFFTWT
//-------------------------------------------------------------------------------------------

template<typename T>
FIRConvolutionAddOverlapFFTWT<T>::FIRConvolutionAddOverlapFFTWT() :
	m_maxBlocks(0),
	m_planR2C(NULL),
	m_planC2R(NULL),
	m_chosenLibrary(defaultFFTLibrary()),
	m_libraryInUse(e_fftLibraryFFTW),
	m_isInitialised(false),
#if defined(OMEGA_MACOSX)
	m_fftForward(NULL),
	m_fftInverse(NULL),
#endif
	m_in(NULL),
	m_X(NULL),
	m_y(NULL)
{}

//-------------------------------------------------------------------------------------------

template<typename T>
FIRConvolutionAddOverlapFFTWT<T>::~FIRConvolutionAddOverlapFFTWT()
{
	FIRConvolutionAddOverlapFFTWT<T>::done();
}

//-------------------------------------------------------------------------------------------

template<typename T>
bool FIRConvolutionAddOverlapFFTWT<T>::setFFTLibrary(FFTLibrary library)
{
	if(!isFFTLibraryAvailable(library))
	{
		return false;
	}
	if(m_isInitialised)
	{
		return false;
	}
	m_chosenLibrary = library;
	return true;
}

//-------------------------------------------------------------------------------------------

template<typename T>
FFTLibrary FIRConvolutionAddOverlapFFTWT<T>::fftLibrary() const
{
	return m_isInitialised ? m_libraryInUse : m_chosenLibrary;
}

//-------------------------------------------------------------------------------------------

template<typename T>
bool FIRConvolutionAddOverlapFFTWT<T>::init(const tfloat64 *firFilter, int firSize, int outputSize, int maxBlocks)
{
	int b;
	bool res;

	if(maxBlocks < 1)
	{
		return false;
	}

	if(!FIRConvolutionAddOverlapBaseT<T>::init(firFilter, firSize, outputSize))
	{
		return false;
	}

	if(!checkSizes())
	{
		return false;
	}

	m_maxBlocks = maxBlocks;

	m_in = new T *[m_maxBlocks];
	m_X = new T *[m_maxBlocks];
	m_y = new T *[m_maxBlocks];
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

	// Every buffer of every block is its own FFWTraits<T> allocation, so all blocks have
	// the alignment the plans are made with.
	res = true;
	for(b = 0; b < m_maxBlocks; b++)
	{
		m_in[b] = FFWTraits<T>::allocReal(forwardTransformSize());
		m_X[b] = FFWTraits<T>::allocComplex(this->m_Nout);
		m_y[b] = FFWTraits<T>::allocReal(this->m_N);
		res = res && (m_in[b] != NULL && m_X[b] != NULL && m_y[b] != NULL);
	}
	if(!res)
	{
		return false;
	}

	// The library really in use: vDSP when it was chosen and BOTH lengths are
	// supported, FFTW otherwise. Never mix the two libraries in one object.
	m_libraryInUse = e_fftLibraryFFTW;
#if defined(OMEGA_MACOSX)
	if(m_chosenLibrary == e_fftLibraryVDSP)
	{
		// vDSP setup create / destroy is not thread safe across objects: the mutex
		// that guards the FFTW planner guards it too.
		std::lock_guard<std::mutex> lock(s_plannerMutex);
		m_fftForward = new FFTvDSP<T>();
		m_fftInverse = new FFTvDSP<T>();
		if(m_fftForward != NULL && m_fftInverse != NULL &&
			m_fftForward->init(forwardTransformSize()) && m_fftInverse->init(this->m_N))
		{
			m_libraryInUse = e_fftLibraryVDSP;
		}
		else
		{
			// Either length is not supported: release both and use FFTW for
			// everything.
			delete m_fftForward;
			m_fftForward = NULL;
			delete m_fftInverse;
			m_fftInverse = NULL;
		}
	}
#endif

	// Plans, once, on block 0's buffers. With vDSP in use, no FFTW plans at all.
	if(m_libraryInUse == e_fftLibraryFFTW)
	{
		{
			std::lock_guard<std::mutex> lock(s_plannerMutex);
			m_planR2C = FFWTraits<T>::planR2C(forwardTransformSize(), m_in[0], m_X[0], c_plannerFlags);
			m_planC2R = FFWTraits<T>::planC2R(this->m_N, m_X[0], m_y[0], c_plannerFlags);
		}
		if(m_planR2C == NULL || m_planC2R == NULL)
		{
			return false;
		}
	}

	if(!computeFilterSpectrum(firFilter))
	{
		return false;
	}

	m_isInitialised = true;

	return true;
}

//-------------------------------------------------------------------------------------------

template<typename T>
bool FIRConvolutionAddOverlapFFTWT<T>::init(const tfloat64 *firFilter, int firSize, int outputSize)
{
	return init(firFilter, firSize, outputSize, 1);
}

//-------------------------------------------------------------------------------------------

template<typename T>
int FIRConvolutionAddOverlapFFTWT<T>::maxBlocks() const
{
	return m_maxBlocks;
}

//-------------------------------------------------------------------------------------------

template<typename T>
int FIRConvolutionAddOverlapFFTWT<T>::inputBlockSize() const
{
	return this->m_L;
}

//-------------------------------------------------------------------------------------------

template<typename T>
template<typename InT>
void FIRConvolutionAddOverlapFFTWT<T>::transformBlockImpl(int blockIdx, const InT *in)
{
	this->copyInputKernel(in, m_in[blockIdx]);
	forwardTransform(m_in[blockIdx], m_X[blockIdx]);
	this->multiplyKernel(m_X[blockIdx], this->m_H);
	inverseTransform(m_X[blockIdx], m_y[blockIdx]);
}

//-------------------------------------------------------------------------------------------

template<typename T>
void FIRConvolutionAddOverlapFFTWT<T>::transformBlock(int blockIdx, const tfloat64 *in)
{
	transformBlockImpl(blockIdx, in);
}

//-------------------------------------------------------------------------------------------

template<typename T>
void FIRConvolutionAddOverlapFFTWT<T>::transformBlock(int blockIdx, const tfloat32 *in)
{
	transformBlockImpl(blockIdx, in);
}

//-------------------------------------------------------------------------------------------

template<typename T>
void FIRConvolutionAddOverlapFFTWT<T>::copyInputKernel(const tfloat64 *in, T *dst)
{
	// Re-declared so the float overload does not hide it: the base implementation
	// copies m_L samples and zero pads up to m_N.
	FIRConvolutionAddOverlapBaseT<T>::copyInputKernel(in, dst);
}

//-------------------------------------------------------------------------------------------

template<typename T>
void FIRConvolutionAddOverlapFFTWT<T>::copyInputKernel(const tfloat32 *in, T *dst)
{
	int i;

	// The only place input conversion happens: float input converted to T, no
	// temporary buffer, then the zero padding up to m_N.
	for(i = 0; i < this->m_L; i++)
	{
		dst[i] = T(in[i]);
	}
	for(; i < this->m_N; i++)
	{
		dst[i] = T(0);
	}
}

//-------------------------------------------------------------------------------------------

template<typename T>
void FIRConvolutionAddOverlapFFTWT<T>::overlapAdd(T *out, int noBlocks)
{
	int b;

	// Serial: block b takes its tail from block b - 1 (m_tail), the tail of the last
	// block is kept for the next call.
	for(b = 0; b < noBlocks; b++)
	{
		this->overlapStageKernel(m_y[b], this->m_tail, out + b * this->m_L);
	}
}

//-------------------------------------------------------------------------------------------

template<typename T>
void FIRConvolutionAddOverlapFFTWT<T>::processBatch(const tfloat64 *in, T *out, int noBlocks)
{
	int b;

	for(b = 0; b < noBlocks; b++)
	{
		transformBlock(b, in + b * inputBlockSize());
	}
	overlapAdd(out, noBlocks);
}

//-------------------------------------------------------------------------------------------

template<typename T>
void FIRConvolutionAddOverlapFFTWT<T>::processBatch(const tfloat32 *in, T *out, int noBlocks)
{
	int b;

	for(b = 0; b < noBlocks; b++)
	{
		transformBlock(b, in + b * inputBlockSize());
	}
	overlapAdd(out, noBlocks);
}

//-------------------------------------------------------------------------------------------

template<typename T>
void FIRConvolutionAddOverlapFFTWT<T>::process(const tfloat64 *in, T *out)
{
	processBatch(in, out, 1);
}

//-------------------------------------------------------------------------------------------

template<typename T>
void FIRConvolutionAddOverlapFFTWT<T>::process(const tfloat32 *in, T *out)
{
	processBatch(in, out, 1);
}

//-------------------------------------------------------------------------------------------

template<typename T>
void FIRConvolutionAddOverlapFFTWT<T>::forwardTransform(const T *in, T *X)
{
#if defined(OMEGA_MACOSX)
	if(m_libraryInUse == e_fftLibraryVDSP)
	{
		// vDSP's forward gives 2 * DFT: the factor is folded into m_H, so there is
		// no scaling pass here.
		m_fftForward->forward(in, X);
		return;
	}
#endif
	FFWTraits<T>::executeR2C(m_planR2C, in, X);
}

//-------------------------------------------------------------------------------------------

template<typename T>
void FIRConvolutionAddOverlapFFTWT<T>::inverseTransform(const T *X, T *y)
{
#if defined(OMEGA_MACOSX)
	if(m_libraryInUse == e_fftLibraryVDSP)
	{
		// vDSP's inverse leaves X unchanged (the FFTW c2r destroys its input).
		m_fftInverse->inverse(X, y);
		return;
	}
#endif
	// c2r destroys its input (FFTW default); X is recomputed for every block.
	FFWTraits<T>::executeC2R(m_planC2R, X, y);
}

//-------------------------------------------------------------------------------------------

template<typename T>
int FIRConvolutionAddOverlapFFTWT<T>::forwardTransformSize() const
{
	return this->m_N;
}

//-------------------------------------------------------------------------------------------

template<typename T>
bool FIRConvolutionAddOverlapFFTWT<T>::checkSizes() const
{
	// N need not be a power of 2 for FFTW.
	return this->m_N >= 16;
}

//-------------------------------------------------------------------------------------------

template<typename T>
bool FIRConvolutionAddOverlapFFTWT<T>::computeFilterSpectrum(const tfloat64 *firFilter)
{
	// FFTW's inverse is unscaled: fold 1 / N into H, H = DFT_N(padded filter) / N.
	// The spectrum is computed in DOUBLE in both modes (the filter taps are double):
	// a temporary N point double plan on temporary buffers, scaled in double, cast
	// to T only when stored into m_H. Only init pays for it.
	tfloat64 *tempIn;
	tfloat64 *tempX;
	typename FFWTraits<tfloat64>::plan tempPlan;

	tempIn = FFWTraits<tfloat64>::allocReal(this->m_N);
	tempX = FFWTraits<tfloat64>::allocComplex(this->m_Nout);
	if(tempIn == NULL || tempX == NULL)
	{
		if(tempIn != NULL)
		{
			FFWTraits<tfloat64>::free(tempIn);
		}
		if(tempX != NULL)
		{
			FFWTraits<tfloat64>::free(tempX);
		}
		return false;
	}

	padFilterDouble(firFilter, this->m_M, this->m_N, tempIn);

#if defined(OMEGA_MACOSX)
	// With vDSP in use, the spectrum is computed with FFTvDSP<tfloat64> of size N
	// (its forward gives 2 * DFT here too), and m_H is half of the FFTW m_H: the
	// scale below is therefore a quarter of the FFTW one. If this init fails, the
	// FFTW path computes the spectrum.
	if(m_libraryInUse == e_fftLibraryVDSP)
	{
		FFTvDSP<tfloat64> specFft;
		bool specOk;
		{
			std::lock_guard<std::mutex> lock(s_plannerMutex);
			specOk = specFft.init(this->m_N);
		}
		if(specOk)
		{
			specFft.forward(tempIn, tempX);
			{
				std::lock_guard<std::mutex> lock(s_plannerMutex);
				specFft.done();
			}
			this->scaleCopySpectrum(tempX, this->m_H, 0.25 / this->m_N);
			FFWTraits<tfloat64>::free(tempIn);
			FFWTraits<tfloat64>::free(tempX);
			return true;
		}
	}
#endif

	{
		std::lock_guard<std::mutex> lock(s_plannerMutex);
		tempPlan = FFWTraits<tfloat64>::planR2C(this->m_N, tempIn, tempX, c_plannerFlags);
	}
	if(tempPlan == NULL)
	{
		FFWTraits<tfloat64>::free(tempIn);
		FFWTraits<tfloat64>::free(tempX);
		return false;
	}

	FFWTraits<tfloat64>::executeR2C(tempPlan, tempIn, tempX);

	{
		std::lock_guard<std::mutex> lock(s_plannerMutex);
		FFWTraits<tfloat64>::destroyPlan(tempPlan);
	}

	this->scaleCopySpectrum(tempX, this->m_H, 1.0 / this->m_N);

	FFWTraits<tfloat64>::free(tempIn);
	FFWTraits<tfloat64>::free(tempX);

	return true;
}

//-------------------------------------------------------------------------------------------

template<typename T>
void FIRConvolutionAddOverlapFFTWT<T>::scaleCopySpectrum(const tfloat64 *src, T *dst, double scale)
{
	int i;

	// src and scale are double: the product stays double and is cast to T only here,
	// when it is stored into m_H.
	for(i = 0; i < this->m_Nout; i++)
	{
		dst[2 * i] = T(src[2 * i] * scale);
		dst[2 * i + 1] = T(src[2 * i + 1] * scale);
	}
}

//-------------------------------------------------------------------------------------------

template<typename T>
void FIRConvolutionAddOverlapFFTWT<T>::done()
{
	int b;

	if(m_planR2C != NULL)
	{
		std::lock_guard<std::mutex> lock(s_plannerMutex);
		FFWTraits<T>::destroyPlan(m_planR2C);
		m_planR2C = NULL;
	}
	if(m_planC2R != NULL)
	{
		std::lock_guard<std::mutex> lock(s_plannerMutex);
		FFWTraits<T>::destroyPlan(m_planC2R);
		m_planC2R = NULL;
	}
#if defined(OMEGA_MACOSX)
	// The vDSP objects, if init set them up. Their destructors destroy the setups:
	// that too goes through the planner mutex.
	if(m_fftForward != NULL)
	{
		std::lock_guard<std::mutex> lock(s_plannerMutex);
		delete m_fftForward;
		m_fftForward = NULL;
	}
	if(m_fftInverse != NULL)
	{
		std::lock_guard<std::mutex> lock(s_plannerMutex);
		delete m_fftInverse;
		m_fftInverse = NULL;
	}
#endif
	m_isInitialised = false;
	if(m_in != NULL)
	{
		for(b = 0; b < m_maxBlocks; b++)
		{
			if(m_in[b] != NULL)
			{
				FFWTraits<T>::free(m_in[b]);
			}
			if(m_X[b] != NULL)
			{
				FFWTraits<T>::free(m_X[b]);
			}
			if(m_y[b] != NULL)
			{
				FFWTraits<T>::free(m_y[b]);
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

	FIRConvolutionAddOverlapBaseT<T>::done();
}

//-------------------------------------------------------------------------------------------
// FIRConvolutionAddOverlapFFTWOctaveUpscaleT
//-------------------------------------------------------------------------------------------

template<typename T>
FIRConvolutionAddOverlapFFTWOctaveUpscaleT<T>::FIRConvolutionAddOverlapFFTWOctaveUpscaleT()
{}

//-------------------------------------------------------------------------------------------

template<typename T>
FIRConvolutionAddOverlapFFTWOctaveUpscaleT<T>::~FIRConvolutionAddOverlapFFTWOctaveUpscaleT()
{}

//-------------------------------------------------------------------------------------------

template<typename T>
int FIRConvolutionAddOverlapFFTWOctaveUpscaleT<T>::inputBlockSize() const
{
	return this->m_L / 2;
}

//-------------------------------------------------------------------------------------------

template<typename T>
int FIRConvolutionAddOverlapFFTWOctaveUpscaleT<T>::forwardTransformSize() const
{
	return this->m_N / 2;
}

//-------------------------------------------------------------------------------------------

template<typename T>
bool FIRConvolutionAddOverlapFFTWOctaveUpscaleT<T>::checkSizes() const
{
	return (this->m_N >= 16) && ((this->m_N % 2) == 0);
}

//-------------------------------------------------------------------------------------------

template<typename T>
template<typename InT>
void FIRConvolutionAddOverlapFFTWOctaveUpscaleT<T>::transformBlockImpl(int blockIdx, const InT *in)
{
	this->copyInputKernel(in, this->m_in[blockIdx]);
	this->forwardTransform(this->m_in[blockIdx], this->m_X[blockIdx]);
	this->expandSpectrumKernel(this->m_X[blockIdx]);
	this->multiplyKernel(this->m_X[blockIdx], this->m_H);
	this->inverseTransform(this->m_X[blockIdx], this->m_y[blockIdx]);
}

//-------------------------------------------------------------------------------------------

template<typename T>
void FIRConvolutionAddOverlapFFTWOctaveUpscaleT<T>::transformBlock(int blockIdx, const tfloat64 *in)
{
	transformBlockImpl(blockIdx, in);
}

//-------------------------------------------------------------------------------------------

template<typename T>
void FIRConvolutionAddOverlapFFTWOctaveUpscaleT<T>::transformBlock(int blockIdx, const tfloat32 *in)
{
	transformBlockImpl(blockIdx, in);
}

//-------------------------------------------------------------------------------------------

template<typename T>
void FIRConvolutionAddOverlapFFTWOctaveUpscaleT<T>::copyInputKernel(const tfloat64 *in, T *dst)
{
	int i;

	// The input block is m_L / 2 samples, zero padded up to m_N / 2.
	for(i = 0; i < this->m_L / 2; i++)
	{
		dst[i] = in[i];
	}
	for(; i < this->m_N / 2; i++)
	{
		dst[i] = T(0);
	}
}

//-------------------------------------------------------------------------------------------

template<typename T>
void FIRConvolutionAddOverlapFFTWOctaveUpscaleT<T>::copyInputKernel(const tfloat32 *in, T *dst)
{
	int i;

	// The input block is m_L / 2 samples: float input converted to T, no temporary
	// buffer, zero padded up to m_N / 2.
	for(i = 0; i < this->m_L / 2; i++)
	{
		dst[i] = T(in[i]);
	}
	for(; i < this->m_N / 2; i++)
	{
		dst[i] = T(0);
	}
}

//-------------------------------------------------------------------------------------------

template<typename T>
void FIRConvolutionAddOverlapFFTWOctaveUpscaleT<T>::expandSpectrumKernel(T *X)
{
	int i;

	// The N point DFT of the zero stuffed input equals the N / 2 point DFT repeated:
	// X[k] = Xh[k mod N / 2]. The r2c of size N / 2 gave Xh[0 .. N / 4]; for
	// N / 4 < k <= N / 2 use X[k] = conj(X[N / 2 - k]), which includes X[N / 2] =
	// conj(X[0]) = Xh[0]. Reads bins <= N / 4 - 1, writes start at bin N / 4 + 1:
	// safe in place.
	for(i = (this->m_N / 2) / 2 + 1; i <= this->m_N / 2; i++)
	{
		T re = X[this->m_N - 2 * i];
		T im = X[this->m_N - 2 * i + 1];
		X[2 * i] = re;
		X[2 * i + 1] = -im;
	}
}

//-------------------------------------------------------------------------------------------

template<typename T>
bool FIRConvolutionAddOverlapFFTWOctaveUpscaleT<T>::computeFilterSpectrum(const tfloat64 *firFilter)
{
	// The filter is NOT zero stuffed: H = 2 / N * DFT_N(padded filter), replacing the
	// run time out *= 2.0 of the radix-2 class. The spectrum is computed in DOUBLE in
	// both modes: a temporary N point double plan on temporary double buffers
	// (m_in[0] holds only N / 2), scaled in double, cast to T only when stored into
	// m_H.
	tfloat64 *tempIn;
	tfloat64 *tempX;
	typename FFWTraits<tfloat64>::plan tempPlan;

	tempIn = FFWTraits<tfloat64>::allocReal(this->m_N);
	tempX = FFWTraits<tfloat64>::allocComplex(this->m_Nout);
	if(tempIn == NULL || tempX == NULL)
	{
		if(tempIn != NULL)
		{
			FFWTraits<tfloat64>::free(tempIn);
		}
		if(tempX != NULL)
		{
			FFWTraits<tfloat64>::free(tempX);
		}
		return false;
	}

	padFilterDouble(firFilter, this->m_M, this->m_N, tempIn);

#if defined(OMEGA_MACOSX)
	// With vDSP in use, the spectrum is computed with FFTvDSP<tfloat64> of size N
	// (its forward gives 2 * DFT here too), and m_H is half of the FFTW m_H: the
	// scale below is therefore a quarter of the FFTW one. If this init fails, the
	// FFTW path computes the spectrum.
	if(this->m_libraryInUse == e_fftLibraryVDSP)
	{
		FFTvDSP<tfloat64> specFft;
		bool specOk;
		{
			std::lock_guard<std::mutex> lock(s_plannerMutex);
			specOk = specFft.init(this->m_N);
		}
		if(specOk)
		{
			specFft.forward(tempIn, tempX);
			{
				std::lock_guard<std::mutex> lock(s_plannerMutex);
				specFft.done();
			}
			this->scaleCopySpectrum(tempX, this->m_H, 0.5 / this->m_N);
			FFWTraits<tfloat64>::free(tempIn);
			FFWTraits<tfloat64>::free(tempX);
			return true;
		}
	}
#endif

	{
		std::lock_guard<std::mutex> lock(s_plannerMutex);
		tempPlan = FFWTraits<tfloat64>::planR2C(this->m_N, tempIn, tempX, c_plannerFlags);
	}
	if(tempPlan == NULL)
	{
		FFWTraits<tfloat64>::free(tempIn);
		FFWTraits<tfloat64>::free(tempX);
		return false;
	}

	FFWTraits<tfloat64>::executeR2C(tempPlan, tempIn, tempX);

	{
		std::lock_guard<std::mutex> lock(s_plannerMutex);
		FFWTraits<tfloat64>::destroyPlan(tempPlan);
	}

	this->scaleCopySpectrum(tempX, this->m_H, 2.0 / this->m_N);

	FFWTraits<tfloat64>::free(tempIn);
	FFWTraits<tfloat64>::free(tempX);

	return true;
}

//-------------------------------------------------------------------------------------------
// The instantiations. The float classes are the tfloat32 ones: the same templates
// with FFWTraits<tfloat32> on the fftwf_ functions.
//-------------------------------------------------------------------------------------------

template class ENGINE_EXPORT FIRConvolutionAddOverlapFFTWT<tfloat64>;
template class ENGINE_EXPORT FIRConvolutionAddOverlapFFTWT<tfloat32>;
template class ENGINE_EXPORT FIRConvolutionAddOverlapFFTWOctaveUpscaleT<tfloat64>;
template class ENGINE_EXPORT FIRConvolutionAddOverlapFFTWOctaveUpscaleT<tfloat32>;

//-------------------------------------------------------------------------------------------

bool firFilterSpectrumFFTW(const double *firCoeff, int firSize, int N, double *spectrum)
{
	std::vector<double> in(static_cast<size_t>(N), 0.0);
	std::vector<double> out(static_cast<size_t>(N) + 2, 0.0);
	fftw_plan plan;
	{
		std::lock_guard<std::mutex> lock(s_plannerMutex);
		plan = fftw_plan_dft_r2c_1d(N, in.data(), reinterpret_cast<fftw_complex *>(out.data()), FFTW_ESTIMATE);
	}
	if(plan == NULL)
	{
		return false;
	}
	std::copy(firCoeff, firCoeff + firSize, in.begin());
	fftw_execute(plan);
	std::copy(out.begin(), out.begin() + (static_cast<size_t>(N / 2) + 1) * 2, spectrum);
	{
		std::lock_guard<std::mutex> lock(s_plannerMutex);
		fftw_destroy_plan(plan);
	}
	return true;
}

//-------------------------------------------------------------------------------------------
} // namespace engine
} // namespace omega
//-------------------------------------------------------------------------------------------