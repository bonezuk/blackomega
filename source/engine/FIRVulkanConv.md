# Task spec: FIR overlap-add on the GPU with Vulkan (Linux and Windows)

Status: APPROVED by Stuart, 2026-12-30.
Read AGENTS.md and AGENTS.local.md first: their build, test, context and git rules apply
throughout.
Branch: vulkan_fft_sdmtrellis_1. Log: source/engine/FIRVulkanConv_LOG.md (format at the end).
Machine: the Linux computer with the RTX 2080 Super (8 GB).
Before this: source/engine/SDMTrellisCUDA_SM75.md, which must be DONE. After this: the trellis on
Vulkan (SDMTrellisVulkan.md), which uses the shared parts made here.

## Goal

1. A Vulkan version of FIRConvolutionAddOverlapCUDA: FIR filtering by FFT overlap-add on the GPU,
   plain and octave upscale, single blocks and batches. VkFFT does the FFTs where CUDA has cuFFT.
   Our own shaders do the rest.
2. The shared base for all Vulkan code of the engine: device, queue, memory, pipelines
   (OmegaVulkanCommon) and the files that keep the compiled shaders (OmegaVulkanStore).
3. A function for the start of the player, omegaVulkanPrepareShaders(), that sees to it in the
   background that all compiled shaders are there and right for this GPU and driver.

The code exists. It was written and tested outside the repository, on a Mac, where Vulkan runs on
top of Metal (MoltenVK). It is in source/engine/FIRVulkanConv_start/. This task puts it in place
and makes it work, right and fast, on a real Vulkan driver. That has NOT been tried yet: expect
small problems with the NVIDIA driver, GCC and Linux, and fix them in the code.

Agreed with Stuart:
- Samples are float in and out. Filter coefficients stay double.
- "Device memory" is an opaque handle. Calls return without waiting for the GPU;
  FIRConvAddOverlapVulkan_CopyToHost waits and copies.
- Only GPUs with Vulkan 1.3 and subgroups of 32. Elsewhere Init returns NULL: the caller uses the CPU.
- Vulkan is built by default on Windows and Linux, not on macOS. No Vulkan SDK is needed: volk
  loads Vulkan at run time, and glslang is part of the engine.
- Our shader sources are GLSL files in source/engine/resource/vulkan, listed in engine.qrc.
- Compiled shaders are kept in the folder "vulkan" inside SBService::applicationDataDirectory().
- omegaVulkanPrepareShaders() does nothing if CUDA or Metal is there, as the player then uses that.
- The unit tests compare with the CPU, so they need no CUDA. CUDA is only used here to compare speed.
- PCMToDSD and PCMUpscale are not connected to it. PCMToDSDTrellis is a later task.

## For Stuart, before the start

On the Linux machine, the Vulkan validation layer has to be installed. It is a package of the
distribution: vulkan-validationlayers (Debian, Ubuntu), vulkan-validation-layers (Fedora, Arch).
Step 0 stops without it. It is needed for this work only, not to build or run the player.
The first configure downloads VkFFT, volk, Vulkan-Headers and glslang from GitHub.

## How the session runs

One interactive opencode session does the whole task. Stuart watches it, but steps in only when
the task stops: do not ask questions, do not end the turn between steps.
- Do steps 0 to 6 in order. At the end of every step: update the log, commit with the message
  given there, go straight on.
- After a compaction, or if the session is resumed: read the log's STATE section, run
  "git log --oneline -8" and "git status --short", and carry on from there.
- Do not read the starting files from beginning to end: together they are about 3900 lines. Use
  grep -n, then read line ranges, when a step or a failure needs it.

STOP the task only for one of these. Write the reason in STATE, commit the log, end the turn:
1. Step 0 says so.
2. The build is still broken after 5 fixes that are really different from each other.
3. A test of the gate still fails after 5 different fixes.
4. A test that passed in step 0 fails, and 5 different fixes did not help.
5. The computer or the graphics driver crashes or hangs twice in the same step.

Never, to get a pass: loosen a limit, delete, skip or edit an existing test, or change what a new
test checks. Never work around a blocked git command. To undo your own uncommitted edits to a file
use "git restore <file>".

## Do not modify

- Any file with CUDA or Metal in its name, any .cu, .mm or .metal file, any test file that exists
  before this task.
- PCMToDSD*, PCMUpscale*, SDMTrellis*, FFTvDSP*, FFTRadix2*, and all FIRConvolutionAddOverlap* files
  but the two of step 1d.
- The FFTW and CUDA parts of source/engine/CMakeLists.txt.
- opencode.json, AGENTS.md, AGENTS.local.md, the specs, the other logs.

## How it works

- OmegaVulkanCommon: one device, one queue with a mutex, and one timeline semaphore for the process.
  Each submit gets the next number; waiting for a number waits for all work up to it.
- Every command buffer starts with a barrier for all compute and transfer work. So filters are
  chained on the GPU and the CPU waits only in CopyToHost.
- A filter has 3 command buffers, used in turn, and FFT plans for up to 8 batch sizes, made on first
  use. The filter's own spectrum is worked out on the CPU in double.
- One step: firPackInput pads the input, VkFFT transforms, firMultiply (plain) or
  firExpandAndMultiply (octave upscale, half size FFT) multiplies, VkFFT transforms back,
  firOverlapAdd adds the overlap.
- Sizes: N = L + M - 1 = f * 2^n, with f = 1, 3, 5 or 15 and n >= 3.
- OmegaVulkanStore keeps two files per GPU. shaders-*.bin has the SPIR-V, right for one version of
  the player, VkFFT and GPU. driver-*.bin has the driver's machine code, right for one driver
  version too. Each ends with a hash, so a damaged file counts as missing.
- VkFFT's shaders depend on the size and batch. The files remember which ones this computer has
  used, so after a driver update the start function can make the same ones again.
- omegaVulkanRemakeFFT is in FIRConvolutionAddOverlapVulkan.cxx, the only file that includes VkFFT.

THE LIMIT of the tests: |a - b| <= 4e-6 * max(1, P), P = the largest expected value; and the error
of the six filter chain below -110 dB. On the Mac: 0.04 to 0.11 of the limit, and -121.1 dB.

## The gate

Always with TIGER_DEBUG_BUILD=OFF (Release), timeout 600000, one program at a time, never two copies
of OmegaUnitTests at once. If AGENTS.local.md gives another path for the test program, use that.

A) the new tests:

	./Build/Omega/Release/OmegaUnitTests --gtest_filter='OmegaVulkan*:FIRConvolutionAddOverlapVulkan.*:-*speed_*' 2>&1 | grep -E '^\[  (FAILED|PASSED|SKIPPED)|Failure|TARGET|OmegaVulkan:|FIRConvAddOverlapVulkan:|tests ran' | head -60

B) the existing FIR code:

	./Build/Omega/Release/OmegaUnitTests --gtest_filter='FIRConvolutionAddOverlap*:-*Vulkan*:*speed_*' 2>&1 | grep -E '^\[  (FAILED|PASSED|SKIPPED)|tests ran' | head -60

C) gate A with the validation layer, which finds wrong use of Vulkan and missing barriers. Write
build/vkfir/set/vk_layer_settings.txt (build/ is not in git):

	khronos_validation.validate_sync = true
	khronos_validation.syncval_shader_accesses_heuristic = true
	khronos_validation.enable_message_limit = false
	khronos_validation.enables = VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT

	VK_LAYER_SETTINGS_PATH=$PWD/build/vkfir/set VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation ./Build/Omega/Release/OmegaUnitTests --gtest_filter='OmegaVulkan*:FIRConvolutionAddOverlapVulkan.*:-*speed_*' > build/vkfir/validation.txt 2>&1
	grep -E '^\[  (FAILED|PASSED|SKIPPED)' build/vkfir/validation.txt | head -20
	grep -oE 'SYNC-HAZARD[A-Z-]*|VUID-[A-Za-z0-9-]*' build/vkfir/validation.txt | sort | uniq -c | head -20

It passes if the tests pass and the last command prints nothing. A warning about the settings file itself
(VALIDATION-SETTINGS) is harmless: its last line is for older versions of the layer. Checking of synchronisation is off
unless this file turns it on; variables such as VK_LAYER_VALIDATE_SYNC do nothing. Never time
anything with the layer.

Expected in gate A, from the tests for wrong arguments and bad files: the lines "cannot do", "no
transform of N", "input must be", "noBlocks ... outside", "the input is the filter's own output",
"is damaged" and "cannot write".

A test that says SKIPPED because there is no suitable GPU has not passed: this machine has one.
stderr then says why ("OmegaVulkan: ... is not used: ...").

## Step 0 - Check the start

1. "git branch --show-current" prints vulkan_fft_sdmtrellis_1. "git status --short" prints nothing.
   The log source/engine/SDMTrellisCUDA_SM75_LOG.md has DONE in its STATE.
2. source/engine/FIRVulkanConv_start/ is there, with the folders cmake, inc, resource, src and test.
3. Log the output of these:

	nvidia-smi --query-gpu=name,driver_version,memory.total --format=csv
	cmake --version | head -1; gcc --version | head -1; git --version
	ls /usr/share/vulkan/explicit_layer.d /etc/vulkan/explicit_layer.d /usr/share/vulkan/icd.d /etc/vulkan/icd.d 2>/dev/null

   CMake has to be 3.22.1 or later. The lists must show an NVIDIA file and a file with
   "validation" in its name.
4. "git ls-remote --tags https://github.com/DTolm/VkFFT.git v1.3.4" prints one line (GitHub can be reached).
5. Build OmegaUnitTests in Release, run gate B and log the counts. This is the baseline.
STOP if: the branch is wrong, the CUDA task is not DONE, or something of 2, 3 or 4 is missing. Say
in STATE which package or file it is.
Commit the log: "FIR Vulkan step 0: baseline"

## Step 1 - Put the files in place and build

1a. Move the starting files, so nothing is left of that folder:

	mkdir -p source/engine/resource/vulkan
	git mv source/engine/FIRVulkanConv_start/inc/*.h source/engine/inc/
	git mv source/engine/FIRVulkanConv_start/src/*.cxx source/engine/src/
	git mv source/engine/FIRVulkanConv_start/test/*.cxx source/engine/test/
	git mv source/engine/FIRVulkanConv_start/resource/vulkan/* source/engine/resource/vulkan/
	git mv source/engine/FIRVulkanConv_start/cmake/*.cmake source/build/cmake/
	find source/engine/FIRVulkanConv_start -type d -empty -delete

1b. source/build/cmake/OmegaEnviroment.cmake, after the "if (OMEGA_USE_CUDA) ... endif()" that defines
OMEGA_CUDA, at the end of the file:

```cmake
# The Vulkan GPU code: built by default where there is no Metal. Needs no Vulkan SDK.
if (OMEGA_MACOSX)
	set(OMEGA_USE_VULKAN OFF CACHE BOOL "Build in Vulkan functionality")
else ()
	set(OMEGA_USE_VULKAN ON CACHE BOOL "Build in Vulkan functionality")
endif ()
if (OMEGA_USE_VULKAN)
	add_compile_definitions(OMEGA_VULKAN)
endif ()
```
1c. source/engine/CMakeLists.txt, after "target_link_libraries(engine PUBLIC FFTW::fftw3 FFTW::fftw3f)".
The file starts with a byte order mark: edit it in place, do not write it anew.

```cmake
# PRIVATE: no public header of the engine includes a Vulkan header.
if (OMEGA_USE_VULKAN)
    include(omegaVulkan)
    target_link_libraries(engine PRIVATE omega_vulkan)
endif ()
```
The .cxx files are found by the GLOB at the top, so configure again after step 1a.
source/build/cmake/omegaVulkan.cmake fetches the four libraries the way FFTW and cutlass are fetched.
vkfft-fixes.cmake, next to it, corrects a barrier in VkFFT that the validation layer complains about.

source/engine/engine.qrc, before the last line:

```xml
    <qresource prefix="/vulkan">
        <file>resource/vulkan/firCommon.glsl</file>
        <file>resource/vulkan/firPackInput.comp</file>
        <file>resource/vulkan/firMultiply.comp</file>
        <file>resource/vulkan/firExpandAndMultiply.comp</file>
        <file>resource/vulkan/firOverlapAdd.comp</file>
    </qresource>
```
source/test/CMakeLists.txt, after the "endif (OMEGA_USE_CUDA)" that adds the CUDA tests:

```cmake
if (OMEGA_USE_VULKAN)
	target_sources(OmegaUnitTests PRIVATE
		../engine/test/FIRConvolutionAddOverlapVulkanTest.cxx
		../engine/test/OmegaVulkanTest.cxx
	)
endif (OMEGA_USE_VULKAN)
```
1d. The spectrum of a filter. In source/engine/inc/FIRConvolutionAddOverlapFFTW.h, after fftLibraryName:

```cpp
/* The FFT of a filter, computed in double with FFTW: firCoeff padded with zeros to N, unscaled.
   spectrum gets N / 2 + 1 complex values. For the GPU code that has no double FFT. */
ENGINE_EXPORT bool firFilterSpectrumFFTW(const double *firCoeff, int firSize, int N, double *spectrum);
```
In source/engine/src/FIRConvolutionAddOverlapFFTW.cxx add #include <algorithm> and #include <vector>
to the includes at the top, and this at the end, after the last "template class ENGINE_EXPORT" line. It
is in this file because of s_plannerMutex: FFTW's planner is not thread safe.

```cpp
//-------------------------------------------------------------------------------------------

bool firFilterSpectrumFFTW(const double *firCoeff, int firSize, int N, double *spectrum)
{
	std::vector<double> in(static_cast<size_t>(N), 0.0);
	std::vector<double> out(static_cast<size_t>(N) + 2, 0.0);
	fftw_plan plan;
	{
		std::lock_guard<std::mutex> lock(s_plannerMutex);
		plan = fftw_plan_dft_r2c_1d(N, in.data(), reinterpret_cast<fftw_complex *>(out.data()), FFTW_ESTIMATE);
	}
	if(plan == NULL)
	{
		return false;
	}
	std::copy(firCoeff, firCoeff + firSize, in.begin());
	fftw_execute(plan);
	std::copy(out.begin(), out.begin() + (static_cast<size_t>(N / 2) + 1) * 2, spectrum);
	{
		std::lock_guard<std::mutex> lock(s_plannerMutex);
		fftw_destroy_plan(plan);
	}
	return true;
}
```
1e. Configure as AGENTS.local.md says, and build OmegaUnitTests in Release. Warnings in our own new files
have to be fixed, except -Wmissing-field-initializers for Vulkan structs; those in the libraries not. Then check that nothing of the libraries can be seen from
outside, as that would clash with the graphics driver:

	nm -DC --defined-only Build/Omega/Release/libengine.so | grep -iE ' (vk[A-Z]|glslang|volk|spv::)' | head

prints nothing.
Tests: 'OmegaVulkanStore.*' (no GPU needed) all pass, and gate B as in step 0.
Commit: "FIR Vulkan step 1: files in place, libraries, build"

## Step 2 - Right results on the GPU

Run gate A. Fix what fails, in the new files.
Where to look:
- "is not used: ..." comes from omegaVulkanMisses in OmegaVulkanCommon.cxx: check with the list of the
  GPU's features before changing a condition. The conditions themselves are agreed: do not drop one.
- "FFT N=... failed (...)" is VkFFT's own error text. Its configuration is in firVulkanMakeFFT.
- "OmegaVulkan: <file>: ..." is an error of the shader compiler, with the line.
- Wrong values in all tests: compare one block of a filter that is 1, 0, 0, ... first.
- Wrong values only now and then: a barrier. Run gate C at once, it says which.
Log the largest ratio to the limit of the tests (they print TARGET lines) and the chain error in dB.
Gates A and B pass.
Commit: "FIR Vulkan step 2: all tests pass on the RTX 2080 Super"

## Step 3 - The validation layer

1. Run gate C and fix every message. A message about VkFFT's own code: look first at how
   firVulkanMakeFFT calls it. If it really is VkFFT, add the correction to vkfft-fixes.cmake, never
   by hand in _deps.
2. Then prove that the check is on. Take out one barrier for a moment: the omegaVulkanBarrier(commands)
   at the end of firVulkanKernel in FIRConvolutionAddOverlapVulkan.cxx. Build, run gate C. It has to
   report SYNC-HAZARD messages (on the Mac: 1345; the tests themselves still passed). Take
   this barrier and no other: on the Mac, taking out the one after the forward FFT was not
   reported. Commit your fixes of 1 before this, then "git restore" the file and build.
   If it reports none, the settings file is not read: fix that, and do 1 again.
Gates A and C pass.
Commit what is not committed yet: "FIR Vulkan step 3: no validation messages"

## Step 4 - The kept shaders and the start of the player

4a. source/player/src/Main.cxx: include "engine/inc/OmegaVulkanShaders.h" after "engine/inc/Codec.h", and

	omega::engine::omegaVulkanPrepareShaders();	// right after WhiteCodecInitialize::start();
	omega::engine::omegaVulkanFinishShaders();	// right before WhiteCodecInitialize::end();

Both return at once if Vulkan is not built in. The first starts a thread, so the window opens as fast
as before; the second stops it, and what is not made then is made at the next start.

4b. Measure what it saves. The driver keeps shaders of its own, so turn that off:

	__GL_SHADER_DISK_CACHE=0 ./Build/Omega/Release/OmegaUnitTests --gtest_filter='OmegaVulkanShaders.speed_start' 2>&1 | grep -E 'TARGET files|BENCH|FAILED'

Its first line names the folder of the files. That folder belongs to the tests, not to the player.
Run it four times. Before each run, only in that folder:
- 1: delete shaders-*.bin and driver-*.bin (nothing kept)
- 2: delete nothing (everything kept)
- 3: delete driver-*.bin (as after a driver update)
- 4: delete nothing
Log the four pairs of times. On the Mac: 0.96 s, 0.29 s, 0.56 s and 0.30 s for the filters.
Runs 2 and 4 have to take less than half of run 1. If not, find out why: does run 2 still compile
(add a temporary fprintf where omegaVulkanFindShader returns nothing)?

4c. The whole player must build. Do not start it: this machine has CUDA, so the function does nothing there.
Gates A, B and C pass.
Commit: "FIR Vulkan step 4: shaders prepared at the start of the player"

## Step 5 - Speed

5a. For this step only, add the CUDA version to speed_filterBankChain in
FIRConvolutionAddOverlapVulkanTest.cxx, before the comment "The CPU:
FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat, the same batch.":

```cpp
#if defined(OMEGA_CUDA)
		// Temporary, for this task only: the CUDA filters, in double, on the same GPU.
		if(initCUDAOmega() >= 0)
		{
			FIRConvAddOverlapCuda_Data *dev[c_noStagesMax];
			for(int s = 0; s < noStages; s++)
			{
				dev[s] = FIRConvAddOverlapCUDA_InitBatch(fir[s], c_firSize[s], c_blockSize[s], batch);
				ASSERT_TRUE(dev[s] != NULL);
			}
			std::vector<tfloat64> out(batch * lastL);
			bool failed = false;
			const std::function<void()> runChain = [&]() {
				const double *buf = &inD[0];
				for(int s = 0; s < noStages && buf != NULL; s++)
				{
					buf = FIRConvAddOverlapCUDA_OctaveUpscale_ProcessBatch_Device(buf, batch, dev[s], s == 0);
				}
				failed = (buf == NULL)
					|| cudaMemcpy(&out[0], buf, out.size() * sizeof(tfloat64), cudaMemcpyDeviceToHost) != cudaSuccess;
			};
			const double ms = speedMsPerBlock(runChain, batch);
			EXPECT_FALSE(failed);
			fprintf(stdout, "BENCH device=cuda stages=%d batch=%d threads=1 ms_per_block=%.3f\n",
				noStages, batch, ms);
			for(int s = 0; s < noStages; s++)
			{
				FIRConvAddOverlapCUDA_Free(dev[s]);
			}
		}
#endif
```
with these after the other includes:

	#if defined(OMEGA_CUDA)
	#include "engine/inc/FIRConvolutionAddOverlapCUDA.h"
	#include "engine/inc/OmegaCUDACommon.h"
	#endif

5b. Run the optimised-build check of AGENTS.local.md, then, twice, as separate runs with nothing else
running:

	./Build/Omega/Release/OmegaUnitTests --gtest_filter='FIRConvolutionAddOverlapVulkan.speed_*' 2>&1 | grep -E 'BENCH|FAILED'

Log a table: stages, batch, ms per block for Vulkan, CUDA, CPU with 1 thread and CPU with all threads.
CUDA works in double here and Vulkan in float, so Vulkan should be the faster of the two. For
the player, 10 stages with batch 2 matters most, then 6 stages with batch 8.

5c. Try these, one at a time, each against the best so far. The figures that count are the two named
above. Keep a change if both runs are at least 2 % faster in one of them and not slower than 1 % in the
other, and gate A passes. Otherwise "git restore" the file. Commit each one that is kept.
1. The queue: the first family with compute, graphics or not, in place of compute without graphics.
2. c_firGroup and local_size_x: 64, then 128, in place of 256. Always change both.
3. c.coalescedMemory in firVulkanMakeFFT: 32, 64, 128 (VkFFT picks one itself when it is 0).
4. c.useLUT = 0. Only if the chain error stays below -110 dB.
5. One idea of your own, from what the measurements show.
A change of the VkFFT configuration needs a new number in c_vulkanShaderVersion
(OmegaVulkanShaders.cxx), or the kept shaders of the old one are used and nothing changes.
No more than these five: the time for the FFT is in VkFFT, and the trellis is the larger part.
There is no speed that has to be reached: a result slower than CUDA is logged, not a reason to stop.

5d. Take the CUDA block and its includes out of the test again.
Gates A and C pass.
Commit: "FIR Vulkan step 5: speed on the RTX 2080 Super"

## Step 6 - Final checks and the report

1. Clean up: no temporary output, comments that fit the code, tabs, no unused function.
   source/engine/FIRVulkanConv_start is gone.
2. Without Vulkan: configure build/vkfir/off with the same options as the Release folder plus
   -DOMEGA_USE_VULKAN=OFF, and build only the target engine there. Its libraries go to the same
   Build/Omega/Release, so build the normal Release again afterwards, all of it.
3. Gates A, B and C on that Release build.
4. Build everything in Debug and run gate A there.
5. Write DONE as the first line of STATE.
Commit: "FIR Vulkan step 6: final checks"
Then end the turn with a summary of at most 15 lines: test counts, the largest ratio to the limit, the
chain error in dB, the four start times, the speed table, what was changed in the starting
code and why, and anything unfinished or surprising.

## Not tested here

Windows (MSVC), AMD and Intel GPUs. Put this in STATE: "Not run: MSVC, AMD, Intel."

## Log format (source/engine/FIRVulkanConv_LOG.md)

A STATE section first, REWRITTEN every step, at most 14 lines: DONE or the reason for stopping (only
when it applies); machine, GPU, driver and compiler; steps done and the next one; the counts of
the gates; the best speed so far; the "Not run" line.
Then one entry per step, APPENDED, at most 20 lines: what was done, the gates with pass and fail
counts, the fixes to the starting code, and at most two lines of what was learned.
