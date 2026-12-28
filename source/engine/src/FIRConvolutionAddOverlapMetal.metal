//-------------------------------------------------------------------------------------------
// FIRConvolutionAddOverlapMetal.metal: the kernels of the Metal FIR overlap-add, one for
// each CUDA kernel in FIRConvolutionAddOverlapCUDA.cu. Compiled at build time by
// source/build/cmake/EmbedMetalLib.cmake's caller (see source/engine/CMakeLists.txt),
// embedded in the engine library, and loaded once as an MTLLibrary.
//
// The parameters live in one constant buffer per dispatch. The struct must match
// FIRMetalParams in FIRConvolutionAddOverlapMetal.mm byte for byte.
//-------------------------------------------------------------------------------------------

#include <metal_stdlib>
using namespace metal;

//-------------------------------------------------------------------------------------------
// Must match FIRMetalParams in FIRConvolutionAddOverlapMetal.mm: 28 bytes.
//-------------------------------------------------------------------------------------------
struct FIRMetalParams { int L; int M; int N; int noBlocks; int inLen; int padLen; float gain; };

//-------------------------------------------------------------------------------------------

static inline float2 firComplexMultiply(float2 x, float2 h)
{
	return float2((x.x * h.x) - (x.y * h.y), (x.x * h.y) + (x.y * h.x));
}

//-------------------------------------------------------------------------------------------
/* Each block's input (inLen samples) laid out at padLen samples per block, zero padded.
   grid: padLen x noBlocks. */
//-------------------------------------------------------------------------------------------

kernel void kFIRPackInput(device const float *in [[buffer(0)]], device float *packed [[buffer(1)]],
	constant FIRMetalParams &p [[buffer(2)]], uint2 g [[thread_position_in_grid]])
{
	packed[((ulong)g.y * p.padLen) + g.x] = ((int)g.x < p.inLen) ? in[((ulong)g.y * p.inLen) + g.x] : 0.0f;
}

//-------------------------------------------------------------------------------------------
/* X[b][k] *= H[k] over the Nout bins of every block. grid: Nout x noBlocks. */
//-------------------------------------------------------------------------------------------

kernel void kFIRMultiply(device const float2 *H [[buffer(0)]], device float2 *X [[buffer(1)]],
	constant FIRMetalParams &p [[buffer(2)]], uint2 g [[thread_position_in_grid]])
{
	const ulong i = ((ulong)g.y * ((p.N >> 1) + 1)) + g.x;
	X[i] = firComplexMultiply(X[i], H[g.x]);
}

//-------------------------------------------------------------------------------------------
/* Octave upscale: the N-point spectrum of a block zero-stuffed by two is its N/2-point
   spectrum repeated, and the real transform of the N/2 samples gives bins 0..N/4 of
   that. Bins N/4 < k < N/2 are the conjugates of bins N/2 - k and bin N/2 is bin 0 again.
   The expansion is fused with the multiplication by the filter spectrum.
   grid: Nout x noBlocks. */
//-------------------------------------------------------------------------------------------

kernel void kFIRExpandAndMultiply(device const float2 *Xh [[buffer(0)]], device const float2 *H [[buffer(1)]],
	device float2 *X [[buffer(2)]], constant FIRMetalParams &p [[buffer(3)]], uint2 g [[thread_position_in_grid]])
{
	const int k = g.x;
	const int halfN = p.N >> 1;
	const int quarterN = p.N >> 2;
	device const float2 *xh = Xh + ((ulong)g.y * (quarterN + 1));
	float2 v;

	if(k <= quarterN)
	{
		v = xh[k];
	}
	else if(k < halfN)
	{
		v = xh[halfN - k];
		v.y = -v.y;
	}
	else
	{
		v = xh[0];
	}
	X[((ulong)g.y * (halfN + 1)) + k] = firComplexMultiply(v, H[k]);
}

//-------------------------------------------------------------------------------------------
/* Overlap-add over a batch. Output sample i of block b is its own inverse transform plus,
   for i < M - 1, the tail (samples L..N-1) of the block before it: block b - 1 of this batch,
   or for block 0 the tail carried in from the previous call. The tail of the last block is
   written to the carry for the next call. gain folds the octave upscale gain (2) and the
   unscaled inverse into one multiply per sample, so one filter can do both plain and
   octave mode. The carry is read from olapIn and written to olapOut, two distinct buffers,
   so there is no ordering between threads.
   grid: L x (noBlocks + 1); the extra row writes the tail for the next call. Needs M - 1 <= L */
//-------------------------------------------------------------------------------------------

kernel void kFIROverlapAdd(device const float *y [[buffer(0)]], device const float *olapIn [[buffer(1)]],
	device float *olapOut [[buffer(2)]], device float *out [[buffer(3)]],
	constant FIRMetalParams &p [[buffer(4)]], uint2 g [[thread_position_in_grid]])
{
	const int i = g.x;
	const int b = g.y;

	if(b < p.noBlocks)
	{
		float v = y[((ulong)b * p.N) + i] * p.gain;
		if(i < p.M - 1)
		{
			v += (b == 0) ? olapIn[i] : (y[((ulong)(b - 1) * p.N) + p.L + i] * p.gain);
		}
		out[((ulong)b * p.L) + i] = v;
	}
	else if(i < p.M - 1)
	{
		olapOut[i] = y[((ulong)(p.noBlocks - 1) * p.N) + p.L + i] * p.gain;
	}
}
