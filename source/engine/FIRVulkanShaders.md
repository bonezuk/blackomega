# Task spec: the fastest design for our shaders in the Vulkan FIR overlap-add

Status: APPROVED by Stuart, 2026-12-30.
Read AGENTS.md and AGENTS.local.md first: their build, test, context and git rules apply
throughout.
Branch: vulkan_fft_sdmtrellis_1. Log: source/engine/FIRVulkanShaders_LOG.md (format at the end).
Machine: the Linux computer with the RTX 2080 Super.
Before this: source/engine/FIRVulkanConv.md, which must be DONE; its best version is where this
starts. After this: the trellis on Vulkan (SDMTrellisVulkan.md).

## Goal

VkFFT does the FFTs of FIRConvolutionAddOverlapVulkan, our own shaders the rest: pack the input,
multiply by the filter, add the overlap. On a Mac our shaders take 31 to 35 % of the GPU's time for
the filter chain. Find the design that makes the whole chain fastest, in measured iterations. Each
one that is faster replaces the best so far. Stop after 3 iterations in a row without an improvement.
At the end only the winning implementation is in the source code; all slower ones are deleted.

What counts is the GPU's time for the whole chain, not that of our shaders alone: a good design may
take work away from VkFFT, or give it some. Iteration 1 does the first and is given with its code.

Only the octave upscale is optimised: the player uses nothing else. Plain mode has to stay right.

## How the session runs

One interactive opencode session does the whole task. Stuart watches it, but steps in only when
the task stops: do not ask questions, do not end the turn between steps.
- Do steps 0 to 4 in order. At the end of every step, and of every iteration: update the log,
  commit with the message given there, go straight on.
- After a compaction, or if the session is resumed: read the log's STATE section, run
  "git log --oneline -8" and "git status --short", and carry on from there.

STOP the task only for one of these. Write the reason in STATE, commit the log, end the turn:
1. Step 0 says so.
2. The build is still broken after 5 fixes that are really different from each other.
3. In step 1 a test of the gate still fails after 5 different fixes. (In iterations this only ends
   the iteration: it is no improvement, undo it and go on with the next.)
4. The computer or the graphics driver crashes or hangs twice in the same step.

Never, to get a pass or a better figure: loosen a limit, delete, skip or edit an existing test,
change FIRVulkanShaderSpeedTest.cxx or compare.sh after step 1, or compute with less than 32 bit
floats. Never work around a blocked git command. To undo your own uncommitted edits to a file use
"git restore <file>".

## The files to change

- source/engine/resource/vulkan/fir*.comp and firCommon.glsl, source/engine/engine.qrc.
- source/engine/src/FIRConvolutionAddOverlapVulkan.cxx. The functions in its header keep their names,
  parameters and meaning. The only new one is that of step 1.
- c_vulkanShaderVersion in source/engine/src/OmegaVulkanShaders.cxx.
- source/engine/test/FIRVulkanShaderSpeedTest.cxx and one line in source/test/CMakeLists.txt (step 1).
- The log. build/vkshader/ is a scratch folder, not in git.
OmegaVulkanCommon and OmegaVulkanStore are shared with the trellis: do not change them.

## The gate

Gates A, B and C are those of source/engine/FIRVulkanConv.md, section "The gate". Read that section.
D) A race or a read of unwritten memory may show only in some starts of the program. So:

	for i in $(seq 1 20); do ./Build/Omega/Release/OmegaUnitTests --gtest_filter='FIRConvolutionAddOverlapVulkan.octaveSizes:FIRConvolutionAddOverlapVulkan.chainOnDevice' 2>&1 | grep -E '^\[  (PASSED|FAILED)'; done | sort | uniq -c

It passes if all 20 lines say "PASSED  ] 2 tests". One failure in 20 is a failure: do not run it again to
get a pass.

## Step 0 - Check the start

1. The branch is vulkan_fft_sdmtrellis_1, "git status --short" prints nothing, and
   source/engine/FIRVulkanConv_LOG.md has DONE in its STATE.
2. source/engine/FIRVulkanShaders_start/ has compare.sh, timing.patch, redesign.patch,
   firOctaveMultiply.comp and FIRVulkanShaderSpeedTest.cxx.
3. Build in Release. Gates A and D pass.
4. Read in FIRVulkanConv_LOG.md what was tried in its step 5, so nothing is tried twice.
STOP if one of these is not so.
Commit the log: "FIR Vulkan shaders step 0: start"

## Step 1 - The measuring

1. The GPU's time for each of the 5 parts of a run, as timestamps. It costs nothing unless a test
   turns it on:

	git apply --3way source/engine/FIRVulkanShaders_start/timing.patch
	git mv source/engine/FIRVulkanShaders_start/FIRVulkanShaderSpeedTest.cxx source/engine/test/

   The patch was made for the starting code of FIRVulkanConv. If that has been changed in the same
   places, solve the conflict by hand: a firVulkanTime(filter, commands, i) after each part.
   Add ../engine/test/FIRVulkanShaderSpeedTest.cxx to the Vulkan tests in source/test/CMakeLists.txt.
2. Build in Release. Run the optimised-build check of AGENTS.local.md, then:

	./Build/Omega/Release/OmegaUnitTests --gtest_filter='FIRVulkanShaderSpeed.*' 2>&1 | grep -E 'BENCH|FAILED'

   "all" is the GPU's time in ms for one block through the whole chain. The lines "BENCH L=..." give the
   5 parts for each of the 10 filters: pack, forward FFT, multiply, inverse FFT, overlap-add.
3. Keep this version, and check that the copy uses its own library:

	mkdir -p build/vkshader && cp source/engine/FIRVulkanShaders_start/compare.sh build/vkshader/
	rm -rf build/vkshader/best && cp -r Build/Omega/Release build/vkshader/best
	LD_LIBRARY_PATH=$PWD/build/vkshader/best ldd build/vkshader/best/OmegaUnitTests | grep libengine

   It must show build/vkshader/best. If not, add LD_PRELOAD="$1/libengine.so" to run() in compare.sh.
   Copies have to be 3 folders below the root of the repository, like this one: the test program looks
   for its files from there.
4. Compare it with itself. It takes 1 to 3 minutes, pass a timeout of 600000:

	bash build/vkshader/compare.sh $PWD/build/vkshader/best $PWD/Build/Omega/Release

   Both "all" ratios have to be within 0.995 to 1.005 (on the Mac: 0.998 and 1.001). If not, wait 5
   minutes and try again. If it stays outside after 3 tries, use 1 plus three times the largest
   deviation seen in place of 1.01 in step 2, and log that.
Nothing else may run while measuring, and the validation layer must be off.
Gates A and D pass.
Commit: "FIR Vulkan shaders step 1: GPU time of each part"

## Step 2 - The iterations

One iteration:
1. Pick the idea with the largest expected gain. Base it on the times of the parts, for the sizes
   where most time is spent, or on what NVIDIA's documentation says of Turing.
2. Write it and build. Then gates A and D. What is not solved after 5 fixes ends the iteration.
3. Run compare.sh twice: A is build/vkshader/best, B is Build/Omega/Release.
4. It is an IMPROVEMENT if in both runs one of the two "all" ratios is at least 1.01 with at least 8 of 9
   wins, and the other "all" ratio is not below 0.995. "ours" only helps to understand the result.
   If a design is better for some L and worse for others, choose by data->N in the C++ code.
5. Improvement: gate C as well, then copy the build to build/vkshader/best as in step 1.
   An improvement replaces the version before it: delete what it no longer uses in the same commit.
   No improvement: "git diff source/engine > build/vkshader/v<n>.diff", then "git restore" the files and
   delete the files the iteration added, by name with rm: git restore leaves new ones behind.
   "git status --short" must then show nothing but the log.
6. Log the idea, the reason, the four ratios of each run and what was learned.
   Commit: "FIR Vulkan shaders iteration <n>: <idea>, <improved|no improvement>"
Trying different constants for one idea is one iteration, not several.
STOP iterating when 3 iterations in a row are no improvement, and go on with step 3.

A change of the VkFFT configuration or of the text of its key needs a new number in
c_vulkanShaderVersion. Otherwise shaders kept from the old configuration are used.

### Iteration 1: complex transforms

This version is given, as it is tested already. On the Mac: ratios 1.35 (6 stages, batch 8) and 1.29 (10
stages, batch 2), chain error -122.1 dB instead of -121.1.

	git apply --3way source/engine/FIRVulkanShaders_start/redesign.patch
	git mv source/engine/FIRVulkanShaders_start/firOctaveMultiply.comp source/engine/resource/vulkan/

Add resource/vulkan/firOctaveMultiply.comp to source/engine/engine.qrc, next to the others, raise
c_vulkanShaderVersion, and configure again if the build does not do it. Conflicts: as in step 1.

How it works, with Q = N / 4 and x the N / 2 real input samples of a block, zeros included:
- z[n] = x[2n] + i x[2n + 1] is what the input already looks like in memory. VkFFT transforms these Q
  complex values straight from the output of the filter before, and adds the zeros itself
  (performZeropadding). So there is no pack shader, and no real-to-complex step in VkFFT.
- The filter is kept as G = FFT(h even) + i FFT(h odd), N / 2 points each. Then the inverse FFT of
  X G, N / 2 complex points, has the even output samples in the real and the odd ones in the imaginary
  part: the output as it should be in memory. So there is no complex-to-real step either.
- firOctaveMultiply.comp does all that is in between. One lane reads Z at k and Q - k and makes the 4
  bins k, Q - k, Q + k and 2Q - k.
It is used when N is a power of 2, as in all chains of the player. Other sizes stay with the first
version: for N = 1536 the complex transforms gave wrong blocks in about 1 of 10 program starts on the Mac,
from a cause that was not found. Do not widen firVulkanIsComplex.

If this is no improvement on the RTX 2080 Super, log it, restore the first version, and go on from that.

### Ideas after that

Add to them and re-order them from the measurements:
- Do the first step of the inverse FFT in firOctaveMultiply.comp, which has Y[k] and Y[k + Q] of the
  product Y = X G at hand. For k < Q:
  A[k] = Y[k] + Y[k + Q] and B[k] = (Y[k] - Y[k + Q]) exp(i pi k / Q). The inverse FFTs of A and B, Q points
  each, are the values 2m and 2m + 1 of the N / 2 point one. VkFFT then does twice as many of half the
  size, which saves a pass for some L. firOverlapAdd.comp puts them together as it reads:
  sample i is in value n = i / 2, which is in A if n is even, else in B, at n / 2.
  exp(i pi k / Q) is the conjugate of the w^k in the table; w^(Q - k) = -conj(w^k).
- Barriers: VkFFT seems to end with one of its own, so ours after VkFFTAppend may be one too many. Gate
  C decides if it can go.
- Groups of 64 or 128 instead of 256 (if not tried in FIRVulkanConv step 5), for each shader on its own.
- firOverlapAdd.comp: separate dispatches, or loops without conditions, for the part with a tail and
  the part without; vec4 instead of float where L is a multiple of 4; the gain put in G.
- No copy of the tail: keep the inverse transforms of the call before, by using two X buffers in turn.
  This needs more memory, so BytesPerBlock changes.
- Specialization constants for N, L and M instead of push constants: one set of pipelines per size,
  which the driver can optimise. They go through the kept driver code like the others.
- G as two halves in the order in which it is read, or interleaved, so each lane reads one vec4.
- disableReorderFourStep of VkFFT: it leaves out the last sorting of the forward FFT and the first of the
  inverse. The multiply shader then has to find Z[k] and Z[Q - k] in that order. A lot of work: only if
  the FFTs of the largest L take most of the time.
- Less memory: packed and H are not needed by the complex transforms, so they could be made on the first
  use of plain mode. No speed here, but the player can then use larger batches. It counts as an improvement
  if both "all" ratios are at least 0.995 and BytesPerBlock can be lowered by 10 %. The formula has to
  cover all buffers that depend on the batch: check it with nvidia-smi for L = 2097152, batch 1 and 4.
Not allowed: changing the limits of the tests, less than 32 bit, work left for a later call that
CopyToHost would have to wait for, and results that depend on the batch size by more than rounding.

## Step 3 - The start of the player

The kept shaders have changed. Run the four starts of FIRVulkanConv step 4b again (speed_start) and
log them next to the old times. If a start with everything kept has become more than 20 % slower, say why.
Commit the log: "FIR Vulkan shaders step 3: start times"

## Step 4 - Final checks and the report

1. Clean up: only the winning implementation stays, in its place in the engine. No unused shader,
   function, pipeline or buffer, no switch between versions, no version numbers in names, comments that
   fit the code. Every .comp file is in engine.qrc and the reverse, and each one is loaded by an
   omegaVulkanMakePipeline call. These two are not slower versions and stay: the shaders of plain mode,
   and those for sizes that the winner cannot do (N not a power of 2).
2. "git rm -r source/engine/FIRVulkanShaders_start".
3. Build in Release. Gates A, B, C and D. compare.sh against build/vkshader/best: both "all" ratios
   within 0.99 to 1.01, so the clean-up has cost nothing.
4. FIRConvolutionAddOverlapVulkan.speed_filterBankChain twice, as in FIRVulkanConv step 5b, but without the
   CUDA block. Log the figures next to those of FIRVulkanConv_LOG.md, those of CUDA too.
5. Build everything in Debug and run gate A there.
6. "rm -rf build/vkshader": the copies and diffs of the slower versions. What was learned is in the log.
7. Write DONE as the first line of STATE.
Commit: "FIR Vulkan shaders step 4: final checks"
Then end the turn with a summary of at most 15 lines: the iterations with their ratios, the time of each
part before and after, the chain error before and after, the speed next to CUDA, and anything unfinished
or surprising.

## Not tested here

Windows (MSVC), AMD and Intel GPUs. Put this in STATE: "Not run: MSVC, AMD, Intel."

## Log format (source/engine/FIRVulkanShaders_LOG.md)

A STATE section first, REWRITTEN every step and iteration, at most 14 lines: DONE or the reason for
stopping (only when it applies); steps done and the next one; the counts of the gates; the best
version, its two "all" times, and how many iterations in a row had no improvement; the "Not run" line.
Then a table with one line per iteration: number, idea, both "all" ratios, result, commit.
Then one entry per step or iteration, APPENDED, at most 20 lines: what was done, the gates with pass and
fail counts, the fixes tried, and at most two lines of what was learned.
