#include "engine/inc/FFTvDSP.h"

#if defined(OMEGA_MACOSX)

#import <Accelerate/Accelerate.h>

#include <cstdint>
#include <vector>

//-------------------------------------------------------------------------------------------
namespace omega
{
namespace engine
{
//-------------------------------------------------------------------------------------------

//-------------------------------------------------------------------------------------------
// The vDSP DFT calls, per precision. The plain names (vDSP_DFT_zrop_CreateSetup,
// vDSP_DFT_Execute, vDSP_DFT_DestroySetup, vDSP_ctoz, vDSP_ztoc) are single
// precision; the same names with a D suffix (...CreateSetupD, ...ExecuteD,
// ...DestroySetupD, vDSP_ctozD, vDSP_ztocD) are double precision. Hiding them
// here keeps the template below free of the D names.
//
// The zrop setup executes in place (Or may equal Ir, Oi may equal Ii), so
// execute passes the scratch pointers as both input and output. The forward
// transform carries the factor 2 (X = 2 * DFT(in), vDSP's convention), the
// inverse is unscaled (out = N * x when X = DFT(x)).
//-------------------------------------------------------------------------------------------
template<typename T>
struct FFTVDSPTraits;

template<>
struct FFTVDSPTraits<tfloat64>
{
	typedef DSPDoubleSplitComplex Split;
	typedef vDSP_DFT_SetupD Setup;

	static Setup create(int N, vDSP_DFT_Direction direction)
	{
		return vDSP_DFT_zrop_CreateSetupD(NULL, (vDSP_Length)N, direction);
	}

	static void destroy(Setup setup)
	{
		vDSP_DFT_DestroySetupD(setup);
	}

	static void execute(Setup setup, tfloat64 *real, tfloat64 *imag)
	{
		vDSP_DFT_ExecuteD(setup, real, imag, real, imag);
	}

	static void split(const tfloat64 *in, Split *z, vDSP_Length N2)
	{
		vDSP_ctozD((const DSPDoubleComplex *)in, 2, z, 1, N2);
	}

	static void join(const Split *z, tfloat64 *out, vDSP_Length N2)
	{
		vDSP_ztocD(z, 1, (DSPDoubleComplex *)out, 2, N2);
	}
};

template<>
struct FFTVDSPTraits<tfloat32>
{
	typedef DSPSplitComplex Split;
	typedef vDSP_DFT_Setup Setup;

	static Setup create(int N, vDSP_DFT_Direction direction)
	{
		return vDSP_DFT_zrop_CreateSetup(NULL, (vDSP_Length)N, direction);
	}

	static void destroy(Setup setup)
	{
		vDSP_DFT_DestroySetup(setup);
	}

	static void execute(Setup setup, tfloat32 *real, tfloat32 *imag)
	{
		vDSP_DFT_Execute(setup, real, imag, real, imag);
	}

	static void split(const tfloat32 *in, Split *z, vDSP_Length N2)
	{
		vDSP_ctoz((const DSPComplex *)in, 2, z, 1, N2);
	}

	static void join(const Split *z, tfloat32 *out, vDSP_Length N2)
	{
		vDSP_ztoc(z, 1, (DSPComplex *)out, 2, N2);
	}
};

//-------------------------------------------------------------------------------------------
// FFTvDSP<T>
//-------------------------------------------------------------------------------------------

template<typename T>
class FFTvDSP<T>::Private
{
	public:
		int m_N;
		typename FFTVDSPTraits<T>::Setup m_forward;
		typename FFTVDSPTraits<T>::Setup m_inverse;
};

//-------------------------------------------------------------------------------------------

template<typename T>
FFTvDSP<T>::FFTvDSP() :
	d(new Private)
{
	d->m_N = 0;
	d->m_forward = NULL;
	d->m_inverse = NULL;
}

//-------------------------------------------------------------------------------------------

template<typename T>
FFTvDSP<T>::~FFTvDSP()
{
	done();
	delete d;
	d = NULL;
}

//-------------------------------------------------------------------------------------------

template<typename T>
bool FFTvDSP<T>::init(int N)
{
	if(N < 8 || (N % 2) != 0)
	{
		// vDSP needs an even length and accepts 0; reject the small and the odd
		// cases here, before calling it.
		return false;
	}

	// init may be called again on the same object: release the old setups first.
	done();

	d->m_N = N;
	// Always pass NULL as "Previous": setups that share memory are not safe to
	// create while another one runs.
	d->m_forward = FFTVDSPTraits<T>::create(N, vDSP_DFT_FORWARD);
	d->m_inverse = FFTVDSPTraits<T>::create(N, vDSP_DFT_INVERSE);

	if(d->m_forward == NULL || d->m_inverse == NULL)
	{
		done();
		return false;
	}

	return true;
}

//-------------------------------------------------------------------------------------------

template<typename T>
void FFTvDSP<T>::done()
{
	FFTVDSPTraits<T>::destroy(d->m_forward);
	FFTVDSPTraits<T>::destroy(d->m_inverse);
	d->m_forward = NULL;
	d->m_inverse = NULL;
	d->m_N = 0;
}

//-------------------------------------------------------------------------------------------

// The scratch buffer of the calling thread, N values. It must not be a member, because
// blocks run in parallel on one object: thread_local, and it only grows. It starts on a
// 64 byte boundary: vDSP_DFT_Execute rounds differently when its buffers do not, so without
// this the last bits of the result would depend on where the allocator put the vector.
template<typename T>
static T *fftVDSPScratch(int N)
{
	const size_t c_alignment = 64;

	thread_local std::vector<T> scratch;
	const size_t required = (size_t)N + (c_alignment / sizeof(T));
	if(scratch.size() < required)
	{
		scratch.resize(required);
	}
	const uintptr_t address = reinterpret_cast<uintptr_t>(&scratch[0]);
	return reinterpret_cast<T *>((address + c_alignment - 1) & ~(uintptr_t)(c_alignment - 1));
}

//-------------------------------------------------------------------------------------------

template<typename T>
void FFTvDSP<T>::forward(const T *in, T *X) const
{
	const int N = d->m_N;
	const vDSP_Length N2 = (vDSP_Length)(N / 2);

	// vDSP works on split data, in the scratch buffer of this thread.
	T *work = fftVDSPScratch<T>(N);

	typename FFTVDSPTraits<T>::Split z;
	z.realp = work;
	z.imagp = work + (N / 2);

	// Pack the real input as N / 2 complex pairs, execute in place, unpack.
	FFTVDSPTraits<T>::split(in, &z, N2);
	FFTVDSPTraits<T>::execute(d->m_forward, z.realp, z.imagp);
	FFTVDSPTraits<T>::join(&z, X, N2);

	// vDSP puts the real bin N / 2 in the imaginary part of bin 0, so after the
	// join X[1] holds it: move it to the Nyquist bin, clear the Nyquist
	// imaginary part, and clear X[1] again (bin 0 is pure real for real input).
	X[N] = X[1];
	X[N + 1] = 0;
	X[1] = 0;
}

//-------------------------------------------------------------------------------------------

template<typename T>
void FFTvDSP<T>::inverse(const T *X, T *out) const
{
	const int N = d->m_N;
	const vDSP_Length N2 = (vDSP_Length)(N / 2);

	T *work = fftVDSPScratch<T>(N);

	typename FFTVDSPTraits<T>::Split z;
	z.realp = work;
	z.imagp = work + (N / 2);

	// Unpack X, put the Nyquist real part back where the forward transform put
	// it, execute in place, join. X is only read: the split copy goes to the
	// scratch, so X is not changed.
	FFTVDSPTraits<T>::split(X, &z, N2);
	z.imagp[0] = X[N];
	FFTVDSPTraits<T>::execute(d->m_inverse, z.realp, z.imagp);
	FFTVDSPTraits<T>::join(&z, out, N2);
}

//-------------------------------------------------------------------------------------------

template class FFTvDSP<tfloat64>;
template class FFTvDSP<tfloat32>;

//-------------------------------------------------------------------------------------------
} // namespace engine
} // namespace omega
//-------------------------------------------------------------------------------------------

#endif
