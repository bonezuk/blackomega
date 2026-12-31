# Task spec: the CUDA trellis on Turing GPUs (compute capability 7.5)

Status: APPROVED by Stuart, 2026-12-30, with the optimisation in step 4 added at Stuart's request.
Read AGENTS.md and AGENTS.local.md first: their build, test, context and git rules apply
throughout.
Branch: vulkan_fft_sdmtrellis_1. Log: source/engine/SDMTrellisCUDA_SM75_LOG.md (format at the end).
Machine: the Linux computer with the RTX 2080 Super (sm_75, 8 GB).
Next after this: the Vulkan tasks, which use the CUDA version on this GPU for comparison.

## Goal

The CUDA trellis works on the RTX 2080 Super. Today its state and cost step uses tensor core
instructions on TF32 numbers, which need compute capability 8.0. Below that, six functions and two
test kernels in SDMTrellisCUDA.cu are empty, so the trellis gives garbage, without an error.

1. Write what is missing for sm_75, so that all tests pass (steps 1 and 2).
2. Then make these new functions as fast as possible in measured iterations. Each one that is faster
   replaces the best so far. Stop after 3 iterations in a row without an improvement (step 4).

Only the new sm_75 code is optimised. Everything else in SDMTrellisCUDA.cu has been through this
already and stays as it is:
- On sm_80 and up the compiled code must not change.
- No caller, no other kernel, no header and no existing test changes. New tests may be added.

## How the session runs

One interactive opencode session does the whole task. Stuart watches it, but steps in only when
the task stops: do not ask questions, do not end the turn between steps.
- Do steps 0 to 5 in order. At the end of every step, and of every iteration of step 4: update the
  log, commit with the message given there, go straight on.
- After a compaction, or if the session is resumed: read the log's STATE section, run
  "git log --oneline -5" and "git status --short", and carry on from there.

STOP the task only for one of these. Write the reason in STATE, commit the log, end the turn:
1. Step 0 says so.
2. The build is still broken after 5 fixes that are really different from each other.
3. A test of the gate still fails after 5 different fixes. (In step 4 this only ends the iteration:
   it is no improvement, go on with the next.)
4. A test fails that has nothing to do with the state and cost step (step 2 says which).

Never, to get a pass: loosen a limit, delete, skip or edit an existing test. Never work around a
blocked git command. To undo your own uncommitted edits to a file use "git restore <file>".

## The files to change

- source/engine/src/SDMTrellisCUDA.cu, and in it only what steps 1 and 4 name.
- source/engine/test/SDMTrellisCUDATest.cxx: only new tests, added at the end.
- The log.
- build/sm75/ is a scratch folder for this task. It is not in git; leave it there at the end.

SDMTrellisCUDA.cu has 4094 lines: use grep -n and read line ranges, never the whole file. The line numbers below
are those of commit aae5216; check them with grep first.

## Background: what the tensor core version does

One step works out D = S * G, with x added to column 0. S has one row of 8 states per path and G is
filterG, 8 x 8. A warp does 16 rows. In the m16n8k8 layout, lane 4g + q (g = 0..7, q = 0..3) gets
four elements of D:

	dFrag[0], dFrag[1]: row g,     columns 2q and 2q + 1
	dFrag[2], dFrag[3]: row g + 8, columns 2q and 2q + 1

kSDMTrellisCalcStateWarp, and what calls it, work from this and use no tensor core instruction.
G is almost empty (initSDMTrellisFilterG_CUDA): ones on the diagonal and just above it, and
filterG[2q + 1][2q] = -g. So for a row s of S:

	D[2q]     = s[2q - 1] + s[2q] + filterG[2q + 1][2q] * s[2q + 1]     (x in place of s[-1])
	D[2q + 1] = s[2q] + s[2q + 1]

Each lane needs one coefficient, and three states for each of its two rows. With the same layout and
the same arguments, only the three functions at the bottom need a second version. The rest can be
shared.

## The gate

Always with TIGER_DEBUG_BUILD=OFF (Release), timeout 600000, one program at a time, never two copies
of OmegaUnitTests at once.

A) the trellis on the GPU:

	./Build/Omega/Release/OmegaUnitTests --gtest_filter='SDMTrellisCUDATest.*:-*ComputeSpeed*' 2>&1 | grep -E '^\[  (FAILED|PASSED|SKIPPED)|CPU vs GPU|tests ran' | head -60

B) the rest of the CUDA code, and the conversion:

	./Build/Omega/Release/OmegaUnitTests --gtest_filter='OmegaCUDACommonTest.*:FIRConvolutionAddOverlapCUDA.*:PCMToDSD.*CUDA*:PCMToDSDTrellis.*CUDA*:-*profile*:*speed_*' 2>&1 | grep -E '^\[  (FAILED|PASSED|SKIPPED)|works again|silence|tests ran' | head -60

A test that says SKIPPED because there is no CUDA device has not passed: this machine has one.
If AGENTS.local.md gives another path for the test program, use that.

## Step 0 - Check the start

1. "git branch --show-current" prints vulkan_fft_sdmtrellis_1. "git status --short" prints nothing,
   apart from this spec.
2. Log the output of these:

	nvidia-smi --query-gpu=name,driver_version,memory.total,memory.used --format=csv
	nvcc --version | tail -2

   If nvcc is not on the PATH, look for /usr/local/cuda/bin/nvcc.
3. CUDA has to be on in the Release build:
   "grep OMEGA_USE_CUDA <release folder>/CMakeCache.txt". If it is not ON, configure that folder again
   the way AGENTS.local.md says, with -DOMEGA_USE_CUDA=ON added.
   Then grep -n CUDA_ARCHITECTURES source/engine/CMakeLists.txt: the list must hold 75.
4. Build OmegaUnitTests in Release. The .cu files are compiled for 5 GPU generations, so this
   takes long the first time.
5. Run gates A and B on the unchanged code and log which tests fail. This is the baseline.
   Expected: calculateStateAndCostUsingTensorCoreFP32_*, runBlockTrellis* and compareProcessRun fail,
   and so do most of the PCMToDSDTrellis tests of gate B. The tests for sorting, pruning, the
   Viterbi step, the integrator, splices and packing do not use the empty functions, so they pass.
6. Keep the machine code of the unchanged kernels for a newer GPU, to compare with later:

	mkdir -p build/sm75
	cuobjdump -sass -arch sm_86 Build/Omega/Release/libengine.so > build/sm75/sm86_before.txt
	grep -c Function build/sm75/sm86_before.txt

   The count must not be 0. Never print this file: it is very long.
STOP if: the branch is wrong; there is no CUDA device or no nvcc; the build fails for a reason
that is not in this repository (a missing package, or a compiler that nvcc refuses: log the
message).
Commit the spec and the log: "CUDA sm_75 step 0: baseline on the RTX 2080 Super"

## Step 1 - The functions

All in SDMTrellisCUDA.cu. There are two "#if defined(__OMEGA_CUDA_SM80)" blocks.

### 1a. The first block, lines 168 to 481

Now: #if, everything with tensor cores (168 to 429), #else, six empty functions (430 to 480), #endif.
Afterwards only what really uses TF32 is inside the #if, and its counterpart in the #else:

| Function                                       | Now            | Afterwards                      |
|------------------------------------------------|----------------|---------------------------------|
| kFloatToTF32, kSplitTF32                       | in the #if     | the same                        |
| kMatrixMultiplyTF32_16x8x8                     | in the #if     | the same                        |
| kSDMTrellisLoadBFragments                      | in both        | in both, sm_75 version below    |
| kSDMTrellisMatrixCalcFP32_16x8x8               | in the #if     | in both, sm_75 version below    |
| kSDMTrellisMMALayout_16x8x8                    | in both        | in both, sm_75 version below    |
| kSDMTrellisFilterAColumn0                      | in both        | after the #endif, once          |
| kSDMTrellisCalcStateWarp                       | in the #if     | after the #endif, once          |
| kSDMTrellisCalcStateAndCostFP32_32Lane         | in both        | after the #endif, once          |
| kSDMTrellisCalcStateAndCostNoSyncFP32_64Lane   | in both        | after the #endif, once          |
| kSDMTrellisCalcStateAndCostFP32_64Lane         | in both        | after the #endif, once          |

So: delete the six empty functions. Move kSDMTrellisFilterAColumn0, with its comment, down to
just before the comment of kSDMTrellisCalcStateWarp. Close the first part with #else after
kSDMTrellisMMALayout_16x8x8, put in the three functions below, then #endif. Move text as it is; do
not change a line of it, and keep its comments.

These three functions were tested outside the repository, lane by lane, with the shared functions
above them unchanged. Use them as they are:

```cpp
/* Compute capability 7.5 (Turing). Its tensor cores do not take TF32, so D = cState * filterG
   is worked out with ordinary arithmetic, from the few terms of filterG that are not zero (see
   initSDMTrellisFilterG_CUDA). For columns 2q and 2q + 1 of a row s:

     D[2q]     = s[2q - 1] + s[2q] + filterG[2q + 1][2q] * s[2q + 1]    (x in place of s[-1])
     D[2q + 1] = s[2q] + s[2q + 1]

   The lanes share the work exactly as in the m16n8k8 C-fragment, lane = 4g + q (see
   kSDMTrellisCalcStateWarp), so everything above these functions is the same for both. */
//-------------------------------------------------------------------------------------------

// bHi[0] is the one coefficient of filterG that this lane needs, as the bits of a float.

__device__ __forceinline__ void kSDMTrellisLoadBFragments(const float* __restrict__ filterB, const int* __restrict__ idxB,
                                                          uint32_t* __restrict__ bHi, uint32_t* __restrict__ bLo)
{
    bHi[0] = __float_as_uint(filterB[idxB[0]]);
    bHi[1] = 0;
    bLo[0] = 0;
    bLo[1] = 0;
}

//-------------------------------------------------------------------------------------------

// The same arguments and the same D and dFrag as the tensor core version.

__device__ __forceinline__ void kSDMTrellisMatrixCalcFP32_16x8x8(const float* __restrict__ A,
                                                 const uint32_t* __restrict__ bHi, const uint32_t* __restrict__ bLo,
                                                 float* __restrict__ D,
                                                 const int* __restrict__ idxA, const int* __restrict__ idxC,
                                                 const float xSample,
                                                 float* __restrict__ dFrag)
{
    const float g = __uint_as_float(bHi[0]);
    const bool isFirst = !(idxC[0] & 0x7);

    // Row g of the warp's 16 rows, then row g + 8.
    #pragma unroll
    for(int i = 0; i < 2; i++)
    {
        const int c = i << 1;
        const float before = (isFirst) ? xSample : A[idxA[c]];
        const float s0 = A[idxA[c + 1]];
        const float s1 = A[idxA[c + 1] + 1];

        dFrag[c] = fmaf(g, s1, before + s0);
        dFrag[c + 1] = s0 + s1;
        D[idxC[c]] = dFrag[c];
        D[idxC[c + 1]] = dFrag[c + 1];
    }
}

//-------------------------------------------------------------------------------------------

/* idxC: where this lane's four results go in D, as in the tensor core version.
   idxA: for each of its two rows the state before column 2q (not read for q = 0) and that of
   column 2q. idxB[0]: the coefficient filterG[2q + 1][2q]. */
//-------------------------------------------------------------------------------------------

__device__ void kSDMTrellisMMALayout_16x8x8(int* __restrict__ idxA, int* __restrict__ idxB, int* __restrict__ idxC)
{
    const int tIdx = threadIdx.x & 0x1f;
    const int col = (tIdx & 0x3) << 1;

    for(int i = 0; i < 2; i++)
    {
        const int c = i << 1;
        const int first = (((tIdx >> 2) + (i << 3)) << 3) + col;
        idxA[c] = (col) ? (first - 1) : first;
        idxA[c + 1] = first;
        idxC[c] = first;
        idxC[c + 1] = first + 1;
    }
    idxB[0] = ((col + 1) << 3) + col;
    idxB[1] = 0;
}
```

### 1b. The second block, near line 2389

It holds the kernels for the unit tests, kSDMTrellisTestCalcStateAndCostFP32_32Lane and _64Lane, with
empty ones in the #else. They only call functions that now exist for both. Delete the #if line, the
#else with the two empty kernels, and the #endif, and keep the two real kernels as they are.

### 1c. Check by reading

- grep -n "__OMEGA_CUDA_SM80" gives 2 lines: the #define and one #if.
- grep -n "^{}" gives nothing in SDMTrellisCUDA.cu (it gives 7 lines before the change).
- "git diff" shows no other change to code that already ran on sm_80.

Build OmegaUnitTests in Release, no new warnings. Then:

	cuobjdump -sass -arch sm_86 Build/Omega/Release/libengine.so > build/sm75/sm86_after.txt
	cmp build/sm75/sm86_before.txt build/sm75/sm86_after.txt && echo SAME

SAME proves that newer GPUs run the code they ran before. If it is not the same, look at
"diff ... | head -20": kernels in another order are harmless. Changed instructions in a
kSDMTrellis kernel are not: find what was not moved as it was. Log the result. Do not commit yet.

## Step 2 - The tests

First add these tests at the end of SDMTrellisCUDATest.cxx. The existing test of this step has one set
of states and the DSD64 filter only; these have many, and all filters. They were run outside the
repository, against both versions of the functions in this spec: the worst difference was 2e-6.

```cpp
/* The state and cost step on its own, on many random states and with the filter of every DSD rate,
   against the matrix products worked out in double precision. */

void testStateAndCostRandom(bool is32Lane)
{
    constexpr int c_noTrials = 50;
    constexpr double c_tolerance = 0.00001;
    const int noRows = (is32Lane) ? 16 : 32;
    double worst = 0.0;

    SDMTrellisDataCUDA *pTrellisGPU = sdmTrellisAllocateCUDA();
    ASSERT_TRUE(pTrellisGPU != nullptr);
    common::Random *random = common::Random::instance();
    random->seed(1234u);

    for(int rate = 64; rate <= 1024; rate <<= 1)
    {
        for(int trial = 0; trial < c_noTrials; trial++)
        {
            SDMTrellisDataCUDA in, out;
            memset(&out, 0, sizeof(SDMTrellisDataCUDA));
            ASSERT_TRUE(initSDMTrellisCUDA(rate, 9, false, &in));
            for(int r = 0; r < noRows; r++)
            {
                in.cost[r] = static_cast<float>(random->randomReal1());
                for(int c = 0; c < 8; c++)
                {
                    in.states[0][r][c] = static_cast<float>((random->randomReal1() * 2.0) - 1.0);
                }
            }
            in.noCandidates = noRows;
            const float x = static_cast<float>(random->randomReal1() - 0.5);

            ASSERT_TRUE(sdmTrellisCopyDataCUDA(&in, pTrellisGPU));
            testSDMTrellisCalcStateAndCostCUDAFP32(pTrellisGPU, x, is32Lane);
            ASSERT_TRUE(sdmTrellisCopyDataCUDA(pTrellisGPU, &out));

            for(int r = 0; r < noRows; r++)
            {
                double d[8];
                double v = static_cast<double>(x);
                for(int c = 0; c < 8; c++)
                {
                    d[c] = (c == 0) ? static_cast<double>(x) : 0.0;
                    for(int k = 0; k < 8; k++)
                    {
                        d[c] += static_cast<double>(in.states[0][r][k]) * static_cast<double>(in.filterG[k][c]);
                    }
                    v += d[c] * static_cast<double>(in.filterA[c][0]);
                }
                for(int j = 0; j < 2; j++)
                {
                    const int candidate = (r << 1) + j;
                    const double y = (j == 0) ? 1.0 : -1.0;
                    const double cost = static_cast<double>(in.cost[r]) + ((v + y) * (v + y));
                    double diff = fabs(static_cast<double>(out.cost[candidate]) - cost);
                    for(int c = 0; c < 8; c++)
                    {
                        const double state = d[c] + ((c == 0) ? y : 0.0);
                        diff = fmax(diff, fabs(static_cast<double>(out.states[1][candidate][c]) - state));
                    }
                    ASSERT_LT(diff, c_tolerance) << "rate " << rate << " trial " << trial << " candidate " << candidate;
                    worst = fmax(worst, diff);
                }
            }
        }
    }
    fprintf(stdout, "State and cost, %d lanes: worst difference %.3e\n", (is32Lane) ? 32 : 64, worst);
    sdmTrellisFreeStatesCUDA(pTrellisGPU);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, stateAndCostRandom_32Lane)
{
    testStateAndCostRandom(true);
}

//-------------------------------------------------------------------------------------------

TEST_F(SDMTrellisCUDATest, stateAndCostRandom_64Lane)
{
    testStateAndCostRandom(false);
}
```

Then gates A and B. Everything must pass, no test skipped for want of a device.

If something fails, in this order:
1. calculateStateAndCostUsingTensorCoreFP32_32Lane and _64Lane first. They compare states and costs
   with the CPU, limit 1e-5, and the block tests cannot work before they do. Then stateAndCostRandom_*.
2. Then runBlockTrellis* and compareProcessRun, then gate B.
3. A failure in a test that passed in the baseline comes from step 1: find it there.
4. Gate B at DSD1024 needs much GPU memory: about 2.8 GB for each channel. If only a DSD1024 test
   fails, log nvidia-smi's memory.used before the test and the message on stderr, and STOP: that is
   not for this task to solve.
5. These tests have never run on any GPU: packBytesMSB, initBlockOnDeviceKeepsBaseFrequency and
   PCMToDSDTrellis.failure_CUDA. A failure in one of them that is not explained by step 1 is a bug
   elsewhere: finish the other tests, log it, and STOP.

Commit: "CUDA sm_75 step 2: trellis state and cost without TF32 tensor cores"

## Step 3 - The benchmark

The deciding figure is the speed of the whole trellis kernel, from tests that exist already:
virbertiComputeSpeedDSD256_V2_32Lane and _V2_64Lane. They fill the GPU, run 10 times and print
"DSD/sec=<samples per second>". Low is 16 to 32 paths on 32 lanes, High is 32 to 64 on 64 lanes.

Two versions cannot be in one program, so the test program of the best version is kept as a copy and
the two programs run in turn.

1. Run the optimised-build check of AGENTS.local.md. nvidia-smi must show nothing but the desktop
   using the GPU, below 5 % load. Leave the machine alone while it measures.
2. Write this to build/sm75/compare.sh:

```bash
#!/bin/bash
# compare.sh <folder A> <folder B> <32|64>: 7 pairs in the order AB, BA, AB, ...
# ratio is the speed of B divided by that of A: above 1, B is faster.
run() {
	LD_LIBRARY_PATH="$1" "$1/OmegaUnitTests" --gtest_filter="SDMTrellisCUDATest.virbertiComputeSpeedDSD256_V2_$2Lane" 2>/dev/null |
		sed -n 's/.*DSD\/sec=\([0-9.]*\).*/\1/p'
}
median() { sort -n | sed -n 4p; }
run "$1" "$3" > /dev/null
as=""; bs=""; ratios=""; wins=0
for pair in 1 2 3 4 5 6 7; do
	if [ $((pair % 2)) = 1 ]; then a=$(run "$1" "$3"); b=$(run "$2" "$3")
	else b=$(run "$2" "$3"); a=$(run "$1" "$3"); fi
	if [ -z "$a" ] || [ -z "$b" ]; then echo "FAILED: no speed from pair $pair"; exit 1; fi
	r=$(awk -v a="$a" -v b="$b" 'BEGIN { printf "%.4f", b / a }')
	wins=$((wins + $(awk -v r="$r" 'BEGIN { print (r > 1) ? 1 : 0 }')))
	as="$as$a\n"; bs="$bs$b\n"; ratios="$ratios$r\n"
done
echo "BENCH lanes=$3 A=$(printf "$as" | median) B=$(printf "$bs" | median) ratio=$(printf "$ratios" | median) wins=$wins/7"
```

3. Keep version 1: "rm -rf build/sm75/best && cp -r Build/Omega/Release build/sm75/best". Check that
   the copy uses its own library:

	LD_LIBRARY_PATH=$PWD/build/sm75/best ldd build/sm75/best/OmegaUnitTests | grep libengine

   It must show build/sm75/best. If it shows the build folder, add LD_PRELOAD="$1/libengine.so" to
   the script's run function, before LD_LIBRARY_PATH.
4. Compare version 1 with itself, for Low and High:

	bash build/sm75/compare.sh $PWD/build/sm75/best $PWD/Build/Omega/Release 32
	bash build/sm75/compare.sh $PWD/build/sm75/best $PWD/Build/Omega/Release 64

   The ratio must be within 0.99 to 1.01. If not, wait 5 minutes and try again; if it stays outside
   after 3 tries, raise the limit of 1.02 in step 4 to 1 plus three times the largest deviation seen,
   and log that. A comparison takes minutes: pass a timeout of 1200000.
5. Log the figures of version 1 as iteration 1.
Commit: "CUDA sm_75 step 3: speed of version 1"

## Step 4 - The iterations

What may change: everything inside the "#else" part of the first block, that is the sm_75 code. An
iteration may also give sm_75 its own version of any of the five shared functions below it. Then
the existing one moves, as it is, to the end of the "#if" part, and the new one goes in the "#else"
part. The names, the parameters and these promises to the callers stay:
- dMatrix holds all of D when the function returns, nCost the cost of every candidate, and nStateA
  the first state of every candidate (not for the NoSync function, which returns the lane's cost).
- The barriers at the end: a warp barrier in the 32 lane function, a block barrier in the 64 lane
  function, none for the block in the NoSync function (its caller has it).
- What the set-up functions put in idxA, idxB, idxC, bHi, bLo, aC0 and aC1 is up to them. The callers
  only pass these on. They are set once per block, so work done there costs nothing.

One iteration:
1. Pick the idea with the largest expected gain. Base it on something measured or counted, for
   example the instructions of kSDMTrellisRun_V2_32Lane for sm_75 (cuobjdump -sass, count lines by
   instruction name; ncu, if it is installed). Look up what Turing does in NVIDIA's documentation
   rather than relying on memory.
2. Write it, build, then run gate A. A failure that is not solved after 5 fixes ends the iteration.
3. Compare it with the best so far, for 32 and for 64, twice, as separate runs of compare.sh:
   A is build/sm75/best, B is Build/Omega/Release.
4. It is an IMPROVEMENT for Low or for High if in both runs the ratio is at least 1.02 and B wins at
   least 6 of the 7 pairs.
   - Better for one and not below 0.99 for the other: it replaces both.
   - Better for one and worse for the other: keep each where it is best. The set-up functions
     can tell them apart by blockDim.x, and the step functions for 32 and 64 lanes are separate.
     Then run gate A again.
5. Improvement: copy the build to build/sm75/best as in step 3. No improvement: save the change with
   "git diff source/engine/src > build/sm75/v<n>.diff", then "git restore source/engine/src/SDMTrellisCUDA.cu".
6. Log the idea, the reason, both ratios and what was learned.
   Commit: "CUDA sm_75 iteration <n>: <idea>, <improved|no improvement>"
Trying different constants for one idea is one iteration, not several.
STOP iterating when 3 iterations in a row are no improvement, and go on with step 5.

### Iteration 2: half a row per lane

This version is given, because it is tested already (as in step 1) and should be a clear gain. In
version 1 each lane does 6 loads and 4 stores of one float, and 5 shuffles. Here it is one load and one
store of four floats, and 2 shuffles. It replaces the whole "#else" part. kSDMTrellisCalcStateWarp, with
its comment, moves from below the #endif to the end of the "#if" part, as it is.
If offsetof is not known, add #include <cstddef> at the top of the file.

```cpp
/* Compute capability 7.5 (Turing). Its tensor cores do not take TF32, so D = cState * filterG
   and the cost input are worked out with ordinary arithmetic, from the few terms of filterG that
   are not zero (see initSDMTrellisFilterG_CUDA). Each lane does half a row, lane = 2r + h:

     h = 0: columns 0 to 3 of row r,    h = 1: columns 4 to 7

   so all it reads and writes in shared memory is one float4 each way. The only state it needs
   from the other half is s[3], for column 4. Lanes 2r and 2r + 1 score the two candidates of
   row r, so after the halves of the dot product are added each lane has its own value.

   What the callers carry from the set-up functions to the step, per lane:
     idxA[0]          where its half row starts, in cState and in dMatrix
     bHi[0], bHi[1]   filterG[c + 1][c] and filterG[c + 3][c + 2], c = 4h, as the bits of a float
     bLo[0], bLo[1]   filterA[c][0] and filterA[c + 1][0], as the bits of a float
     aC0, aC1         filterA[c + 2][0] and filterA[c + 3][0]; idxC[0] and [1] choose them */
//-------------------------------------------------------------------------------------------

static_assert(offsetof(SDMTrellisDataCUDA, filterA) == offsetof(SDMTrellisDataCUDA, filterG) + (64 * sizeof(float)),
              "kSDMTrellisLoadBFragments finds filterA behind filterG");

__device__ __forceinline__ void kSDMTrellisLoadBFragments(const float* __restrict__ filterB, const int* __restrict__ idxB,
                                                          uint32_t* __restrict__ bHi, uint32_t* __restrict__ bLo)
{
    const float* __restrict__ filterA = filterB + 64;
    const int c = idxB[0] & 0x7;
    bHi[0] = __float_as_uint(filterB[idxB[0]]);
    bHi[1] = __float_as_uint(filterB[idxB[1]]);
    bLo[0] = __float_as_uint(filterA[c << 3]);
    bLo[1] = __float_as_uint(filterA[(c + 1) << 3]);
}

//-------------------------------------------------------------------------------------------

__device__ void kSDMTrellisMMALayout_16x8x8(int* __restrict__ idxA, int* __restrict__ idxB, int* __restrict__ idxC)
{
    const int tIdx = threadIdx.x & 0x1f;
    const int c = (tIdx & 0x1) << 2;

    for(int i = 0; i < 4; i++)
    {
        idxA[i] = tIdx << 2;
        idxC[i] = c + 2 + (i & 0x1);
    }
    idxB[0] = ((c + 1) << 3) + c;
    idxB[1] = ((c + 3) << 3) + c + 2;
}

//-------------------------------------------------------------------------------------------

/* The same as the tensor core version: D for the 16 rows this warp owns goes to dMatrix, and the
   result is v = (D * filterA)[row][0] + x for this lane's candidate. */
//-------------------------------------------------------------------------------------------

__device__ __forceinline__ float kSDMTrellisCalcStateWarp(const float* __restrict__ cState,
                 const uint32_t* __restrict__ bHiG, const uint32_t* __restrict__ bLoG,
                 const int* __restrict__ idxA, const int* __restrict__ idxC,
                 float* __restrict__ dMatrix,
                 const float aC0, const float aC1, float xSample)
{
    const float4 s = *reinterpret_cast<const float4*>(&cState[idxA[0]]);
    const float other = __shfl_xor_sync(0xffffffff, s.w, 1);
    const float before = (threadIdx.x & 0x1) ? other : xSample;

    float4 d;
    d.x = fmaf(__uint_as_float(bHiG[0]), s.y, before + s.x);
    d.y = s.x + s.y;
    d.z = fmaf(__uint_as_float(bHiG[1]), s.w, s.y + s.z);
    d.w = s.z + s.w;
    *reinterpret_cast<float4*>(&dMatrix[idxA[0]]) = d;

    float v = d.x * __uint_as_float(bLoG[0]);
    v = fmaf(d.y, __uint_as_float(bLoG[1]), v);
    v = fmaf(d.z, aC0, v);
    v = fmaf(d.w, aC1, v);
    v += __shfl_xor_sync(0xffffffff, v, 1);
    __syncwarp();
    return xSample + v;
}
```

### Ideas after that

Add to them and re-order them from the measurements:
- nStateA in the 32 lane function: D[row][0] from the neighbour lane by a shuffle, instead of storing
  it and reading it back. The store in dMatrix stays.
- The cost straight from the states: v = x * (1 + a[0]) + the sum of s[k] * w[k], with w = filterG * a
  worked out in the set-up. The cost then no longer waits for D or for the state of the other half.
- s[3] of the other half read from cState by the lane that needs it, instead of the shuffle.
- Two loads and stores of float2 instead of one of float4, or one lane that works out a whole row.
- Fewer dependent operations: other groupings of the additions and fmaf.
- Fewer registers, if the kernel for sm_75 needs so many that fewer blocks fit on the GPU
  ("Full throttle" prints the block count, compare it with that of version 1).
Not allowed, as they change the callers or the results: another layout of cState or dMatrix, half
precision, and leaving out candidates.

## Step 5 - Final checks and the report

1. Clean up: only the best version stays in the file, no unused function, no version numbers in names,
   and the comments fit the code. Rename nothing that a caller uses.
2. Build in Release. Gates A and B. The sm_86 comparison of step 1 again, against sm86_before.txt.
3. The speed must be the same as before the clean-up: compare.sh within 0.98 to 1.02.
4. These figures are what the Vulkan version will be compared with. Twice, as separate runs:

	./Build/Omega/Release/OmegaUnitTests --gtest_filter='SDMTrellisCUDATest.virbertiComputeSpeed*_V2_*' 2>&1 | grep -E '^\[ RUN|Complete|throttle|FAILED'

   Log one table with the better figure of each test: rate, lanes, blocks, DSD samples per second.
5. Build everything in Debug (nothing may break there), but run only gate A in it.
6. Write DONE as the first line of STATE.
Commit: "CUDA sm_75 step 5: final checks and speed on the RTX 2080 Super"
Then end the turn with a summary of at most 15 lines: test counts before and after, the worst "CPU vs
GPU" difference in dB, the iterations with their ratios, the speed table, the gain over version 1, and
anything unfinished or surprising.

## Not tested here

GPUs of sm_80 and up: Stuart runs gates A and B on one afterwards, as functions were moved there.
Windows (MSVC). Put this in STATE: "Not run: sm_80 and up, MSVC."

## Log format (source/engine/SDMTrellisCUDA_SM75_LOG.md)

A STATE section first, REWRITTEN every step and iteration, at most 14 lines: DONE or the reason for stopping (only
when it applies); machine, GPU, driver and CUDA version; steps done and the next one; the counts of
the baseline and of now; the best version and how many iterations in a row had no improvement; the
"Not run" line.
Then a table with one line per iteration: number, idea, Low ratio, High ratio, result, commit.
Then one entry per step or iteration, APPENDED, at most 20 lines: what was done, the gates with pass and fail
counts, the fixes tried, and at most two lines of what was learned.
