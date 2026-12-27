//-------------------------------------------------------------------------------------------
#ifndef __OMEGA_ENGINE_FFTVDSP_H
#define __OMEGA_ENGINE_FFTVDSP_H
//-------------------------------------------------------------------------------------------
#if defined(OMEGA_MACOSX)
//-------------------------------------------------------------------------------------------

#include "common/inc/CommonTypes.h"

// No Apple includes: the class declares no Apple types, so this header can be
// included from plain C++ files, and the whole file is empty off macOS.

//-------------------------------------------------------------------------------------------
namespace omega
{
namespace engine
{
//-------------------------------------------------------------------------------------------

//-------------------------------------------------------------------------------------------
// Apple's vDSP DFT for one precision, T = tfloat64 or tfloat32, with vDSP's own
// rules:
//   - supported lengths: N = f * 2^n with f = 1, 3, 5 or 15. init returns false
//     for N < 8 or odd N before calling vDSP (it accepts 0), and false when vDSP
//     has no implementation for N.
//   - forward: X = 2 * DFT(in), N / 2 + 1 interleaved complex bins, N + 2 values.
//   - inverse: out = N * x when X = DFT(x), the unscaled inverse like FFTW. X is
//     not changed.
// A setup is only read during execution, so many threads may use one object at
// once. Not copyable.
//-------------------------------------------------------------------------------------------
template<typename T>
class FFTvDSP
{
	public:
		FFTvDSP();
		~FFTvDSP();
		// false if vDSP does not support the length N (real samples)
		bool init(int N);
		void done();
		// X: N / 2 + 1 interleaved complex bins (N + 2 values), equal to 2 * DFT(in)
		void forward(const T *in, T *X) const;
		// out: N samples, unscaled like FFTW: out = N * x when X = DFT(x). X is not changed
		void inverse(const T *X, T *out) const;

		FFTvDSP(const FFTvDSP &) = delete;
		FFTvDSP &operator=(const FFTvDSP &) = delete;

	private:
		class Private;
		Private *d;
};

extern template class FFTvDSP<tfloat64>;
extern template class FFTvDSP<tfloat32>;

//-------------------------------------------------------------------------------------------
} // namespace engine
} // namespace omega
//-------------------------------------------------------------------------------------------
#endif
//-------------------------------------------------------------------------------------------
#endif
