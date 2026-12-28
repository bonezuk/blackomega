# SDMTrellisMetal LOG

## STATE

- Running.
- Machine: MacBookPro-M1Pro.
- Steps done: 0 to 3. Next: 4.
- Best version, Low and High: none yet. Iterations in a row without an improvement: 0.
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
