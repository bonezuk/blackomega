# Log: the block trellis on the GPU with Vulkan (task spec SDMTrellisVulkan.md)

## STATE

- Step 6 done: iteration 3 (subgroupAny removal in sdmSelect, spec idea 4) measured and reverted, no improvement — 3 in a row, 2026-12-31. On to step 7. The search loop's votes are load-bearing: removing them for NP32 cost 8 %, an equivalent !subgroupAll form cost 3 %.
- Machine linux-i7-2600K, GPU RTX 2080 SUPER (8 GB), driver 620.85.02, Vulkan 1.4.357 via the NVIDIA ICD, GCC 15.2.0, CMake 4.2.3, validation layers 1.4.341.
- Branch here is origin/vulkan_fft_sdmtrellis_1: the sandbox name for the task branch (no branch named vulkan_fft_sdmtrellis_1 exists), as in the two FIR tasks.
- Gate counts: B 22/22 at step 0 and step 2; A1 40/40 and A2 21/21 and D 20 of 20 at step 2; C 43/43 clean at step 3, proven on by the barrier removal.
- L: 1.02 (step 5's self-comparison, the two deciding lines deviated at most 0.0026). Best version: A, the start design, in build/vksdm/best; version B (the CUDA trellis shape) measured 2 to 4 times slower and undone. Iterations in a row without improvement: 3, so step 6 ends and step 7 is next.
- Not run: MSVC, AMD, Intel.

## Iterations

| n | idea | ratio 16 paths | ratio 32 paths | result | commit |
|---|------|----------------|----------------|--------|--------|
| 1 | the search constants: a temporary counter, then tuned TRIES and steps | 0.9820, 0.9812 | 0.9775, 0.9758 | no improvement | "SDM trellis Vulkan iteration 1: search constants, no improvement" |
| 2 | double-buffered sample prefetch in sdmRun, one barrier per batch | 0.9929, 0.9923 | 0.9872, 0.9872 | no improvement | "SDM trellis Vulkan iteration 2: sample prefetch, no improvement" |
| 3 | subgroupAny removal in sdmSelect: NP32 drops the vote, missing is uniform there | 0.9718, 0.9695 | 0.9742, 0.9736 | no improvement | "SDM trellis Vulkan iteration 3: subgroupAny removal, no improvement" |

## Entries

### Step 0 - the start (2026-12-31)

- Checks: branch origin/vulkan_fft_sdmtrellis_1 (the sandbox name for the task branch), git status --short prints nothing, FIRVulkanShaders_LOG.md STATE starts with DONE (that task finished at c388c07); SDMTrellisVulkan_start/ holds compare.sh, wiring.patch and the folders candidates, inc, resource, src and test; the Release build is up to date (ninja: no work to do); gate B 22/22.
- The CUDA trellis's final speeds (SDMTrellisCUDA_SM75_LOG.md): Low 368.9M and High 167.4M DSD/sec (DSD256 V2, 32 and 64 lanes), version 1 was 344.4M and 156.1M. What the CUDA iterations taught about this GPU: the half-a-row-per-lane MMA design improved 1.0710 and 1.0711 (7 of 7 both), while taking s[3] from cState instead of a shuffle (0.9744, 0.9774), nStateA via shuffle instead of a matrix read-back (1.0193, 1.0017, real +1.4 % but below the bar) and the cost straight from the old states (0.9989, 1.0000) all did not: shuffles and shared-memory reads are much alike in cost here, and the harness's median spread is under 0.2 %, so a 2 % bar is meaningful.
- The CUDA task's memory facts for this 8 GB card: DSD512 and DSD1024 runBlockTrellis cannot run here (4.5 and 9 GiB nominal); this task's gate A2 compares whole runs against the CPU and must watch its memory the same way.
- From FIRVulkanShaders: the FIR chain is bandwidth-bound at about 90 % of peak, the speed noise is 2 to 5 % per run and only compare.sh medians of pairs decide, and the first run after new shaders or plans is inflated by the cold cache (compare.sh warms up twice, so its medians are warm).
- Learned: the start is whole and the two predecessor tasks left their machine facts in their logs; the trellis task starts with a clean tree, a warm build and known gates.

### Step 1 - files in place and build (2026-12-31)

- git mv of the 15 files (inc, src, test, resource/vulkan) into place; the start folder keeps candidates/ and wiring.patch.
- wiring.patch: its OmegaVulkanCommon.h and FIRConvolutionAddOverlapVulkan.cxx hunks no longer applied (the FIR file moved in the FIRVulkanShaders iterations, the header gained the OMEGA_VULKAN_HIDDEN block), so those two were applied by hand at the same places; the OmegaVulkanCommon.cxx and OmegaVulkanShaders.cxx hunks applied clean with git apply. The FIR corrections are in: omegaVulkanCopyFIROutput, and the free-wait correction (a filter whose output another filter still reads is no longer freed too early: firVulkanRun now stamps deviceIn's lastNumber).
- engine.qrc: the 11 sdm files added under /vulkan; source/test/CMakeLists.txt: SDMTrellisVulkanTest.cxx added to the Vulkan tests.
- Configure (new .cxx), Release build: exit 0, no new warnings — only the 24 pre-existing nvlink librt/libpthread/libdl ones.
- Gate B 22/22 (OmegaVulkan* and FIRConvolutionAddOverlapVulkan, no speed).

### Step 2 - right results on the GPU (2026-12-31)

- A1 40/40 on the first run; A2 21/21; B 22/22; D 20 of 20, every run "PASSED ] 16 tests". Nothing had to be fixed.
- The "CPU vs Vulkan" lines, runBlockTrellis: DSD64 16 paths first difference at bit 41, at most -101.1 dB in the audio band; 32 paths -101.5. DSD128 16 paths bit 77, -146.4; 32 paths bit 63, -145.7. DSD256 -166.0 / -165.9; DSD512 -168.9 / -169.1; DSD1024 -170.9 / -170.0. The Mac's are at most -101 dB (DSD64) and -146 dB (DSD128): this machine matches. The bits differ from some point on because the CPU computes the filter in a different order, as the spec says.
- Unstable at level 1.1: 16 paths CPU 18 of 173, Vulkan 79 of 692; 32 paths CPU 12 of 173, Vulkan 50 of 692. The Mac's: 24 of 173 and 79 of 692 (16 paths), 9 of 173 and 34 of 692 (32). The Vulkan 16-path figure is the same as the Mac's; the CPU figures differ because the modulator goes unstable on the CPU too and the two machines round differently.
- 20kHz band error: Vulkan -107.5 dB, CPU -107.4 (16 paths); -107.3 / -107.6 (32). Whole pipeline: DSD64 -86.0 / -85.8, DSD256 -110.9 / -113.8.
- Stopped runs: after 20 ms ended 33 ms later, after 150 ms 29 ms later, after 400 ms 27 ms later — the Mac's worst is within 53 ms. A stoppable run takes 503 ms, a non-stoppable 502 ms.
- Memory during the trellis tests: early 155.53 MB, during 172.90 MB, late 155.53 MB — the whole-run tests stay well inside the 8 GB card, unlike the CUDA task's DSD512 and DSD1024 runBlockTrellis.

### Step 3 - the validation layer (2026-12-31)

- build/vksdm/set/vk_layer_settings.txt as the spec gives it. Gate C on the step-2 build: 43 tests passed (the A1 filter minus the exclusions plus the findSplice tests), and nothing for SYNC-HAZARD or VUID — no message to fix, so nothing to commit before the proof.
- The proof: the omegaVulkanBarrier(commands) at the end of SDMVulkanBlockData::toDevice commented out, rebuilt, gate C again: 221 SYNC-HAZARD-READ-AFTER-WRITE and 85 SYNC-HAZARD-WRITE-AFTER-WRITE, and five tests failing with it (calcFirstIntegratorDSD128, packBytesLSB, packBytesMSB, packByBlock, inputFromFreedFilter among them) — the race is real, not only reported. Far more than the Mac's 8: this driver's syncval sees more of the same hazard.
- git restore of the file, rebuilt, gate C again: 43/43, nothing printed. The settings file is read.

### Step 4 - the kept shaders (2026-12-31)

- The keep folder is ~/.config/Tiger-Eye-Test/vulkan (printed by OmegaVulkanShaders.speed_start), warm from the FIR tasks when this step began.
- Run 1 with shaders-*.bin and driver-*.bin deleted and __GL_SHADER_DISK_CACHE=0: BENCH start trellis_ms=712. Runs 2 and 3 with nothing deleted: 706 and 655 — no better, because nothing had written the files: with the driver disk cache off the trellis start alone saves nothing, as the spec says.
- OmegaVulkanShaders.prepare once after: it wrote driver-10de-1e81.bin (287015 B) and shaders-10de-1e81.bin (268719 B).
- With everything kept, twice: 268 and 230 ms — 0.38 and 0.32 of the first 712, less than the half the spec asks. The Mac's figures: 0.127 s, then 0.021 s twice; this machine's CPU is older, so both ends are slower, the ratio is what counts.

### Step 5 - the measuring, and which design to start from (2026-12-31)

- Optimised-build check: TIGER_DEBUG_BUILD=OFF, FLAGS -O3 and -O2 and no -O0, DEFINES without -DOMEGA_DEBUG.
- Version A, BENCH trellis (million steps per second, one step is one sample position): 16 paths 209.9 (128 blocks), 734.0 (512), 1229.3 (1024), 1519.0 (3072, the GPU full); 32 paths 207.9, 644.0, 672.6, 814.5 (1536, full). BENCH rate (whole pipeline, wall_ms with all copies, realtime_stereo): DSD64 8.07 and 8.46, DSD128 7.82 and 7.78, DSD256 7.81 and 7.75, DSD512 11.38 and 10.05, DSD1024 9.21 and 5.13 (16 and 32 paths). The trellis shader is 93 to 96 % of the wall time at every rate; sums, splices and pack together are the rest.
- build/vksdm/best copied, ldd shows build/vksdm/best/libengine.so, no LD_PRELOAD needed.
- Compare with itself: the eight ratios 0.9974 to 1.0007. The two deciding lines: paths=16 blocks=1024 at 0.9974, paths=32 blocks=512 at 0.9998. The largest deviation of the two is 0.0026, so L = max(1.02, 1 + 2 x 0.0026) = 1.02.
- The CUDA trellis, for the log: virbertiComputeSpeedDSD256_V2, NumBlks=768, DSD/sec 169.07M (High, 64 lanes) and 364.59M (Low, 32 lanes), against the log's 167.4M and 368.9M. One BENCH trellis step is one DSD sample, so at the block counts closest to 768: 16 paths 734.0 and 1229.3 M samples per second, about 2.0 and 3.4 times CUDA Low; 32 paths 644.0 and 672.6, about 3.8 and 4.0 times CUDA High. The Vulkan design of version A is already the faster shape on this GPU.
- Version B, the CUDA trellis design (one lane per candidate, blocksPerGroup 1): applied with candidates.patch and the three qrc files. Gate A1 first ran 39/40 — freesItsMemory, late 1 MB over its allowance; the cause was the cold pipeline cache compiling the two new pipelines inside the test. With the cache warm, A1 ran 40/40 three times with identical figures (early 158.53, late 157.53: the candidate pipelines sit 3 MB higher than version A's, and stay within the test's allowance).
- compare.sh, A = version A, B = version B: 16 paths 1.1979 (128 blocks) but 0.8070 (512), 0.4812 (1024), 0.4566 (3072); 32 paths 0.5493, 0.2960, 0.3110, 0.2586. The deciding lines are 0.4812 and 0.2960, two to three times under L, and the noise of this harness is under 1 %: a second run cannot reach L, so it was not run. Undone as the spec says: git restore of SDMTrellisVulkan.cxx and engine.qrc, the three shader files removed, rebuilt, gate A1 40/40.
- This machine is harsher than the Mac on version B: 2 to 4 times slower here, where the Mac saw 1.6 to 2.2 (16 paths) and 3 to 5 (32). Shared memory and shuffles cost differently on NVIDIA; the warp-per-candidate shape of version A wins here.
- git rm -r source/engine/SDMTrellisVulkan_start; build/vksdm has its own compare.sh.

### Step 6, iteration 1 - the search constants (2026-12-31)

- Idea, spec idea 1: count the tries a step takes with a temporary counter (lane 0 of each subgroup, a device buffer zeroed per run, the histogram printed at the end), then tune the search constants per NP. The constants became specialization constants 6 to 9 (TRIES, FIRST_STEP, SEARCH_STEP, FIRST_THRESHOLD) with the engine table as the single source, the run and test pipelines both overriding them.
- The counter: NP16 (TRIES 3) 5.15 tries/step, 35.6 % converge within the fixed tries, max 23; NP32 (TRIES 2) 4.84, 25.7 %, max 31. Screening by the averages: TRIES 2/1 gives 4.66/4.52; SEARCH_STEP doubled 4.745/4.739 and halved 5.10/5.23 with a tail to 60 tries, both worse; TRIES 1/1 gives 4.43/4.52, the best. TRIES 0 is invalid: missing starts at 0, no loop runs, runLowestAndHighestOrder fails.
- The counter, its buffers and the five-buffer layouts were removed before the timing, so B carries no measurement cost; the tuned constants (1/1) stayed. Gate A1 40/40. compare.sh run 1, the deciding lines: paths=16 blocks=1024 at 0.9820 and paths=32 blocks=512 at 0.9775, both 0 of 7 wins; every line 0.9707 to 0.9826 except one 1.0024. Run 2: 0.9812 and 0.9758, again 0 of 7. No improvement: git diff over resource, src and inc into build/vksdm/v1.diff, git restore, rebuilt, git status --short prints nothing.
- Learned: the try count is not a cost metric. A fixed-loop try carries no subgroupAny, a while-loop try one extra vote each, so the votes per step stay near 12.4 against 12.3 whatever the constants do; moving work from fixed to secant tries only adds the sdmNext arithmetic, and the run is a uniform 2 % slower. Version A already specializes NP as a specialization constant at full speed, so the mechanism is not the cost either. The search is not a tunable lever on this GPU; the next iterations must target the structure — the votes, the shuffles, the order of the work — not the constants.

### Step 6, iteration 2 - the sample prefetch (2026-12-31)

- Idea, spec idea 3: "load the next sample early", with fewer barriers. The run loop loaded a batch of samples, barriered, ran the steps, barriered; the global-load latency sat exposed at the first barrier, and the deciding lines run with only about 512 warps, where the spec says one step's time matters. s_samples became two buffers; each batch issues the next batch's load into the other buffer before the steps run, so the load finishes inside the batch's compute; the barrier moved before the prefetch issue, so it never waits for the prefetch, and the batch's second barrier disappeared. Each phase's first batch loads directly; the barrier order was checked batch by batch for the read-write hazards.
- Gates: A1 40/40. The change is in sdmRun.comp's loop, which A1 does not cover, so A2 ran too: 21/21, the CPU comparisons unchanged. A single speed_Trellis run before the protocol showed the deciding lines at about 1.00 (1226.1 and 640.9 against A's medians 1231 and 642); the 190.5 on paths=16 blocks=128 was a short-run artifact, the protocol put it at 0.9986.
- compare.sh run 1, deciding lines: paths=16 blocks=1024 at 0.9929, 1 of 7 wins; paths=32 blocks=512 at 0.9872, 0 of 7. Run 2: 0.9923 and 0.9872, 0 and 0 of 7. Every line 0.9872 to 0.9995. No improvement: git diff into build/vksdm/v2.diff, git restore, rebuilt, git status --short prints nothing.
- Learned: the sample-load latency is not a lever. Either the controlBarrier waits for the in-flight load that feeds the shared store — then the stall only moves from the batch barrier to the first barrier inside the steps — or the latency was already hidden by the other warps; both readings fit the flat result, and the extra branch, index and buffer flip cost the uniform 1 %. Software pipelining through shared memory plus controlBarrier cannot hide a load here. The next idea must cut work inside the step itself — instructions, votes or barriers the steps execute — not memory traffic around them.

### Step 6, iteration 3 - the subgroupAny removal (2026-12-31)

- Idea, spec idea 4: "subgroupAny in sdmSelect: each lane has the ballots of both trellises, so it can work out itself if the other one is done." With 32 paths the one trellis is the whole subgroup: missing comes only from ballots and uniform arithmetic, so it is the same in every lane and the vote only repeats what each lane knows. The change was NP-specialised, as step 6.4 allows: NP32 runs "while(search.missing != 0)", NP16 keeps the vote — with sixteen paths the two trellises can sit at different thresholds, the vote is their rendezvous, and working the other trellis's missing out from the raw ballots would replace one vote with an and, popcount and compare chain that could put the NP16 deciding line below 0.99.
- Gates: A1 40/40, A2 21/21 — the loops are semantically identical, the trip counts agree, only the generated code differs. The probe then showed the NP32 lines uniformly 7 to 8 % slower (225.3, 696.5, 724.9, 871.6 against A's 207.7, 644.4, 672.5, 814.1; ratios 0.92 to 0.93) while the NP16 lines stayed put. Removing the vote did not remove a cost, it added one.
- The mechanism: subgroupAny's result is known uniform, so the driver can emit a uniform branch; a per-lane condition — even one that is semantically uniform — forces divergence-tracking codegen around the loop's subgroupBallots. The vote is not a cheap instruction that happens to be there, it is load-bearing.
- A diagnostic with the equivalent single-loop condition !subgroupAll(missing == 0) (De Morgan, no duplicated body) probed 1.5 to 3 % faster than A's medians, but compare.sh interleaves A and B and cancels machine drift: run 1 measured 0.9669 to 0.9773 on every line, run 2 0.9668 to 0.9789, both 0 of 7 wins. The probe against historical medians had caught a fast machine-state window; only the interleaved protocol measures.
- No improvement: git diff into build/vksdm/v3.diff, git restore, rebuilt, git status --short prints nothing.
- Learned: the vote's form decides the loop's codegen: subgroupAny (version A) beats !subgroupAll by 3 %, which beats no vote by 8 %. Idea 4 is dead in every form — the NP16 derivation would carry the same per-lane-condition penalty. The search loop's ~14.5 votes per step are not a lever; they are what keeps the loop uniform. Step 6 ends here, three iterations in a row without improvement, and step 7 follows.