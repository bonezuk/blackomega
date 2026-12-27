//-------------------------------------------------------------------------------------------
// FIRConvolutionAddOverlapSIMD.cxx - Highway kernels for the FFTW convolution classes.
//
// The FFT work stays with FFTW (inherited from FIRConvolutionAddOverlapFFTWT); only the
// kernels between and around the FFTW calls are replaced here, following the dynamic
// dispatch pattern of SDMTrellisSIMD.cxx:
//
//   - every kernel is a template on the arithmetic type T inside omega::engine::
//     HWY_NAMESPACE (N_SSE2, N_SSSE3, N_SSE4, ...), compiled once per target with
//     hn::ScalableTag<T> resolving per pass to that target's full width vector, plus a
//     plain wrapper per type (..._F64) because HWY_EXPORT cannot take a template,
//   - HWY_EXPORT builds the dispatch tables, HWY_DYNAMIC_DISPATCH picks the entry for
//     the CPU the program runs on,
//   - the vector code is width agnostic: the same source runs unchanged on SSE2 (2
//     lanes) through AVX-512 (8 lanes) and on machines without any SIMD target
//     (HWY_SCALAR / HWY_EMU128: the kernels then report "not SIMD" and the FFTW base
//     class kernels run instead).
//
// The octave class fuses the spectrum expansion with the filter multiply: the upper
// half of the bins is mirrored (conjugate) and multiplied by H in one scalar pass -
// bit identical to expanding first and multiplying after - and the lower half goes
// through the same shared vector complex multiply as the non-octave class.
//-------------------------------------------------------------------------------------------

#include "engine/inc/FIRConvolutionAddOverlapSIMD.h"

#undef HWY_TARGET_INCLUDE
#define HWY_TARGET_INCLUDE "engine/src/FIRConvolutionAddOverlapSIMD.cxx"
#include "hwy/foreach_target.h"
#include "hwy/highway.h"
#include "hwy/targets.h"

//-------------------------------------------------------------------------------------------
HWY_BEFORE_NAMESPACE();
namespace omega
{
namespace engine
{
namespace HWY_NAMESPACE
{

namespace hn = hwy::HWY_NAMESPACE;

//-------------------------------------------------------------------------------------------
// Shared kernels. A template on T, the arithmetic type: hn::ScalableTag<T> resolves per
// pass to the full width tag of that pass, so the signatures are identical everywhere.
// HWY_EXPORT cannot take a template, so each kernel has a plain wrapper per type
// (..._F64) that the dispatch tables are built from; the wrappers just call the
// template. The tfloat32 wrappers (..._F32) come with the float classes.

//-------------------------------------------------------------------------------------------
// dst[0 .. copyLen) = in[0 .. copyLen); dst[copyLen .. totalLen) = 0.
template<typename T>
void firConvCopyInputKernel_Impl(const T *in, T *dst, int copyLen, int totalLen)
{
	hn::ScalableTag<T> d;
	const int lanes = static_cast<int>(hn::Lanes(d));
	int i = 0;

	// LoadU / StoreU, not Load / Store: the caller's buffers carry no alignment
	// guarantee (Load / Store are the aligned variants and trap on x86 when the
	// pointer is not vector aligned).
	for(; i + lanes <= copyLen; i += lanes)
	{
		hn::StoreU(hn::LoadU(d, in + i), d, dst + i);
	}
	for(; i < copyLen; i++)
	{
		dst[i] = in[i];
	}

	const auto zero = hn::Zero(d);
	for(; i + lanes <= totalLen; i += lanes)
	{
		hn::StoreU(zero, d, dst + i);
	}
	for(; i < totalLen; i++)
	{
		dst[i] = T(0);
	}
}

void firConvCopyInputKernel_Impl_F64(const tfloat64 *in, tfloat64 *dst, int copyLen, int totalLen)
{
	firConvCopyInputKernel_Impl<tfloat64>(in, dst, copyLen, totalLen);
}

void firConvCopyInputKernel_Impl_F32(const tfloat32 *in, tfloat32 *dst, int copyLen, int totalLen)
{
	firConvCopyInputKernel_Impl<tfloat32>(in, dst, copyLen, totalLen);
}

//-------------------------------------------------------------------------------------------
// Input conversion kernels: copy in[0 .. copyLen) from one type to the other, scalar
// loop for the tail, then the zero padding up to totalLen. Width agnostic: the
// vectors are the lanes of ScalableTag<double> and its Rebind to the other type (same
// lane count), so the same source runs on every target. DemoteTo / PromoteTo give
// exactly the same values as the C++ casts of the scalar tail.
//-------------------------------------------------------------------------------------------
// double in, float out: the float classes' double input overload.
void firConvCopyInputD2FKernel_Impl(const tfloat64 *in, tfloat32 *dst, int copyLen, int totalLen)
{
	hn::ScalableTag<double> dd;
	const hn::Rebind<float, decltype(dd)> df;	// as many lanes as dd
	const int lanes = static_cast<int>(hn::Lanes(dd));
	int i = 0;

	for(; i + lanes <= copyLen; i += lanes)
	{
		hn::StoreU(hn::DemoteTo(df, hn::LoadU(dd, in + i)), df, dst + i);
	}
	for(; i < copyLen; i++)
	{
		dst[i] = (tfloat32)in[i];
	}

	const auto zero = hn::Zero(df);
	for(; i + lanes <= totalLen; i += lanes)
	{
		hn::StoreU(zero, df, dst + i);
	}
	for(; i < totalLen; i++)
	{
		dst[i] = tfloat32(0);
	}
}

// float in, double out: the double classes' float input overload.
void firConvCopyInputF2DKernel_Impl(const tfloat32 *in, tfloat64 *dst, int copyLen, int totalLen)
{
	hn::ScalableTag<double> dd;
	const hn::Rebind<float, decltype(dd)> df;	// as many lanes as dd
	const int lanes = static_cast<int>(hn::Lanes(dd));
	int i = 0;

	for(; i + lanes <= copyLen; i += lanes)
	{
		hn::StoreU(hn::PromoteTo(dd, hn::LoadU(df, in + i)), dd, dst + i);
	}
	for(; i < copyLen; i++)
	{
		dst[i] = (tfloat64)in[i];
	}

	const auto zero = hn::Zero(dd);
	for(; i + lanes <= totalLen; i += lanes)
	{
		hn::StoreU(zero, dd, dst + i);
	}
	for(; i < totalLen; i++)
	{
		dst[i] = tfloat64(0);
	}
}

//-------------------------------------------------------------------------------------------
// In place X[k] *= H[k] over noBins interleaved complex bins.
template<typename T>
void firConvMultiplyKernel_Impl(T *X, const T *H, int noBins)
{
	hn::ScalableTag<T> d;
	const int lanes = static_cast<int>(hn::Lanes(d));
	const auto zero = hn::Zero(d);
	int i = 0;

	for(; i + lanes <= noBins; i += lanes)
	{
		auto xRe = hn::Zero(d);
		auto xIm = hn::Zero(d);
		auto hRe = hn::Zero(d);
		auto hIm = hn::Zero(d);
		hn::LoadInterleaved2(d, X + 2 * i, xRe, xIm);
		hn::LoadInterleaved2(d, H + 2 * i, hRe, hIm);
		auto re = hn::MulAdd(xRe, hRe, zero);
		re = hn::NegMulAdd(xIm, hIm, re);
		auto im = hn::MulAdd(xRe, hIm, zero);
		im = hn::MulAdd(xIm, hRe, im);
		hn::StoreInterleaved2(re, im, d, X + 2 * i);
	}
	for(; i < noBins; i++)
	{
		T t[2];
		t[0] = (X[2 * i] * H[2 * i]) - (X[2 * i + 1] * H[2 * i + 1]);
		t[1] = (X[2 * i] * H[2 * i + 1]) + (X[2 * i + 1] * H[2 * i]);
		X[2 * i] = t[0];
		X[2 * i + 1] = t[1];
	}
}

void firConvMultiplyKernel_Impl_F64(tfloat64 *X, const tfloat64 *H, int noBins)
{
	firConvMultiplyKernel_Impl<tfloat64>(X, H, noBins);
}

void firConvMultiplyKernel_Impl_F32(tfloat32 *X, const tfloat32 *H, int noBins)
{
	firConvMultiplyKernel_Impl<tfloat32>(X, H, noBins);
}

//-------------------------------------------------------------------------------------------
// The overlap stage for one block, same semantics as the base class kernel:
// y[i] += tail[i] for i < tailLen; out[0 .. blockLen) = y[0 .. blockLen);
// tail[j] = y[fftLen - tailLen + j] for j < tailLen (the base reads y[m_N + 1 - m_M + j]).
template<typename T>
void firConvOverlapStageKernel_Impl(T *y, T *tail, T *out, int tailLen, int blockLen, int fftLen)
{
	hn::ScalableTag<T> d;
	const int lanes = static_cast<int>(hn::Lanes(d));
	int i;

	for(i = 0; i + lanes <= tailLen; i += lanes)
	{
		hn::StoreU(hn::Add(hn::LoadU(d, y + i), hn::LoadU(d, tail + i)), d, y + i);
	}
	for(; i < tailLen; i++)
	{
		y[i] += tail[i];
	}

	for(i = 0; i + lanes <= blockLen; i += lanes)
	{
		hn::StoreU(hn::LoadU(d, y + i), d, out + i);
	}
	for(; i < blockLen; i++)
	{
		out[i] = y[i];
	}

	// The base kernel copies tail[j] = y[m_N + 1 - m_M + j], j < m_M - 1, i.e. from
	// y[fftLen - tailLen .. fftLen) - never past the end of y.
	const int src = fftLen - tailLen;
	for(i = 0; i + lanes <= tailLen; i += lanes)
	{
		hn::StoreU(hn::LoadU(d, y + src + i), d, tail + i);
	}
	for(; i < tailLen; i++)
	{
		tail[i] = y[src + i];
	}
}

void firConvOverlapStageKernel_Impl_F64(tfloat64 *y, tfloat64 *tail, tfloat64 *out, int tailLen, int blockLen, int fftLen)
{
	firConvOverlapStageKernel_Impl<tfloat64>(y, tail, out, tailLen, blockLen, fftLen);
}

void firConvOverlapStageKernel_Impl_F32(tfloat32 *y, tfloat32 *tail, tfloat32 *out, int tailLen, int blockLen, int fftLen)
{
	firConvOverlapStageKernel_Impl<tfloat32>(y, tail, out, tailLen, blockLen, fftLen);
}

//-------------------------------------------------------------------------------------------
// Octave upscale: fused spectrum expansion and filter multiply over the m_Nout =
// fftLen / 2 + 1 interleaved bins of an N point spectrum.
//
// The r2c of size N / 2 filled bins 0 .. (N / 2) / 2. The upper half bins
// (N / 2) / 2 + 1 .. N / 2 must end up as conj(X[N / 2 - k]) * H[k]; doing the
// mirror and the multiply in one scalar pass is bit identical to expanding first
// (the negation and a - (-b) = a + b are exact), and it reads only bins the r2c
// wrote and that are not multiplied yet, because the lower half runs afterwards.
// The lower half bins 0 .. (N / 2) / 2 are the plain complex multiply, the same
// shared vector loop as the non-octave class.
template<typename T>
void firConvOctaveMultiplyKernel_Impl(T *X, const T *H, int fftLen)
{
	int i;
	const int halfLen = fftLen / 2;

	for(i = (halfLen / 2) + 1; i <= halfLen; i++)
	{
		const T srcRe = X[fftLen - 2 * i];
		const T srcIm = X[fftLen - 2 * i + 1];
		X[2 * i] = srcRe * H[2 * i] + srcIm * H[2 * i + 1];
		X[2 * i + 1] = srcRe * H[2 * i + 1] - srcIm * H[2 * i];
	}

	firConvMultiplyKernel_Impl<T>(X, H, (halfLen / 2) + 1);
}

void firConvOctaveMultiplyKernel_Impl_F64(tfloat64 *X, const tfloat64 *H, int fftLen)
{
	firConvOctaveMultiplyKernel_Impl<tfloat64>(X, H, fftLen);
}

void firConvOctaveMultiplyKernel_Impl_F32(tfloat32 *X, const tfloat32 *H, int fftLen)
{
	firConvOctaveMultiplyKernel_Impl<tfloat32>(X, H, fftLen);
}

//-------------------------------------------------------------------------------------------
// The dispatched target a real SIMD target? HWY_SCALAR and HWY_EMU128 have no SIMD:
// the kernels then report false and the FFTW base class kernels run instead.
bool firConvIsSIMDTarget_Impl()
{
#if HWY_TARGET == HWY_SCALAR || HWY_TARGET == HWY_EMU128
	return false;
#else
	return true;
#endif
}

const char *firConvTargetName_Impl()
{
	return hwy::TargetName(HWY_TARGET);
}

template<typename T>
int firConvLanes_Impl()
{
	hn::ScalableTag<T> d;
	return static_cast<int>(hn::Lanes(d));
}

int firConvLanes_Impl_F64()
{
	return firConvLanes_Impl<tfloat64>();
}

int firConvLanes_Impl_F32()
{
	return firConvLanes_Impl<tfloat32>();
}

//-------------------------------------------------------------------------------------------
} // namespace HWY_NAMESPACE
} // namespace engine
} // namespace omega
HWY_AFTER_NAMESPACE();
//-------------------------------------------------------------------------------------------
#if HWY_ONCE
//-------------------------------------------------------------------------------------------
namespace omega
{
namespace engine
{

HWY_EXPORT(firConvCopyInputKernel_Impl_F64);
HWY_EXPORT(firConvCopyInputKernel_Impl_F32);
HWY_EXPORT(firConvCopyInputD2FKernel_Impl);
HWY_EXPORT(firConvCopyInputF2DKernel_Impl);
HWY_EXPORT(firConvMultiplyKernel_Impl_F64);
HWY_EXPORT(firConvMultiplyKernel_Impl_F32);
HWY_EXPORT(firConvOverlapStageKernel_Impl_F64);
HWY_EXPORT(firConvOverlapStageKernel_Impl_F32);
HWY_EXPORT(firConvOctaveMultiplyKernel_Impl_F64);
HWY_EXPORT(firConvOctaveMultiplyKernel_Impl_F32);
HWY_EXPORT(firConvIsSIMDTarget_Impl);
HWY_EXPORT(firConvTargetName_Impl);
HWY_EXPORT(firConvLanes_Impl_F64);
HWY_EXPORT(firConvLanes_Impl_F32);

//-------------------------------------------------------------------------------------------
// The dispatch helpers: one name per kernel, overloaded on the pointer type; each
// calls HWY_DYNAMIC_DISPATCH of the wrapper of that type. The class templates call
// these, for both the double and the float instantiation.
static void firConvCopyInput(const tfloat64 *in, tfloat64 *dst, int copyLen, int totalLen)
{
	HWY_DYNAMIC_DISPATCH(firConvCopyInputKernel_Impl_F64)(in, dst, copyLen, totalLen);
}

static void firConvCopyInput(const tfloat32 *in, tfloat32 *dst, int copyLen, int totalLen)
{
	HWY_DYNAMIC_DISPATCH(firConvCopyInputKernel_Impl_F32)(in, dst, copyLen, totalLen);
}

// Input copy with conversion, overloaded on the input and the output pointer type:
// the two same-type pairs forward to the copy kernels of that type, the two mixed
// pairs dispatch the conversion kernels. The class templates call this from both
// copyInputKernel overloads; resolution picks the pair for the class's own T.
static void firConvCopyInputConvert(const tfloat64 *in, tfloat64 *dst, int copyLen, int totalLen)
{
	firConvCopyInput(in, dst, copyLen, totalLen);
}

static void firConvCopyInputConvert(const tfloat32 *in, tfloat32 *dst, int copyLen, int totalLen)
{
	firConvCopyInput(in, dst, copyLen, totalLen);
}

static void firConvCopyInputConvert(const tfloat64 *in, tfloat32 *dst, int copyLen, int totalLen)
{
	HWY_DYNAMIC_DISPATCH(firConvCopyInputD2FKernel_Impl)(in, dst, copyLen, totalLen);
}

static void firConvCopyInputConvert(const tfloat32 *in, tfloat64 *dst, int copyLen, int totalLen)
{
	HWY_DYNAMIC_DISPATCH(firConvCopyInputF2DKernel_Impl)(in, dst, copyLen, totalLen);
}

static void firConvMultiply(tfloat64 *X, const tfloat64 *H, int noBins)
{
	HWY_DYNAMIC_DISPATCH(firConvMultiplyKernel_Impl_F64)(X, H, noBins);
}

static void firConvMultiply(tfloat32 *X, const tfloat32 *H, int noBins)
{
	HWY_DYNAMIC_DISPATCH(firConvMultiplyKernel_Impl_F32)(X, H, noBins);
}

static void firConvOverlapStage(tfloat64 *y, tfloat64 *tail, tfloat64 *out, int tailLen, int blockLen, int fftLen)
{
	HWY_DYNAMIC_DISPATCH(firConvOverlapStageKernel_Impl_F64)(y, tail, out, tailLen, blockLen, fftLen);
}

static void firConvOverlapStage(tfloat32 *y, tfloat32 *tail, tfloat32 *out, int tailLen, int blockLen, int fftLen)
{
	HWY_DYNAMIC_DISPATCH(firConvOverlapStageKernel_Impl_F32)(y, tail, out, tailLen, blockLen, fftLen);
}

static void firConvOctaveMultiply(tfloat64 *X, const tfloat64 *H, int fftLen)
{
	HWY_DYNAMIC_DISPATCH(firConvOctaveMultiplyKernel_Impl_F64)(X, H, fftLen);
}

static void firConvOctaveMultiply(tfloat32 *X, const tfloat32 *H, int fftLen)
{
	HWY_DYNAMIC_DISPATCH(firConvOctaveMultiplyKernel_Impl_F32)(X, H, fftLen);
}

// Lanes of hn::ScalableTag<T>, selected by a typed null pointer.
static int firConvLanes(const tfloat64 *)
{
	return HWY_DYNAMIC_DISPATCH(firConvLanes_Impl_F64)();
}

static int firConvLanes(const tfloat32 *)
{
	return HWY_DYNAMIC_DISPATCH(firConvLanes_Impl_F32)();
}

//-------------------------------------------------------------------------------------------
// FIRConvolutionAddOverlapSIMDT: the same kernels as the FFTW class template, replaced
// by the dispatched Highway implementations. The dispatch check is not cached in a
// member because tests change the supported targets after construction.

template<typename T>
FIRConvolutionAddOverlapSIMDT<T>::FIRConvolutionAddOverlapSIMDT() :
	m_simdEnabled(true)
{
}

template<typename T>
FIRConvolutionAddOverlapSIMDT<T>::~FIRConvolutionAddOverlapSIMDT()
{
}

template<typename T>
void FIRConvolutionAddOverlapSIMDT<T>::setSIMDEnabled(bool enabled)
{
	m_simdEnabled = enabled;
}

template<typename T>
bool FIRConvolutionAddOverlapSIMDT<T>::isSIMDEnabled() const
{
	return m_simdEnabled;
}

template<typename T>
const char *FIRConvolutionAddOverlapSIMDT<T>::simdTargetName()
{
	return HWY_DYNAMIC_DISPATCH(firConvTargetName_Impl)();
}

template<typename T>
int FIRConvolutionAddOverlapSIMDT<T>::simdLanes()
{
	return firConvLanes((const T *)NULL);
}

template<typename T>
std::vector<int64_t> FIRConvolutionAddOverlapSIMDT<T>::simdSupportedTargets()
{
	return hwy::SupportedAndGeneratedTargets();
}

template<typename T>
void FIRConvolutionAddOverlapSIMDT<T>::simdSetTarget(int64_t target)
{
	hwy::SetSupportedTargetsForTest(target);
}

template<typename T>
void FIRConvolutionAddOverlapSIMDT<T>::copyInputKernel(const tfloat64 *in, T *dst)
{
	if(m_simdEnabled && HWY_DYNAMIC_DISPATCH(firConvIsSIMDTarget_Impl)())
	{
		firConvCopyInputConvert(in, dst, this->m_L, this->m_N);
	}
	else
	{
		FIRConvolutionAddOverlapFFTWT<T>::copyInputKernel(in, dst);
	}
}

template<typename T>
void FIRConvolutionAddOverlapSIMDT<T>::copyInputKernel(const tfloat32 *in, T *dst)
{
	if(m_simdEnabled && HWY_DYNAMIC_DISPATCH(firConvIsSIMDTarget_Impl)())
	{
		firConvCopyInputConvert(in, dst, this->m_L, this->m_N);
	}
	else
	{
		FIRConvolutionAddOverlapFFTWT<T>::copyInputKernel(in, dst);
	}
}

template<typename T>
void FIRConvolutionAddOverlapSIMDT<T>::multiplyKernel(T *X, const T *H)
{
	if(m_simdEnabled && HWY_DYNAMIC_DISPATCH(firConvIsSIMDTarget_Impl)())
	{
		firConvMultiply(X, H, this->m_Nout);
	}
	else
	{
		FIRConvolutionAddOverlapFFTWT<T>::multiplyKernel(X, H);
	}
}

template<typename T>
void FIRConvolutionAddOverlapSIMDT<T>::overlapStageKernel(T *y, T *tail, T *out)
{
	if(m_simdEnabled && HWY_DYNAMIC_DISPATCH(firConvIsSIMDTarget_Impl)())
	{
		firConvOverlapStage(y, tail, out, this->m_M - 1, this->m_L, this->m_N);
	}
	else
	{
		FIRConvolutionAddOverlapFFTWT<T>::overlapStageKernel(y, tail, out);
	}
}

//-------------------------------------------------------------------------------------------
// FIRConvolutionAddOverlapSIMDOctaveUpscaleT: the same, with the fused octave multiply
// and a no-op spectrum expansion (the expansion happens in the fused multiply).

template<typename T>
FIRConvolutionAddOverlapSIMDOctaveUpscaleT<T>::FIRConvolutionAddOverlapSIMDOctaveUpscaleT() :
	m_simdEnabled(true)
{
}

template<typename T>
FIRConvolutionAddOverlapSIMDOctaveUpscaleT<T>::~FIRConvolutionAddOverlapSIMDOctaveUpscaleT()
{
}

template<typename T>
void FIRConvolutionAddOverlapSIMDOctaveUpscaleT<T>::setSIMDEnabled(bool enabled)
{
	m_simdEnabled = enabled;
}

template<typename T>
bool FIRConvolutionAddOverlapSIMDOctaveUpscaleT<T>::isSIMDEnabled() const
{
	return m_simdEnabled;
}

template<typename T>
const char *FIRConvolutionAddOverlapSIMDOctaveUpscaleT<T>::simdTargetName()
{
	return HWY_DYNAMIC_DISPATCH(firConvTargetName_Impl)();
}

template<typename T>
int FIRConvolutionAddOverlapSIMDOctaveUpscaleT<T>::simdLanes()
{
	return firConvLanes((const T *)NULL);
}

template<typename T>
std::vector<int64_t> FIRConvolutionAddOverlapSIMDOctaveUpscaleT<T>::simdSupportedTargets()
{
	return hwy::SupportedAndGeneratedTargets();
}

template<typename T>
void FIRConvolutionAddOverlapSIMDOctaveUpscaleT<T>::simdSetTarget(int64_t target)
{
	hwy::SetSupportedTargetsForTest(target);
}

template<typename T>
void FIRConvolutionAddOverlapSIMDOctaveUpscaleT<T>::copyInputKernel(const tfloat64 *in, T *dst)
{
	if(m_simdEnabled && HWY_DYNAMIC_DISPATCH(firConvIsSIMDTarget_Impl)())
	{
		firConvCopyInputConvert(in, dst, this->m_L / 2, this->m_N / 2);
	}
	else
	{
		FIRConvolutionAddOverlapFFTWOctaveUpscaleT<T>::copyInputKernel(in, dst);
	}
}

template<typename T>
void FIRConvolutionAddOverlapSIMDOctaveUpscaleT<T>::copyInputKernel(const tfloat32 *in, T *dst)
{
	if(m_simdEnabled && HWY_DYNAMIC_DISPATCH(firConvIsSIMDTarget_Impl)())
	{
		firConvCopyInputConvert(in, dst, this->m_L / 2, this->m_N / 2);
	}
	else
	{
		FIRConvolutionAddOverlapFFTWOctaveUpscaleT<T>::copyInputKernel(in, dst);
	}
}

template<typename T>
void FIRConvolutionAddOverlapSIMDOctaveUpscaleT<T>::multiplyKernel(T *X, const T *H)
{
	if(m_simdEnabled && HWY_DYNAMIC_DISPATCH(firConvIsSIMDTarget_Impl)())
	{
		firConvOctaveMultiply(X, H, this->m_N);
	}
	else
	{
		FIRConvolutionAddOverlapFFTWOctaveUpscaleT<T>::multiplyKernel(X, H);
	}
}

template<typename T>
void FIRConvolutionAddOverlapSIMDOctaveUpscaleT<T>::expandSpectrumKernel(T *X)
{
	// No-op when the fused multiply runs: the expansion happens there instead.
	if(!(m_simdEnabled && HWY_DYNAMIC_DISPATCH(firConvIsSIMDTarget_Impl)()))
	{
		FIRConvolutionAddOverlapFFTWOctaveUpscaleT<T>::expandSpectrumKernel(X);
	}
}

template<typename T>
void FIRConvolutionAddOverlapSIMDOctaveUpscaleT<T>::overlapStageKernel(T *y, T *tail, T *out)
{
	if(m_simdEnabled && HWY_DYNAMIC_DISPATCH(firConvIsSIMDTarget_Impl)())
	{
		firConvOverlapStage(y, tail, out, this->m_M - 1, this->m_L, this->m_N);
	}
	else
	{
		FIRConvolutionAddOverlapFFTWOctaveUpscaleT<T>::overlapStageKernel(y, tail, out);
	}
}

//-------------------------------------------------------------------------------------------
// The instantiations: the double classes and the float classes, both with the
// ..._F64 and the ..._F32 wrappers above.
//-------------------------------------------------------------------------------------------

template class ENGINE_EXPORT FIRConvolutionAddOverlapSIMDT<tfloat64>;
template class ENGINE_EXPORT FIRConvolutionAddOverlapSIMDOctaveUpscaleT<tfloat64>;
template class ENGINE_EXPORT FIRConvolutionAddOverlapSIMDT<tfloat32>;
template class ENGINE_EXPORT FIRConvolutionAddOverlapSIMDOctaveUpscaleT<tfloat32>;

//-------------------------------------------------------------------------------------------
} // namespace engine
} // namespace omega
//-------------------------------------------------------------------------------------------
#endif
//-------------------------------------------------------------------------------------------