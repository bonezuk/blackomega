# PCMToDSDTrellisMetal LOG

## STATE

- Running.
- Machine: MacBookPro-M1Pro.
- Steps done: 0 to 2. Next: 3.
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
