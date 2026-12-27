//-------------------------------------------------------------------------------------------
#ifndef __OMEGA_ENGINE_FIRCONVOLUTIONADDOVERLAPSIMD_H
#define __OMEGA_ENGINE_FIRCONVOLUTIONADDOVERLAPSIMD_H
//-------------------------------------------------------------------------------------------

#include "engine/inc/FIRConvolutionAddOverlapFFTW.h"

#include <cstdint>
#include <vector>

//-------------------------------------------------------------------------------------------
namespace omega
{
namespace engine
{
//-------------------------------------------------------------------------------------------

//---------------------------------------------------------------------------
// FIRConvolutionAddOverlapSIMDT: the FFTW class template with the arithmetic done BETWEEN
// and AROUND the FFTW calls replaced by Highway SIMD (dynamic dispatch, width agnostic,
// ScalableTag<T>, following SDMTrellisSIMD.cxx). FIRConvolutionAddOverlapSIMD (typedef
// below) is the double class; the float classes instantiate the template for tfloat32.
//
// The FFTs stay with FFTW: no transform is implemented, overridden or wrapped here.
// The forward and inverse FFTs, the plans, the buffers, init and the transformBlock /
// overlapAdd / processBatch / process sequence are all inherited from the FFTW classes
// and call FFTW exactly as in step 3. Only the protected virtual kernels are replaced:
// the input copy with zero padding, the complex multiply over the interleaved bins,
// the overlap stage, and (octave class) the spectrum expansion fused with the multiply.
//
// Fallback: if the dispatched Highway target is HWY_SCALAR or HWY_EMU128 (no SIMD), or
// setSIMDEnabled(false) was called, the kernels call the FFTW base class kernels.
//
// Thread safety: same contract as the FFTW class - the kernels touch only their
// arguments, so transformBlock stays thread safe for distinct blockIdx.
//---------------------------------------------------------------------------

template<typename T>
class FIRConvolutionAddOverlapSIMDT : public FIRConvolutionAddOverlapFFTWT<T>
{
	public:
		FIRConvolutionAddOverlapSIMDT();
		virtual ~FIRConvolutionAddOverlapSIMDT();

		// Force the base (FFTW class) kernels; tests use this to check the fallback
		// path. Default true.
		void setSIMDEnabled(bool enabled);
		bool isSIMDEnabled() const;

		// The Highway target the kernels dispatch to, and its lanes of T.
		static const char *simdTargetName();
		static int simdLanes();

		// Target test helpers: Highway is linked statically, so the mock of the supported
		// targets (hwy::SetSupportedTargetsForTest) is per-DSO state and the dispatch
		// tables live in the engine DSO. Tests must force a target through engine code:
		// calling hwy:: directly from the test binary would mock a copy of the state the
		// engine never reads. Same pattern as sdmTrellisSetTarget in SDMTrellis.h.
		static std::vector<int64_t> simdSupportedTargets();
		static void simdSetTarget(int64_t target);

	protected:
		// Re-declares the base kernel so that the float overload below does not hide
		// it; both fall back to the FFTW class kernels of the same T.
		virtual void copyInputKernel(const tfloat64 *in, T *dst);
		// Float input: converted to T by the dispatched conversion kernel (scalar
		// tail loop, then the zero padding), width agnostic.
		virtual void copyInputKernel(const tfloat32 *in, T *dst);
		virtual void multiplyKernel(T *X, const T *H);
		virtual void overlapStageKernel(T *y, T *tail, T *out);

	private:
		bool m_simdEnabled;
};

typedef FIRConvolutionAddOverlapSIMDT<tfloat64> FIRConvolutionAddOverlapSIMD;

#if !defined(OMEGA_WIN32)
extern template class FIRConvolutionAddOverlapSIMDT<tfloat64>;
#elif !defined(OMEGA_ENGINE_DLL)
extern template class ENGINE_EXPORT FIRConvolutionAddOverlapSIMDT<tfloat64>;
#endif

typedef FIRConvolutionAddOverlapSIMDT<tfloat32> FIRConvolutionAddOverlapSIMDFloat;

#if !defined(OMEGA_WIN32)
extern template class FIRConvolutionAddOverlapSIMDT<tfloat32>;
#elif !defined(OMEGA_ENGINE_DLL)
extern template class ENGINE_EXPORT FIRConvolutionAddOverlapSIMDT<tfloat32>;
#endif

//---------------------------------------------------------------------------
// The octave upscale class: the same kernels, with the spectrum expansion fused with
// the multiply (one dispatched kernel expands the upper half and multiplies by H). The
// inherited transformBlock sequence is unchanged: copyInputKernel, forwardTransform,
// expandSpectrumKernel (a no-op here, the expansion happens in the fused multiply),
// multiplyKernel (fused), inverseTransform.
//---------------------------------------------------------------------------

template<typename T>
class FIRConvolutionAddOverlapSIMDOctaveUpscaleT : public FIRConvolutionAddOverlapFFTWOctaveUpscaleT<T>
{
	public:
		FIRConvolutionAddOverlapSIMDOctaveUpscaleT();
		virtual ~FIRConvolutionAddOverlapSIMDOctaveUpscaleT();

		void setSIMDEnabled(bool enabled);
		bool isSIMDEnabled() const;

		static const char *simdTargetName();
		static int simdLanes();

		// See FIRConvolutionAddOverlapSIMDT::simdSupportedTargets / simdSetTarget.
		static std::vector<int64_t> simdSupportedTargets();
		static void simdSetTarget(int64_t target);

	protected:
		// Re-declares both base kernels so that neither is hidden; both fall back to
		// the FFTW octave class kernels of the same T. The input block is m_L / 2
		// samples, zero padded up to m_N / 2.
		virtual void copyInputKernel(const tfloat64 *in, T *dst);
		virtual void copyInputKernel(const tfloat32 *in, T *dst);
		// Fused octave upscale spectrum expansion and multiply: X[k] = conj(X[m_N / 2 - k]) * H[k]
		// for the upper half, X[k] *= H[k] for the lower half.
		virtual void multiplyKernel(T *X, const T *H);
		// No-op when the fused multiply runs: the expansion happens there instead.
		virtual void expandSpectrumKernel(T *X);
		virtual void overlapStageKernel(T *y, T *tail, T *out);

	private:
		bool m_simdEnabled;
};

typedef FIRConvolutionAddOverlapSIMDOctaveUpscaleT<tfloat64> FIRConvolutionAddOverlapSIMDOctaveUpscale;

#if !defined(OMEGA_WIN32)
extern template class FIRConvolutionAddOverlapSIMDOctaveUpscaleT<tfloat64>;
#elif !defined(OMEGA_ENGINE_DLL)
extern template class ENGINE_EXPORT FIRConvolutionAddOverlapSIMDOctaveUpscaleT<tfloat64>;
#endif

typedef FIRConvolutionAddOverlapSIMDOctaveUpscaleT<tfloat32> FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat;

#if !defined(OMEGA_WIN32)
extern template class FIRConvolutionAddOverlapSIMDOctaveUpscaleT<tfloat32>;
#elif !defined(OMEGA_ENGINE_DLL)
extern template class ENGINE_EXPORT FIRConvolutionAddOverlapSIMDOctaveUpscaleT<tfloat32>;
#endif

//-------------------------------------------------------------------------------------------
}
}
//-------------------------------------------------------------------------------------------
#endif