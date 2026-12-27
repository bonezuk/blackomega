#include "engine/inc/FIRConvolutionAddOverlap.h"

//-------------------------------------------------------------------------------------------
namespace omega
{
namespace engine
{
//-------------------------------------------------------------------------------------------

//-------------------------------------------------------------------------------------------
// FIRConvolutionAddOverlapBaseT
//-------------------------------------------------------------------------------------------

template<typename T>
FIRConvolutionAddOverlapBaseT<T>::FIRConvolutionAddOverlapBaseT() : m_M(0),
	m_L(0),
	m_N(0),
	m_Nout(0),
	m_H(NULL),
	m_tail(NULL)
{}

//-------------------------------------------------------------------------------------------

template<typename T>
FIRConvolutionAddOverlapBaseT<T>::~FIRConvolutionAddOverlapBaseT()
{
	FIRConvolutionAddOverlapBaseT<T>::done();
}

//-------------------------------------------------------------------------------------------

template<typename T>
bool FIRConvolutionAddOverlapBaseT<T>::init(const tfloat64 *firFilter, int firSize, int outputSize)
{
	int i;

	m_M = firSize;
	m_L = outputSize;
	m_N = m_L + m_M - 1;

	m_Nout = (m_N / 2) + 1;

	m_H = new T [m_Nout * 2];
	m_tail = new T [m_M - 1];
	if(m_H == NULL || m_tail == NULL)
	{
		return false;
	}
	
	for(i = 0; i < m_M - 1; i++)
	{
		m_tail[i] = T(0);
	}

	return true;
}

//-------------------------------------------------------------------------------------------

template<typename T>
void FIRConvolutionAddOverlapBaseT<T>::done()
{
	if(m_H != NULL)
	{
		delete [] m_H;
		m_H = NULL;
	}
	if(m_tail != NULL)
	{
		delete [] m_tail;
		m_tail = NULL;
	}
}

//-------------------------------------------------------------------------------------------

template<typename T>
void FIRConvolutionAddOverlapBaseT<T>::copyInputKernel(const tfloat64 *in, T *dst)
{
	int i;

	for(i = 0; i < m_L; i++)
	{
		dst[i] = in[i];
	}
	for(; i < m_N; i++)
	{
		dst[i] = T(0);
	}
}

//-------------------------------------------------------------------------------------------

template<typename T>
void FIRConvolutionAddOverlapBaseT<T>::multiplyKernel(T *X, const T *H)
{
	int i;
	T(*Xc)[2] = reinterpret_cast<T(*)[2]>(X);
	const T(*Hc)[2] = reinterpret_cast<const T(*)[2]>(H);

	for(i = 0; i < m_Nout; i++)
	{
		T t[2];
		t[0] = (Xc[i][0] * Hc[i][0]) - (Xc[i][1] * Hc[i][1]);
		t[1] = (Xc[i][0] * Hc[i][1]) + (Xc[i][1] * Hc[i][0]);
		Xc[i][0] = t[0];
		Xc[i][1] = t[1];
	}
}

//-------------------------------------------------------------------------------------------

template<typename T>
void FIRConvolutionAddOverlapBaseT<T>::overlapStageKernel(T *y, T *tail, T *out)
{
	int i, j;

	for(i = 0; i < m_M - 1; i++)
	{
		y[i] += tail[i];
	}

	for(i = 0; i < m_L; i++)
	{
		out[i] = y[i];
	}

	for(i = m_N + 1 - m_M, j = 0; i < m_N; i++, j++)
	{
		tail[j] = y[i];
	}
}

//-------------------------------------------------------------------------------------------

template<typename T>
void FIRConvolutionAddOverlapBaseT<T>::padFilter(const tfloat64 *firFilter, T *dst)
{
	int i;

	for(i = 0; i < m_M; i++)
	{
		dst[i] = firFilter[i];
	}
	for(; i < m_N; i++)
	{
		dst[i] = T(0);
	}
}

//-------------------------------------------------------------------------------------------

template<typename T>
void FIRConvolutionAddOverlapBaseT<T>::filterSpectrum(const tfloat64 *firFilter, T *dst)
{
	padFilter(firFilter, dst);
	forwardTransform(dst, m_H);
}

//-------------------------------------------------------------------------------------------

template<typename T>
void FIRConvolutionAddOverlapBaseT<T>::convolution(T *X, T *y, T *out)
{
	multiplyKernel(X, m_H);
	inverseTransform(X, y);
	overlapStageKernel(y, m_tail, out);
}

//-------------------------------------------------------------------------------------------
// FIRConvolutionAddOverlap
//-------------------------------------------------------------------------------------------

FIRConvolutionAddOverlap::FIRConvolutionAddOverlap() :
	m_in(NULL),
	m_X(NULL),
	m_y(NULL)
{}

//-------------------------------------------------------------------------------------------

FIRConvolutionAddOverlap::~FIRConvolutionAddOverlap()
{
	FIRConvolutionAddOverlap::done();
}

//-------------------------------------------------------------------------------------------

bool FIRConvolutionAddOverlap::init(const tfloat64 *firFilter, int firSize, int outputSize)
{
	if(!FIRConvolutionAddOverlapBase::init(firFilter, firSize, outputSize))
	{
		return false;
	}

	if(!m_FFT.init(m_N) || !m_iFFT.init(m_N))
	{
		return false;
	}

	m_in = new tfloat64 [m_N];
	m_X = new tfloat64 [m_Nout * 2];
	m_y = new tfloat64 [m_N];
	if(m_in == NULL || m_X == NULL || m_y == NULL)
	{
		return false;
	}
	
	filterSpectrum(firFilter, m_in);

	return true;
}

//-------------------------------------------------------------------------------------------

void FIRConvolutionAddOverlap::done()
{
	if(m_in != NULL)
	{
		delete [] m_in;
		m_in = NULL;
	}
	if(m_X != NULL)
	{
		delete [] m_X;
		m_X = NULL;
	}
	if(m_y != NULL)
	{
		delete [] m_y;
		m_y = NULL;
	}
	FIRConvolutionAddOverlapBase::done();
}

//-------------------------------------------------------------------------------------------

void FIRConvolutionAddOverlap::forwardTransform(const tfloat64 *in, tfloat64 *X)
{
	m_FFT.DFT(in, X);
}

//-------------------------------------------------------------------------------------------

void FIRConvolutionAddOverlap::inverseTransform(const tfloat64 *X, tfloat64 *y)
{
	m_iFFT.iDFT(X, y);
}

//-------------------------------------------------------------------------------------------

void FIRConvolutionAddOverlap::process(const tfloat64 *in, tfloat64 *out)
{
	copyInputKernel(in, m_in);
	forwardTransform(m_in, m_X);
	convolution(m_X, m_y, out);
}

//-------------------------------------------------------------------------------------------
// FIRConvolutionAddOverlapOctaveUpscale
//-------------------------------------------------------------------------------------------

FIRConvolutionAddOverlapOctaveUpscale::FIRConvolutionAddOverlapOctaveUpscale()
{}

//-------------------------------------------------------------------------------------------

FIRConvolutionAddOverlapOctaveUpscale::~FIRConvolutionAddOverlapOctaveUpscale()
{}

//-------------------------------------------------------------------------------------------

bool FIRConvolutionAddOverlapOctaveUpscale::init(const tfloat64 *firFilter, int firSize, int outputSize)
{
	bool res;

	if(FIRConvolutionAddOverlap::init(firFilter, firSize, outputSize))
	{
		res = m_FFTUpscale.init(m_N);
	}
	else
	{
		res = false;
	}
	return res;
}

//-------------------------------------------------------------------------------------------

void FIRConvolutionAddOverlapOctaveUpscale::forwardTransform(const tfloat64 *in, tfloat64 *X)
{
	m_FFTUpscale.DFT(in, X);
}

//-------------------------------------------------------------------------------------------

void FIRConvolutionAddOverlapOctaveUpscale::copyInputKernel(const tfloat64 *in, tfloat64 *dst)
{
	int i;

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

void FIRConvolutionAddOverlapOctaveUpscale::filterSpectrum(const tfloat64 *firFilter, tfloat64 *dst)
{
	// The filter is not zero stuffed, so its spectrum is the plain N point DFT
	// (m_FFT), not the upscale DFT that forwardTransform would dispatch to.
	padFilter(firFilter, dst);
	m_FFT.DFT(dst, m_H);
}

//-------------------------------------------------------------------------------------------

void FIRConvolutionAddOverlapOctaveUpscale::process(const tfloat64 *in, tfloat64 *out)
{
	int i;

	copyInputKernel(in, m_in);
	forwardTransform(m_in, m_X);
	convolution(m_X, m_y, out);

	for(i = 0; i < m_L; i++)
	{
		out[i] *= 2.0;
	}
}

//-------------------------------------------------------------------------------------------
// The double instantiation of the base template. The radix-2 classes above build on it
// through the FIRConvolutionAddOverlapBase typedef; the FFTW and SIMD templates
// instantiate it again for their own T, tfloat32 included (the float FFTW classes).
//-------------------------------------------------------------------------------------------

template class ENGINE_EXPORT FIRConvolutionAddOverlapBaseT<tfloat64>;
template class ENGINE_EXPORT FIRConvolutionAddOverlapBaseT<tfloat32>;

//-------------------------------------------------------------------------------------------
} // namespace engine
} // namespace omega
//-------------------------------------------------------------------------------------------