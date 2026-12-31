# Log: FIR overlap-add on the GPU with Vulkan (task spec FIRVulkanConv.md)

## STATE

- DONE. Step 6 done (final checks and report), 2026-12-31; the task is finished, all six steps committed.
- Machine linux-i7-2600K, GPU RTX 2080 SUPER (8 GB), driver 620.85.02, Vulkan 1.4.357 via the NVIDIA ICD, GCC 15.2.0, CMake 4.2.3, validation layers 1.4.341 (installed before step 0).
- Branch here is origin/vulkan_fft_sdmtrellis_1: the sandbox name for the task branch (no branch named vulkan_fft_sdmtrellis_1 exists), as in the CUDA task.
- Gate counts: Release A 22/22, B 66/66, C 22/22 with the layer and no SYNC-HAZARD or VUID messages; everything also built in Debug, gate A 22/22 there; the engine builds with OMEGA_USE_VULKAN=OFF too.
- Best speed: Vulkan 10 stages batch 2 = 5.229 ms/block and 6 stages batch 8 = 0.317 ms/block, 2.2x and 2.4x the CUDA times (11.470 / 0.751). No step 5 candidate was kept, so this is the step 5b baseline.
- Not run: MSVC, AMD, Intel.

## Entries

### Step 0 - baseline (2026-12-31)

- Checks of the spec's step 0: tree clean at 7409c58 (the CUDA task's step 5 commit); CUDA log DONE; FIRVulkanConv_start/ there with cmake, inc, resource, src, test; CMake 4.2.3 (>= 3.22.1), GCC 15.2.0, git 2.53.0; nvidia-smi: RTX 2080 SUPER, 620.85.02, 8192 MiB.
- Vulkan: /etc/vulkan/icd.d/nvidia_icd.json present; /usr/share/vulkan/explicit_layer.d has VkLayer_khronos_validation.json (package vulkan-validationlayers 1.4.341.0-1, installed by Stuart before this step). vulkaninfo --summary: GPU0 NVIDIA GeForce RTX 2080 SUPER, Vulkan 1.4.357; GPU1 is an llvmpipe CPU device - the device selection must pick the NVIDIA one, it must not take the CPU device.
- git ls-remote --tags https://github.com/DTolm/VkFFT.git v1.3.4: one line, tag at 066a17c17068c0f11c9298d848c2976c71fad1c1. GitHub reachable.
- Release build: ninja reports no work to do (the tree is the one the CUDA task built). Gate B 'FIRConvolutionAddOverlap*:-*Vulkan*:*speed_*': 66 passed, 0 failed. This is the baseline the later steps must not change.
- Learned: the loader also sees llvmpipe; gates must never accept a SKIPPED "no suitable GPU" on this machine.

### Step 1 - files in place, libraries, build (2026-12-31)

- 1a: git mv of the 17 start files into inc/, src/, test/, resource/vulkan/, cmake/. 1b: OMEGA_USE_VULKAN block in OmegaEnviroment.cmake. 1c: Vulkan block in engine/CMakeLists.txt (include(omegaVulkan) + PRIVATE omega_vulkan), engine.qrc resource, test/CMakeLists.txt Vulkan test sources. 1d: firFilterSpectrumFFTW declared in FIRConvolutionAddOverlapFFTW.h and implemented in .cxx (the code the spec gives).
- omegaVulkan.cmake: FetchContent Vulkan-Headers/volk/glslang at tag vulkan-sdk-1.4.370.0 and VkFFT v1.3.4; hidden-visibility presets for the fetched libs; vulkanheaders-fixes.cmake and vkfft-fixes.cmake PATCH_COMMANDs.
- Configure fix: CMake 4.2's FindVulkan and Qt 6.12's FindWrapVulkanHeaders both create an imported Vulkan::Headers target, which collides. vulkanheaders-fixes.cmake guards the alias; omega_vulkan now links Vulkan-Headers directly, not Vulkan::Headers. Counted as build-fix 1 of 5.
- Build: OmegaUnitTests 3036/3036, exit 0. Zero warnings from the new files (the 27 warnings are all pre-existing: Log.cxx, PListXMLParser, nvlink).
- nm check (spec :257) printed nothing after two fixes. (1) omegaVulkanBind matched only via the VkB of its demangled VkBuffer_T* parameter; it is engine-internal (header says other code must not include it, no test or player caller), so it gets a portable OMEGA_VULKAN_HIDDEN macro (__GNUC__ -> visibility("hidden"), empty on MSVC) on declaration and definition. (2) A weak DEFAULT-visibility glslang template symbol (_Map_base<...TBlockStorageClass>::operator[]) leaked from libglslang.a despite -fvisibility=hidden (GCC 15 system-header quirk, minimal-reproduced). Hidden with target_link_options --exclude-libs, one option per archive (a comma list excludes only the first name; repeated options accumulate; matched by basename, not full path). NOT ALL: libhwy.a is linked by the same rule and its symbols must stay. Linux only (GNU ld); MSVC exports nothing of a static lib by default, macOS ld has no such option.
- Tests: OmegaVulkanStore.* 6/6 (no GPU needed). Gate B 66/66, unchanged from the baseline.
- Learned: --exclude-libs matches by basename; CMake's LINKER: prefix passes it through verbatim; a comma-separated list in one --exclude-libs excludes only the first archive, so repeat the option per archive.

### Step 2 - right results on the GPU (2026-12-31)

- Gate A failed on freesItsMemory: early=60227584 B, late=62324736 B, delta exactly 2 MiB, the limit is early + 2 MiB exclusive - off by 1 byte.
- Traced with a temporary volk wrapper (env OMEGA_VULKAN_MEM_TRACE, removed before commit): the growth is driver-internal system memory (heap1), a step of +2 MiB at cumulative vkQueueSubmit ~256, ~9 submits per iteration (1 engine + ~8 VkFFT plan-creation transfers), independent of LUTs and host allocs. Each iteration made and destroyed 3 VkFFT plans, churning host-visible buffers and driver memory.
- Fix 1 (OmegaVulkanCommon.cxx): host-visible buffers are recycled by size (g_hostBufferCache, max 256); omegaVulkanFree hands them back still mapped instead of freeing; a real drop unmaps first (freeing mapped memory was also wrong before). Device buffers unchanged.
- Fix 2 (FIRConvolutionAddOverlapVulkan.cxx): finished VkFFT plans are pooled per (n, noBatch, isInverse), 4 per key. On take, real/bins are rebound and performBufferSetUpdate=1 is set on every axis of the plan's direction(s), so VkFFT rewrites the descriptor sets from the new handles at the next append (it clears the flag itself after; without this a pooled plan would write the OLD freed buffers - the engine's zeroed launch params never trip VkFFT's own pointer-comparison trigger). deleteVkFFT never frees user real/bins buffers, so pooling is safe. The pool is kept to the end on purpose (leaky static): its destructor would run after the Vulkan loader is gone and deleteVkFFT would segfault - the engine leaks the device the same way.
- Result: freesItsMemory delta 0, exit 0. Gate A 22/22, gate B 66/66 unchanged. Largest ratio to the limit: 0.108 (largeSizes); others 0.040-0.082. Chain error: -121.10 dB (limit -110).
- Learned: a static whose destructor calls into Vulkan must outlive the loader; VkFFT reads input/output handles at descriptor-update time, not append time.

### Step 3 - the validation layer (2026-12-31)

- Settings file written as the spec gives it: build/vkfir/set/vk_layer_settings.txt, the 4 khronos_validation lines (build/ is not in git).
- Gate C, part 1: 22/22 pass with VK_LAYER_KHRONOS_validation, and the SYNC-HAZARD/VUID grep prints nothing - no messages to fix, no source change. The only layer output is one VALIDATION-SETTINGS warning that the spec's own "enables" line is deprecated; the spec says it is harmless, and the deprecated setting takes precedence, so sync validation is on.
- Gate C, part 2, prove the check is on: took out the omegaVulkanBarrier(commands) at the end of firVulkanKernel and no other, built, ran gate C: 1182 SYNC-HAZARD-READ-AFTER-WRITE, every one "vkCmdDispatch(): READ_AFTER_WRITE ... reads VkBuffer ... previously written by another vkCmdDispatch" - exactly the missing barrier. The tests FAILED here rather than passing as on the Mac (1345 messages there): on this driver the race really corrupts the output, which is stronger proof. git restore + build, then gate C again: 22/22, no messages.
- Learned: the first gate C run died with "Unknown C++ exception ... environments or event listeners" - that is the missing LD_LIBRARY_PATH (plugins dlopen()ed by bare name), not the layer; always run with it.
- No code changed in this step, so the commit is the log only.

### Step 4 - the kept shaders and the start of the player (2026-12-31)

- 4a: source/player/src/Main.cxx - #include "engine/inc/OmegaVulkanShaders.h" after Codec.h; omega::engine::omegaVulkanPrepareShaders() right after WhiteCodecInitialize::start(); omega::engine::omegaVulkanFinishShaders() right before WhiteCodecInitialize::end(). Both no-op without Vulkan; the prepare thread does nothing where CUDA is, as here.
- 4b: optimised-build check passed first (TIGER_DEBUG_BUILD=OFF, FLAGS -O3 -O2 no -O0, no -DOMEGA_DEBUG). OmegaVulkanShaders.speed_start with __GL_SHADER_DISK_CACHE=0, four runs, folder /home/bonez/.config/Tiger-Eye-Test/vulkan (the tests' folder, named by the first line): 1 nothing kept: device 439 ms, filters 4188 ms; 2 everything kept: 309 / 969; 3 no driver cache: 336 / 3331; 4 everything kept: 309 / 960. Runs 2 and 4 are 23 % of run 1, under the half the spec asks. Run 3 shows the saving here is mostly the driver pipeline cache (driver-*.bin): the SPIR-V files alone still leave the driver compiling, 3331 ms against 4188.
- 4c: the whole player builds (target Omega, links clean); not started, this machine has CUDA so the prepare call does nothing there. Gates rerun: A 22/22, B 66/66, C 22/22 with no SYNC-HAZARD or VUID message.
- Learned: speed_start's folder belongs to the tests (applicationDataDirectory of Tiger-Eye-Test), not the player; deleting only driver-*.bin mimics a driver update and costs the most of the three kept states.

### Step 5 - speed on the RTX 2080 Super (2026-12-31)

- 5a: the spec's temporary CUDA block and its two includes added to speed_filterBankChain, before "The CPU:". 5b: optimised-build check passed first; two baseline runs, best of each (ms per block): Vulkan 6b1 0.549, 6b8 0.317, 10b1 5.411, 10b2 5.229; CUDA 1.688 / 0.751 / 12.555 / 11.470; CPU 1 thread 3.455 / 3.501 / 139.361 / 137.899; CPU all threads 6b8 1.828, 10b2 135.970. Vulkan is 2.2-2.4x CUDA on the two figures that count, the float-over-double win the spec expects.
- 5c: five candidates, each against the best so far and each gated; none kept, all git restored, so the engine code is unchanged and c_vulkanShaderVersion stays "shaders 1":
  1. queue family = first with compute, graphics or not (family 0, 16 queues) instead of compute-without-graphics (family 2, 8): slower in both runs, 10b2 5.293 / 5.327, 6b8 0.325 / 0.327.
  2. c_firGroup and local_size_x 64 then 128, both changed together: 10b2 5.251 / 5.316 and 5.286 / 5.240, never 2 % faster in both runs.
  3. c.coalescedMemory 32 / 64 / 128: all worse, best 10b2 5.250, 6b8 0.318.
  4. c.useLUT = 0: run 2 10b2 5.100 (2.5 % faster) but run 1 5.262 (0.6 % slower), fails the both-runs rule; the chain error was not reached.
  5. my idea from the measurements: the barrier after the overlap kernel is the last command of the command buffer, nothing in the buffer reads out after it, and the chained stages read out across command buffers on the one shared queue, so it is redundant. Removed it behind a sync flag on firVulkanKernel (false only for overlap): gate C 22/22 with zero SYNC-HAZARD, proving it was dead weight. Timed twice, 10b2 5.500 / 5.237 and 6b8 0.322 / 0.317 - neither run 2 % faster, neutral within the 2-5 % run-to-run noise. Restored.
- 5d: CUDA block and includes taken out again (git restore of the test); gates A 22/22 and C 22/22 with no hazard. The best speed stands at the 5b baseline; the trellis of the next task is the larger part.
- Learned: on this driver the compute-only queue family is slower than the graphics+compute one for these small submits, and a trailing barrier in a command buffer is safe to remove but bought no time here.

### Step 6 - final checks and the report (2026-12-31)

- 1: cleanup checked - the Vulkan sources carry no temporary output or markers (only stderr error handling), no unused function, FIRVulkanConv_start/ has been gone since step 1.
- 2: build/vkfir/off configured with the Release options plus -DOMEGA_USE_VULKAN=OFF; target engine built there, 2524/2524: OMEGA_VULKAN is not defined, the Vulkan bodies compile to nothing and libengine.so keeps only the three stubs the player calls. The full Release was rebuilt afterwards (144 targets, Omega and OmegaUnitTests fresh, 17 Vulkan symbols back in libengine.so).
- 3: gates on that Release build: A 22/22, B 66/66, C 22/22 with the layer and zero SYNC-HAZARD or VUID messages.
- 4: everything built in Debug (3142 targets, TIGER_DEBUG_BUILD=TRUE confirmed in the cache); gate A 22/22 there.
- Learned: the off-build writes its libraries into the same Build/Omega/Release, so the normal Release must be rebuilt after it; the #if defined(OMEGA_VULKAN) guards plus the three stubs are what let the player link without Vulkan.