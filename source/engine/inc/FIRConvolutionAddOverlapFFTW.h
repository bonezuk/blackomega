 //-------------------------------------------------------------------------------------------
#ifndef __OMEGA_ENGINE_FIRCONVOLUTIONADDOVERLAPFFTW_H
#define __OMEGA_ENGINE_FIRCONVOLUTIONADDOVERLAPFFTW_H
//-------------------------------------------------------------------------------------------

#include "engine/inc/FIRConvolutionAddOverlap.h"

// fftw3.h declares BOTH precisions: the fftw_ (double) and fftwf_ (float)
// functions and types, so one include covers FFWTraits<tfloat64> and
// FFWTraits<tfloat32> below. There is no separate fftw3f.h.
#include <fftw3.h>

#if defined(OMEGA_MACOSX)
// FFTvDSP.h declares the Apple vDSP wrapper the classes below can use instead
// of FFTW. The header is empty on every other platform; the include is guarded
// so that nothing macOS only leaks into other platforms' builds.
#include "engine/inc/FFTvDSP.h"
#endif

//-------------------------------------------------------------------------------------------
namespace omega
{
namespace engine
{
//-------------------------------------------------------------------------------------------

//-------------------------------------------------------------------------------------------
// The FFT library choice, on ALL platforms. The convolution classes use FFTW by
// default; on macOS they can also use Apple's vDSP DFT (Accelerate framework)
// through the FFTvDSP wrapper. The functions are plain ENGINE_EXPORT functions
// over one std::atomic in the .cxx, not static members of the class templates:
// there would then be one default for double and another for float.
//-------------------------------------------------------------------------------------------

enum FFTLibrary { e_fftLibraryFFTW = 0, e_fftLibraryVDSP };

// vDSP: only on macOS.
ENGINE_EXPORT bool isFFTLibraryAvailable(FFTLibrary library);
ENGINE_EXPORT FFTLibrary defaultFFTLibrary();
// false if the library is not available: the default does not change.
ENGINE_EXPORT bool setDefaultFFTLibrary(FFTLibrary library);
ENGINE_EXPORT const char *fftLibraryName(FFTLibrary library);

/* The FFT of a filter, computed in double with FFTW: firCoeff padded with zeros to N, unscaled.
   spectrum gets N / 2 + 1 complex values. For the GPU code that has no double FFT. */
ENGINE_EXPORT bool firFilterSpectrumFFTW(const double *firCoeff, int firSize, int N, double *spectrum);

//-------------------------------------------------------------------------------------------

//-------------------------------------------------------------------------------------------
// The FFTW calls of the convolution class templates, per precision: fftw_ and fftwf_
// are different names, so the templates go through this traits struct. The plan type
// is the same for both precisions; the complex type differs (fftw_complex is double[2],
// fftwf_complex is float[2]). Everything is an inline static function; the traits hold
// no state. Both specialisations are here: tfloat64 on fftw_, tfloat32 on fftwf_.
//-------------------------------------------------------------------------------------------

template<typename T>
struct FFWTraits;

template<>
struct FFWTraits<tfloat64>
{
	typedef fftw_plan plan;
	typedef fftw_complex complex;

	static tfloat64 *allocReal(int noReals)
	{
		return (tfloat64 *)fftw_alloc_real(noReals);
	}

	static tfloat64 *allocComplex(int noBins)
	{
		return (tfloat64 *)fftw_alloc_complex(noBins);
	}

	static void free(tfloat64 *p)
	{
		fftw_free(p);
	}

	static plan planR2C(int noReals, tfloat64 *in, tfloat64 *out, unsigned int flags)
	{
		return fftw_plan_dft_r2c_1d(noReals, (double *)in, (fftw_complex *)out, flags);
	}

	static plan planC2R(int noBins, tfloat64 *X, tfloat64 *y, unsigned int flags)
	{
		return fftw_plan_dft_c2r_1d(noBins, (fftw_complex *)X, (double *)y, flags);
	}

	static void destroyPlan(plan p)
	{
		fftw_destroy_plan(p);
	}

	static void executeR2C(plan p, const tfloat64 *in, tfloat64 *out)
	{
		fftw_execute_dft_r2c(p, (tfloat64 *)in, (fftw_complex *)out);
	}

	static void executeC2R(plan p, const tfloat64 *X, tfloat64 *y)
	{
		fftw_execute_dft_c2r(p, (fftw_complex *)X, (tfloat64 *)y);
	}
};

template<>
struct FFWTraits<tfloat32>
{
	typedef fftwf_plan plan;
	typedef fftwf_complex complex;

	static tfloat32 *allocReal(int noReals)
	{
		return (tfloat32 *)fftwf_alloc_real(noReals);
	}

	static tfloat32 *allocComplex(int noBins)
	{
		return (tfloat32 *)fftwf_alloc_complex(noBins);
	}

	static void free(tfloat32 *p)
	{
		fftwf_free(p);
	}

	static plan planR2C(int noReals, tfloat32 *in, tfloat32 *out, unsigned int flags)
	{
		return fftwf_plan_dft_r2c_1d(noReals, (float *)in, (fftwf_complex *)out, flags);
	}

	static plan planC2R(int noBins, tfloat32 *X, tfloat32 *y, unsigned int flags)
	{
		return fftwf_plan_dft_c2r_1d(noBins, (fftwf_complex *)X, (float *)y, flags);
	}

	static void destroyPlan(plan p)
	{
		fftwf_destroy_plan(p);
	}

	static void executeR2C(plan p, const tfloat32 *in, tfloat32 *out)
	{
		fftwf_execute_dft_r2c(p, (tfloat32 *)in, (fftwf_complex *)out);
	}

	static void executeC2R(plan p, const tfloat32 *X, tfloat32 *y)
	{
		fftwf_execute_dft_c2r(p, (fftwf_complex *)X, (tfloat32 *)y);
	}
};

//-------------------------------------------------------------------------------------------
// Overlap-add FIR convolution on FFTW 3.3.11, with the batch / two phase API:
//
// - transformBlock(blockIdx, in) does the forward FFT, X *= H and the inverse FFT for
//   one block into that block's own buffers. It is thread safe for DISTINCT blockIdx in
//   [0, maxBlocks): no shared state is written. The caller runs the blocks of a batch in
//   parallel (QtConcurrent::blockingMap).
// - overlapAdd(out, noBlocks) is the serial overlap stage for blocks 0 .. noBlocks - 1,
//   run AFTER the transforms (block b needs block b - 1's tail). The tail of the last
//   block is kept for the next call.
// - processBatch(in, out, noBlocks) runs transformBlock for each block and then
//   overlapAdd, in the calling thread.
// - process(in, out) is processBatch(in, out, 1).
//
// The class is a template on T, the arithmetic type: FIRConvolutionAddOverlapFFTWT<tfloat64>
// is the double class FIRConvolutionAddOverlapFFTW (typedef below); FIRConvolutionAddOverlapFFTWT<tfloat32>
// is the float class FIRConvolutionAddOverlapFFTWFloat. The FFT calls go through
// FFWTraits<T>. Both classes take const tfloat64 * and const tfloat32 * input (two
// overloads each of transformBlock, processBatch and process); the conversion happens
// in copyInputKernel, and only there.
//
// The FFT calls sit in the forward / inverse transform overrides, which are final: the
// SIMD classes replace the arithmetic kernels, not the transforms. FFTW stays
// single threaded (no fftw_init_threads / fftw_plan_with_nthreads); parallelism comes
// from the caller.
//
// The FFT library is per object: FFTW everywhere, or on macOS vDSP through the
// FFTvDSP wrapper (setFFTLibrary before init; the constructor takes the choice
// from defaultFFTLibrary()). With vDSP in use no FFTW plans are made, and the
// factor 2 of vDSP's forward transform is folded into m_H: m_H is then half of
// what it is with FFTW, with no scaling pass at run time.
//-------------------------------------------------------------------------------------------

template<typename T>
class FIRConvolutionAddOverlapFFTWT : public FIRConvolutionAddOverlapBaseT<T>
{
	public:
		FIRConvolutionAddOverlapFFTWT();
		virtual ~FIRConvolutionAddOverlapFFTWT();
		
		bool init(const tfloat64 *firFilter, int firSize, int outputSize, int maxBlocks);
		virtual bool init(const tfloat64 *firFilter, int firSize, int outputSize);

		// The FFT library of this object. setFFTLibrary works before init() only:
		// false if the library is not available, or if the object is already
		// initialised. The constructor takes the choice from defaultFFTLibrary();
		// changing the default later does not touch objects that exist.
		bool setFFTLibrary(FFTLibrary library);
		// Before init: the choice. After init: the library really in use (vDSP was
		// chosen but a length is not supported: FFTW).
		FFTLibrary fftLibrary() const;

		int maxBlocks() const;
		// The input block length: m_L for the plain class, m_L / 2 for the octave upscale.
		virtual int inputBlockSize() const;

		// Thread safe for DISTINCT blockIdx in [0, maxBlocks). Two overloads, double
		// and float input; both share one pipeline through transformBlockImpl.
		virtual void transformBlock(int blockIdx, const tfloat64 *in);
		virtual void transformBlock(int blockIdx, const tfloat32 *in);
		// Serial overlap stage for blocks 0 .. noBlocks - 1; out holds noBlocks * m_L
		// samples; the tail of the last block is kept for the next call.
		virtual void overlapAdd(T *out, int noBlocks);
		// transformBlock for each block, then overlapAdd, in the calling thread.
		// in holds noBlocks * inputBlockSize() samples. Two overloads each, double
		// and float input.
		virtual void processBatch(const tfloat64 *in, T *out, int noBlocks);
		virtual void processBatch(const tfloat32 *in, T *out, int noBlocks);
		virtual void process(const tfloat64 *in, T *out);
		virtual void process(const tfloat32 *in, T *out);

	protected:
		int m_maxBlocks;
		// Plans, made once in init on block 0's buffers (all blocks have the same
		// alignment: every buffer is its own fftw_alloc_* allocation). The planner is
		// not thread safe: the .cxx wraps every plan call in a static mutex.
		typename FFWTraits<T>::plan m_planR2C;
		typename FFWTraits<T>::plan m_planC2R;
		// The library state: m_chosenLibrary is the choice (the default at
		// construction, or setFFTLibrary); m_libraryInUse is what init really set
		// up; m_isInitialised is true between a successful init and done().
		FFTLibrary m_chosenLibrary;
		FFTLibrary m_libraryInUse;
		bool m_isInitialised;
#if defined(OMEGA_MACOSX)
		// The vDSP transforms, NULL unless init set up vDSP (both forwardTransformSize()
		// and m_N supported). Created and released under the planner mutex: vDSP setup
		// create / destroy is not thread safe across objects. Execution only reads the
		// setups, so forward / inverse need no lock.
		FFTvDSP<T> *m_fftForward;
		FFTvDSP<T> *m_fftInverse;
#endif
		// Per block buffers, [m_maxBlocks] entries each, owned by this class.
		T **m_in;	// forwardTransformSize() reals per block
		T **m_X;		// m_Nout interleaved complex bins per block
		T **m_y;		// m_N reals per block

		// Re-declares the base kernel so that the float overload below does not hide
		// it; the body delegates to the base implementation.
		virtual void copyInputKernel(const tfloat64 *in, T *dst);
		// The only place input conversion happens: float input converted to T, then
		// the zero padding up to m_N. No temporary buffer.
		virtual void copyInputKernel(const tfloat32 *in, T *dst);

		// The only places the FFTW plan functions are executed: final, so the
		// SIMD classes cannot replace them.
		virtual void forwardTransform(const T *in, T *X) final;
		virtual void inverseTransform(const T *X, T *y) final;

		// Size of the forward (r2c) transform and of the per block input buffer:
		// m_N for the plain class, m_N / 2 for the octave upscale.
		virtual int forwardTransformSize() const;
		// Sizes this class accepts: N >= 16 (FFTW needs no power of 2).
		virtual bool checkSizes() const;
		// Pads the filter and computes m_H, folding the 1 / N scaling in: FFTW's inverse
		// transform is unscaled, so H = DFT_N(padded filter) / N. The spectrum is
		// computed in DOUBLE in both modes (a temporary double plan and buffers),
		// scaled in double, cast to T only when stored into m_H.
		virtual bool computeFilterSpectrum(const tfloat64 *firFilter);
		// dst[k] = T(src[k] * scale) over m_Nout interleaved complex bins: src and
		// scale are double, the product stays double, the cast to T happens here.
		void scaleCopySpectrum(const tfloat64 *src, T *dst, double scale);

		virtual void done();

	private:
		// The one pipeline, shared by both transformBlock overloads: copyInputKernel,
		// forwardTransform, multiplyKernel, inverseTransform.
		template<typename InT>
		void transformBlockImpl(int blockIdx, const InT *in);
};

typedef FIRConvolutionAddOverlapFFTWT<tfloat64> FIRConvolutionAddOverlapFFTW;

#if !defined(OMEGA_WIN32)
extern template class FIRConvolutionAddOverlapFFTWT<tfloat64>;
#elif !defined(OMEGA_ENGINE_DLL)
extern template class ENGINE_EXPORT FIRConvolutionAddOverlapFFTWT<tfloat64>;
#endif

typedef FIRConvolutionAddOverlapFFTWT<tfloat32> FIRConvolutionAddOverlapFFTWFloat;

#if !defined(OMEGA_WIN32)
extern template class FIRConvolutionAddOverlapFFTWT<tfloat32>;
#elif !defined(OMEGA_ENGINE_DLL)
extern template class ENGINE_EXPORT FIRConvolutionAddOverlapFFTWT<tfloat32>;
#endif

//-------------------------------------------------------------------------------------------
// Octave upscale (2x): the input block is m_L / 2 samples. The N point DFT of the zero
// stuffed input equals the N / 2 point DFT repeated: X[k] = Xh[k mod N / 2]. The forward
// transform is an r2c of size N / 2 (inherited, final: only the plan differs), then
// expandSpectrumKernel fills the upper half in place. N must be even. The radix-2 class
// multiplies its output by 2.0 at run time; here the 2 is folded into H (2 / N).
//-------------------------------------------------------------------------------------------

template<typename T>
class FIRConvolutionAddOverlapFFTWOctaveUpscaleT : public FIRConvolutionAddOverlapFFTWT<T>
{
	public:
		FIRConvolutionAddOverlapFFTWOctaveUpscaleT();
		virtual ~FIRConvolutionAddOverlapFFTWOctaveUpscaleT();

		// The input block is m_L / 2 samples.
		virtual int inputBlockSize() const;
		// copyInputKernel, forwardTransform (inherited), expandSpectrumKernel,
		// multiplyKernel, inverseTransform (inherited): the expansion is its own kernel
		// so the SIMD classes may fuse it with the multiply. Both transformBlock
		// overloads share one pipeline through transformBlockImpl.
		virtual void transformBlock(int blockIdx, const tfloat64 *in);
		virtual void transformBlock(int blockIdx, const tfloat32 *in);

	protected:
		virtual int forwardTransformSize() const;
		virtual bool checkSizes() const;

		// Re-declares both base kernels so that neither is hidden: the input block is
		// m_L / 2 samples, zero padded up to m_N / 2. The float one converts to T.
		virtual void copyInputKernel(const tfloat64 *in, T *dst);
		virtual void copyInputKernel(const tfloat32 *in, T *dst);
		// Fills bins (N / 4) + 1 .. N / 2 of X in place: for N / 4 < k <= N / 2,
		// X[k] = conj(X[N / 2 - k]). Reads only bins <= N / 4 - 1, so it is safe in
		// place.
		virtual void expandSpectrumKernel(T *X);
		// The filter is NOT zero stuffed: H = 2 / N * DFT_N(padded filter), computed
		// in DOUBLE in both modes via a temporary N point double plan on temporary
		// buffers (m_in[0] holds only N / 2); scaled in double, cast to T into m_H.
		virtual bool computeFilterSpectrum(const tfloat64 *firFilter);

	private:
		// The one pipeline, shared by both transformBlock overloads: copyInputKernel,
		// forwardTransform, expandSpectrumKernel, multiplyKernel, inverseTransform.
		template<typename InT>
		void transformBlockImpl(int blockIdx, const InT *in);
};

typedef FIRConvolutionAddOverlapFFTWOctaveUpscaleT<tfloat64> FIRConvolutionAddOverlapFFTWOctaveUpscale;

#if !defined(OMEGA_WIN32)
extern template class FIRConvolutionAddOverlapFFTWOctaveUpscaleT<tfloat64>;
#elif !defined(OMEGA_ENGINE_DLL)
extern template class ENGINE_EXPORT FIRConvolutionAddOverlapFFTWOctaveUpscaleT<tfloat64>;
#endif

typedef FIRConvolutionAddOverlapFFTWOctaveUpscaleT<tfloat32> FIRConvolutionAddOverlapFFTWOctaveUpscaleFloat;

#if !defined(OMEGA_WIN32)
extern template class FIRConvolutionAddOverlapFFTWOctaveUpscaleT<tfloat32>;
#elif !defined(OMEGA_ENGINE_DLL)
extern template class ENGINE_EXPORT FIRConvolutionAddOverlapFFTWOctaveUpscaleT<tfloat32>;
#endif

//-------------------------------------------------------------------------------------------
} // namespace engine
} // namespace omega
//-------------------------------------------------------------------------------------------
#endif