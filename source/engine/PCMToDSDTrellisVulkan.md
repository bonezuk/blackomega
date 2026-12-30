# Task spec: Vulkan in PCMToDSDTrellis (Linux and Windows)

Status: APPROVED by Stuart, 2026-12-30.
Read AGENTS.md and AGENTS.local.md first: their build, test, context and git rules apply
throughout.
Branch: vulkan_fft_sdmtrellis_1. Log: source/engine/PCMToDSDTrellisVulkan_LOG.md (format at the end).
Machine: the Linux computer with the RTX 2080 Super (8 GB).
Before this: source/engine/SDMTrellisVulkan.md, which must be DONE. This is the last task of the
Vulkan campaign.

## Goal

1. PCMToDSDTrellis converts on the GPU with Vulkan: the filter bank of FIRConvolutionAddOverlapVulkan,
   then the trellis of SDMTrellisVulkan.
2. Vulkan is used by itself, but only where neither CUDA nor Metal is available. The player needs no change.
3. The blocks per pass and the number of paths for each DSD rate, chosen from measurements on this GPU.
4. After the start-up function has run once, no track waits for a shader.

The code exists: source/engine/PCMToDSDTrellisVulkan_start/wiring.patch. It was written and tested outside
the repository, on a Mac, where Vulkan runs on top of Metal (MoltenVK). All its tests pass there and the
validation layer has nothing to say. It has NOT been tried on a real Vulkan driver, on Linux or with GCC:
expect small problems and fix them in the code.

Agreed with Stuart:
- Order: CUDA, Metal, Vulkan, CPU. ComputeMethod gets e_computeMethodVulkan = 3 on every platform.
- PCMUpscale and the plain PCMToDSD stay as they are: isComputeMethodAvailable(Vulkan) is false for both.
- The tests compare with the CPU. CUDA is only used here to compare speed.

## How the session runs

One interactive opencode session does the whole task. Stuart watches it, but steps in only when
the task stops: do not ask questions, do not end the turn between steps.
- Do steps 0 to 7 in order. At the end of every step: update the log, commit with the message given
  there, go straight on.
- After a compaction, or if the session is resumed: read the log's STATE section, run
  "git log --oneline -8" and "git status --short", and carry on from there.
- wiring.patch is long. Do not read it from beginning to end. After step 1 use grep -n Vulkan in the
  changed files, then read line ranges.

STOP the task only for one of these. Write the reason in STATE, commit the log, end the turn:
1. Step 0 says so.
2. The build is still broken after 5 fixes that are really different from each other.
3. A test of a gate still fails after 5 different fixes.
4. The computer or the graphics driver crashes or hangs twice in the same step.

Never, to get a pass or a better figure: loosen a limit, delete, skip or weaken a test, or shorten a
warm-up, an overlap or a path count. The only test to edit is choosesPathsAndBlocks_Vulkan, in step 4.
Never work around a blocked git command. To undo your own uncommitted edits to a file use
"git restore <file>"; files that you added have to be deleted by name with rm.

## The files to change

- PCMToDSD.h and .cxx, PCMToDSDTrellis.h and .cxx, PCMToDSDTrellisTest.cxx, PCMToDSDProcessorTest.cxx,
  OmegaVulkanShaders.h and .cxx.
- If a fault is found there: SDMTrellisVulkan.*, FIRConvolutionAddOverlapVulkan.*, OmegaVulkanCommon.*.
  Then also run their gates (step 2).
- The log. build/vkpcm/ is a scratch folder, not in git.
Nothing else. In particular no file with CUDA or Metal in its name, not PCMUpscale, PCMToDSDProcessor.h or .cxx, or
the player, no spec, no other log. The CPU, CUDA and Metal paths must do the same as before.

## How it works

It is the Metal version (source/docs/engine/PCMToDSDTrellisMetal.md, no need to read it) with other names:
- PCMToDSD has the filter bank: initFilterBankVulkan, processFilterBankBatchVulkan, freeFilterBankVulkan.
  filterTypesOfBank lists the filters of a conversion; init did that itself before.
- filterBatchForBudgetVulkan: how many input blocks the bank takes at a time, from 256 MB per channel. It is
  a power of 2, so that it divides the input blocks of a pass. Otherwise the last batch of every pass
  would need FFTs of another size, compiled while the music waits.
- PCMToDSDTrellis::processSDMTrellisVulkan is one pass: upscaleVulkan, runTrellisVulkan (a second try if it
  fails), findSplicesVulkan, packVulkan. The input goes to the GPU once and stays there until the packed
  bytes come back.
- A pass that fails gives silence and a line on stderr, as with the other methods. If Vulkan cannot be set
  up, for example for lack of memory, the CPU takes over and stderr says so.
- defaultsForVulkan has the table of blocks and paths. All channels must have the same number of blocks, so
  the memory of the GPU is asked for once per program: the free amount changes.
- omegaVulkanPrepareShaders() also makes every filter of the usual conversions once (filterShapesVulkan),
  which compiles their FFTs. The list of them is kept with the shaders, under the key "banks": it is done
  again only if the list or the shaders change.

The tests with Metal and Vulkan in their names share functions that take the compute method. The 20 sine
tests of Metal are 5 now, one per DSD rate, with the same checks and limits.

## The gates

Always with TIGER_DEBUG_BUILD=OFF (Release), one program at a time, never two copies of OmegaUnitTests
at once: they share a temporary folder. If AGENTS.local.md gives another path for the test program, use
that. A test that says SKIPPED because there is no suitable GPU has not passed: this machine has one.

A) Vulkan, timeout 1200000. Expected: 16 passed.

	./Build/Omega/Release/OmegaUnitTests --gtest_filter='PCMToDSDTrellis.*Vulkan*:-*speed_*' 2>&1 | grep -E '^\[  (FAILED|PASSED|SKIPPED)|Failure|from the CPU|took|worst window|tests ran' | head -80

B) the other methods and the classes around them, timeout 1800000. The same count as
   in step 0. The Metal tests do not exist here.

	./Build/Omega/Release/OmegaUnitTests --gtest_filter='PCMToDSD*:PCM2DSDProcessor.*:PCMUpscale.*:-*speed_*:*Vulkan*' 2>&1 | grep -E '^\[  (FAILED|PASSED|SKIPPED)|Failure|tests ran' | head -40

B2) the same classes without CUDA, so that the player's converter takes Vulkan by itself. Timeout 600000.

	CUDA_VISIBLE_DEVICES= ./Build/Omega/Release/OmegaUnitTests --gtest_filter='PCM2DSDProcessor.*:PCMToDSDTrellis.vulkanIsTheLastGPU' 2>&1 | grep -E '^\[  (FAILED|PASSED|SKIPPED)|Failure|Trellis: |tests ran' | head -40

   Known failures of step 0 are allowed. The lines "Trellis: Vulkan rate=..." must be there. If they are not, Vulkan was not used and the gate has
   not passed.

C) the validation layer. Write build/vkpcm/set/vk_layer_settings.txt:

	khronos_validation.validate_sync = true
	khronos_validation.syncval_shader_accesses_heuristic = true
	khronos_validation.enable_message_limit = false
	khronos_validation.enables = VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT

   Then, timeout 1800000. Expected: 8 passed.

	VK_LAYER_SETTINGS_PATH=$PWD/build/vkpcm/set VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation ./Build/Omega/Release/OmegaUnitTests --gtest_filter='PCMToDSDTrellis.stereo_Vulkan:PCMToDSDTrellis.failure_*Vulkan:PCMToDSDTrellis.shortInputs_Vulkan:PCMToDSDTrellis.stopWhile*Vulkan:PCMToDSDTrellis.prepared*:PCMToDSDTrellis.outputF*Vulkan:PCMToDSDTrellis.filterBank_Vulkan' > build/vkpcm/validation.txt 2>&1
	grep -E '^\[  (FAILED|PASSED|SKIPPED)' build/vkpcm/validation.txt | head -20
	grep -oE 'SYNC-HAZARD[A-Z-]*|VUID-[A-Za-z0-9-]*' build/vkpcm/validation.txt | sort | uniq -c | head -20

   It passes if the last command prints nothing. The layer makes everything slower: if the only failure is
   the 0.5 s of stopWhileRunning_Vulkan, and gate A passes, the gate has passed. Say so in the log.
   Never time anything with the layer.

## Step 0 - Check the start

1. The branch is vulkan_fft_sdmtrellis_1, "git status --short" prints nothing, and
   source/engine/SDMTrellisVulkan_LOG.md has DONE in its STATE.
2. source/engine/PCMToDSDTrellisVulkan_start/wiring.patch is there.
3. source/player/src/Main.cxx calls omegaVulkanPrepareShaders and omegaVulkanFinishShaders.
4. Build in Release. Run gate B. Log its count, and the names of tests that fail. A test that fails now is a
   known failure, for example one that opens a music file which only another computer has. Leave it alone.
   PCM2DSDProcessor.runProcessorDSD512 can fail here: it has too little audio for the long passes of CUDA. The
   patch of step 1 gives it more.
STOP if 1, 2 or 3 is not so.
Commit the log: "PCMToDSDTrellis Vulkan step 0: start"

## Step 1 - The patch

	git apply --3way source/engine/PCMToDSDTrellisVulkan_start/wiring.patch

It was made for the starting code of SDMTrellisVulkan. If OmegaVulkanShaders has been changed in the same
places since then, solve the conflict by hand. No new file, so no change to a CMake list.
Build everything in Release, the player too. Fix the warnings in the changed code.
Gate B: the same count and the same known failures as in step 0, but runProcessorDSD512 has to pass now.
Commit: "PCMToDSDTrellis Vulkan step 1: Vulkan as a compute method"

## Step 2 - Right results on the GPU

Run gate A and fix what fails. Then B2. Where to look:
- filterBank_Vulkan compares only the filters with the CPU. The limit is -110 dB, the Mac had -116 to -124.
- sineResidual_*: the whole chain, at most 3 dB worse than the CPU. If the filter bank is right and this is not,
  compare the numbers of samples: blocksPerInput() times m_outSamplesPerBlock is what one input block makes.
- preparedShaders_Vulkan: something was compiled in a pass that the start-up function had not made. Print
  the key in omegaVulkanKeepShader to see which.
- "Vulkan could not be set up" on stderr: no memory, or a filter that cannot be made.
- stopWhileRunning_Vulkan: 0.5 s. On the Mac at most 0.21 s.
If you had to change a file of SDMTrellisVulkan or FIRConvolutionAddOverlapVulkan, also run:

	./Build/Omega/Release/OmegaUnitTests --gtest_filter='SDMTrellisVulkanTest.*:OmegaVulkan*:FIRConvolutionAddOverlapVulkan.*:-*speed_*' 2>&1 | grep -E '^\[  (FAILED|PASSED|SKIPPED)|tests ran' | head -20

Gates A, B and B2 pass.
Commit: "PCMToDSDTrellis Vulkan step 2: all tests pass on the RTX 2080 Super"

## Step 3 - The validation layer

Run gate C and fix every message. That the check works was proved in the tasks before this one.
Gates A and C pass.
Commit: "PCMToDSDTrellis Vulkan step 3: no validation messages"

## Step 4 - Blocks and paths

The table in defaultsForVulkan (PCMToDSDTrellis.cxx) is a guess. Replace it by measurements. "load" is the part
of the time that two channels need: 60% leaves enough for the desktop and for slower moments.

1. Run the optimised-build check of AGENTS.local.md. Nothing else may run. Then twice, timeout 1200000:

	./Build/Omega/Release/OmegaUnitTests --gtest_filter='PCMToDSDTrellis.speed_Shapes_Vulkan' 2>&1 | grep -E 'BENCH|FAILED|could not'

   It tries 12 shapes (blocks and samples per block), each with 16 and with 32 paths. If one fails for lack
   of memory, take it out of the list for the rest of this step, and out of the choice.
   On the Mac twice as many blocks of half the size took the load at DSD64 from 16 to 9%.
2. For each DSD rate, with the higher load of the two runs:
   a. Leave out shapes that need more than 3500 MB (gpu_mb), or more than 5 s for first_pass_s.
   b. If a shape with 32 paths has a load of at most 60%, choose among those with 32 paths. Otherwise among
      those with 16.
   c. Of these take the one with the lowest load. If others are within 2 points of it, take the one of them
      with the shortest pass_audio_s: the music then starts sooner.
3. Write the choice into defaultsForVulkan: noBlocks, outSamplesPerBlock, and minForHigh, the size of GPU from
   which on there are 32 paths:

	minForHigh = 768 * (load of the chosen shape with 32 paths, in %) / 60, rounded up

   768 is what sdmTrellisVulkanQueryBlockDimensions(2, High) gives here; "max32=" in the line "Trellis: Vulkan
   rate=..." shows it. If it is another number, use that one. Do this for every rate, also where this GPU gets
   16 paths: a larger one then gets 32. Rewrite the comment above the switch: what was measured, on which GPU.
   The number of blocks must be a multiple of blocksPerInput().
4. The memory for the filter bank: speed_Chain_Vulkan twice, then c_filterBankMemoryVulkan in PCMToDSD.cxx from
   256 to 512 MB, and twice again:

	./Build/Omega/Release/OmegaUnitTests --gtest_filter='PCMToDSDTrellis.speed_Chain_Vulkan' 2>&1 | grep -E 'BENCH|FAILED'

   Keep 512 only if the load at DSD512 or DSD1024 is at least 5 % lower (a factor of 0.95) in both runs, and
   at no rate more than 2 % higher. Otherwise back to 256. If it stays 512, do step 3 of this list again with
   the new loads.
5. Correct the table of choosesPathsAndBlocks_Vulkan to the new rules. Work out the expected values by hand from
   the rules, not by copying what the function returns.
6. Speed next to CUDA, for the log only. The CUDA line has the shapes and paths that the CUDA code chooses:

	./Build/Omega/Release/OmegaUnitTests --gtest_filter='PCMToDSDTrellis.speed_Chain_*' 2>&1 | grep -E 'BENCH|FAILED'

If DSD1024 is below 1.3 times real time (realtime_stereo), go on, but say so in the first line of the final report.
Gates A and B2 pass.
Commit: "PCMToDSDTrellis Vulkan step 4: blocks and paths measured"

## Step 5 - The start of the player

The driver keeps shaders of its own, so turn that off:

	__GL_SHADER_DISK_CACHE=0 ./Build/Omega/Release/OmegaUnitTests --gtest_filter='PCMToDSDTrellis.speed_Prepare_Vulkan' 2>&1 | grep -E 'BENCH|FAILED'

prepare_ms is what the start-up function takes on its own thread, while the player is already on the screen.
set_up_ms is what a track then waits for, for one channel. Run it four times. The files are in the folder that
OmegaVulkanShaders.speed_start prints; it belongs to the tests, not to the player. Before each run, only there:
- 1: delete shaders-*.bin and driver-*.bin (the first start ever). On the Mac: 4776 ms.
- 2: delete nothing (every other start). 145 ms, and shaders_made=0.
- 3: delete driver-*.bin (after a driver update). 1116 ms.
- 4: delete nothing.
Runs 2 and 4 must say shaders_made=0 and take less than a quarter of run 1. If not, find out what is made again.
Log the four lines. set_up_ms of DSD1024 should be about the same in all four runs.
Commit: "PCMToDSDTrellis Vulkan step 5: start times"

## Step 6 - The long run

Timeout 1800000. It converts five minutes of stereo at DSD512 and at DSD1024, and makes 50 converters:

	./Build/Omega/Release/OmegaUnitTests --gtest_filter='PCMToDSDTrellis.speed_LongRun_Vulkan' 2>&1 | grep -E 'BENCH|FAILED|Failure|failed at'

No silent pass, no growth of the memory beyond the limits in the test. A growth that goes on with the number of
passes is a leak: find it.
Commit: "PCMToDSDTrellis Vulkan step 6: long run"

## Step 7 - Final checks and the report

1. "git rm -r source/engine/PCMToDSDTrellisVulkan_start".
2. Build everything in Release, no new warnings. Gates A, B, B2 and C, and the filter of step 2 for the trellis
   and the filters.
3. Without Vulkan: configure build/vkpcm/off with -DOMEGA_USE_VULKAN=OFF and the other options as in the
   Release folder. Build engine and OmegaUnitTests there. It writes to the same Build/Omega/Release, so
   afterwards delete libengine and OmegaUnitTests there and build the normal Release again, all of it.
4. Build everything in Debug, and run this there, timeout 1800000:

	--gtest_filter='PCMToDSDTrellis.filterBank_Vulkan:PCMToDSDTrellis.stereo_Vulkan:PCMToDSDTrellis.choosesPaths*'

5. "rm -rf build/vkpcm".
6. Write DONE as the first line of STATE.
Commit: "PCMToDSDTrellis Vulkan step 7: final checks"
Then end the turn with a summary of at most 15 lines: test counts and known failures, the table of blocks, paths
and loads next to CUDA, the start times, the memory growth, what was changed in the given code and why, and
anything unfinished or surprising. End with this, for Stuart:

	To hear Vulkan on this computer, start the player from a terminal with CUDA_VISIBLE_DEVICES= in front.
	The line "Trellis: Vulkan rate=..." shows that it is used. Try each rate the DAC takes, a change of
	track in the middle of a pass, and closing the player while it plays.

## Not tested here

Windows (MSVC), AMD and Intel GPUs, GPUs with less memory, and the player with a DAC. Put this in STATE:
"Not run: MSVC, AMD, Intel, the player."

## Log format (source/engine/PCMToDSDTrellisVulkan_LOG.md)

A STATE section first, REWRITTEN every step, at most 12 lines: DONE or the reason for stopping (only when it
applies); steps done and the next one; the counts of the gates and the known failures of step 0; the "Not run"
line. Then one entry per step, APPENDED, at most 20 lines: what was done, the gates with pass and fail counts,
the fixes tried, the tables of steps 4 and 5, and at most two lines of what was learned.
