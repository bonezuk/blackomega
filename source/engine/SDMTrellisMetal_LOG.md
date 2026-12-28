# SDMTrellisMetal LOG

## STATE

- Running.
- Machine: MacBookPro-M1Pro.
- Steps done: 0 to 4. Next: 5.
- Best version, Low and High: V1, not timed yet. Iterations in a row without an improvement: 0.
- Step 0 count: gate A 132 passed, 0 failed, 16 skipped (8 lane SIMD, not supported on this CPU).
- Not run: MSVC, GCC, real Intel Mac, other Apple GPUs, and the CUDA fixes of step 1.

## Iterations

| No. | Idea | Low ratio | High ratio | Result | Commit |
|-----|------|-----------|------------|--------|--------|

## Step 0 - check the start (2026-12-28)

- Branch macos_fft_smdtrellis_1, tree clean, spec already committed (f911276), Metal compiler works.
- First gate A: 131 passed, 1 failed, FIRConvolutionAddOverlapFFTWFloat.filterBankQtConcurrent, which
  fails at random (12 of 40 runs, every time by rounding only, about 1e-6).
- Cause: on macOS these filters use vDSP by default. vDSP_DFT_Execute rounds differently when its work
  buffer is not on a 64 byte boundary, and the scratch vector in FFTvDSP.mm was only sure of 16.
- Fixed in FFTvDSP.mm with Stuart's agreement, in a commit of its own. The test: 0 of 40 runs fail.
- Gate A: 132 passed, 0 failed.
- Gate A runs the suites that read files alone, and then the SDMTrellisBlock suites, which use no files,
  as 5 shards (allowed by AGENTS.local.md). The shards must be started one after the other: all copies
  delete and create the same temporary folder while they start.

## Step 1 - the two CUDA fixes (2026-12-28)

- SDMTrellisCUDATest.packBytesMSB passes isLSB = false. initSDMTrellisBlockCUDA passes baseFrequency to
  its call for the CPU copy. New test SDMTrellisCUDATest.initBlockOnDeviceKeepsBaseFrequency.
- NOT COMPILED AND NOT RUN: no CUDA here. Checked by reading; the Release build here is not affected.
- Stuart runs on a CUDA machine:
  --gtest_filter='SDMTrellisCUDATest.packBytes*:SDMTrellisCUDATest.initBlockOnDevice*'

## Step 2 - the shared device and queue (2026-12-28)

- New inc/OmegaMetalCommon.h and src/OmegaMetalCommon.mm: omegaMetalDevice(), omegaMetalQueue().
  FIRConvolutionAddOverlapMetal.mm uses them; nothing else in it changed.
- Gate A: 132 passed, 0 failed.

## Step 3 - structures, set-up, integrator sums (2026-12-28)

- New SDMTrellisMetal.h, .mm, .metal, SDMTrellisMetalCommon.h, SDMTrellisMetalTest.metal and .cxx. The
  shaders include SDMTrellisMetal.h, so the CPU and the GPU use one definition of the structures.
- The trellis data holds only the 32 survivors, not the 64 candidates of the CUDA struct.
- Gate B: 10 passed. Gate C: 10 passed, no validation messages.

## Step 4 - version 1 of the trellis (2026-12-28)

- SDMTrellisMetal_V1.metal: the step as functions, one per test. SDMTrellisMetalKernels.h: the kernel
  that runs it, and the test kernels, compiled for every version. Segments of about 30 ms.
- First gate B: 40 of 41. runBlockTrellisDSD512_Low failed: with 16 paths the modulator itself goes
  unstable now and then at full scale. Metal lost block 9 and the CPU block 17. Metal alone, blocks lost of
  865 at DSD512: level 1.0 4, 0.95 1, 0.9 1, 0.8 0. At level 1.1: CPU 25 of 173, Metal 18. 32 paths: none.
- Stuart's decision: Low block tests at level 0.8, limit unchanged, and a new test
  stabilityAtHighLevel_Low (CPU 24 of 173, Metal 77 of 692).
- For Stuart: this concerns the Low setting of the CPU, and by design CUDA, versions too.
- Gate B: 42 passed. Gate C: 42 passed, no validation messages. Worst difference from the CPU -100.7 dB
  at DSD64, below -145 dB from DSD128 up.
