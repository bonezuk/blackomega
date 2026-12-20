//-------------------------------------------------------------------------------------------
// FIRConvolutionAddOverlapSIMD.cxx - Highway kernels for the FFTW convolution classes.
//
// The FFT work stays with FFTW (inherited from FIRConvolutionAddOverlapFFTW); only the
// kernels between and around the FFTW calls are replaced here, following the dynamic
// dispatch pattern of SDMTrellisSIMD.cxx:
//
//   - every kernel is compiled once per target into omega::engine::HWY_NAMESPACE
//     (N_SSE2, N_SSSE3, N_SSE4, ...) with a D-free signature: hn::ScalableTag<double>
//     resolves per pass to that target's full width vector (SSE4: 2 double lanes),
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
// Shared kernels. No template parameter D: hn::ScalableTag<double> resolves per pass
// to the full width tag of that pass, so the signatures are identical everywhere and
// HWY_EXPORT can build one dispatch table per kernel.

//-------------------------------------------------------------------------------------------
// dst[0 .. copyLen) = in[0 .. copyLen); dst[copyLen .. totalLen) = 0.
void firConvCopyInputKernel_Impl(const tfloat64 *in, tfloat64 *dst, int copyLen, int totalLen)
{
	hn::ScalableTag<double> d;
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
		dst[i] = 0.0;
	}
}

//-------------------------------------------------------------------------------------------
// In place X[k] *= H[k] over noBins interleaved complex bins.
void firConvMultiplyKernel_Impl(tfloat64 *X, const tfloat64 *H, int noBins)
{
	hn::ScalableTag<double> d;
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
		tfloat64 t[2];
		t[0] = (X[2 * i] * H[2 * i]) - (X[2 * i + 1] * H[2 * i + 1]);
		t[1] = (X[2 * i] * H[2 * i + 1]) + (X[2 * i + 1] * H[2 * i]);
		X[2 * i] = t[0];
		X[2 * i + 1] = t[1];
	}
}

//-------------------------------------------------------------------------------------------
// The overlap stage for one block, same semantics as the base class kernel:
// y[i] += tail[i] for i < tailLen; out[0 .. blockLen) = y[0 .. blockLen);
// tail[j] = y[fftLen - tailLen + j] for j < tailLen (the base reads y[m_N + 1 - m_M + j]).
void firConvOverlapStageKernel_Impl(tfloat64 *y, tfloat64 *tail, tfloat64 *out, int tailLen, int blockLen, int fftLen)
{
	hn::ScalableTag<double> d;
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
void firConvOctaveMultiplyKernel_Impl(tfloat64 *X, const tfloat64 *H, int fftLen)
{
	int i;
	const int halfLen = fftLen / 2;

	for(i = (halfLen / 2) + 1; i <= halfLen; i++)
	{
		const tfloat64 srcRe = X[fftLen - 2 * i];
		const tfloat64 srcIm = X[fftLen - 2 * i + 1];
		X[2 * i] = srcRe * H[2 * i] + srcIm * H[2 * i + 1];
		X[2 * i + 1] = srcRe * H[2 * i + 1] - srcIm * H[2 * i];
	}

	firConvMultiplyKernel_Impl(X, H, (halfLen / 2) + 1);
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

int firConvLanes_Impl()
{
	hn::ScalableTag<double> d;
	return static_cast<int>(hn::Lanes(d));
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

HWY_EXPORT(firConvCopyInputKernel_Impl);
HWY_EXPORT(firConvMultiplyKernel_Impl);
HWY_EXPORT(firConvOverlapStageKernel_Impl);
HWY_EXPORT(firConvOctaveMultiplyKernel_Impl);
HWY_EXPORT(firConvIsSIMDTarget_Impl);
HWY_EXPORT(firConvTargetName_Impl);
HWY_EXPORT(firConvLanes_Impl);

//-------------------------------------------------------------------------------------------
// FIRConvolutionAddOverlapSIMD: the same kernels as the FFTW class, replaced by the
// dispatched Highway implementations. The dispatch check is not cached in a member
// because tests change the supported targets after construction.

FIRConvolutionAddOverlapSIMD::FIRConvolutionAddOverlapSIMD() :
	m_simdEnabled(true)
{
}

FIRConvolutionAddOverlapSIMD::~FIRConvolutionAddOverlapSIMD()
{
}

void FIRConvolutionAddOverlapSIMD::setSIMDEnabled(bool enabled)
{
	m_simdEnabled = enabled;
}

bool FIRConvolutionAddOverlapSIMD::isSIMDEnabled() const
{
	return m_simdEnabled;
}

const char *FIRConvolutionAddOverlapSIMD::simdTargetName()
{
	return HWY_DYNAMIC_DISPATCH(firConvTargetName_Impl)();
}

int FIRConvolutionAddOverlapSIMD::simdLanes()
{
	return HWY_DYNAMIC_DISPATCH(firConvLanes_Impl)();
}

std::vector<int64_t> FIRConvolutionAddOverlapSIMD::simdSupportedTargets()
{
	return hwy::SupportedAndGeneratedTargets();
}

void FIRConvolutionAddOverlapSIMD::simdSetTarget(int64_t target)
{
	hwy::SetSupportedTargetsForTest(target);
}

void FIRConvolutionAddOverlapSIMD::copyInputKernel(const tfloat64 *in, tfloat64 *dst)
{
	if(m_simdEnabled && HWY_DYNAMIC_DISPATCH(firConvIsSIMDTarget_Impl)())
	{
		HWY_DYNAMIC_DISPATCH(firConvCopyInputKernel_Impl)(in, dst, m_L, m_N);
	}
	else
	{
		FIRConvolutionAddOverlapFFTW::copyInputKernel(in, dst);
	}
}

void FIRConvolutionAddOverlapSIMD::multiplyKernel(tfloat64 *X, const tfloat64 *H)
{
	if(m_simdEnabled && HWY_DYNAMIC_DISPATCH(firConvIsSIMDTarget_Impl)())
	{
		HWY_DYNAMIC_DISPATCH(firConvMultiplyKernel_Impl)(X, H, m_Nout);
	}
	else
	{
		FIRConvolutionAddOverlapFFTW::multiplyKernel(X, H);
	}
}

void FIRConvolutionAddOverlapSIMD::overlapStageKernel(tfloat64 *y, tfloat64 *tail, tfloat64 *out)
{
	if(m_simdEnabled && HWY_DYNAMIC_DISPATCH(firConvIsSIMDTarget_Impl)())
	{
		HWY_DYNAMIC_DISPATCH(firConvOverlapStageKernel_Impl)(y, tail, out, m_M - 1, m_L, m_N);
	}
	else
	{
		FIRConvolutionAddOverlapFFTW::overlapStageKernel(y, tail, out);
	}
}

//-------------------------------------------------------------------------------------------
// FIRConvolutionAddOverlapSIMDOctaveUpscale: the same, with the fused octave multiply
// and a no-op spectrum expansion (the expansion happens in the fused multiply).

FIRConvolutionAddOverlapSIMDOctaveUpscale::FIRConvolutionAddOverlapSIMDOctaveUpscale() :
	m_simdEnabled(true)
{
}

FIRConvolutionAddOverlapSIMDOctaveUpscale::~FIRConvolutionAddOverlapSIMDOctaveUpscale()
{
}

void FIRConvolutionAddOverlapSIMDOctaveUpscale::setSIMDEnabled(bool enabled)
{
	m_simdEnabled = enabled;
}

bool FIRConvolutionAddOverlapSIMDOctaveUpscale::isSIMDEnabled() const
{
	return m_simdEnabled;
}

const char *FIRConvolutionAddOverlapSIMDOctaveUpscale::simdTargetName()
{
	return HWY_DYNAMIC_DISPATCH(firConvTargetName_Impl)();
}

int FIRConvolutionAddOverlapSIMDOctaveUpscale::simdLanes()
{
	return HWY_DYNAMIC_DISPATCH(firConvLanes_Impl)();
}

std::vector<int64_t> FIRConvolutionAddOverlapSIMDOctaveUpscale::simdSupportedTargets()
{
	return hwy::SupportedAndGeneratedTargets();
}

void FIRConvolutionAddOverlapSIMDOctaveUpscale::simdSetTarget(int64_t target)
{
	hwy::SetSupportedTargetsForTest(target);
}

void FIRConvolutionAddOverlapSIMDOctaveUpscale::copyInputKernel(const tfloat64 *in, tfloat64 *dst)
{
	if(m_simdEnabled && HWY_DYNAMIC_DISPATCH(firConvIsSIMDTarget_Impl)())
	{
		HWY_DYNAMIC_DISPATCH(firConvCopyInputKernel_Impl)(in, dst, m_L / 2, m_N / 2);
	}
	else
	{
		FIRConvolutionAddOverlapFFTWOctaveUpscale::copyInputKernel(in, dst);
	}
}

void FIRConvolutionAddOverlapSIMDOctaveUpscale::multiplyKernel(tfloat64 *X, const tfloat64 *H)
{
	if(m_simdEnabled && HWY_DYNAMIC_DISPATCH(firConvIsSIMDTarget_Impl)())
	{
		HWY_DYNAMIC_DISPATCH(firConvOctaveMultiplyKernel_Impl)(X, H, m_N);
	}
	else
	{
		FIRConvolutionAddOverlapFFTWOctaveUpscale::multiplyKernel(X, H);
	}
}

void FIRConvolutionAddOverlapSIMDOctaveUpscale::expandSpectrumKernel(tfloat64 *X)
{
	// No-op when the fused multiply runs: the expansion happens there instead.
	if(!(m_simdEnabled && HWY_DYNAMIC_DISPATCH(firConvIsSIMDTarget_Impl)()))
	{
		FIRConvolutionAddOverlapFFTWOctaveUpscale::expandSpectrumKernel(X);
	}
}

void FIRConvolutionAddOverlapSIMDOctaveUpscale::overlapStageKernel(tfloat64 *y, tfloat64 *tail, tfloat64 *out)
{
	if(m_simdEnabled && HWY_DYNAMIC_DISPATCH(firConvIsSIMDTarget_Impl)())
	{
		HWY_DYNAMIC_DISPATCH(firConvOverlapStageKernel_Impl)(y, tail, out, m_M - 1, m_L, m_N);
	}
	else
	{
		FIRConvolutionAddOverlapFFTWOctaveUpscale::overlapStageKernel(y, tail, out);
	}
}

//-------------------------------------------------------------------------------------------
} // namespace engine
} // namespace omega
//-------------------------------------------------------------------------------------------
#endif
//-------------------------------------------------------------------------------------------