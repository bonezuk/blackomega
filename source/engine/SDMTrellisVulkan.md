# Task spec: the block trellis on the GPU with Vulkan (Linux and Windows)

Status: APPROVED by Stuart, 2026-12-30.
Read AGENTS.md and AGENTS.local.md first: their build, test, context and git rules apply
throughout.
Branch: vulkan_fft_sdmtrellis_1. Log: source/engine/SDMTrellisVulkan_LOG.md (format at the end).
Machine: the Linux computer with the RTX 2080 Super (8 GB).
Before this: source/engine/FIRVulkanShaders.md, which must be DONE. After this: the trellis in
the player (PCMToDSDTrellisVulkan.md).

## Goal

1. A Vulkan version of the V2 block trellis of SDMTrellisCUDA: PCM at the DSD rate in, packed DSD
   bytes out, for DSD64 to DSD1024. Two quality settings: Low keeps 16 paths and makes 32
   candidates per step, High keeps 32 paths and makes 64.
2. The fastest design for it on this GPU, found in measured iterations. Each one that is faster
   replaces the best so far. Stop after 3 iterations in a row without an improvement. At the end only
   the winning implementation is in the source code; all slower ones are deleted.
3. Its shaders are made and kept by omegaVulkanPrepareShaders(), like those of the FIR filters.

The code exists: source/engine/SDMTrellisVulkan_start/. It was written and tested outside the
repository, on a Mac, where Vulkan runs on top of Metal (MoltenVK). All its tests pass there and the
validation layer has nothing to say. It has NOT been tried on a real Vulkan driver, on Linux or with
GCC: expect small problems and fix them in the code.

Agreed with Stuart:
- The functions are those of SDMTrellisMetal.h, with Vulkan in the names.
- Only GPUs that can run the Vulkan FIR filters and have 8 and 16 bit integers. Elsewhere
  isSDMTrellisVulkanAvailable() is false and the caller uses the CPU.
- The unit tests compare with the CPU trellis. CUDA is only used here to compare speed.
- The player is not connected to it yet. PCMToDSDTrellis is the next task.

## How the session runs

One interactive opencode session does the whole task. Stuart watches it, but steps in only when
the task stops: do not ask questions, do not end the turn between steps.
- Do steps 0 to 7 in order. At the end of every step, and of every iteration: update the log,
  commit with the message given there, go straight on.
- After a compaction, or if the session is resumed: read the log's STATE section, run
  "git log --oneline -8" and "git status --short", and carry on from there.
- Do not read the starting files from beginning to end: together they are about 5500 lines. Use
  grep -n, then read line ranges. Only sdmStep.glsl (245 lines) and sdmRun.comp (188 lines) are worth
  reading as a whole, before step 6.

STOP the task only for one of these. Write the reason in STATE, commit the log, end the turn:
1. Step 0 says so.
2. The build is still broken after 5 fixes that are really different from each other.
3. Before step 6, a test of a gate still fails after 5 different fixes. (In an iteration this only ends
   the iteration: it is no improvement, undo it and go on with the next.)
4. The computer or the graphics driver crashes or hangs twice in the same step.

Never, to get a pass or a better figure: loosen a limit, delete, skip or edit an existing test, change
what a new test checks, change speed_Trellis or compare.sh after step 5, compute with less than 32 bit
floats, or keep fewer paths. Never work around a blocked git command. To undo your own uncommitted edits
to a file use "git restore <file>"; files that you added have to be deleted by name with rm.

## The files to change

- The new files that step 1 puts in place: SDMTrellisVulkan.h, SDMTrellisVulkan.cxx,
  SDMTrellisVulkanCommon.h, SDMTrellisVulkanTest.cxx, resource/vulkan/sdm*.
- source/engine/engine.qrc and one line in source/test/CMakeLists.txt.
- OmegaVulkanCommon.h and .cxx, OmegaVulkanShaders.cxx and FIRConvolutionAddOverlapVulkan.cxx: only what
  wiring.patch does, and fixes to that.
- The log. build/vksdm/ is a scratch folder, not in git.
Nothing else. In particular no file with CUDA or Metal in its name, no SDMTrellis file but those above,
no PCMToDSD* or PCMUpscale* file, no spec, no other log.

## How it works

The input of a run is divided into blocks that overlap. Each block is a trellis of its own that
starts early to warm up. Where two blocks overlap, the best place to go from one to the other is
searched for. Four shaders, run in this order by runSDMTrellisVulkan, ...FindSplices and ...Pack:
- sdmPartialSums.comp: the sum of the input of each block, as 64 bit integers with 62 fraction bits.
  From these sums every block knows what the first integrator of the modulator would be at its start.
- sdmRun.comp: the trellis, most of the time. A workgroup is one subgroup of 32 lanes, with one lane per
  path: one block with 32 paths, or two with 16. The step is in sdmStep.glsl. Its comments say how it
  works. The number of paths (NP) and the order of the trellis are specialization constants.
- sdmFindSplices.comp: one workgroup per splice. The lanes share the overlap, see its comment.
- sdmPack.comp: joins the blocks and makes bytes.
Around them:
- The steps are divided into segments of at most about 30 ms, one submit each, never more than two ahead
  of the GPU. Between two segments the paths are in the buffer "saved". So the desktop stays alive and a
  run can be stopped.
- The block data is ordinary memory for the caller. Every function copies it to the GPU, and what the
  shaders wrote back. The structures are declared twice, in SDMTrellisVulkan.h and sdmCommon.glsl.
- sdmTest*.comp run one function of the step at a time, for the unit tests. They are made when a test
  asks for them.
- SDMVulkanCommands in SDMTrellisVulkan.cxx has the command buffers and the timestamps.

Things that went wrong, or nearly, while this was written. Keep them in mind when you change a shader:
- "active", "invariant" and "sample" are reserved words in GLSL.
- Ballots, shuffles and barriers must be reached by all 32 lanes together. Vulkan does not promise what
  they do in a branch or loop that only some lanes enter. With 16 paths the two trellises of a subgroup
  can be at different points: that is why the search in sdmSelect goes on until both are done.
- Shared memory is not empty at the start. An entry of s_table can be an old one.
- With a subgroup size of 32 asked for, the workgroup size must be a multiple of 32.
- A dispatch can have no more than 65535 workgroups in a row: sdmPack.comp uses rows of 256.
- An edited shader is compiled again by itself: the key of a kept shader has the hash of its source.

## The gates

Always with TIGER_DEBUG_BUILD=OFF (Release), one program at a time, never two copies of OmegaUnitTests
at once. If AGENTS.local.md gives another path for the test program, use that. The expected counts are
those of the Mac.

A1) quick, timeout 600000. Expected: 40 passed.

	./Build/Omega/Release/OmegaUnitTests --gtest_filter='SDMTrellisVulkanTest.*:-*runBlock*:*stability*:*speed*:*runStops*:*pipeline*:*joinQuality*:*compareProcess*:*findSplice_*' 2>&1 | grep -E '^\[  (FAILED|PASSED|SKIPPED)|Failure|TARGET trellis|OmegaVulkan:|SDMTrellisVulkan:|tests ran' | head -40

A2) the whole trellis against the CPU, timeout 1800000, as the CPU has a lot to do. Expected: 21 passed.

	./Build/Omega/Release/OmegaUnitTests --gtest_filter='SDMTrellisVulkanTest.*runBlock*:SDMTrellisVulkanTest.*stability*:SDMTrellisVulkanTest.*runStops*:SDMTrellisVulkanTest.*pipeline*:SDMTrellisVulkanTest.*joinQuality*:SDMTrellisVulkanTest.*compareProcess*:SDMTrellisVulkanTest.*findSplice_*' 2>&1 | grep -E '^\[  (FAILED|PASSED|SKIPPED)|Failure|CPU vs|unstable|band error|stopped|a run that|OmegaVulkan:|SDMTrellisVulkan:|tests ran' | head -60

B) the FIR filters and the shared Vulkan code, timeout 600000. Counts as in step 0.

	./Build/Omega/Release/OmegaUnitTests --gtest_filter='OmegaVulkan*:FIRConvolutionAddOverlapVulkan.*:-*speed_*' 2>&1 | grep -E '^\[  (FAILED|PASSED|SKIPPED)|tests ran' | head -20

C) gate A1 with the validation layer. Write build/vksdm/set/vk_layer_settings.txt:

	khronos_validation.validate_sync = true
	khronos_validation.syncval_shader_accesses_heuristic = true
	khronos_validation.enable_message_limit = false
	khronos_validation.enables = VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT

	VK_LAYER_SETTINGS_PATH=$PWD/build/vksdm/set VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation ./Build/Omega/Release/OmegaUnitTests --gtest_filter='SDMTrellisVulkanTest.*:-*runBlock*:*stability*:*speed*:*runStops*:*joinQuality*:*compareProcess*:*freesItsMemory*' > build/vksdm/validation.txt 2>&1
	grep -E '^\[  (FAILED|PASSED|SKIPPED)' build/vksdm/validation.txt | head -20
	grep -oE 'SYNC-HAZARD[A-Z-]*|VUID-[A-Za-z0-9-]*' build/vksdm/validation.txt | sort | uniq -c | head -20

It passes if the tests pass and the last command prints nothing. A warning about the settings file itself
(VALIDATION-SETTINGS) is harmless. Never time anything with the layer.

D) a race or a read of unwritten memory may show only in some starts of the program:

	for i in $(seq 1 20); do ./Build/Omega/Release/OmegaUnitTests --gtest_filter='SDMTrellisVulkanTest.viterbi*:SDMTrellisVulkanTest.rank*:SDMTrellisVulkanTest.findDup*:SDMTrellisVulkanTest.runUnequal*:SDMTrellisVulkanTest.runContinues*:SDMTrellisVulkanTest.runInSegments*:SDMTrellisVulkanTest.inputFrom*' 2>&1 | grep -E '^\[  (PASSED|FAILED)'; done | sort | uniq -c

It passes if all 20 lines say "PASSED" with the same count. One failure in 20 is a failure: do not run it
again to get a pass.

A test that says SKIPPED because there is no suitable GPU has not passed: this machine has one.

## Step 0 - Check the start

1. The branch is vulkan_fft_sdmtrellis_1, "git status --short" prints nothing, and
   source/engine/FIRVulkanShaders_LOG.md has DONE in its STATE.
2. source/engine/SDMTrellisVulkan_start/ has compare.sh, wiring.patch and the folders candidates, inc,
   resource, src and test.
3. Build in Release. Gate B passes. Log its count.
4. From source/engine/SDMTrellisCUDA_SM75_LOG.md, copy the final speeds of the CUDA trellis to the log, and
   what was learned about this GPU in the iterations. From FIRVulkanShaders_LOG.md the same.
STOP if one of these is not so.
Commit the log: "SDM trellis Vulkan step 0: start"

## Step 1 - Put the files in place and build

	git mv source/engine/SDMTrellisVulkan_start/inc/*.h source/engine/inc/
	git mv source/engine/SDMTrellisVulkan_start/src/* source/engine/src/
	git mv source/engine/SDMTrellisVulkan_start/test/*.cxx source/engine/test/
	git mv source/engine/SDMTrellisVulkan_start/resource/vulkan/* source/engine/resource/vulkan/
	git apply --3way source/engine/SDMTrellisVulkan_start/wiring.patch

wiring.patch was made for the starting code of FIRVulkanConv, and applies to that of FIRVulkanShaders
iteration 1 too. If the FIR code has been changed in the same places, solve the conflict by hand. It does this:
- OmegaVulkanCommon: omegaVulkanMakePipeline takes specialization constants; new hasSmallInts,
  hasTimestamps, noSubgroups and omegaVulkanMemoryBudget().
- OmegaVulkanShaders.cxx: the start-up function makes the shaders of the trellis too.
- FIRConvolutionAddOverlapVulkan.cxx: omegaVulkanCopyFIROutput, a copy from a filter to the trellis on the
  GPU. And a correction: a filter whose output another filter still reads could be freed too early.
  Freeing it now waits for that run.

source/engine/engine.qrc, in the part with the prefix "/vulkan":

```xml
        <file>resource/vulkan/sdmCommon.glsl</file>
        <file>resource/vulkan/sdmStep.glsl</file>
        <file>resource/vulkan/sdmIntegrator.glsl</file>
        <file>resource/vulkan/sdmSplice.glsl</file>
        <file>resource/vulkan/sdmPartialSums.comp</file>
        <file>resource/vulkan/sdmRun.comp</file>
        <file>resource/vulkan/sdmFindSplices.comp</file>
        <file>resource/vulkan/sdmPack.comp</file>
        <file>resource/vulkan/sdmTestStep.comp</file>
        <file>resource/vulkan/sdmTestFirstIntegrator.comp</file>
        <file>resource/vulkan/sdmTestSpliceFilter.comp</file>
```
source/test/CMakeLists.txt: add ../engine/test/SDMTrellisVulkanTest.cxx to the Vulkan tests.

Configure again, as there are new .cxx files, and build OmegaUnitTests in Release. Warnings in our own new
files have to be fixed, except -Wmissing-field-initializers for Vulkan structs.
Gate B passes.
Commit: "SDM trellis Vulkan step 1: files in place, build"

## Step 2 - Right results on the GPU

Run gate A1 and fix what fails. Then A2. Where to look:
- "no 8 and 16 bit integers", "no pipeline for ...": isSDMTrellisVulkanAvailable and omegaVulkanMisses.
- The tests go from small to large: calculateStateAndCost, lowestCostAndOutputBit, findDuplicates,
  rankCandidates, viterbiStep, then whole runs. Fix the first one that fails first.
- Only runs with 16 paths wrong: the two trellises of a subgroup upset each other. Look for a subgroup
  operation in a branch.
- Right in one start and wrong in the next: gate C at once.
- runBlockTrellis compares with the CPU in the audio band. The bits differ from some point on, because the
  CPU computes the filter in a different order: that is expected.
- With 16 paths the modulator itself goes unstable now and then above a level of 0.8, on the CPU too. The
  tests take care of it.
Log what the "CPU vs Vulkan" lines, "unstable blocks" and "ended ... later" say. On the Mac: at most -101 dB
(DSD64) and -146 dB (DSD128); unstable at level 1.1 24 of 173 (CPU) and 79 of 692 (Vulkan) with 16 paths,
9 of 173 and 34 of 692 with 32; a stopped run ended within 53 ms.
Gates A1, A2, B and D pass.
Commit: "SDM trellis Vulkan step 2: all tests pass on the RTX 2080 Super"

## Step 3 - The validation layer

1. Run gate C and fix every message.
2. Then prove that the check is on. Take out one barrier for a moment: the omegaVulkanBarrier(commands) at
   the end of SDMVulkanBlockData::toDevice. Build, run gate C: it has to report SYNC-HAZARD messages
   (on the Mac 8 from runContinues and findSplice_Low alone). Commit
   your fixes of 1 before this, then "git restore" the file and build. If it reports none, the settings file
   is not read: fix that, and do 1 again.
Gates A1 and C pass.
Commit what is not committed yet: "SDM trellis Vulkan step 3: no validation messages"

## Step 4 - The kept shaders

The driver keeps shaders of its own, so turn that off:

	__GL_SHADER_DISK_CACHE=0 ./Build/Omega/Release/OmegaUnitTests --gtest_filter='SDMTrellisVulkanStart.speed_start' 2>&1 | grep -E 'BENCH|FAILED'

"OmegaVulkanShaders.speed_start" prints the folder of the kept files. Run the command above three times: with
shaders-*.bin and driver-*.bin deleted from that folder, then with nothing deleted, twice. Nothing writes the
files in the first run: run 'OmegaVulkanShaders.prepare' once after it, which does. Log the times. With
everything kept it has to take less than half of the first time. On the Mac: 0.127 s, then 0.021 s twice.
Commit: "SDM trellis Vulkan step 4: shaders kept"

## Step 5 - The measuring, and which design to start from

1. Run the optimised-build check of AGENTS.local.md, then:

	./Build/Omega/Release/OmegaUnitTests --gtest_filter='SDMTrellisVulkanTest.speed_*' 2>&1 | grep -E 'BENCH|FAILED'

   "BENCH trellis" is the speed of sdmRun.comp in million steps per second, for 128, 512 and 1024 blocks and
   for as many as fill the GPU. "BENCH rate" is the whole pipeline with the block counts of the player:
   the GPU's time for each of the four shaders, and wall_ms with all copies. Log both tables as version A.
2. Keep this version, and check that the copy uses its own library:

	mkdir -p build/vksdm && cp source/engine/SDMTrellisVulkan_start/compare.sh build/vksdm/
	rm -rf build/vksdm/best && cp -r Build/Omega/Release build/vksdm/best
	LD_LIBRARY_PATH=$PWD/build/vksdm/best ldd build/vksdm/best/OmegaUnitTests | grep libengine

   It must show build/vksdm/best. If not, add LD_PRELOAD="$1/libengine.so" to run() in compare.sh.
   Copies have to be 3 folders below the root of the repository, like this one: the test program looks
   for its files from there.
3. Compare it with itself. Pass a timeout of 1200000:

	bash build/vksdm/compare.sh $PWD/build/vksdm/best $PWD/Build/Omega/Release

   It prints a line for each number of paths and blocks. Two of them decide everything, the most demanding
   settings of the player: "paths=16 blocks=1024" and "paths=32 blocks=512". On the Mac all ratios were
   within 0.999 to 1.000 but for one of 1.018: the speed can differ from one start to the next. If one of the two
   is outside 0.99 to 1.01, compare again. The limit L for an improvement is 1.02, or 1 plus twice the
   largest deviation of the two seen in the second comparison if that is more. Log L.
Nothing else may run while measuring, and the validation layer must be off.
4. The speed of the CUDA trellis, for the log only:

	./Build/Omega/Release/OmegaUnitTests --gtest_filter='SDMTrellisCUDATest.virbertiComputeSpeedDSD256_V2_*' 2>&1 | grep -E 'Complete|FAILED'

   DSD/sec there is to be compared with "BENCH trellis" for the block count closest to its NumBlks.
5. Version B, the design of the CUDA trellis: one lane per candidate, so 32 lanes for 16 paths and two
   subgroups for 32, with the paths in shared memory in the order of their costs. On the Mac it is right,
   but 1.6 to 2.2 times slower with 16 paths and 3 to 5 times with 32. Shared memory and shuffles cost
   different amounts on NVIDIA, so measure it:

	cp source/engine/SDMTrellisVulkan_start/candidates/sdmRunCandidates* source/engine/resource/vulkan/
	git apply source/engine/SDMTrellisVulkan_start/candidates/candidates.patch

   Add sdmRunCandidates.glsl, sdmRunCandidates16.comp and sdmRunCandidates32.comp to engine.qrc. If the patch
   does not apply because of your fixes, make its two changes by hand. Build, gate A1, and compare.sh twice: A
   is build/vksdm/best, B is Build/Omega/Release.
   Not at least L in both runs for either deciding line: undo it. "git restore" SDMTrellisVulkan.cxx and
   engine.qrc, and rm the three files from resource/vulkan.
   At least L in both for one of them or both: keep it for that number of paths only. Choose the file and the
   blocks per workgroup by "paths" in SDMTrellisVulkan.cxx. Gates A2, C and D, and copy the build to
   build/vksdm/best. What the final design does not use is deleted in step 7.
6. "git rm -r source/engine/SDMTrellisVulkan_start". build/vksdm has its own compare.sh.
Commit: "SDM trellis Vulkan step 5: speed of versions A and B"

## Step 6 - The iterations

One iteration:
1. Pick the idea with the largest expected gain. Base it on something measured or counted, on what the CUDA
   task learned about this GPU, or on what NVIDIA's documentation says of Turing.
2. Write it and build. Then gate A1. What is not solved after 5 fixes ends the iteration.
3. Run compare.sh twice: A is build/vksdm/best, B is Build/Omega/Release.
4. It is an IMPROVEMENT if in both runs one of the two deciding ratios is at least L with at least 6 of 7
   wins, the other one is not below 0.99, and no other line is below 0.97.
   If it is better for one number of paths and worse for the other, choose by NP in the shader. NP is
   known when the driver compiles the shader, so the branch costs nothing.
5. Improvement: gates A2, C and D as well. If one fails and 5 fixes do not help, it is no improvement. Then
   copy the build to build/vksdm/best as in step 5. An improvement replaces the version before it: delete
   what it no longer uses in the same commit.
   No improvement: "git diff source/engine/resource source/engine/src source/engine/inc > build/vksdm/v<n>.diff",
   then "git restore" the files and rm those that the iteration added. "git status --short" must then show
   nothing but the log.
6. Log the idea, the reason, the two deciding ratios of each run and what was learned.
   Commit: "SDM trellis Vulkan iteration <n>: <idea>, <improved|no improvement>"
Trying different constants for one idea is one iteration, not several.
STOP iterating when 3 iterations in a row are no improvement, and go on with step 7. Version B of step 5
does not count.

If a function of sdmStep.glsl changes its parameters, change the call in sdmTestStep.comp too: what the
tests check stays the same.

Ideas. Add to them and re-order them from the measurements:
- The constants of the search in sdmSelect: c_sdmTries, c_sdmFirstStep and c_sdmSearchStep. They were
  measured on an Apple GPU. Count first how many tries a step takes, with a temporary counter.
- The second survivors through subgroupShuffle in place of s_nState and s_nPath. A lane with none finds
  the lane to read from as the n-th bit of "two". The same for s_costs and s_states in sdmDuplicates: then
  only the table is in shared memory. Shared memory was much faster than a shuffle from a lane that is
  only known at run time on the Apple GPU; on NVIDIA the two may be alike.
- The player has fewer blocks than this GPU has room for (1536 subgroups), so the time that one step
  takes matters more than the number of operations. Fewer barriers and fewer results that wait for
  each other: for example start sdmDuplicates before sdmLowestCost, or load the next sample early.
- subgroupAny in sdmSelect: each lane has the ballots of both trellises, so it can work out itself
  if the other one is done.
- The minimum with 32 paths by five fixed shuffles, or with 16 by subgroupMin over other values.
- In sdmDuplicates, a lane without a path writes to a spare entry behind the table, not in a branch.
- Shared memory of a workgroup: with 16 paths it is 2112 bytes with order 9. If a subgroup needs more than
  2048, fewer of them may fit on the GPU at a time. This only shows with a full GPU.
- With 32 paths 32 samples per read; the output word in shared memory instead of in every lane.
- fma() where the compiler does not use it by itself, and the filter coefficients in registers or as
  specialization constants.
- sdmFindSplices.comp, only if splices_ms is more than 5 % of the four in "BENCH rate" for DSD512: no energy
  for pieces that lie before the overlap, and the unit vectors in the first 8 lanes only. For this idea the
  figure that decides is splices_ms, at least 10 % lower in both of two runs.
Not allowed: other survivors than the cheapest NP that are left without duplicates, results that depend on
the segments or on the number of blocks, and a larger limit in a test.

## Step 7 - Final checks and the report

1. Clean up: only the winning implementation stays, in its place in the engine. No unused shader, function,
   structure or shared memory, no switch between versions, no version numbers or letters in names. The
   comment at the top of sdmStep.glsl says what was measured on this GPU. Every sdm file in resource/vulkan is
   in engine.qrc and the reverse, and each .comp file is used.
   If the design of version B won for a number of paths: its step goes into a .glsl file of functions like
   sdmStep.glsl, and sdmTestStep.comp runs those for that number of paths, with the same checks.
2. sdmTrellisVulkanQueryBlockDimensions: 1536 for 32 and 3072 for 16 paths are expected here (test
   queryBlockDimensions prints them). If the winner has other blocks per workgroup, correct it.
3. The segments: the speeds in sdmTrellisVulkanSegmentSteps are a guess for slow GPUs. Leave them, but
   log how long the longest segment takes here, with a temporary fprintf of the time
   that SDMVulkanCommands::wait adds: it must stay under 50 ms.
4. Build in Release. Gates A1, A2, B, C and D. compare.sh against build/vksdm/best: both deciding ratios
   within 0.98 to 1.02, so the clean-up has cost nothing.
5. The two tables of step 5.1 once more, and the start times of step 4. Log them next to the first ones and to
   those of CUDA.
6. Configure and build only the target engine with -DOMEGA_USE_VULKAN=OFF in build/vksdm/off, with the other
   options as in the Release folder. Its libraries go to the same Build/Omega/Release, so build the normal
   Release again afterwards, all of it: delete libengine first, as ninja does not notice.
7. Build everything in Debug and run gate A1 there.
8. "rm -rf build/vksdm". What was learned is in the log.
9. Write DONE as the first line of STATE.
Commit: "SDM trellis Vulkan step 7: final checks"
Then end the turn with a summary of at most 15 lines: test counts, the largest difference from the CPU in
dB, versions A and B, the iterations with their ratios, the speed table next to CUDA, the start times,
what was changed in the starting code and why, and anything unfinished or surprising.

## Not tested here

Windows (MSVC), AMD and Intel GPUs. Put this in STATE: "Not run: MSVC, AMD, Intel."

## Log format (source/engine/SDMTrellisVulkan_LOG.md)

A STATE section first, REWRITTEN every step and iteration, at most 14 lines: DONE or the reason for
stopping (only when it applies); steps done and the next one; the counts of the gates; L; the best
version, its two deciding speeds, and how many iterations in a row had no improvement; the "Not run" line.
Then a table with one line per iteration: number, idea, the ratios for 16 and for 32 paths, result, commit.
Then one entry per step or iteration, APPENDED, at most 20 lines: what was done, the gates with pass and
fail counts, the fixes tried, and at most two lines of what was learned.
