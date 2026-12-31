// Must match FIRVulkanParams in FIRConvolutionAddOverlapVulkan.cxx: 40 bytes.
layout(push_constant, std430) uniform Params { int L; int M; int N; int noBlocks; int inLen; int padLen; float gain; int tailOffset; float prevGain; int prevSplit; } p;
layout(local_size_x = 256) in;

vec2 firComplexMultiply(vec2 x, vec2 h)
{
	return vec2((x.x * h.x) - (x.y * h.y), (x.x * h.y) + (x.y * h.x));
}
