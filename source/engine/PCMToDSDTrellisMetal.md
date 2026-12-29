# Task spec: Metal in PCMToDSDTrellis (macOS)

Status: APPROVED 2026-12-29.
Run by Claude Code. Read AGENTS.md and AGENTS.local.md first: their build, test and git rules
apply throughout.
Branch: macos_fft_smdtrellis_1. Log: source/engine/PCMToDSDTrellisMetal_LOG.md (format at the end).
Before this: FIRMetalConv.md and SDMTrellisMetal.md, both DONE.

## Goal

1. PCMToDSDTrellis converts on the GPU with Metal: the FIR filter bank of
   FIRConvolutionAddOverlapMetal, then the trellis of SDMTrellisMetal.
2. It is used by itself where it is available, as CUDA is. The player needs no change.
3. A pass that fails, with any compute method, gives silence and a log line. Playback goes on.
4. Two bugs fixed: the splice filter at 48 kHz rates, and the shutdown of PCMToDSD's threads.

Not in this task: Metal for PCMUpscale or for the plain PCMToDSD; a setting in the player; Metal 4;
the Qt 6 bundle script; faster kernels.

## Rules

- Do steps 0 to 8 in order. Every step ends with a build, its gates, a log entry and a commit.
- Stop and tell Stuart if: step 0 fails; a test from before this task breaks and 5 different fixes
  do not help; or a gate can only be passed by changing its limit.
- Never, to get a pass or a speed-up: loosen a limit, skip or weaken a test, or shorten a warm-up,
  an overlap or a path count.
- Files that may change: PCMToDSD.h/.cxx, PCMToDSDTrellis.h/.cxx and their tests; SDMTrellisMetal.h,
  .mm and its test (stopping, memory); SDMTrellis.h (a getter); CMake lists if a file is added.
  FIRConvolutionAddOverlapMetal.mm only for the handle leak found in step 7, as Stuart allowed.
  Nothing else: not the shaders, the other FIR code, SDMTrellisCUDA.*, PCMUpscale or the player.
- The CPU and CUDA paths do the same as before, apart from goals 3 and 4.
- Never run two copies of OmegaUnitTests, or a build and a timing, at the same time.
- Commits: stage files by name; never push. Message "PCMToDSDTrellis Metal step <n>: <what>", ending
  with the line Co-Authored-By: Claude Opus 5.6 <noreply@anthropic.com>

## Design

### Choosing Metal

- ComputeMethod gets e_computeMethodMetal = 2, on every platform.
- PCMToDSD::isComputeMethodAvailable(Metal) is false: the plain class cannot do it. PCMUpscale asks
  the same function, so it needs no change.
- PCMToDSDTrellis gets its own static isComputeMethodAvailable: true for Metal if both
  isSDMTrellisMetalAvailable() and FIRConvAddOverlapMetal_IsAvailable() are.
- The default constructor takes CUDA, then Metal, then the CPU. The other one takes what it is given
  and falls back to the CPU.
- If setting up Metal fails, initInterleaved says so on stderr and starts again with the CPU.

### Filter bank

- PCMToDSD gets m_filtersMetal next to m_filtersCUDA, inside OMEGA_MACOSX, with a branch wherever
  m_filtersCUDA has one: init, done, noFilters, filterTypeAtIndex.
- The batch is known before the filters are made, so that they are made once:
  FIRConvAddOverlapMetal_BatchForBudget with 256 MB per channel. That is 8 input blocks at DSD64 and
  1 at DSD512 and above, which costs little speed (measured: 1.2% of real time against 1.0% with 32
  at DSD64; 23.8% against 21.9% with 2 at DSD1024).

### A pass: processSDMTrellisMetal

The same steps as processSDMTrellisCUDA:
1. Take whole input blocks until there are m_noBlocks trellis blocks. Convert them to float.
2. Send them through the bank in batches, and each batch with sdmTrellisMetalCopyFIRToInput to its
   place in the input of the trellis. Nothing waits for the GPU here.
3. sdmTrellisMetalCalcBlockSize, make the output larger if needed, runSDMTrellisMetal,
   sdmTrellisMetalFindSplices, sdmTrellisMetalPackByBlock into the buffers of the output queue.
initSDMTrellisBlockMetal gets the base frequency. The numbers of blocks are multiples of
blocksPerInput(), which is at most 4, so a pass never has more than m_noBlocks.

### Blocks per pass and paths

| Rate | Blocks | Samples per block | Audio per pass | Paths | Load, stereo |
|------|--------|-------------------|----------------|-------|--------------|
| DSD64 | 32 | 131072 | 1.5 s | 32 | 12% |
| DSD128 | 64 | 131072 | 1.5 s | 32 | 19% |
| DSD256 | 128 | 262144 | 3 s | 32 | 25% |
| DSD512 | 256 | 262144 | 3 s | 32 | 43% |
| DSD1024 | 512 | 524288 | 6 s | 16 | 58% |

(Loads on an M1 Pro, 16 cores, measured in step 7: the highest of four runs. The estimates were 16, 22, 28,
42 and 57%.)
- 32 paths only if the estimated load stays at or below 60%, otherwise 16. As in the CUDA code, the
  question to the GPU is sdmTrellisMetalQueryBlockDimensions(noChannels, High), which is 192 here for
  stereo. 32 paths need at least 192 * load / 0.6 of it: 39, 61, 80 and 135 for DSD64 to DSD512. DSD1024
  always has 16. More channels, or a GPU with fewer cores, thus get 16 paths by themselves.
- Memory: halve the number of blocks, not below 64 (nor below the table), while the trellis input
  of all channels together is more than a quarter of what Metal recommends the program to use
  (recommendedMaxWorkingSetSize, through a new function in SDMTrellisMetal).
- requiredMultipler(), the passes held back until finalise: 2 on Metal at every rate. The other
  methods stay as they are.

### Stopping

Destroying the object waits for the pass that is running: up to 3.4 s at DSD1024, in which the player
would hang. So:
- runSDMTrellisMetal gets a last argument, const volatile bool *pIsRunning = nullptr. It keeps at most
  4 segments (about 30 ms each) committed ahead, and returns false soon after *pIsRunning is false.
- The pass also checks m_isRunning between filter batches and before each of its later stages.
- A pass that was stopped is not a failure: no silence, no log line.
Target: destroyed within 0.5 s at DSD1024 stereo, both channels together.

### A pass that fails

Now a failed pass returns false, its input blocks are gone and nothing goes to the output queue.
available() has counted them already, so pullInterleaved waits for ever. For all three methods:
1. The trellis fails: run it once more, from the same input and state. Both runSDMTrellisMetal and
   runSDMTrellis_V2 leave pBlock->trellis alone when they fail. (Not on the CPU, where it cannot fail.)
2. If that fails too, or another stage did: one output buffer of 0x69 for every input block the pass
   took, exactly as many bytes as it owed. Buffers it already had are used for this, not lost.
3. Before the next pass: make the filter bank anew and set the trellis back to its start. After a
   failure the filters can hold garbage for the next block. If this fails, that pass is silent too,
   and the one after it tries again.
4. One line on stderr per failed pass: method, stage, DSD rate, channel, blocks, how much audio is
   silent. One line when it works again.
0x69 has as many ones as zeros and is silence in either bit order; DoP markers are added later, as
always. There can be a click where silence starts and ends. That is accepted.

sdmTrellisMain does steps 2 to 4 for every method. The process functions only report how many input
blocks they took. Each stage that can fail is behind a small virtual function, so that a test can
derive a class and make it fail. In processSDMTrellisCUDA, outputCPUA and outputCPUB also leak when
packing fails: use std::vector.

### The two bugs

- initSDMCPU calls m_sdmTrellisBlock.setBaseFrequency(baseFrequency(m_inputFrequency)) before init.
  Until now 48, 96 and 192 kHz sources chose their joins with the filter for 44.1 kHz. SDMTrellis gets
  int baseFrequency() const, for the test.
- PCMToDSD::stopThreads waits for m_threadIDs[0] only (idx < 1). It must be both, as on Windows. The
  delta-sigma thread could otherwise use queues that are already freed.

## Tests

In PCMToDSDTrellisTest.cxx unless it says otherwise. The Metal ones skip without a suitable GPU.
1. sineResidual_*_Metal: the 20 combinations of rate and source, same limit as now, -75 dB.
2. Each of them also at most 3 dB worse in overall residual than the CPU's (known: -99 to -102 dB).
3. stereo_CPU, stereo_Metal: two objects fed from one interleaved buffer at the same time, a tone of
   its own in each channel, at DSD64 and DSD512, 44.1 and 192 kHz. Both channels within -75 dB of
   their own tone, so nothing of the other one either.
4. outputFormats_Metal: LSB, MSB, Int24 and Int32 hold the same DSD bits; the DoP markers alternate.
5. shortInputs_Metal: 1 sample, one input block, one block and a bit, and one pass and a bit, then
   finalise. The number of bytes is the same as on the CPU.
6. stopWhileRunning_Metal: destroyed at different times in a pass, at DSD64 and DSD1024, within 0.5 s.
7. failure_*: a derived class makes a stage fail in pass 2 of 4.
   - trellis once: the output is the same, bit for bit, as without a failure.
   - trellis twice, filter bank, splices, packing: pass 2 is all 0x69, the length is right, and from
     one block into pass 3 the windows are below -75 dB again.
   - every pass: everything is 0x69 and nothing hangs. Set-up fails: the CPU takes over.
   Silence for the CPU and Metal here; the same tests are written for CUDA.
8. choosesPathsAndBlocks: the rules above for 1, 2 and 6 channels and for 8, 10, 16 and 32 cores, with
   the core count and memory passed in, so that it needs no such GPU.
9. baseFrequency_CPU: 44100 for 44.1 to 176.4 kHz sources, 48000 for 48 to 192 kHz.
10. PCMToDSDTest.cxx, stopsBothThreads: started and destroyed in mid-stream 100 times; after
    stopThreads both thread IDs are 0.
11. PCM2DSDProcessor: the tests there now run on Metal by themselves. New: runProcessorDSD512, the
    way the player uses it.
12. SDMTrellisMetalTest: runStops, and runs with pIsRunning give the same bits as without.

## Gates

Release build of everything, no new warnings, then without speed_*:
A) PCMToDSDTrellis.*, PCMToDSD.*, PCM2DSDProcessor.*, PCMUpscale.*. Every step.
B) SDMTrellisMetalTest.*, FIRConvolutionAddOverlapMetal*, SDMTrellisBlock*. Steps 0, 4 and 8.
C) The Metal tests of this task and SDMTrellisMetalTest.* with MTL_DEBUG_LAYER=1
   MTL_SHADER_VALIDATION=1, as ONE process (see step 8 of SDMTrellisMetal_LOG.md). Steps 3, 4 and 8.
D) A under arch -x86_64: steps 3 and 8.
E) The new CPU and Metal tests, one per block shape, under Guard Malloc: steps 3, 5 and 8.

## Steps

0. Check the start: branch, clean tree apart from this spec, gates A and B (record the counts).
   Commit the spec with the log.
1. The two bugs, with tests 9 and 10.
2. Choosing Metal, the filter bank, blocks and paths. Test 8, and the bank against the CPU's: at most
   -110 dB difference for each source rate. The default stays the CPU until step 3 is done.
3. The pass, and Metal as the default. Tests 1 to 5 and 11.
4. Stopping. Tests 6 and 12. speed_Rates of the trellis within 3% of before.
5. Failures on the CPU and Metal. Test 7.
6. The same for CUDA. A commit with nothing else in it. NOT COMPILED AND NOT RUN here: check it by
   reading, and say so in the log and the report. Stuart runs on a CUDA machine:
	--gtest_filter='PCMToDSDTrellis.*'
7. Measure, with a new test speed_Chain for stereo at every rate: multiple of real time, time to the
   first pass, set-up time, memory. Correct the loads, the table and the limits for 32 paths if they
   are off by more than a tenth. If DSD1024 is below 1.3 times real time, stop and tell Stuart.
   Then 10 minutes of audio at DSD512 and DSD1024: no memory growth after the first passes, no failed
   pass. And 50 times set-up and destroy: no growth.
8. Final checks: Release, Debug and RelWithDebInfo build; gate A in Debug; all gates in Release. DONE
   in the log, and a report to Stuart.

## Not tested here

Step 6; MSVC and GCC; a real Intel Mac; other Apple GPUs, so also the choice of 16 paths on smaller
ones; the player with a real DAC, which Stuart should try at each rate the DAC takes.

## Log format

STATE first, rewritten every time, at most 15 lines: DONE or the reason for stopping; machine; steps
done and the next one; the counts of step 0; what was not run. Then an entry per step: what was done,
what was surprising, the gates with their counts.
