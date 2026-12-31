# Log: FIR overlap-add on the GPU with Vulkan (task spec FIRVulkanConv.md)

## STATE

- Step 1 done (files in place, libraries, build), 2026-12-31. Next: step 2, gate A, right results on the GPU.
- Machine linux-i7-2600K, GPU RTX 2080 SUPER (8 GB), driver 620.85.02, Vulkan 1.4.357 via the NVIDIA ICD, GCC 15.2.0, CMake 4.2.3, validation layers 1.4.341 (installed before step 0).
- Branch here is origin/vulkan_fft_sdmtrellis_1: the sandbox name for the task branch (no branch named vulkan_fft_sdmtrellis_1 exists), as in the CUDA task.
- Gate counts: B (existing FIR code) 66/66, unchanged from the baseline. OmegaVulkanStore.* 6/6. Gate A not run yet: step 2. Gate C not run yet.
- Best speed so far: none, step 5 has not run.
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