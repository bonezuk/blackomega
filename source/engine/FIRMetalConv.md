# Task spec: FIR overlap-add on the GPU with Metal (macOS)

Read AGENTS.md and AGENTS.local.md first: their build, test, context and git rules apply
throughout, including the section "GPU and Metal" of AGENTS.local.md.
Branch: macos_fft_smdtrellis_1. Log: source/engine/FIRMetalConv_LOG.md (format at the end).
This task follows source/engine/FIRvDSPConv.md, which must be DONE before it starts.

## Goal

A Metal version of FIRConvolutionAddOverlapCUDA, for macOS only: FIR filtering by FFT
overlap-add on the GPU, plain and octave upscale, single blocks and batches.
- Apple's MPSGraph does the FFTs, where the CUDA version uses cuFFT.
- Our own kernels, in a .metal file, do the rest, one for each CUDA kernel. They are compiled
  while the project is built and embedded in the engine library.
- The C API is the CUDA API with FIRConvAddOverlapMetal_ in place of FIRConvAddOverlapCUDA_,
  except where this spec says otherwise.

Differences from CUDA, all agreed with Stuart:
- Metal has no double. Samples are float in and out. Filter coefficients stay double.
- "Device memory" is an opaque handle, not a pointer to samples. Calls return without waiting
  for the GPU; FIRConvAddOverlapMetal_CopyToHost waits and copies, like cudaMemcpy.
- It runs only on Apple GPUs. Elsewhere Init returns NULL, so a caller can use the CPU.
- firSize > outputSize + 1 is refused. The CUDA code accepts it and loses part of the overlap.
- PCMToDSD and PCMUpscale are not connected to it. That is a later task.

## How the session runs

One interactive opencode session does the whole task, overnight. Stuart looks in now and then,
but nobody is there to answer: do not ask questions, do not end the turn between steps.
- Do steps 0 to 5 in order. At the end of every step: build, run the gate, update the log,
  commit with the step's message, go straight on to the next step.
- After a compaction, or if the session is resumed: read the log's STATE section, run
  "git log --oneline -8" and "git status --short", and carry on from there.
- Work in small edits and build often. Fix the FIRST compiler error, then build again.

STOP the task only for one of these. Write the reason in STATE, then end the turn:
1. Step 0 fails.
2. The build, or a test that existed before this task, is still broken after 5 fixes that are
   really different from each other.
3. A new test still fails after 5 different fixes AND a later step needs what it tests.
If a new test fails after 5 different fixes and no later step needs it: leave the test in and
failing, describe it in the log, and carry on.

Never, to get a pass: loosen a limit, delete, skip or edit an existing test, or change what a
new test checks. Never work around a blocked git command. To undo your own uncommitted edits
to a file use "git restore <file>", one named file at a time.

## Do not modify

- Any file with CUDA in its name, any .cu file, and any test file that exists before this task.
- PCMToDSD.*, PCMToDSDTrellis.*, PCMUpscale.*, FIRConvolutionAddOverlap*.h/.cxx, FFTvDSP.*,
  FFTRadix2*, all SDMTrellis* files, the FFTW and CUDA parts of source/engine/CMakeLists.txt.
- opencode.json, AGENTS.md, AGENTS.local.md, the specs, the other logs.

## Existing code (use grep -n, then read line ranges)

- source/engine/inc/FIRConvolutionAddOverlapCUDA.h, src/FIRConvolutionAddOverlapCUDA.cu (566
  lines): the API and behaviour to copy. Keep its comments where they still apply.
- source/engine/test/FIRConvolutionAddOverlapCUDATest.cxx: the four tests to port.
- source/engine/inc/FFTvDSP.h: the double FFT for the filter spectrum. forward gives 2 * DFT.
- source/player/inc/CocoaInitializer.h, src/CocoaInitializer.mm: how this repository wraps
  Apple code: no Apple header or type in the .h, everything inside #if defined(OMEGA_MACOSX).
- source/engine/CMakeLists.txt starts with a byte order mark: edit it in place, never rewrite
  the whole file. src/FFTvDSP.mm shows how a .mm file is added for macOS only.
- source/test/CMakeLists.txt: TEST_OBJECTIVE_SOURCE holds the tests built only on macOS.

## New files

- source/engine/inc/FIRConvolutionAddOverlapMetal.h
- source/engine/src/FIRConvolutionAddOverlapMetal.mm
- source/engine/src/FIRConvolutionAddOverlapMetal.metal
- source/build/cmake/EmbedMetalLib.cmake
- source/engine/test/FIRConvolutionAddOverlapMetalTest.cxx

## The gate (every step)

Build everything in Release (the build command in AGENTS.local.md, without a target name), then:

A) the tests from before this task, arm64:

	./build/Omega/Release/OmegaUnitTests --gtest_filter='FFTWBuild*:FFTvDSP.*:FIRConvolutionAddOverlap*:PCMToDSD.*:PCMUpscale.*:-*speed_*:*Metal*' 2>&1 | grep -E 'FAILED|PASSED' | head -40

   Step 0 records how many pass; that number must not change.
B) from step 2 on, the new suite: --gtest_filter='FIRConvolutionAddOverlapMetal.*:-*speed_*'.
   Also check that it does not say SKIPPED: this machine has an Apple GPU.
C) B again with Metal's checks on. Any line with "Validation" and "error" or "failed" in it is
   a bug, even if the tests pass:

	MTL_DEBUG_LAYER=1 MTL_SHADER_VALIDATION=1 ./build/Omega/Release/OmegaUnitTests --gtest_filter='FIRConvolutionAddOverlapMetal.*:-*speed_*' 2>&1 | grep -iE 'FAILED|PASSED|SKIPPED|validation|error' | head -40

D) B on the Intel half, through Rosetta: arch -x86_64 before the program.

NEVER run two copies of OmegaUnitTests at the same time: they share a temporary folder.

THE LIMIT, wherever a Metal result is compared with the CPU or with another batch size:
      |a - b| <= 4e-6 * max(1, P), with P = the largest |expected| in that test.
Measured beforehand: 4e-7 to 1.2e-6 times the peak. An error far above the limit is a bug.
Identical (EXPECT_EQ) is right only where this spec says so: the same work with the same batch
size repeats bit for bit, but another batch size gives other last bits, because Apple's FFT
then works differently.

## Step 0 - Check the start

- "git branch --show-current" prints macos_fft_smdtrellis_1; "git status --short" prints nothing.
- FIRvDSPConv_LOG.md has DONE as the first line of STATE, and FFTvDSP.h exists.
- "xcrun -sdk macosx metal --version" prints a version. If it says the Metal Toolchain is
  missing: STOP. Never download it yourself.
- Build Release. Gate A passes without failures, except tests that the earlier logs already
  record as failing.
If any of this is not so: STOP. Create the log, with the number of tests that passed. No
commit; it goes in with step 1.

## Step 1 - The shaders and their build

FIRConvolutionAddOverlapMetal.metal. These kernels are tested; reformat them to the style of the
repository and give each a comment like that of its CUDA kernel, but keep the arithmetic:

```metal
#include <metal_stdlib>
using namespace metal;

// Must match FIRMetalParams in FIRConvolutionAddOverlapMetal.mm: 28 bytes.
struct FIRMetalParams { int L; int M; int N; int noBlocks; int inLen; int padLen; float gain; };

static inline float2 firComplexMultiply(float2 x, float2 h)
{
	return float2((x.x * h.x) - (x.y * h.y), (x.x * h.y) + (x.y * h.x));
}

// grid: padLen x noBlocks
kernel void kFIRPackInput(device const float *in [[buffer(0)]], device float *packed [[buffer(1)]],
	constant FIRMetalParams &p [[buffer(2)]], uint2 g [[thread_position_in_grid]])
{
	packed[((ulong)g.y * p.padLen) + g.x] = ((int)g.x < p.inLen) ? in[((ulong)g.y * p.inLen) + g.x] : 0.0f;
}

// grid: Nout x noBlocks
kernel void kFIRMultiply(device const float2 *H [[buffer(0)]], device float2 *X [[buffer(1)]],
	constant FIRMetalParams &p [[buffer(2)]], uint2 g [[thread_position_in_grid]])
{
	const ulong i = ((ulong)g.y * ((p.N >> 1) + 1)) + g.x;
	X[i] = firComplexMultiply(X[i], H[g.x]);
}

// grid: Nout x noBlocks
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

// grid: L x (noBlocks + 1); the extra row writes the tail for the next call. Needs M - 1 <= L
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
```

EmbedMetalLib.cmake, run with cmake -P, turns the library into a C++ source file:

```cmake
file(READ "${IN}" HEX HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," HEX "${HEX}")
file(WRITE "${OUT}" "alignas(16) extern const unsigned char ${NAME}[] = {${HEX}};\nextern const unsigned long ${NAME}Size = sizeof(${NAME});\n")
```

source/engine/CMakeLists.txt, only if (OMEGA_MACOSX), before the library target is created:
- find_program for xcrun, then execute_process "xcrun -sdk macosx metal --version". If it fails:
  message(FATAL_ERROR ...) that says to run "xcodebuild -downloadComponent MetalToolchain".
- add_custom_command, OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/FIRConvolutionAddOverlapMetalLib.cxx,
  three commands, VERBATIM:
  1. xcrun -sdk macosx metal -std=metal3.1 -mmacosx-version-min=${CMAKE_OSX_DEPLOYMENT_TARGET}
     -Wall -Werror -c <the .metal> -o <.air in the binary folder>
  2. xcrun -sdk macosx metallib <.air> -o <.metallib in the binary folder>
  3. ${CMAKE_COMMAND} -DIN=<.metallib> -DOUT=<the .cxx> -DNAME=g_firConvMetalLib -P EmbedMetalLib.cmake
  DEPENDS on the .metal file and on EmbedMetalLib.cmake.
- Append the generated .cxx to ENGINE_SOURCE.
MSL 3.1 is the version of macOS 14. Do not use a newer one: the app must run on macOS 14.4.

Check, and log: the build makes the .metallib; "nm build/Omega/Release/libengine.dylib | grep
firConvMetalLib" shows the symbols for both CPUs; a deliberate error in the .metal file stops
the build (put it back afterwards); touching the .metal file rebuilds it, and a second build
says "no work to do".
Gate: A.
Commit: "FIR Metal step 1: shaders, pre-built and embedded in the engine"

## Step 2 - The implementation

### Header

Entirely inside #if defined(OMEGA_MACOSX). No Apple types. ENGINE_EXPORT on every function.

```cpp
// Samples in GPU memory: the output of one filter, and the input of the next. Belongs to the
// filter that returned it. Valid until the next call on that filter, or until it is freed.
typedef struct s_FIRConvMetalBuffer FIRConvMetalBuffer;

typedef struct s_FIRConvAddOverlapMetal_Data
{
	int M;        // firSize
	int L;        // outputSize
	int N;        // L + M - 1, a multiple of 4
	int Nout;     // N / 2 + 1
	int maxBatch;
	void *impl;   // internal to the implementation
} FIRConvAddOverlapMetal_Data;

bool FIRConvAddOverlapMetal_IsAvailable();	// takes the place of initCUDAOmega
void FIRConvAddOverlapMetal_Free(FIRConvAddOverlapMetal_Data *data);
FIRConvAddOverlapMetal_Data *FIRConvAddOverlapMetal_Init(const double *firCoeff, int firSize, int outputSize);
FIRConvAddOverlapMetal_Data *FIRConvAddOverlapMetal_InitBatch(const double *firCoeff, int firSize, int outputSize, int maxBatch);
int FIRConvAddOverlapMetal_MaxBatch(const FIRConvAddOverlapMetal_Data *data);
size_t FIRConvAddOverlapMetal_BytesPerBlock(int firSize, int outputSize);
int FIRConvAddOverlapMetal_BatchForBudget(const int *firSizes, const int *outputSizes, int noFilters, int wanted, size_t budgetBytes);

// host to host
bool FIRConvAddOverlapMetal_Process(const float *in, float *out, FIRConvAddOverlapMetal_Data *data);
bool FIRConvAddOverlapMetal_OctaveUpscale_Process(const float *in, float *out, FIRConvAddOverlapMetal_Data *data);
bool FIRConvAddOverlapMetal_OctaveUpscale_ProcessBatch(const float *in, float *out, int noBlocks, FIRConvAddOverlapMetal_Data *data);

// These return before the GPU has finished; NULL on failure. In CUDA they are one function
// with an isInputHost argument.
const FIRConvMetalBuffer *FIRConvAddOverlapMetal_OctaveUpscale_Process_HostToDevice(const float *in, FIRConvAddOverlapMetal_Data *data);
const FIRConvMetalBuffer *FIRConvAddOverlapMetal_OctaveUpscale_ProcessBatch_HostToDevice(const float *in, int noBlocks, FIRConvAddOverlapMetal_Data *data);
const FIRConvMetalBuffer *FIRConvAddOverlapMetal_OctaveUpscale_Process_Device(const FIRConvMetalBuffer *in, FIRConvAddOverlapMetal_Data *data);
const FIRConvMetalBuffer *FIRConvAddOverlapMetal_OctaveUpscale_ProcessBatch_Device(const FIRConvMetalBuffer *in, int noBlocks, FIRConvAddOverlapMetal_Data *data);

// Waits for the GPU, then copies the first noSamples samples. false if the work, or the work
// of any filter before it in the chain, failed, or if the buffer holds fewer samples.
bool FIRConvAddOverlapMetal_CopyToHost(const FIRConvMetalBuffer *buffer, float *out, size_t noSamples);
```

### Build

Add src/FIRConvolutionAddOverlapMetal.mm to ENGINE_SOURCE for macOS. This file, and only this
one, is compiled with ARC: set_source_files_properties(... PROPERTIES COMPILE_OPTIONS
"-fobjc-arc"). With ARC, C++ structs may hold Objective-C objects as members: no retain, no
release. Frameworks: Foundation, Metal, MetalPerformanceShaders, MetalPerformanceShadersGraph;
find_library for the new ones next to the others in OmegaEnviroment.cmake; link PRIVATE.

### Design of the .mm

This design was built and tested outside the repository on this machine. Follow it.

One shared context, made once (std::call_once): MTLCreateSystemDefaultDevice, one
MTLCommandQueue, the library from the embedded bytes, the four pipelines, an MPSGraphDevice.
Available only if all of that worked and [device supportsFamily:MTLGPUFamilyApple7].
The library:

```objc
dispatch_data_t d = dispatch_data_create(g_firConvMetalLib, g_firConvMetalLibSize, nil, DISPATCH_DATA_DESTRUCTOR_DEFAULT);
id<MTLLibrary> lib = [device newLibraryWithData:d error:&error];
```

One queue for everything matters: Metal then runs the command buffers in the order they were
committed and keeps each kernel's reads after the writes before it. That is what lets a filter
use the output of another without waiting. Do not use untracked buffers, fences or events.

FFTs: one compiled MPSGraphExecutable per length, direction and batch size, made on first use,
kept per filter like the cuFFT plan sets: at most 8 batch sizes; when full, wait for the
filter's last run, then drop the newest set. There are three: r2c of N (plain only), r2c of
N / 2 (octave only), c2r of N.

```objc
static MPSGraphExecutable *makeFFT(MPSGraphDevice *device, int n, int batch, bool inverse)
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
```

To run one: [executable encodeToCommandBuffer:cb inputsArray:@[in] resultsArray:@[out]
executionDescriptor:nil], where in and out are MPSGraphTensorData made with
initWithMTLBuffer:shape:dataType:. Real data has shape [batch, n], spectra [batch, n / 2 + 1]
as MPSDataTypeComplexFloat32, which is interleaved like float2.

Buffers, in floats, B = maxBatch: H N + 2; in B * L; out B * L; olap[2] M - 1 each: all
MTLResourceStorageModeShared. packed B * N; Xh B * (N / 2 + 2); X B * (N + 2); y B * N: only the
GPU uses them, MTLResourceStorageModePrivate. Compute sizes as size_t. Check every buffer
for nil.

Filter spectrum: on the CPU in double, with FFTvDSP<tfloat64> of size N on the zero padded
coefficients, times 0.5 / N (0.5 for vDSP's factor 2, 1 / N for the unscaled inverse), then cast
to float. The gain (2 for the octave upscale, 1 for plain) is applied by kFIROverlapAdd, so one
filter can do both, as in CUDA.

InitBatch returns NULL for: firCoeff NULL, firSize < 2, outputSize < 2 or odd, maxBatch < 1,
firSize > outputSize + 1, N not a multiple of 4, no Apple GPU, or a size FFTvDSP refuses (N
must be 8 or more and f * 2^n with f = 1, 3, 5 or 15). It ends with a warm-up: one octave
upscale of maxBatch blocks of zeros, waited for. The first run compiles Apple's shaders and
takes 0.1 to 0.8 s, which must not happen on the audio path. Zeros leave the carry at zero.
Other batch sizes, and plain mode, still compile on their first use: say so in the header.

One run, for noBlocks blocks:
1. Check the arguments, as firCudaRunBatch does. Refuse a handle with fewer than noBlocks *
   inLen samples, and a filter's own output handle as its input.
2. Host input only: wait for this filter's previous run, because the GPU may still be reading
   the "in" buffer. Then memcpy into it.
3. One MPSCommandBuffer (commandBufferFromCommandQueue:): kFIRPackInput; r2c (into Xh for the
   octave upscale, into X for plain); kFIRExpandAndMultiply or kFIRMultiply; c2r into y;
   kFIROverlapAdd. Each kernel has its own compute encoder, setBytes for the parameters,
   dispatchThreads:, and a threadgroup width of min(256, maxTotalThreadsPerThreadgroup).
4. Swap olapIdx. Take cb.rootCommandBuffer just before the commit, not earlier, and keep it.
   Commit. Do NOT wait.
The host to host functions are a run followed by CopyToHost.

Failures: keep for each run its command buffer and a std::shared_ptr to the run that made its
input. CopyToHost waits for the last one ([waitUntilCompleted]), then checks that the status of
every run in the chain is MTLCommandBufferStatusCompleted.

Every function that touches Objective-C has its own @autoreleasepool: they are called from Qt
threads, which have none. Wrap InitBatch and the run in @try / @catch (NSException *): MPSGraph
reports errors that way. Report failures to stderr as the CUDA file does.
Different filters may be used on different threads at once; one filter by one thread at a time.
Free waits for the filter's last run.
BytesPerBlock: 3 * 4 * (2 * L + 3.5 * N) bytes. The part after the 3 is our own buffers; Apple's
FFT needs about as much again, or twice as much. BatchForBudget: copy the CUDA version.
static_assert(sizeof(FIRMetalParams) == 28).

### First tests

FIRConvolutionAddOverlapMetalTest.cxx, inside #if defined(OMEGA_MACOSX), listed in
TEST_OBJECTIVE_SOURCE, fixture FIRConvolutionAddOverlapMetal: like the CUDA fixture, with
GTEST_SKIP if FIRConvAddOverlapMetal_IsAvailable() is false. Port the four CUDA tests under
their own names: halfLowPassFFTSameFrequency, halfLowPassFFTDoubleFrequency,
halfLowPassFFTDoubleFrequencyOctaveUpscale, halfLowPassFFTDoubleFrequencyOctaveUpscaleBatch.
Same audio file, filter, sizes and run lengths, same CPU classes in double for the expected
values. Changes: float buffers for Metal, THE LIMIT in place of 1e-8, and free the filter
coefficients at the end. Find the largest error first, then check it once, so that a bug does
not print thousands of lines. Print each largest error as TARGET metal test=<name> ratio=<n>.
Gate: A, B, C, D.
Commit: "FIR Metal step 2: overlap-add on the GPU with MPSGraph FFTs"

## Step 3 - More tests

In the same file. Random input in [-1, 1] unless stated; the expected values come from the
double FFTW classes with their default library.
- plainSizes: Process, (firSize, outputSize) = (513, 1024), (4097, 4096), (65537, 65536), 6
  blocks each.
- octaveSizes: ProcessBatch with maxBatch 3, the same sizes, 7 blocks as runs of 3, 1 and 3.
- largeSizes: octave upscale with the filters e_lpQuarter_DSD256 (L = 524288) and
  e_lpQuarter_DSD1024 (L = 2097152), 3 blocks each, maxBatch 1.
- mixedModes: one filter, blocks alternating between Process and OctaveUpscale_Process. Expected:
  one plain CPU filter, given for the octave blocks 2 * the input, zero-stuffed. This shows
  that the carry has the right gain.
- repeatable: the same input through two new filters, batch 4: identical (EXPECT_EQ).
- chainOnDevice: the three filter chain of the filterBankQtConcurrent test in
  FIRConvolutionAddOverlapSIMDTest.cxx, batch 4, 6 runs, once with handles from filter to
  filter and once host to host at every stage: identical (EXPECT_EQ).
- chainAccuracy: the 6 stage chain and input of FIRConvolutionAddOverlapSIMDFloat.chainAccuracy,
  on Metal, against the double chain: below -110 dB. About -117 was measured beforehand. Print
  TARGET chain=6 metal error_dB=<n>.
- twoThreads: two filters, each driven by its own std::thread for 100 blocks, L = 8192:
  identical (EXPECT_EQ) to the same work done alone.
- invalidArguments: InitBatch returns NULL for every refusal listed in step 2, among them
  (firSize, outputSize) = (4097, 2048), (4096, 4096) and (1001, 2000). Free(NULL) is safe. The
  run functions refuse NULL, noBlocks 0 and noBlocks > maxBatch, a handle with too few samples,
  and the filter's own handle. CopyToHost refuses NULL and more samples than there are. After
  each refusal the filter still gives the right output.
- budget: BatchForBudget as documented in the CUDA header: 32 wanted with room for 31 gives 16;
  room for all gives 32; no room gives 1.
Gate: A, B, C, D.
Commit: "FIR Metal step 3: tests for sizes, chains, threads and errors"

## Step 4 - Benchmark

1. Run the optimised-build check in AGENTS.local.md. If it fails, do a Release build and run it
   again. If it still fails, skip the timings, say so in the log, and go on to step 5.
2. Add speed_filterBankChain to the test file: the octave upscale chain from L = 4096, doubling,
   with 6 stages (to L = 131072) and with 10 (to L = 2097152). Metal hands the samples on with
   handles and uses CopyToHost once at the end; batch 1 and 8 for 6 stages, 1 and 2 for 10. The
   CPU runs the same chain with FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat, the same batch,
   with threads=1 and, for the larger batch, also threads=T, using the pattern of the speed_*
   tests in FIRConvolutionAddOverlapSIMDFloatTest.cxx. Warm up first; best of at least 10 runs:
      BENCH device=<metal|cpu> stages=<n> batch=<n> threads=<n> ms_per_block=<n>
3. Log the output of "pmset -g batt" (mains or battery). Never set MTL_DEBUG_LAYER or
   MTL_SHADER_VALIDATION here. Run the test TWICE, as separate program runs with nothing else
   running; log the better figure per line as a table.
   Measured beforehand, Metal: 6 stages 0.84 ms (batch 1) and 0.29 ms (batch 8); 10 stages
   5.6 ms and 5.2 ms (batch 2). If a figure is more than twice that, check that the build is
   Release and that nothing waits between the stages. Do not start optimising.
Gate: A, B.
Commit: "FIR Metal step 4: benchmark Metal against the CPU"

## Step 5 - Final checks and report

1. Build everything in Release, Debug and RelWithDebInfo, one after the other. Run gates A, B, C
   and D in Release; and B and C in Debug (timeout 600000).
2. The header, the .mm and the test file are wrapped in #if defined(OMEGA_MACOSX); every new line
   in a CMake file is under if (OMEGA_MACOSX). The build prints no warning for a new file.
3. "git diff --stat <last commit before step 1> -- <the files under Do not modify>" shows no
   changes, except the macOS lines in source/engine/CMakeLists.txt.
4. Write DONE as the first line of STATE.
Commit: "FIR Metal step 5: final checks"
Then end the turn with a summary for Stuart of at most 15 lines: test counts, the largest error
ratios, the chain error, the speed table, and anything that is unfinished or surprising.

## Not tested here

Windows (MSVC), Linux, a real Intel Mac and other Apple GPUs: Stuart checks these afterwards.
Put this line in STATE: "Not run: MSVC, GCC, real Intel Mac, Apple GPUs other than M1 Pro."

## Log format (source/engine/FIRMetalConv_LOG.md)

A STATE section first, REWRITTEN every step, at most 12 lines: DONE or the reason for stopping
(only when it applies); machine name; steps done and the next step; the number of tests that
passed in step 0; the "Not run" line.
Then one entry per step, APPENDED, at most 15 lines: what was built, the gate results with
pass and fail counts, the fixes tried, and at most two lines of what was learned.
