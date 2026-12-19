 //-------------------------------------------------------------------------------------------
#ifndef __OMEGA_ENGINE_FIRCONVOLUTIONADDOVERLAPFFTW_H
#define __OMEGA_ENGINE_FIRCONVOLUTIONADDOVERLAPFFTW_H
//-------------------------------------------------------------------------------------------

#include "engine/inc/FIRConvolutionAddOverlap.h"

#include <fftw3.h>

//-------------------------------------------------------------------------------------------
namespace omega
{
namespace engine
{
//-------------------------------------------------------------------------------------------

//---------------------------------------------------------------------------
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
// The FFT calls sit in the forward / inverse transform overrides, which are final: the
// step 4 SIMD classes replace the arithmetic kernels, not the transforms. FFTW stays
// single threaded (no fftw_init_threads / fftw_plan_with_nthreads); parallelism comes
// from the caller.
//---------------------------------------------------------------------------

class ENGINE_EXPORT FIRConvolutionAddOverlapFFTW : public FIRConvolutionAddOverlapBase
{
	public:
		FIRConvolutionAddOverlapFFTW();
		virtual ~FIRConvolutionAddOverlapFFTW();
		
		bool init(const tfloat64 *firFilter, int firSize, int outputSize, int maxBlocks);
		virtual bool init(const tfloat64 *firFilter, int firSize, int outputSize);

		int maxBlocks() const;
		// The input block length: m_L for the plain class, m_L / 2 for the octave upscale.
		virtual int inputBlockSize() const;

		// Thread safe for DISTINCT blockIdx in [0, maxBlocks).
		virtual void transformBlock(int blockIdx, const tfloat64 *in);
		// Serial overlap stage for blocks 0 .. noBlocks - 1; out holds noBlocks * m_L
		// samples; the tail of the last block is kept for the next call.
		virtual void overlapAdd(tfloat64 *out, int noBlocks);
		// transformBlock for each block, then overlapAdd, in the calling thread.
		// in holds noBlocks * inputBlockSize() samples.
		virtual void processBatch(const tfloat64 *in, tfloat64 *out, int noBlocks);
		virtual void process(const tfloat64 *in, tfloat64 *out);

	protected:
		int m_maxBlocks;
		// Plans, made once in init on block 0's buffers (all blocks have the same
		// alignment: every buffer is its own fftw_alloc_* allocation). The planner is
		// not thread safe: the .cxx wraps every plan call in a static mutex.
		fftw_plan m_planR2C;
		fftw_plan m_planC2R;
		// Per block buffers, [m_maxBlocks] entries each, owned by this class.
		tfloat64 **m_in;	// forwardTransformSize() reals per block
		tfloat64 **m_X;		// m_Nout interleaved complex bins per block
		tfloat64 **m_y;		// m_N reals per block

		// The only places the FFTW plan functions are executed: final, so the step 4
		// SIMD classes cannot replace them.
		virtual void forwardTransform(const tfloat64 *in, tfloat64 *X) final;
		virtual void inverseTransform(const tfloat64 *X, tfloat64 *y) final;

		// Size of the forward (r2c) transform and of the per block input buffer:
		// m_N for the plain class, m_N / 2 for the octave upscale.
		virtual int forwardTransformSize() const;
		// Sizes this class accepts: N >= 16 (FFTW needs no power of 2).
		virtual bool checkSizes() const;
		// Pads the filter and computes m_H, folding the 1 / N scaling in: FFTW's inverse
		// transform is unscaled, so H = DFT_N(padded filter) / N. No scaling pass at
		// run time.
		virtual bool computeFilterSpectrum(const tfloat64 *firFilter);
		// dst[k] = src[k] * scale over m_Nout interleaved complex bins.
		void scaleCopySpectrum(const tfloat64 *src, tfloat64 *dst, tfloat64 scale);

		virtual void done();
};

//---------------------------------------------------------------------------
// Octave upscale (2x): the input block is m_L / 2 samples. The N point DFT of the zero
// stuffed input equals the N / 2 point DFT repeated: X[k] = Xh[k mod N / 2]. The forward
// transform is an r2c of size N / 2 (inherited, final: only the plan differs), then
// expandSpectrumKernel fills the upper half in place. N must be even. The radix-2 class
// multiplies its output by 2.0 at run time; here the 2 is folded into H (2 / N).
//---------------------------------------------------------------------------

class ENGINE_EXPORT FIRConvolutionAddOverlapFFTWOctaveUpscale : public FIRConvolutionAddOverlapFFTW
{
	public:
		FIRConvolutionAddOverlapFFTWOctaveUpscale();
		virtual ~FIRConvolutionAddOverlapFFTWOctaveUpscale();

		// The input block is m_L / 2 samples.
		virtual int inputBlockSize() const;
		// copyInputKernel, forwardTransform (inherited), expandSpectrumKernel,
		// multiplyKernel, inverseTransform (inherited): the expansion is its own kernel
		// so step 4 may fuse it with the multiply.
		virtual void transformBlock(int blockIdx, const tfloat64 *in);

	protected:
		virtual int forwardTransformSize() const;
		virtual bool checkSizes() const;

		// The input block is m_L / 2 samples, zero padded up to m_N / 2.
		virtual void copyInputKernel(const tfloat64 *in, tfloat64 *dst);
		// Fills bins (N / 4) + 1 .. N / 2 of X in place: for N / 4 < k <= N / 2,
		// X[k] = conj(X[N / 2 - k]). Reads only bins <= N / 4 - 1, so it is safe in
		// place.
		virtual void expandSpectrumKernel(tfloat64 *X);
		// The filter is NOT zero stuffed: H = 2 / N * DFT_N(padded filter), via a
		// temporary N point plan on temporary buffers (m_in[0] holds only N / 2).
		virtual bool computeFilterSpectrum(const tfloat64 *firFilter);
};

//---------------------------------------------------------------------------
} // namespace engine
} // namespace omega
//---------------------------------------------------------------------------
#endif