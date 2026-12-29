# PCMToDSDTrellisMetal LOG

## STATE

- DONE.
- Machine: MacBookPro-M1Pro.
- Steps done: 0 to 8. Next: none. Gate A in Debug was stopped part way by Stuart (step 8).
- Step 0 counts: gate A 47 passed, 1 failed (below); gate B 57 + 14 + 26 passed, 16 skipped (8 lane SIMD).
- Known failure, not a fault: PCM2DSDProcessor.runProcessorDSD64_192kHz_ContinuousParts opens
  D:\Development\Temp\dsd\chopin1.wav, which only Stuart's Windows machine has.
- Not run: CUDA, MSVC, GCC, real Intel Mac, other Apple GPUs, a real DAC.

## Step 0 - check the start (2026-12-29)

- Branch macos_fft_smdtrellis_1, clean apart from the spec. Gates A and B as in STATE.
- The failing test is left as it is. Step 3 adds one at 192 kHz with generated audio.

## Step 1 - the two bugs (2026-12-29)

- The CPU path tells its trellis the base frequency. PCMToDSD::stopThreads waits for both threads.
- Both tests failed before the fixes. Gate A: 49 passed, the known failure.

## Step 2 - choosing Metal, the filter bank, blocks and paths (2026-12-29)

- As in the spec. The Metal bank against the CPU's: -112.9 to -117.1 dB. The first version of that test
  had 3 blocks at DSD1024, all silent: ten filters delay the signal by 5 blocks. It has 12 now.
- Not in the spec: a retry of the trellis needs input that is known to be good, and runSDMTrellisMetal
  forgets what it knew. Step 3 adds sdmTrellisMetalWaitForInput, which waits for the filters and checks.
- Gate A: 52 passed, the known failure. The suites that read files must run alone: another program that
  starts empties the temporary folder they share.

## Step 3 - the pass, Metal as the default (2026-12-29)

- As in the spec. The 20 sine tests: overall residual within 0.1 dB of the CPU's, worst windows below -75 dB.
- PCMToDSDProcessor needs no change. From 96 kHz up it adds one part of padding (up to 512 frames, 10.7 ms)
  after the end of a stream, with the CPU as with Metal. Not in the files of this task: left as it is. The
  new 192 kHz test leaves the time of the last part out, as the existing one does.
- The rule "never two copies of OmegaUnitTests" was broken by gate A of step 2 and by a first gate A here,
  which ran shards side by side. The first was repeated in effect by the gate A below, in one process; the
  other was stopped. All gates are one process from here on.
- Gates, one process each: A 79 passed, the known failure. C 84 passed, no validation message. D (x86_64)
  79 passed, the known failure. E 9 passed.

## Step 4 - stopping (2026-12-29)

- runSDMTrellisMetal takes pIsRunning. 2 segments ahead, not the 4 the spec allows at most: with 4, runStops
  took 324 to 397 ms under shader validation, over its limit of 250. With 2 a run ends 20 to 30 ms after
  the flag, 120 to 190 under validation, and is as fast: 875 ms by the clock with the flag and without.
- Both channels destroyed in mid-pass: 0.04 to 0.18 s at DSD64 and DSD1024 (with 4 ahead; limit 0.5).
- speed_Rates within 0.1% of before.
- Gates: A 80 passed, the known failure. B 98 passed, 16 skipped. C 86 passed, no validation message.

## Step 5 - failures on the CPU and Metal (2026-12-29)

- As in the spec, with one addition: a new filter bank starts empty, and its delay (half a block per filter)
  would lengthen the silence by 3 (DSD64) to 5 (DSD1024) input blocks. So the last input blocks are kept, one
  per filter, and fed to the new bank first. The tone is clean from one input block into the next pass on.
- The failure tests spoil the input of the failing filter bank with 1.0e6, so they do show that it is remade.
- On CUDA a failed pass is still lost, as before; that is step 6.
- Gates: A 83 passed, the known failure. E 13 passed.

## Step 6 - the same for CUDA (2026-12-29)

- NOT COMPILED WITH CUDA AND NOT RUN. Checked by reading, and the CUDA branches of PCMToDSD.cxx,
  PCMToDSDTrellis.cxx and the test pass a syntax and type check against a stub cuda_runtime.h.
- Stuart, on a CUDA machine: --gtest_filter='PCMToDSDTrellis.*' (failure_CUDA is new).
- A pass now takes its input blocks from the queue first and then works on them, as Metal does. Remaking the
  filter bank frees the old one first, as the GPU may not have room for two. outputCPUA and outputCPUB are
  vectors, so they no longer leak.
- Gate A: 83 passed, the known failure (CPU and Metal: unchanged).

## Step 7 - measuring (2026-12-29)

- speed_Chain, stereo, lowest of four runs, times real time: DSD64 8.0, DSD128 5.3, DSD256 4.0, DSD512 2.3,
  DSD1024 1.7. First pass after 0.2, 0.3, 0.7, 1.3 and 3.6 s; set-up 0.1 to 0.45 s for both channels.
- Highest loads 12, 19, 25, 43 and 58%. The first three were estimated a tenth to a quarter too high: table in the
  spec and limits for 32 paths corrected (39, 61, 80; DSD512 stays at 135, its load would give 138). With
  that, 6 channels at DSD128 get 32 paths on 16 cores. Stereo does not change.
- The long runs found a leak: 1.9 MB per pass at DSD512, 4.7 at DSD1024, 8 to 16 MB per set-up. Every device
  run of a Metal FIR filter returned a new handle that nobody freed, and it kept command buffers alive. The
  header says the filter owns it; now it does. Outside the files of this task: Stuart allowed it. Own commit.
- New test filterBankMemory_Metal: 0.1 MB more after 3000 runs, 31.7 MB with the old filter code.
- 10 minutes of stereo after the fix: DSD512 1447 to 1465 MB, 2.0 times real time; DSD1024 4075 to 4109 MB, 1.65
  times. No silent pass. 50 set-ups, 10th to 50th: DSD1024 1173 to 1191 MB; DSD64 357 to 356 MB.
- Gates: A 84 passed, the known failure. B 98 passed, 16 skipped.

## Step 8 - final checks (2026-12-29)

- Release, Debug and RelWithDebInfo build, no new warnings in the changed files.
- Gates, one process at a time: A 84 passed, the known failure. B 98 passed, 16 skipped. C 89 passed, no
  validation message. D 84 passed, the known failure. E 13 passed.
- Gate A in Debug NOT FINISHED: stopped at Stuart's request after 24 of 85 tests, all 24 passed. Stuart runs it
  later, and takes care of the known failure (chopin1.wav).
