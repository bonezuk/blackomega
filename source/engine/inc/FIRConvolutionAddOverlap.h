//-------------------------------------------------------------------------------------------
#ifndef __OMEGA_ENGINE_FIRCONVOLUTIONADDOVERLAP_H
#define __OMEGA_ENGINE_FIRCONVOLUTIONADDOVERLAP_H
//-------------------------------------------------------------------------------------------

#include "engine/inc/FIRFilterDB.h"
#include "engine/inc/FFTRadix2_R2C.h"
#include "engine/inc/FFTRadix2_C2R.h"

//-------------------------------------------------------------------------------------------
namespace omega
{
namespace engine
{
//-------------------------------------------------------------------------------------------

//-------------------------------------------------------------------------------------------
// Abstract base of the overlap-add FIR convolution: the sizes (M, L, N, Nout), the filter
// spectrum H, the overlap tail and the overlap stage logic live here, written once. The
// per-block arithmetic goes through protected virtual kernels taking explicit pointers, so
// they can be called per block and per buffer (the FFTW classes split a batch into
// transformBlock + overlapAdd, the SIMD classes replace the kernels). The forward and
// inverse transforms are pure virtual hooks.
//
// The class is a template on T, the arithmetic type: FIRConvolutionAddOverlapBaseT<tfloat64>
// is the double base FIRConvolutionAddOverlapBase (typedef below), which the radix-2 classes
// and the FFTW / SIMD class templates build on. T = tfloat32 (the float mode) comes with the
// FFTWFloat classes; the filter taps stay tfloat64 in every mode.
//-------------------------------------------------------------------------------------------

template<typename T>
class FIRConvolutionAddOverlapBaseT
{
	public:
		FIRConvolutionAddOverlapBaseT();
		virtual ~FIRConvolutionAddOverlapBaseT();
		
		virtual bool init(const tfloat64 *firFilter, int firSize, int outputSize);

	protected:
		// length of FIR filter = firSize
		int m_M;
		// length of input/output audio block = outputSize
		int m_L;
		// length of FFT (N = L + M - 1)
		int m_N;
		// number of interleaved complex spectrum bins (N / 2 + 1)
		int m_Nout;

		// filter spectrum H: m_Nout interleaved complex bins, filled by the derived init
		T *m_H;
		// overlap tail: m_M - 1 samples carried from the previous block into the next
		T *m_tail;

		// Kernels for one block. They take explicit pointers and touch nothing but their
		// arguments (plus the sizes), so they can be called per block. The SIMD classes
		// override them.

		// copies m_L input samples into dst, zero pads dst up to m_N
		virtual void copyInputKernel(const tfloat64 *in, T *dst);
		// in place X[k] *= H[k] over m_Nout interleaved complex bins
		virtual void multiplyKernel(T *X, const T *H);
		// overlap stage for one block: y[i] += tail[i] for i < M - 1; out[0 .. L) = y[0 .. L);
		// tail = y[L .. N). Also handles M - 1 > L.
		virtual void overlapStageKernel(T *y, T *tail, T *out);

		// transform hooks, implemented by the derived classes
		virtual void forwardTransform(const T *in, T *X) = 0;
		virtual void inverseTransform(const T *X, T *y) = 0;

		// pads firFilter (m_M taps) with zeros up to m_N into dst (dst must hold m_N samples)
		void padFilter(const tfloat64 *firFilter, T *dst);
		// pads the filter and computes the filter spectrum m_H via forwardTransform
		virtual void filterSpectrum(const tfloat64 *firFilter, T *dst);
		// the spectrum-to-time + overlap pipeline for one block, written once here:
		// X *= H, inverse transform, overlap stage
		void convolution(T *X, T *y, T *out);

		virtual void done();
};

typedef FIRConvolutionAddOverlapBaseT<tfloat64> FIRConvolutionAddOverlapBase;

#if !defined(OMEGA_WIN32)
extern template class FIRConvolutionAddOverlapBaseT<tfloat64>;
#elif !defined(OMEGA_ENGINE_DLL)
extern template class ENGINE_EXPORT FIRConvolutionAddOverlapBaseT<tfloat64>;
#endif

//-------------------------------------------------------------------------------------------

class ENGINE_EXPORT FIRConvolutionAddOverlap : public FIRConvolutionAddOverlapBase
{
	public:
		FIRConvolutionAddOverlap();
		virtual ~FIRConvolutionAddOverlap();
		
		virtual bool init(const tfloat64 *firFilter, int firSize, int outputSize);
		virtual void process(const tfloat64 *in, tfloat64 *out);

	protected:
		FFTRadix2_R2C m_FFT;
		FFTRadix2_C2R m_iFFT;

		tfloat64 *m_in;
		tfloat64 *m_X;
		tfloat64 *m_y;

		virtual void forwardTransform(const tfloat64 *in, tfloat64 *X);
		virtual void inverseTransform(const tfloat64 *X, tfloat64 *y);

		virtual void done();
};

//-------------------------------------------------------------------------------------------

class ENGINE_EXPORT FIRConvolutionAddOverlapOctaveUpscale : public FIRConvolutionAddOverlap
{
	public:
		FIRConvolutionAddOverlapOctaveUpscale();
		virtual ~FIRConvolutionAddOverlapOctaveUpscale();
		
		virtual bool init(const tfloat64 *firFilter, int firSize, int outputSize);
		virtual void process(const tfloat64 *in, tfloat64 *out);
	protected:
		FFTRadix2_R2C_OctaveUpscale m_FFTUpscale;

		// the upscale DFT: N point transform of the input zero stuffed to N / 2 samples
		virtual void forwardTransform(const tfloat64 *in, tfloat64 *X);
		// the input block is L / 2 samples, zero padded up to N / 2
		virtual void copyInputKernel(const tfloat64 *in, tfloat64 *dst);
		// the filter is NOT zero stuffed, so its spectrum is the plain N point DFT
		// (m_FFT), not the upscale DFT: filterSpectrum bypasses forwardTransform
		virtual void filterSpectrum(const tfloat64 *firFilter, tfloat64 *dst);
};

//-------------------------------------------------------------------------------------------
} // namespace engine
} // namespace omega
//-------------------------------------------------------------------------------------------
#endif
//-------------------------------------------------------------------------------------------