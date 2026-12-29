 //-------------------------------------------------------------------------------------------
// FIRConvolutionAddOverlapMetal.mm: FIR filtering by FFT overlap-add on the GPU, with
// Apple's MPSGraph doing the transforms and the kernels of FIRConvolutionAddOverlapMetal.metal
// the rest, like FIRConvolutionAddOverlapCUDA.cu does with cuFFT. macOS only: the whole
// file is inside OMEGA_MACOSX, and it is compiled with ARC (it holds Metal and MPSGraph
// objects as C++ struct members).
//
// One shared context: the embedded library, the four pipelines and an MPSGraphDevice, made
// once, and the device and command queue of OmegaMetalCommon.h, which the other Metal code
// of the engine uses too. One queue for everything matters: Metal runs the command buffers
// in the order they were committed and keeps each kernel's reads after the writes before
// it, which is what lets a filter use the output of another without waiting. No untracked buffers, fences or events.
//
// The FFTs are MPSGraph executables, one per length, direction and batch size, made on
// first use and kept per filter like the cuFFT plan sets: at most 8 batch sizes, and when
// full the filter's last run is waited for and the newest set dropped. The filter spectrum
// H is computed on the CPU in double with FFTvDSP<tfloat64>, times 0.5 / N (0.5 for vDSP's
// factor 2, 1 / N for the unscaled inverse), and cast to float; the gain (2 for the octave
// upscale, 1 for plain) is applied by kFIROverlapAdd, so one filter does both modes.
//
// The calls return before the GPU has finished. Each run keeps its command buffer and a
// shared_ptr to the run that made its input; CopyToHost waits for the last one and then
// checks that every run in the chain completed.
 //-------------------------------------------------------------------------------------------

#if defined(OMEGA_MACOSX)

#import <Metal/Metal.h>
#import <MetalPerformanceShaders/MetalPerformanceShaders.h>
#import <MetalPerformanceShadersGraph/MetalPerformanceShadersGraph.h>

#include <dispatch/dispatch.h>

#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <vector>

#include "engine/inc/FFTvDSP.h"
#include "engine/inc/FIRConvolutionAddOverlapMetal.h"
#include "engine/inc/OmegaMetalCommon.h"

 //-------------------------------------------------------------------------------------------
// The embedded library, from FIRConvolutionAddOverlapMetalLib.cxx (EmbedMetalLib.cmake).
 //-------------------------------------------------------------------------------------------

extern const unsigned char g_firConvMetalLib[];
extern const unsigned long g_firConvMetalLibSize;

 //-------------------------------------------------------------------------------------------
// Must match FIRMetalParams in FIRConvolutionAddOverlapMetal.metal byte for byte.
 //-------------------------------------------------------------------------------------------

struct FIRMetalParams
{
	int L;
	int M;
	int N;
	int noBlocks;
	int inLen;
	int padLen;
	float gain;
};

static_assert(sizeof(FIRMetalParams) == 28, "FIRMetalParams must match FIRConvolutionAddOverlapMetal.metal");

 //-------------------------------------------------------------------------------------------
// The shared context, made once by std::call_once. The statics are never released: they
// live as long as the process.
 //-------------------------------------------------------------------------------------------

static id<MTLDevice> g_firMetalDevice = nil;
static id<MTLCommandQueue> g_firMetalQueue = nil;
static id<MTLLibrary> g_firMetalLibrary = nil;
static id<MTLComputePipelineState> g_firMetalPack = nil;
static id<MTLComputePipelineState> g_firMetalMultiply = nil;
static id<MTLComputePipelineState> g_firMetalExpand = nil;
static id<MTLComputePipelineState> g_firMetalOverlap = nil;
static MPSGraphDevice *g_firMetalGraphDevice = nil;
static std::once_flag g_firMetalOnce;

static id<MTLComputePipelineState> firMetalPipeline(const char *name, NSError **error)
{
	id<MTLFunction> function = [g_firMetalLibrary newFunctionWithName:[NSString stringWithUTF8String:name]];
	if(function == nil)
	{
		return nil;
	}
	return [g_firMetalDevice newComputePipelineStateWithFunction:function error:error];
}

static void firMetalBuildContext()
{
	NSError *error = nil;
	g_firMetalDevice = omega::engine::omegaMetalDevice();
	g_firMetalQueue = omega::engine::omegaMetalQueue();
	if(g_firMetalDevice == nil || g_firMetalQueue == nil)
	{
		fprintf(stderr, "FIRConvAddOverlapMetal: no Metal device or command queue\n");
		return;
	}
	dispatch_data_t data = dispatch_data_create(g_firConvMetalLib, g_firConvMetalLibSize, nil, DISPATCH_DATA_DESTRUCTOR_DEFAULT);
	g_firMetalLibrary = [g_firMetalDevice newLibraryWithData:data error:&error];
	if(g_firMetalLibrary == nil)
	{
		fprintf(stderr, "FIRConvAddOverlapMetal: library load failed (%s)\n",
			(error != nil) ? [[error localizedDescription] UTF8String] : "unknown");
		return;
	}
	g_firMetalPack = firMetalPipeline("kFIRPackInput", &error);
	g_firMetalMultiply = firMetalPipeline("kFIRMultiply", &error);
	g_firMetalExpand = firMetalPipeline("kFIRExpandAndMultiply", &error);
	g_firMetalOverlap = firMetalPipeline("kFIROverlapAdd", &error);
	if(g_firMetalPack == nil || g_firMetalMultiply == nil || g_firMetalExpand == nil || g_firMetalOverlap == nil)
	{
		fprintf(stderr, "FIRConvAddOverlapMetal: pipeline creation failed (%s)\n",
			(error != nil) ? [[error localizedDescription] UTF8String] : "unknown");
		return;
	}
	g_firMetalGraphDevice = [MPSGraphDevice deviceWithMTLDevice:g_firMetalDevice];
	if(g_firMetalGraphDevice == nil)
	{
		fprintf(stderr, "FIRConvAddOverlapMetal: no MPSGraph device\n");
		return;
	}
}

bool FIRConvAddOverlapMetal_IsAvailable()
{
	std::call_once(g_firMetalOnce, firMetalBuildContext);
	return (g_firMetalDevice != nil) && (g_firMetalQueue != nil) && (g_firMetalLibrary != nil)
		&& (g_firMetalPack != nil) && (g_firMetalMultiply != nil) && (g_firMetalExpand != nil)
		&& (g_firMetalOverlap != nil) && (g_firMetalGraphDevice != nil);
}

 //-------------------------------------------------------------------------------------------
// The FFTs: one compiled MPSGraphExecutable per length, direction and batch size. The
// default scaling mode, none: the filter spectrum carries the 1 / N and the octave gain
// carries the 2, both folded into H and the overlap-add gain.
 //-------------------------------------------------------------------------------------------

static MPSGraphExecutable *firMetalMakeFFT(MPSGraphDevice *device, int n, int batch, bool inverse)
{
	@autoreleasepool
	{
		MPSGraph *g = [MPSGraph new];
		g.options = MPSGraphOptionsNone;
		MPSGraphFFTDescriptor *f = [MPSGraphFFTDescriptor descriptor];	// no scaling
		f.inverse = inverse;
		NSArray *shape = inverse ? @[@(batch), @(n / 2 + 1)] : @[@(batch), @(n)];
		MPSDataType type = inverse ? MPSDataTypeComplexFloat32 : MPSDataTypeFloat32;
		MPSGraphTensor *x = [g placeholderWithShape:shape dataType:type name:nil];
		MPSGraphTensor *y = inverse ? [g HermiteanToRealFFTWithTensor:x axes:@[@1] descriptor:f name:nil]
		                            : [g realToHermiteanFFTWithTensor:x axes:@[@1] descriptor:f name:nil];
		return [g compileWithDevice:device
		                      feeds:@{x : [[MPSGraphShapedType alloc] initWithShape:shape dataType:type]}
		              targetTensors:@[y] targetOperations:nil compilationDescriptor:nil];
	}
}

 //-------------------------------------------------------------------------------------------
// The runs and the handles. A run record keeps the command buffer it committed and the
// record of the run that made its input, so CopyToHost can check the whole chain. The
// buffer handle belongs to the filter that returned it and knows its producer, so a
// filter's own output can be refused as its input.
 //-------------------------------------------------------------------------------------------

struct s_FIRMetalRun
{
	id<MTLCommandBuffer> commandBuffer;
	std::shared_ptr<const s_FIRMetalRun> inputRun;

	s_FIRMetalRun(id<MTLCommandBuffer> cb, std::shared_ptr<const s_FIRMetalRun> in)
		: commandBuffer(cb), inputRun(in) {}
};

struct s_FIRConvMetalBuffer
{
	id<MTLBuffer> output;
	size_t noOutSamples;
	id<MTLCommandBuffer> rootCommandBuffer;
	std::shared_ptr<const s_FIRMetalRun> run;
	FIRConvAddOverlapMetal_Data *owner;

	s_FIRConvMetalBuffer(id<MTLBuffer> o, size_t n, id<MTLCommandBuffer> c,
		std::shared_ptr<const s_FIRMetalRun> r, FIRConvAddOverlapMetal_Data *w)
		: output(o), noOutSamples(n), rootCommandBuffer(c), run(r), owner(w) {}
};

 //-------------------------------------------------------------------------------------------
// One filter: its buffers, its carry index, the last command buffer it committed, and the
// FFT executables per batch size, at most 8 of them.
 //-------------------------------------------------------------------------------------------

struct s_FIRMetalPlanSet
{
	int batch;
	bool hasHalf;
	MPSGraphExecutable *r2c;	// N: packed [batch, N] to X [batch, N / 2 + 1]
	MPSGraphExecutable *r2cHalf;	// N / 2: packed [batch, N / 2] to Xh [batch, N / 4 + 1]
	MPSGraphExecutable *c2r;	// N: X [batch, N / 2 + 1] to y [batch, N]

	s_FIRMetalPlanSet() : batch(0), hasHalf(false), r2c(nil), r2cHalf(nil), c2r(nil) {}
};

struct s_FIRMetalFilter
{
	int maxBatch;
	id<MTLBuffer> H;	// N + 2 floats: the filter spectrum, interleaved complex bins
	id<MTLBuffer> in;	// maxBatch * L floats, shared: host input is copied here
	id<MTLBuffer> out;	// maxBatch * L floats, shared: the output of one run
	id<MTLBuffer> olap[2];	// M - 1 floats each, shared: the carried tail, ping-ponged
	id<MTLBuffer> packed;	// maxBatch * N floats, private: the zero padded input
	id<MTLBuffer> Xh;	// maxBatch * (N / 2 + 2) floats, private: N / 2 bins of the octave
	id<MTLBuffer> X;	// maxBatch * (N + 2) floats, private: the N point spectrum
	id<MTLBuffer> y;	// maxBatch * N floats, private: the inverse transforms
	int olapIdx;
	id<MTLCommandBuffer> lastRun;
	// What the last run returned. It keeps command buffers alive, so it goes with the next run.
	std::unique_ptr<s_FIRConvMetalBuffer> handle;
	s_FIRMetalPlanSet plans[8];
	int planCount;

	s_FIRMetalFilter() : maxBatch(0), olapIdx(0), lastRun(nil), planCount(0)
	{
		H = nil;
		in = nil;
		out = nil;
		packed = nil;
		Xh = nil;
		X = nil;
		y = nil;
		olap[0] = nil;
		olap[1] = nil;
	}
};

 //-------------------------------------------------------------------------------------------
// The FFT executables of one batch size, made on first use. Like the cuFFT plan sets: at
// most 8, and when full the filter's last run is waited for (the executables may still be
// in use by it) and the most recently added set is given up.
 //-------------------------------------------------------------------------------------------

static s_FIRMetalPlanSet *firMetalPlanSet(FIRConvAddOverlapMetal_Data *data, int batch, bool needHalf)
{
	s_FIRMetalFilter *filter = static_cast<s_FIRMetalFilter *>(data->impl);
	if(batch < 1 || batch > filter->maxBatch)
	{
		return NULL;
	}

	s_FIRMetalPlanSet *set = NULL;
	for(int i = 0; i < filter->planCount; i++)
	{
		if(filter->plans[i].batch == batch)
		{
			set = &filter->plans[i];
		}
	}

	if(set == NULL)
	{
		@autoreleasepool
		{
			bool added = false;
			if(filter->planCount >= 8)
			{
				// Full: give up the most recently added set. Its executables may still be
				// in use by the filter's last run, so wait for that first.
				if(filter->lastRun != nil)
				{
					[filter->lastRun waitUntilCompleted];
				}
				set = &filter->plans[filter->planCount - 1];
			}
			else
			{
				set = &filter->plans[filter->planCount];
				filter->planCount++;
				added = true;
			}
			set->batch = 0;
			set->hasHalf = false;
			set->r2c = nil;
			set->r2cHalf = nil;
			set->c2r = nil;

			set->r2c = firMetalMakeFFT(g_firMetalGraphDevice, data->N, batch, false);
			if(set->r2c == nil)
			{
				fprintf(stderr, "FIRConvAddOverlapMetal: r2c plan N=%d batch=%d failed\n", data->N, batch);
				if(added)
				{
					filter->planCount--;
				}
				return NULL;
			}
			set->c2r = firMetalMakeFFT(g_firMetalGraphDevice, data->N, batch, true);
			if(set->c2r == nil)
			{
				fprintf(stderr, "FIRConvAddOverlapMetal: c2r plan N=%d batch=%d failed\n", data->N, batch);
				set->r2c = nil;
				if(added)
				{
					filter->planCount--;
				}
				return NULL;
			}
			set->batch = batch;
		}
	}

	if(needHalf && !set->hasHalf)
	{
		@autoreleasepool
		{
			set->r2cHalf = firMetalMakeFFT(g_firMetalGraphDevice, data->N / 2, batch, false);
			if(set->r2cHalf == nil)
			{
				fprintf(stderr, "FIRConvAddOverlapMetal: r2c plan N=%d batch=%d failed\n", data->N / 2, batch);
				return NULL;
			}
			set->hasHalf = true;
		}
	}
	return set;
}

 //-------------------------------------------------------------------------------------------
// The threadgroup width: 256 threads, or the pipeline's maximum if it is smaller.
 //-------------------------------------------------------------------------------------------

static NSUInteger firMetalThreadgroup(id<MTLComputePipelineState> pso)
{
	const NSUInteger width = pso.maxTotalThreadsPerThreadgroup;
	return (width > 256) ? 256 : width;
}

 //-------------------------------------------------------------------------------------------
// The batch: pack, forward transform (half length for the octave upscale), multiply by the
// filter, inverse transform, overlap-add. One MPSCommandBuffer holds it all, in issue
// order. Returns the output handle, or NULL after saying why on stderr. Exactly one of
// hostIn and deviceIn is given; deviceIn is another filter's output, read in place, which
// is why one queue for everything matters.
 //-------------------------------------------------------------------------------------------

static const FIRConvMetalBuffer *firMetalRun(const float *hostIn, const FIRConvMetalBuffer *deviceIn,
	int noBlocks, bool isOctave, FIRConvAddOverlapMetal_Data *data)
{
	if(data == NULL)
	{
		return NULL;
	}
	s_FIRMetalFilter *filter = static_cast<s_FIRMetalFilter *>(data->impl);

	if((hostIn == NULL) == (deviceIn == NULL))
	{
		fprintf(stderr, "FIRConvAddOverlapMetal: input must be host or device, not both or neither\n");
		return NULL;
	}
	if(noBlocks < 1 || noBlocks > filter->maxBatch)
	{
		fprintf(stderr, "FIRConvAddOverlapMetal: noBlocks %d outside 1..%d\n", noBlocks, filter->maxBatch);
		return NULL;
	}

	const int inLen = (isOctave) ? (data->L >> 1) : data->L;
	const int padLen = (isOctave) ? (data->N >> 1) : data->N;

	if(deviceIn != NULL)
	{
		if(deviceIn->noOutSamples < static_cast<size_t>(noBlocks) * inLen)
		{
			fprintf(stderr, "FIRConvAddOverlapMetal: input handle holds %d samples, %d needed\n",
				static_cast<int>(deviceIn->noOutSamples), noBlocks * inLen);
			return NULL;
		}
		if(deviceIn->owner == data)
		{
			fprintf(stderr, "FIRConvAddOverlapMetal: a filter's own output as its input\n");
			return NULL;
		}
	}

	s_FIRMetalPlanSet *plans = firMetalPlanSet(data, noBlocks, isOctave);
	if(plans == NULL)
	{
		return NULL;
	}

	@autoreleasepool
	{
		@try
		{
			FIRMetalParams p;
			p.L = data->L;
			p.M = data->M;
			p.N = data->N;
			p.noBlocks = noBlocks;
			p.inLen = inLen;
			p.padLen = padLen;
			p.gain = (isOctave) ? 2.0f : 1.0f;

			MPSCommandBuffer *cb = [MPSCommandBuffer commandBufferFromCommandQueue:g_firMetalQueue];
			if(cb == nil)
			{
				fprintf(stderr, "FIRConvAddOverlapMetal: command buffer failed N=%d batch=%d\n", data->N, noBlocks);
				return NULL;
			}

			// Host input: the GPU may still be reading the in buffer of the previous run.
			if(hostIn != NULL)
			{
				if(filter->lastRun != nil)
				{
					[filter->lastRun waitUntilCompleted];
				}
				memcpy(filter->in.contents, hostIn, static_cast<size_t>(noBlocks) * inLen * sizeof(float));
			}

			MTLComputePassDescriptor *passDescriptor = [MTLComputePassDescriptor computePassDescriptor];
			id<MTLBuffer> source = (hostIn != NULL) ? filter->in : deviceIn->output;

			// Pack the input blocks, zero padded to padLen samples each.
			{
				id<MTLComputeCommandEncoder> encoder = [cb computeCommandEncoderWithDescriptor:passDescriptor];
				[encoder setComputePipelineState:g_firMetalPack];
				[encoder setBuffer:source offset:0 atIndex:0];
				[encoder setBuffer:filter->packed offset:0 atIndex:1];
				[encoder setBytes:&p length:sizeof(p) atIndex:2];
				[encoder dispatchThreads:MTLSizeMake(padLen, noBlocks, 1)
					threadsPerThreadgroup:MTLSizeMake(firMetalThreadgroup(g_firMetalPack), 1, 1)];
				[encoder endEncoding];
			}

			// The forward transform: into Xh for the octave upscale, into X for plain.
			MPSGraphTensorData *fftIn = [[MPSGraphTensorData alloc] initWithMTLBuffer:filter->packed
			                                                                    shape:@[@(noBlocks), @(padLen)]
			                                                                 dataType:MPSDataTypeFloat32];
			if(isOctave)
			{
				MPSGraphTensorData *fftOut = [[MPSGraphTensorData alloc] initWithMTLBuffer:filter->Xh
			                                                                        shape:@[@(noBlocks), @((data->N >> 2) + 1)]
			                                                                     dataType:MPSDataTypeComplexFloat32];
				[plans->r2cHalf encodeToCommandBuffer:cb inputsArray:@[fftIn] resultsArray:@[fftOut] executionDescriptor:nil];
			}
			else
			{
				MPSGraphTensorData *fftOut = [[MPSGraphTensorData alloc] initWithMTLBuffer:filter->X
			                                                                        shape:@[@(noBlocks), @(data->Nout)]
			                                                                     dataType:MPSDataTypeComplexFloat32];
				[plans->r2c encodeToCommandBuffer:cb inputsArray:@[fftIn] resultsArray:@[fftOut] executionDescriptor:nil];
			}

			// The multiplication by the filter spectrum, fused with the expansion for the
			// octave upscale.
			{
				id<MTLComputeCommandEncoder> encoder = [cb computeCommandEncoderWithDescriptor:passDescriptor];
				if(isOctave)
				{
					[encoder setComputePipelineState:g_firMetalExpand];
					[encoder setBuffer:filter->Xh offset:0 atIndex:0];
					[encoder setBuffer:filter->H offset:0 atIndex:1];
					[encoder setBuffer:filter->X offset:0 atIndex:2];
					[encoder setBytes:&p length:sizeof(p) atIndex:3];
				}
				else
				{
					[encoder setComputePipelineState:g_firMetalMultiply];
					[encoder setBuffer:filter->H offset:0 atIndex:0];
					[encoder setBuffer:filter->X offset:0 atIndex:1];
					[encoder setBytes:&p length:sizeof(p) atIndex:2];
				}
				[encoder dispatchThreads:MTLSizeMake(data->Nout, noBlocks, 1)
					threadsPerThreadgroup:MTLSizeMake(firMetalThreadgroup((isOctave) ? g_firMetalExpand : g_firMetalMultiply), 1, 1)];
				[encoder endEncoding];
			}

			// The inverse transform.
			{
				MPSGraphTensorData *fftIn = [[MPSGraphTensorData alloc] initWithMTLBuffer:filter->X
			                                                                        shape:@[@(noBlocks), @(data->Nout)]
			                                                                     dataType:MPSDataTypeComplexFloat32];
				MPSGraphTensorData *fftOut = [[MPSGraphTensorData alloc] initWithMTLBuffer:filter->y
			                                                                        shape:@[@(noBlocks), @(data->N)]
			                                                                     dataType:MPSDataTypeFloat32];
				[plans->c2r encodeToCommandBuffer:cb inputsArray:@[fftIn] resultsArray:@[fftOut] executionDescriptor:nil];
			}

			// The overlap-add, with the gain that folds the unscaled inverse and the octave
			// upscale into one multiply per sample.
			{
				id<MTLComputeCommandEncoder> encoder = [cb computeCommandEncoderWithDescriptor:passDescriptor];
				[encoder setComputePipelineState:g_firMetalOverlap];
				[encoder setBuffer:filter->y offset:0 atIndex:0];
				[encoder setBuffer:filter->olap[filter->olapIdx] offset:0 atIndex:1];
				[encoder setBuffer:filter->olap[filter->olapIdx ^ 1] offset:0 atIndex:2];
				[encoder setBuffer:filter->out offset:0 atIndex:3];
				[encoder setBytes:&p length:sizeof(p) atIndex:4];
				[encoder dispatchThreads:MTLSizeMake(data->L, noBlocks + 1, 1)
					threadsPerThreadgroup:MTLSizeMake(firMetalThreadgroup(g_firMetalOverlap), 1, 1)];
				[encoder endEncoding];
			}
			filter->olapIdx ^= 1;

			// Take the root command buffer just before the commit, and keep it. Commit, and
			// do NOT wait: the caller decides when to wait, with CopyToHost.
			id<MTLCommandBuffer> root = cb.rootCommandBuffer;
			[cb commit];
			filter->lastRun = root;

			std::shared_ptr<const s_FIRMetalRun> input;
			if(deviceIn != NULL)
			{
				input = deviceIn->run;
			}
			std::shared_ptr<s_FIRMetalRun> run = std::make_shared<s_FIRMetalRun>(root, input);
			filter->handle.reset(new s_FIRConvMetalBuffer(filter->out, static_cast<size_t>(noBlocks) * data->L, root, run, data));
			return filter->handle.get();
		}
		@catch (NSException *e)
		{
			fprintf(stderr, "FIRConvAddOverlapMetal: run failed N=%d batch=%d (%s)\n",
				data->N, noBlocks, [[e reason] UTF8String]);
			return NULL;
		}
	}
}

 //-------------------------------------------------------------------------------------------

void FIRConvAddOverlapMetal_Free(FIRConvAddOverlapMetal_Data *data)
{
	if(data != NULL)
	{
		@autoreleasepool
		{
			s_FIRMetalFilter *filter = static_cast<s_FIRMetalFilter *>(data->impl);
			if(filter != NULL)
			{
				// Wait for the filter's last run: it may still be reading its buffers.
				if(filter->lastRun != nil)
				{
					[filter->lastRun waitUntilCompleted];
				}
				delete filter;
			}
			delete data;
		}
	}
}

 //-------------------------------------------------------------------------------------------

FIRConvAddOverlapMetal_Data *FIRConvAddOverlapMetal_InitBatch(const double *firCoeff, int firSize, int outputSize, int maxBatch)
{
	if(firCoeff == NULL)
	{
		fprintf(stderr, "FIRConvAddOverlapMetal: firCoeff is NULL\n");
		return NULL;
	}
	if(firSize < 2)
	{
		fprintf(stderr, "FIRConvAddOverlapMetal: firSize %d < 2\n", firSize);
		return NULL;
	}
	if(outputSize < 2 || (outputSize & 1))
	{
		fprintf(stderr, "FIRConvAddOverlapMetal: outputSize %d must be at least 2 and even\n", outputSize);
		return NULL;
	}
	if(maxBatch < 1)
	{
		fprintf(stderr, "FIRConvAddOverlapMetal: maxBatch %d < 1\n", maxBatch);
		return NULL;
	}
	if(firSize > outputSize + 1)
	{
		fprintf(stderr, "FIRConvAddOverlapMetal: firSize %d > outputSize + 1 (%d)\n", firSize, outputSize + 1);
		return NULL;
	}
	const int N = outputSize + firSize - 1;
	if(N & 0x3)
	{
		fprintf(stderr, "FIRConvAddOverlapMetal: N = L + M - 1 = %d is not a multiple of 4\n", N);
		return NULL;
	}
	if(!FIRConvAddOverlapMetal_IsAvailable())
	{
		fprintf(stderr, "FIRConvAddOverlapMetal: no Apple GPU that can run the kernels\n");
		return NULL;
	}
	omega::engine::FFTvDSP<tfloat64> spectrum;
	if(!spectrum.init(N))
	{
		fprintf(stderr, "FIRConvAddOverlapMetal: N = %d has no vDSP transform\n", N);
		return NULL;
	}

	FIRConvAddOverlapMetal_Data *data = new FIRConvAddOverlapMetal_Data();
	s_FIRMetalFilter *filter = new s_FIRMetalFilter();
	data->impl = filter;
	data->M = firSize;
	data->L = outputSize;
	data->N = N;
	data->Nout = (N / 2) + 1;
	data->maxBatch = maxBatch;
	filter->maxBatch = maxBatch;

	bool ok = false;
	@autoreleasepool
	{
		@try
		{
			// The filter spectrum, on the CPU in double: H = DFT(h) / N. vDSP's forward
			// transform gives 2 * DFT, so multiply by 0.5 / N, then cast to float.
			std::vector<double> padded(static_cast<size_t>(N), 0.0);
			memcpy(padded.data(), firCoeff, static_cast<size_t>(firSize) * sizeof(double));
			std::vector<double> spec(static_cast<size_t>(N) + 2);
			spectrum.forward(padded.data(), spec.data());
			const double scale = 0.5 / static_cast<double>(N);

			// The buffers, in floats.
			id<MTLDevice> device = g_firMetalDevice;
			filter->H = [device newBufferWithLength:static_cast<size_t>(data->Nout) * 2 * sizeof(float)
	                                        options:MTLResourceStorageModeShared];
			filter->in = [device newBufferWithLength:static_cast<size_t>(maxBatch) * outputSize * sizeof(float)
	                                        options:MTLResourceStorageModeShared];
			filter->out = [device newBufferWithLength:static_cast<size_t>(maxBatch) * outputSize * sizeof(float)
	                                        options:MTLResourceStorageModeShared];
			filter->olap[0] = [device newBufferWithLength:static_cast<size_t>(firSize - 1) * sizeof(float)
	                                             options:MTLResourceStorageModeShared];
			filter->olap[1] = [device newBufferWithLength:static_cast<size_t>(firSize - 1) * sizeof(float)
	                                             options:MTLResourceStorageModeShared];
			filter->packed = [device newBufferWithLength:static_cast<size_t>(maxBatch) * N * sizeof(float)
	                                            options:MTLResourceStorageModePrivate];
			filter->Xh = [device newBufferWithLength:static_cast<size_t>(maxBatch) * ((N / 2) + 2) * sizeof(float)
	                                            options:MTLResourceStorageModePrivate];
			filter->X = [device newBufferWithLength:static_cast<size_t>(maxBatch) * (N + 2) * sizeof(float)
	                                        options:MTLResourceStorageModePrivate];
			filter->y = [device newBufferWithLength:static_cast<size_t>(maxBatch) * N * sizeof(float)
	                                        options:MTLResourceStorageModePrivate];
			if(filter->H == nil || filter->in == nil || filter->out == nil
				|| filter->olap[0] == nil || filter->olap[1] == nil
				|| filter->packed == nil || filter->Xh == nil || filter->X == nil || filter->y == nil)
			{
				fprintf(stderr, "FIRConvAddOverlapMetal: buffer allocation failed N=%d batch=%d\n", N, maxBatch);
			}
			else
			{
				float *h = static_cast<float *>(filter->H.contents);
				for(int i = 0; i < data->Nout * 2; i++)
				{
					h[i] = static_cast<float>(spec[static_cast<size_t>(i)] * scale);
				}
				memset(filter->olap[0].contents, 0, static_cast<size_t>(firSize - 1) * sizeof(float));
				memset(filter->olap[1].contents, 0, static_cast<size_t>(firSize - 1) * sizeof(float));

				// The warm-up: one octave upscale of maxBatch blocks of zeros, waited for, so
				// the first real run does not pay for compiling Apple's shaders. Zeros leave
				// the carry at zero. Other batch sizes, and plain mode, still compile on
				// their first use.
				std::vector<float> zeros(static_cast<size_t>(maxBatch) * (outputSize / 2), 0.0f);
				const FIRConvMetalBuffer *warm = firMetalRun(zeros.data(), NULL, maxBatch, true, data);
				if(warm != NULL)
				{
					[warm->rootCommandBuffer waitUntilCompleted];
				}
				if(warm == NULL || warm->rootCommandBuffer.status != MTLCommandBufferStatusCompleted)
				{
					fprintf(stderr, "FIRConvAddOverlapMetal: warm-up run failed N=%d batch=%d\n", N, maxBatch);
				}
				else
				{
					ok = true;
				}
			}
		}
		@catch (NSException *e)
		{
			fprintf(stderr, "FIRConvAddOverlapMetal: init failed (%s)\n", [[e reason] UTF8String]);
		}
	}

	if(!ok)
	{
		// The warm-up run may have been committed and failed on the GPU: wait for it
		// before the buffers go.
		if(filter->lastRun != nil)
		{
			[filter->lastRun waitUntilCompleted];
		}
		delete filter;
		delete data;
		return NULL;
	}
	return data;
}

 //-------------------------------------------------------------------------------------------

FIRConvAddOverlapMetal_Data *FIRConvAddOverlapMetal_Init(const double *firCoeff, int firSize, int outputSize)
{
	return FIRConvAddOverlapMetal_InitBatch(firCoeff, firSize, outputSize, 1);
}

 //-------------------------------------------------------------------------------------------

int FIRConvAddOverlapMetal_MaxBatch(const FIRConvAddOverlapMetal_Data *data)
{
	return (data != NULL) ? data->maxBatch : 0;
}

 //-------------------------------------------------------------------------------------------

size_t FIRConvAddOverlapMetal_BytesPerBlock(int firSize, int outputSize)
{
	// Our own buffers per block: in and out L each, the carry M - 1, packed N, Xh N / 2,
	// X and y N: 2 L + 3.5 N floats. Apple's FFT needs about as much again, or twice as
	// much: the x3.
	const size_t L = (outputSize > 0) ? static_cast<size_t>(outputSize) : 0;
	const size_t N = (L > 0) ? (static_cast<size_t>(firSize) + L - 1) : 0;
	return static_cast<size_t>(3.0 * 4.0 * (2.0 * static_cast<double>(L) + 3.5 * static_cast<double>(N)));
}

 //-------------------------------------------------------------------------------------------

int FIRConvAddOverlapMetal_BatchForBudget(const int *firSizes, const int *outputSizes, int noFilters, int wanted, size_t budgetBytes)
{
	size_t perBlock = 0;

	if(wanted < 1 || firSizes == NULL || outputSizes == NULL || noFilters < 1)
	{
		return 1;
	}
	for(int i = 0; i < noFilters; i++)
	{
		perBlock += FIRConvAddOverlapMetal_BytesPerBlock(firSizes[i], outputSizes[i]);
	}
	if(perBlock == 0)
	{
		return 1;
	}
	size_t batch = budgetBytes / perBlock;
	if(batch < 1)
	{
		batch = 1;
	}
	if(batch >= static_cast<size_t>(wanted))
	{
		return wanted;
	}
	// The same number of runs with the blocks spread evenly over them.
	const int runs = (wanted + static_cast<int>(batch) - 1) / static_cast<int>(batch);
	return (wanted + runs - 1) / runs;
}

 //-------------------------------------------------------------------------------------------
// The host to host functions: a run followed by CopyToHost.
 //-------------------------------------------------------------------------------------------

bool FIRConvAddOverlapMetal_Process(const float *in, float *out, FIRConvAddOverlapMetal_Data *data)
{
	if(out == NULL)
	{
		return false;
	}
	const FIRConvMetalBuffer *buffer = firMetalRun(in, NULL, 1, false, data);
	if(buffer == NULL)
	{
		return false;
	}
	const bool ok = FIRConvAddOverlapMetal_CopyToHost(buffer, out, static_cast<size_t>(data->L));
	return ok;
}

 //-------------------------------------------------------------------------------------------

bool FIRConvAddOverlapMetal_OctaveUpscale_Process(const float *in, float *out, FIRConvAddOverlapMetal_Data *data)
{
	if(out == NULL)
	{
		return false;
	}
	const FIRConvMetalBuffer *buffer = firMetalRun(in, NULL, 1, true, data);
	if(buffer == NULL)
	{
		return false;
	}
	const bool ok = FIRConvAddOverlapMetal_CopyToHost(buffer, out, static_cast<size_t>(data->L));
	return ok;
}

 //-------------------------------------------------------------------------------------------

bool FIRConvAddOverlapMetal_OctaveUpscale_ProcessBatch(const float *in, float *out, int noBlocks, FIRConvAddOverlapMetal_Data *data)
{
	if(out == NULL)
	{
		return false;
	}
	const FIRConvMetalBuffer *buffer = firMetalRun(in, NULL, noBlocks, true, data);
	if(buffer == NULL)
	{
		return false;
	}
	const bool ok = FIRConvAddOverlapMetal_CopyToHost(buffer, out, static_cast<size_t>(noBlocks) * data->L);
	return ok;
}

 //-------------------------------------------------------------------------------------------

const FIRConvMetalBuffer *FIRConvAddOverlapMetal_OctaveUpscale_Process_HostToDevice(const float *in, FIRConvAddOverlapMetal_Data *data)
{
	return firMetalRun(in, NULL, 1, true, data);
}

 //-------------------------------------------------------------------------------------------

const FIRConvMetalBuffer *FIRConvAddOverlapMetal_OctaveUpscale_ProcessBatch_HostToDevice(const float *in, int noBlocks, FIRConvAddOverlapMetal_Data *data)
{
	return firMetalRun(in, NULL, noBlocks, true, data);
}

 //-------------------------------------------------------------------------------------------

const FIRConvMetalBuffer *FIRConvAddOverlapMetal_OctaveUpscale_Process_Device(const FIRConvMetalBuffer *in, FIRConvAddOverlapMetal_Data *data)
{
	return firMetalRun(NULL, in, 1, true, data);
}

 //-------------------------------------------------------------------------------------------

const FIRConvMetalBuffer *FIRConvAddOverlapMetal_OctaveUpscale_ProcessBatch_Device(const FIRConvMetalBuffer *in, int noBlocks, FIRConvAddOverlapMetal_Data *data)
{
	return firMetalRun(NULL, in, noBlocks, true, data);
}

 //-------------------------------------------------------------------------------------------
// Waits for the last run of the chain, then checks that every run in it completed, then
// copies. False if the work failed, or the buffer holds fewer samples.
 //-------------------------------------------------------------------------------------------

bool FIRConvAddOverlapMetal_CopyToHost(const FIRConvMetalBuffer *buffer, float *out, size_t noSamples)
{
	if(buffer == NULL || out == NULL || noSamples > buffer->noOutSamples)
	{
		return false;
	}
	if(noSamples == 0)
	{
		return true;
	}
	@autoreleasepool
	{
		const s_FIRMetalRun *run = buffer->run.get();
		if(run == NULL || run->commandBuffer == nil)
		{
			return false;
		}
		[run->commandBuffer waitUntilCompleted];
		const s_FIRMetalRun *chain = run;
		while(chain != NULL)
		{
			if(chain->commandBuffer == nil || chain->commandBuffer.status != MTLCommandBufferStatusCompleted)
			{
				fprintf(stderr, "FIRConvAddOverlapMetal: a run in the chain did not complete\n");
				return false;
			}
			chain = chain->inputRun.get();
		}
		memcpy(out, buffer->output.contents, noSamples * sizeof(float));
	}
	return true;
}

 //-------------------------------------------------------------------------------------------
// For the other Metal code of the engine, see OmegaMetalCommon.h.
 //-------------------------------------------------------------------------------------------

bool omega::engine::omegaMetalFIROutput(const FIRConvMetalBuffer *handle, OmegaMetalFIROutput *output)
{
	if(handle == NULL || output == NULL || !handle->run)
	{
		return false;
	}
	output->buffer = handle->output;
	output->noSamples = handle->noOutSamples;
	output->run = handle->run;
	return true;
}

bool omega::engine::omegaMetalFIRCompleted(const std::shared_ptr<const void>& run)
{
	const s_FIRMetalRun *chain = static_cast<const s_FIRMetalRun *>(run.get());
	while(chain != NULL)
	{
		if(chain->commandBuffer == nil || chain->commandBuffer.status != MTLCommandBufferStatusCompleted)
		{
			return false;
		}
		chain = chain->inputRun.get();
	}
	return true;
}

 //-------------------------------------------------------------------------------------------

#endif
 //-------------------------------------------------------------------------------------------