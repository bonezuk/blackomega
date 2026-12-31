# Log: FIR overlap-add on the GPU with Vulkan (task spec FIRVulkanConv.md)

## STATE

- Step 0 done (baseline), 2026-12-31. Next: step 1, files in place and build.
- Machine linux-i7-2600K, GPU RTX 2080 SUPER (8 GB), driver 620.85.02, Vulkan 1.4.357 via the NVIDIA ICD, GCC 15.2.0, CMake 4.2.3, validation layers 1.4.341 (installed before step 0).
- Branch here is origin/vulkan_fft_sdmtrellis_1: the sandbox name for the task branch (no branch named vulkan_fft_sdmtrellis_1 exists), as in the CUDA task. Tree was clean at start; SDMTrellisCUDA_SM75_LOG.md is DONE.
- Gate counts: B (existing FIR code) 66/66 at the baseline. Gates A and C not run yet: the Vulkan tests do not exist yet.
- Best speed so far: none, step 5 has not run.
- Not run: MSVC, AMD, Intel.

## Entries

### Step 0 - baseline (2026-12-31)

- Checks of the spec's step 0: tree clean at 7409c58 (the CUDA task's step 5 commit); CUDA log DONE; FIRVulkanConv_start/ there with cmake, inc, resource, src, test; CMake 4.2.3 (>= 3.22.1), GCC 15.2.0, git 2.53.0; nvidia-smi: RTX 2080 SUPER, 620.85.02, 8192 MiB.
- Vulkan: /etc/vulkan/icd.d/nvidia_icd.json present; /usr/share/vulkan/explicit_layer.d has VkLayer_khronos_validation.json (package vulkan-validationlayers 1.4.341.0-1, installed by Stuart before this step). vulkaninfo --summary: GPU0 NVIDIA GeForce RTX 2080 SUPER, Vulkan 1.4.357; GPU1 is an llvmpipe CPU device - the device selection must pick the NVIDIA one, it must not take the CPU device.
- git ls-remote --tags https://github.com/DTolm/VkFFT.git v1.3.4: one line, tag at 066a17c17068c0f11c9298d848c2976c71fad1c1. GitHub reachable.
- Release build: ninja reports no work to do (the tree is the one the CUDA task built). Gate B 'FIRConvolutionAddOverlap*:-*Vulkan*:*speed_*': 66 passed, 0 failed. This is the baseline the later steps must not change.
- Learned: the loader also sees llvmpipe; gates must never accept a SKIPPED "no suitable GPU" on this machine.