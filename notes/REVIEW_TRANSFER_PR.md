# Review — transfer PR `prod/xfer-main` (unite / union_transfer)

Head `8c99539f` (6 commits), actual diff base `origin/main` `f1595eb3` (`git -C $R/repo diff origin/main...prod/xfer-main`: 28 files, +3379 / -723).
Date 2026-11-28. Machine: 4x RTX PRO 6000 (P2P only inside pairs 0-1 and 2-3), Xeon 8559C (AVX-512), 96 cores, release build, TPC-H SF1000, config untouched.
Reviewed binaries: `$R/wt-xfer` (head), `$R/wt-main` (base), both built by the author and reused read-only; probes built in `$R/wt-review-xfer` (branch `review/xfer` `07555c4c` = head + probes only).
Independence: one reviewer for correctness / probes / measurement; two read-only subagents (design + docs + hygiene; stack rebase). Their consequential claims were re-checked where the report says "verified".

**Decision: approve the code (no correctness, lifetime or leak defect found; headline reproduced). Changes requested before the PR is opened: F1 (tests), F5 (contract text); human decision needed on F2-F4 (ownership of the helper threads, interface width, PR split).**
Nothing here authorizes a merge.

## Ranked issues

| Rank | ID / title | Priority | Category | Group | Reachability | Evidence | Impact |
|---|---|---|---|---|---|---|---|
| 1 | F1 `unite` is never called directly by a test; several of its own dimensions are untested | P2 | test-rigor | tests | default | static + probes run | A wrong slot / window / shape change would pass the suite |
| 2 | F2 Helper threads are a process singleton owned by a default member of the memory manager | P2 | design | production | default | static | 7 threads on every manager; hidden lifetime and CPU-placement rules |
| 3 | F3 Commit `5cc01079` adds 1042 lines with no test and no caller; PR is 3379 lines with no description yet | P2 | config-build (hygiene) | production | default | static | Fails CONTRIBUTING "PR reviewability" items 1-3 as it stands |
| 4 | F4 Interface wider than its one caller needs; route log wording wrong | P2 | design | production | default | static | Test seams and report fields leak into the builder header; misleading log |
| 5 | F5 Documented contract of `unite` does not match what it throws / returns | P3 | documentation | production | supported-nondefault | reproduced (R5) | Caller reading the header handles the wrong exception type |
| 6 | F6 Helper thread details (affinity reset, `std::thread`, silent `catch (...)`) | P3 | design | production | default | static | Placement policy hidden in a leaf file; lost diagnostics |
| 7 | N1-N4 nits | Nit | documentation | nits | - | static | Polish |

Counts: P0 0, P1 0, P2 4, P3 2, nits 4. No finding is a wrong-result, race, use-after-free or leak.

## Production findings

### F2 — [P2] Helper threads: process singleton kept alive by the memory manager
- Location: `src/memory/sirius_memory_reservation_manager.hpp` (`std::shared_ptr<host_or_workers> host_or_workers_ = host_or_workers::shared();`), `src/memory/host_or.cpp:135-146` (`shared()`: function-local mutex + `weak_ptr`), `src/cuda/sirius_dynamic_bloom_filter.cu:825` (`finish` calls `shared()` every time).
- Cause: the lifetime rule is split over three files. Every manager (1 GPU, full P2P, every test fixture) starts `clamp(cores/4,1,8) - 1` threads that only a publication with >= 2 contributing islands uses (`union_transfer.cu:455`). With no live manager each `finish` creates and joins the threads.
- Consequence: no measured cost on this machine (threads sleep; TSan / ASan stress clean). The cost is comprehension and an include of `<thread>/<mutex>/<condition_variable>` into the manager header.
- Remedy (property): the helpers have one explicit owner and exist only where a multi-input host OR can happen; the manager header does not name the type. Cheapest change that gives this is the author's choice; no new machinery is required.

### F3 — [P2] Commit and PR hygiene (CONTRIBUTING.md "PR reviewability")
- `5cc01079` (verified with `git show --stat`): `union_transfer.cu` 819 + header 159 lines, no test, no caller; its tests arrive in `964656c8`.
- Item 1 / 3: no PR text yet. It must state motivation, the Q2 behaviour change (device scratch refused now publishes through the host, `degraded`), numbers (section "Measurement" below) and what is not covered (full-P2P and no-P2P machines only by unit tests).
- Item 2: 3379 lines. Commits 1-3 (`peer_islands`, `host_or`, `union_plan`) are leaf units with their own tests: a natural stack. Either split or justify in the description. The repo squash-merges, so the title must carry `feat(dynamic-filter)!`.
- Pass: Conventional Commit titles, one author identity, no agent co-author trailer (verified).
- Not checked: that each of the 6 commits builds.

### F4 — [P2] Interface wider than needed; log wording
- `finish_impl(..., islands, or_runner, report)` (`sirius_dynamic_bloom_filter.cu:829-834`): three parameters exist for tests only; lines 853-868 are production validation of test-only input. `accumulated_bloom_builder.hpp` includes `union_transfer.hpp` -> `host_or.hpp` to carry them.
- Three stacked erasures for one call: `union_or_runner` -> `host_or_executor` concept -> `run_job(part_function)`; the second model (`inline_host_or_executor`) is test-only and `host_or_workers{1}` already runs inline.
- `publication_route` has 4 values; the only consumer folds it to a bool (`dynamic_filter_publisher.cpp:459-461`, verified) and logs "peer copies" for `NONE` and "HOST staging" for `PEER_AND_HOST` (`:488-493`, verified).
- `union_transfer.hpp:21-22` says "`unite` knows nothing about filters" while `union_transfer.cu:31,34` includes the builder header and the replica reservation.
- Remedy (property): the public builder header exposes none of unite's types; the log names the route that ran. Prefer deletion (one executor type; report = what production reads) over new layers. Keep per-array `union_shape`: the #2570 stack passes per-key shapes (subagent D3), and R1 below shows it works.

### F5 — [P3] Contract text of `unite`
- `@throw accumulation_cuda_error if a CUDA call fails` — reproduced otherwise: an event-creation or stream-acquisition failure in `prepare()` escapes as `cucascade` `cuda_error` (R5: `create_event` 145 of 145 and `acquire_stream` 6 of 6 failures "other-type"; log `runs/review_xfer/logs/r5b.log`). State is clean in all of them (nothing submitted, nothing held). Callers use `catch (...)`, so no misbehaviour today.
- `@return nullopt iff the smallest pinned window or a host allocation was refused`: `union_transfer.cu:802` returns nullopt for any `std::bad_alloc`, which includes `rmm::bad_alloc` from device code.
- `docs/super-sirius/dynamic-filters.md:334` "up to min(8, 2 x groups) CPU threads" omits the cores/4 cap and the 128 KiB-per-part cap.
- Fix: correct the three sentences.

### F6 — [P3] Helper thread details
- `host_or.cpp:99-108` `use_process_cpus`: helpers take the main thread's CPU mask. Needed here (author measured 130-150 ms -> 74 ms for q21's finish), but it is an engine-wide placement decision made in a leaf file, and it silently does nothing above 1024 CPUs.
- `host_or.cpp:150-157`: constructor swallows every thread-start exception without a log. `std::thread` + manual stop flag where the repo uses `std::jthread` elsewhere.
- Remedy (property): placement follows one stated policy; a degraded helper count is logged once.

## Test findings and coverage gaps

### F1 — [P2] `unite` has no direct test
- `grep 'unite(' test/` on the head: none. Every test goes through `builder_access::finish`, whose arrays all share one shape and whose chunk is >= the builder's minimum.
- Not covered by the author's suite, each now covered by a probe that passes:
  - arrays of different sizes, empty arrays (null pointer) first / middle / last, 16-byte chunks (37 per array), slots spanning 2.5 pinned blocks, sizes that are not multiples of 64 (R1, R2);
  - one chunk in flight with >= 2 inputs (author tests W = 1 only for the pass-through on 2 GPUs), combined with root scratch refused and another leader's lease refused (R3);
  - every call index failing, not 27 sampled points (R5); every call delayed (R6).
- Weak oracle: `expect_workspace` (`test_dynamic_filter_union_transfer.cpp:130-155`) recomputes the expected report with the same `union_plan` helpers the executor uses; `union_plan::merge_slots` exists only for that test.
- Data in the author's tests is sparse (100 keys per GPU); the probes use dense random words (1/8 of bits set) and exact comparison on every GPU.
- Remedy: adopt R1, R3, R5, R6 (branch `review/xfer`, files `test/cpp/operator/review_unite_{common.hpp,direct.cpp,fault.cpp}`) or equivalents. R5 needs `acquire_stream` limited to skip 0 (harness rule).

## Optional nits
- N1 `union_transfer.cu:251` `--index` on `size_t` at index 0 relies on wraparound.
- N2 Parameter is `or_executor` (header), `runner` (.cu), `or_runner` (builder).
- N3 `test/cpp/memory/test_pool_peer_access.cpp:221` title still says "bounded HOST staging"; `find_pair_without_pool_access` has only test callers left (verified by grep).
- N4 255-member limit checked in three places.

## Pre-existing concerns (not introduced by this PR)
- Compute Sanitizer reports "CUDA Stream does not belong to the expected context" at `cudaStreamDestroy` in `cucascade::memory::memory_space::~memory_space()` and engine teardown (117 reports in one test process): streams destroyed without their GPU current. Files not touched by the PR.
- `join_on_failure` synchronizes streams of other GPUs with the root GPU current (same on main). R5 shows it works on this driver (0 invalid joins in 1300+ injected failures).

## Validation and new probes
All GPU runs under `flock $R/machine.lock`. Logs: `$R/runs/review_xfer/logs/`, summary `tests.txt`. Scripts: `$R/runs/review_xfer/bin/`.

| ID | What | Command | Result |
|---|---|---|---|
| H1 | `host_or` fuzz: 6000 cases, sizes 0-70000, 1-8 inputs, unaligned in/out, guard bytes | `runs/review_xfer/host/build_run.sh` | pass (plain, ASan+UBSan with leaks on, TSan) |
| H2 | `host_or_workers` stress: 1/2/8 workers x 3-24 submitters, 860k parts, each part exactly once, no helper inside after `run` returns | same | pass; **0 ThreadSanitizer warnings** |
| H3 | 1500 create / job / destroy cycles; 12 threads racing `shared()` acquire / release | same | pass |
| R1 | direct `unite`, devices 1-4, every refinement of the real islands x every mask x every root, mixed shapes, content only established by work still pending on member streams (nap + zero fill + copy), pool and inline executors | `bin/wt_test.sh r1 wt-review-xfer sirius_unittest "[r1]"` | pass, 322 calls, 0 inexact |
| R2 | 9 tiny / odd shape sets x all plans on 4 GPUs | `"[r2]"` | pass (59757 assertions) |
| R3 | root scratch refused x other leader's lease refused x pinned pool with room for one chunk in flight; 8 masks, roots 0 and 3 | `"[r3]"` | pass (exact union, bytes back to baseline) |
| R4 | 6 threads x 40 concurrent `unite` calls, roots 0-3, rotating groupings, shared workers | `"[r4]"` | pass |
| R5 | one-shot CUDA failure at **every** call index of 9 operations x 6 plans (real islands, singletons, pass-through); checks: exception, every submitted stream joined, streams idle, device and pinned bytes at baseline, a second `unite` completes the exact union | `bin/wt_test.sh r5b wt-review-xfer sirius_cuda_fault_test "[r5]"` | pass (51462 assertions); first run had 1 failure = my misuse of the harness (`acquire_stream` needs skip 0), fixed |
| R6 | 4 ms delay injected at every `copy_peer` / `wait_event` / `record_event` / `enqueue_copy_batch` call x 6 plans | `"[r6]"` | pass, 0 inexact |
| M1 | Compute Sanitizer memcheck, leak check full, on R1 | `logs/memcheck_r1_full.log` | 0 bytes leaked; no report with a `unite` / kernel frame. Other reports: 7300 "potential" use-after-free / before-alloc from the probe's own blocking `cudaMemcpy` against stream-ordered allocations (probe noise), plus the pre-existing teardown errors above |
| A1 | Author's gates on the reviewed binaries | `author_unit`, `author_fault` | 649 cases / 118453 assertions pass; 25 fault cases pass |

Design invariants (DESIGN_TRANSFER_PR section 7):

| Inv. | Evidence |
|---|---|
| I1 union | author matrix + R1-R4 (dense data, exact on every GPU) |
| I2 read after inserts | author "pending zero fill" test + R1 (content only exists after pending stream work) |
| I3 overwrite after read, I4 slot reuse | proof by reading the event graph (`union_transfer.cu:276-309, 537-744`: download j is submitted after merge j and before merge j+2; host OR k precedes download k+W; output slot waits `up_done` of k-W) + R6 delay sweep |
| I5 fixed plan | by construction: `prepare()` finishes before `submit()` |
| I6 quiescence | R5 (every call index) + author fault tests |
| I7 nothing for nothing | author test; softened (still waits for the member streams) — acceptable, documented in IMPL deviation 3 |
| I8 peer legality | builder check + author rejection test |
| I9 bounded workspace | author asserts report bytes (self-referential oracle, F1); R3 checks baselines |
| I10 one island = old PEER | **not asserted** (no copy-count test; no engine measurement on a full-P2P machine) |

Not run: whole `make test`; per-commit builds; TSan / ASan on the engine binary (host OR facility only, standalone); Compute Sanitizer racecheck / initcheck; a real "stream cannot be joined" case (`unjoined_gpu_work` -> workspace leaked) — the harness is one-shot; kernel-launch failure injection.

## Measurement (independent)
Protocol as the author's: fresh process per query, 6 iterations, hot iterations 2-5 kept, order A B B A then B A A B in one lock hold per query, n = 16 per arm, ms. `python3 runs/review_xfer/bin/table.py main xfer r1 r2`. All 32 processes rc = 0, results identical between arms.

| q | main | prod/xfer-main | delta | author's delta |
|---|---|---|---|---|
| 6 (control) | 377.8 | 377.7 | -0.0 | +0.4 |
| 7 | 741.0 | 705.2 | -35.8 | -35.3 |
| 10 | 909.7 | 879.8 | -29.9 | -20.0 |
| 21 | 1428.0 | 1237.4 | -190.6 | -187.0 |

Finish lines (debug pass, untimed run, `runs/review_xfer/dbg_xferA`): 1393.9 MiB per GPU in 74.1-76.6 ms = **54-56 ms/GiB** (host OR 31-32 ms, waits 15-17 ms); 278.3 MiB 14.4-15.1 ms (53-56); 109.4 MiB 6.0-6.1 ms (57); 84.9 MiB 4.9-5.0 ms (59-60); 22.9 MiB pass-through 1.0 ms (44-46). No publication degraded. Headline confirmed.

## Design and efficiency assessment
Read: APoSD and Iglberger chapters via the design subagent; Agner Fog 10.x (non-temporal writes: correct use — write-only destination, 64-byte aligned, `sfence` before the next reader, which is a DMA upload) and 11 (data decomposition: parts cut at 64 bytes, no shared cache line); CUDA Best Practices 10.1 (minimize transfers, batch small ones), 10.1.1 (pinned memory, do not overuse), 10.1.2 (async + non-default streams to overlap), 9.1 (sync points stall the pipeline).
- Sound, keep: pure `union_plan` separate from GPU state; all workspace acquired before the first submit; refusals become plan refinements; one join then one release; `device_event` / `island_state` with their GPU current; the ordering comment on `union_run`.
- Pinned use is bounded: 2 x (inputs + 1) x 8 MiB = 48 MiB here, 80 MiB for 4 singletons, per publication. Copies are async on separate streams per direction; host copies are batched per pinned block.
- Sync points: one `cudaEventSynchronize` per input per chunk when >= 2 islands contribute. Inherent to a CPU OR; measured 15-17 ms of 75 ms on q21.
- `host_or_workers`: claim-based, the submitter always works; verified race-free by TSan stress.

## Performance hypotheses and other unverified leads
- Full-P2P machine (one island): expected equal to main's PEER pipeline; not measurable on this box without changing the config. Next experiment: q21 / q7 on a 2-GPU or NVLink box, main vs head.
- No-P2P machine with 4+ singletons: unit-tested (forced groupings) and microbenched by the author only.
- AVX-512 non-temporal path on CPUs that down-clock under 512-bit load: unmeasured.
- 8+ concurrent publications each holding 48-80 MiB pinned: functional (R4), cost unmeasured.

## Rebased stack heads (sanity check, read-only subagent; nothing built by this review)
- Head trees of `prod/stack-2569-on-xfer` `91dbc27f` and `prod/stack-2570-on-xfer` `67aeb069` are **faithful**: control stack + transfer PR, nothing dropped or duplicated. Outside the transfer PR's files only 3 differ from `prod/ctl-stack-*-on-main`: `accumulation_partial.cuh` (uses the shared `accumulation_cuda.cuh` helpers) and `build_filter_construction.{hpp,cpp}` (`transport` -> `route` + `bloom_degraded`). No conflict markers; `unite` is the only finish transport; no old transport identifiers.
- **History is not clean** (by reading, not built): commits 8-14 use `publication_transport`, which no longer exists there (fixed only by F1 `91dbc27f`); commits 18-26 revert F1's test adaptation (fixed only by F2 `67aeb069`). Fold F1 / F2 into the commits they repair before these branches are proposed.
- Nothing asserts `construction::result::bloom_degraded`.

## Coverage, dispositions and residual risk
- Changed units: `union_transfer.cu`, `union_transfer.hpp`, `union_plan.{hpp,cpp}`, `host_or.{hpp,cpp}`, `peer_islands.{hpp,cpp}`, `finish_impl` read in full by the reviewer; publisher / stats / docs / manager diffs read; test files outlined, key tests read; the deleted `chunk_pipeline` and HOST loop not re-read.
- Withdrawn leads: non-temporal stores visible to DMA (`sfence` present per call); helper touching a destroyed job (`inside` counted under the mutex before the submitter's erase); stream-pool deadlock (leases use GROW); `rmm::out_of_memory` vs `cucascade_out_of_memory` (derived); span invalidation in `finish_impl` (`arrays` reserved up front); split-loop index mapping (split keeps position; re-visit adds the singletons).
- Residual risk: islands of 3+ GPUs and non-transitive access cannot occur on this hardware (plan logic tested exhaustively by the author, executor not); `unjoined_gpu_work` path unexercised; behaviour under real GPU memory pressure in the engine (degrade now spends a host bounce — accepted user decision Q2) not measured; I10 not asserted.
- Rollback signal after merge: `accumulation_publications_degraded` > 0 in normal runs, or `[unite] ... refused` log lines.

## Checkpoint log
- 2026-11-28: review started. Head prod/xfer-main 8c99539f, base origin/main f1595eb3. Scripts: $R/runs/review_xfer/bin.
  Timing blocks r1 (abba) + r2 (baab), q21 q7 q10 q6, 6 iters, launched in background -> $R/runs/review_xfer/r{1,2}_{main,xfer}{A,B}.
- Worktree $R/wt-review-xfer (branch review/xfer = 8c99539f + probes test/cpp/operator/review_unite_{common.hpp,direct.cpp,fault.cpp}, cmake registration). Build log runs/review_xfer/logs/build_wt-review-xfer.log.
- Host probe (TSan / ASan+UBSan / plain) runs/review_xfer/host/{host_probe.cpp,build_run.sh}; logs run_*.log there.
- Subagent (stack rebase, read-only, nothing built): head trees of stack-2569-on-xfer / stack-2570-on-xfer FAITHFUL (3 files outside the transfer PR differ from control: accumulation_partial.cuh dedup of check_cuda/cuda_event, build_filter_construction.{hpp,cpp} transport->route+bloom_degraded; no markers; unite sole finish transport).
  History NOT clean (by reading, unbuilt): commits 8-14 use publication_transport removed earlier (fixed by F1 91dbc27f); commits 18-26 revert F1's test adaptation (fixed by F2 67aeb069). Fold F1/F2. Nothing asserts construction::result::bloom_degraded.
- Subagent (design/docs/hygiene, by inspection): no P1. P2: host_or_workers singleton owned by manager default member init (threads on every manager); 3 stacked erasures (union_or_runner/concept/inline executor);
  test-only params in finish_impl + union_report overexposed; "unite knows nothing about filters" false (includes builder header); per-array union_shape unused generality; publication_route 4 values collapsed to bool, log wording;
  commit 5cc01079 adds unite with no test/caller; PR 3379 lines, commits 1-3 natural stack. P3: stale find_pair_without_pool_access + test title "bounded HOST staging"; @throw omits cucascade::cuda_error, nullopt on any bad_alloc; docs thread cap; affinity reset; std::thread vs jthread.
- Timing r1 (abba) + r2 (baab) DONE, all rc=0, results identical: q6 377.8/377.7 (-0.0), q7 741.0/705.2 (-35.8), q10 909.7/879.8 (-29.9), q21 1428.0/1237.4 (-190.6); n=16/arm. `python3 runs/review_xfer/bin/table.py main xfer r1 r2`.
- Host probe TSan: OK, 0 ThreadSanitizer warnings (run_tsan.log). ASan/plain pending. Review build rc=0 17:40 (after 2 probe compile fixes). R5/R6 fault sweeps queued (logs/r5.log, r6.log), then R1-R4 (sirius_unittest "[review_xfer]").
- Debug pass (runs/review_xfer/dbg_xferA, q21 q7 q10, 3 iters, untimed): finish 1393.9 MiB 74.1-76.6 ms (54-56 ms/GiB, host OR 31-32 ms, wait 15-17 ms); 278.3 MiB 14.4-15.1 ms (53-56); 109.4 MiB 6.0-6.1 (57); 84.9 MiB 4.9-5.0 (59-60); 22.9 MiB pass-through 1.0 ms (44-46). 0 degraded.
- Host probe ASan+UBSan (detect_leaks=1) and plain: OK.
- GPU probes (logs runs/review_xfer/logs/r*.log; summary tests.txt): R1 pass (322 direct unite calls, mixed shapes incl. empty arrays, 16-byte chunks x37, 2.5-block slots, every refinement/mask/root, devices 1-4, content pending on streams); R2 pass (59757 assertions; 0/1/2/3-word arrays, non-64 multiples);
  R3 pass (root scratch refused x other lease refused x window 1, 8 masks, 2 roots); R4 pass (6 threads x 40 concurrent unites, shared workers); R6 pass (4 ms delay at every copy_peer/wait_event/record_event/enqueue_copy_batch call, 6 plans: 0 inexact);
  R5 first run: all 8 ops x 6 plans clean (every call index: joined, idle, no leak, second unite completes union); 1 failed assertion = my misuse of harness (acquire_stream requires skip==0) -> probe fixed, rerun r5b queued. create_event failure escapes as cucascade cuda_error, not accumulation_cuda_error (doc gap).
- Queued: r5b, Compute Sanitizer memcheck on R1 (logs/memcheck_r1.log), author gates on wt-xfer binaries (author_unit, author_fault).
- R5 rerun (r5b) pass 51462 assertions; memcheck on R1: 0 leaks, no unite frame in any report (probe noise + pre-existing teardown stream-destroy errors); author gates rerun pass (649 / 25 cases). Probes committed on review/xfer 07555c4c. Report written. DONE.
