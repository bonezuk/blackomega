# PCMToDSDTrellisMetal LOG

## STATE

- Running.
- Machine: MacBookPro-M1Pro.
- Steps done: 0. Next: 1.
- Step 0 counts: gate A 47 passed, 1 failed (below); gate B 57 + 14 + 26 passed, 16 skipped (8 lane SIMD).
- Known failure, not a fault: PCM2DSDProcessor.runProcessorDSD64_192kHz_ContinuousParts opens
  D:\Development\Temp\dsd\chopin1.wav, which only Stuart's Windows machine has.
- Not run: CUDA, MSVC, GCC, real Intel Mac, other Apple GPUs, a real DAC.

## Step 0 - check the start (2026-12-29)

- Branch macos_fft_smdtrellis_1, clean apart from the spec. Gates A and B as in STATE.
- The failing test is left as it is. Step 3 adds one at 192 kHz with generated audio.
