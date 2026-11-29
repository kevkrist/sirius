# Review R2 — transfer PR stack (`peer_islands` / `host_or` -> `unite` -> switch)

Heads: `prod/xfer-1-islands-hostor` b76694e0 -> `prod/xfer-2-unite` 50d92338 -> `prod/xfer-3-switch` e7c52e04, base `origin/main` f1595eb3 (37 files, +4688 / -805).
Restructure delta reviewed: `git diff prod/xfer-main-round1 (3acf9c06) prod/xfer-3-switch` (22 files, +830 / -613). Dependent stack: `prod/stack3-2569-on-xfer` 9ce6a052, `prod/stack3-2570-on-xfer` 6a613171.
Date 2026-11-29. Machine: 4 GPUs in two islands `{0,1}`, `{2,3}`, 96 CPUs, TPC-H SF1000, `/home/ubuntu/sirius/specific_config.yaml` untouched (md5 30cb0741...).
Binaries: `wt-xfer` (e7c52e04), `wt-main`, `wt-stack3` (6a613171) reused read-only after checking that the installed `libsirius.so` is the built one; everything else built in `wt-review-xfer-r2`
(branch `review/xfer-r2` 3373c3e9 = e7c52e04 + clang workaround + LSan hook + probes + env-selected mutations). Every build / GPU run under `flock machine.lock`.
Independence: one reviewer for experiments; two read-only subagents (S1: assertion-by-assertion test comparison, stale names, interface width; S2: stack2 vs stack3, PR drafts against the code).
Their consequential claims that this report relies on were re-checked where marked "verified".

**Decision: ready to open as three draft PRs after the text fixes F1 (descriptions + one commit body). No correctness, race, lifetime or leak defect found; the measured gain is reproduced.
Human decision wanted on D1 (drop the `helper_cpus` parameter or keep it) and D2 (representation of `bloom_crossed_host` in the stack).** Nothing here authorizes a merge.

## Ranked issues

| Rank | ID / title | Priority | Category | Group | Reachability | Evidence | Impact |
|---|---|---|---|---|---|---|---|
| 1 | F1 PR descriptions and one commit body state things the code does not do | P2 | documentation | production | default | static (verified) | A reviewer of PR 1-3 is told wrong facts (process-wide state, what main did, sizes) |
| 2 | T1 Three small coverage holes: helper hand-over not asserted, one check skipped on all-peer machines, nothing runs on one GPU | P3 | test-rigor | tests | supported-nondefault | reproduced (mutation runs) | 1 of 17 mutations survives here; all 3 tried survive on a single-GPU runner |
| 3 | T2 `test_host_or_ownership` reads `/proc/self/task` names; one unbounded wait | P3 | test-rigor | tests | default | static + developer's own first `make test` failure | Flaky by construction when another test's helpers are alive; one loop has no deadline |
| 4 | D1 `helper_cpus` constructor parameter repeats what the engine's ambient startup affinity already gives | P3 | design | production | default | static | One more parameter + default on two constructors; only tests use the default |
| 5 | D2 `std::optional<bool> bloom_crossed_host` (stack) | P3 | design | production | default | static | `!x` reads "did not cross" but means "no Bloom"; sibling flag is a plain bool |
| 6 | F2 Docs: "island" not in the glossary, "groups" vs "islands", thread owner not in memory-management.md, two sentences wrong for a split island | P3 | documentation | production | default | static | Two words for one concept; PR 1 starts threads main does not document until PR 3 |
| 7 | F3 Leftovers of the old shape (test names, tags, comments, a local name) | Nit | documentation | nits | - | static | Polish |

Counts: P0 0, P1 0, P2 1, P3 5, nits 1.

## Answers to the seven questions

### 1. Thread ownership and lifetime — no defect

Structure (verified by reading `src/memory/host_or.{hpp,cpp}`, `sirius_memory_reservation_manager.{hpp,cpp}`, `sirius_dynamic_bloom_filter.cu`, `sirius_context.cpp`):
- The manager holds `std::unique_ptr<host_or_workers>`; the destructor body first removes its spaces from the registry (so `host_or_workers_of` returns null), then members are destroyed
  (helpers stopped and joined) before the base class destroys the spaces. A constructor failure after the helpers started unwinds the same way.
- A builder stores the raw pointer at `try_create`; it also holds raw space pointers and leases of the same manager, so the workers add no new lifetime rule: a builder must not outlive its manager, as before.
- Engine: `SiriusContext::terminate` stops the scheduler, scan manager, task creator and downgrade executors and clears the task queues before `memory_manager_.reset()` (`sirius_context.cpp:1292-1348`),
  so no `finish` can be in flight when the helpers are joined.
- `host_or_workers` states the rule itself: "No job may be running when the workers are destroyed."

Experiments:

| ID | What | Result |
|---|---|---|
| L1 | 1500 create / use / destroy cycles, 0-8 threads, destruction lands before the helpers wake, inside the 500 us polling window, and asleep | pass: plain, ASan+UBSan (leaks on), TSan; 0 reports |
| L2 | 3000 x destroyed immediately after construction | pass, 0 reports |
| L3 | 2000 x destroyed by the submitter right after its job returned | pass |
| L4 | two worker sets in one process, concurrent submitters: no thread ran parts of both (6 + 6 threads, 0 shared); 400 create/destroy cycles of one set beside a busy one | pass, 0 reports |
| L5 | explicit CPU list: helpers ran only there, caller's affinity restored; CPU id out of range / negative throws and leaves nothing | pass |
| L6 | 0, 1, 100000 parts; a job submitted from inside a part (nested) on 0 / 1 / 8 threads | pass, no deadlock |
| L7 | 300 x 12 submitters stop at once, set destroyed the moment the last returns | pass, 0 reports |
| V1 | **Contract violated on purpose**: set destroyed while another thread's job is in flight | Destructor blocked 121 ms until every part of the job had run (a helper inside a job finishes it; a stop request does not abandon parts), then returned; no ASan report in the one run. A window of a few instructions remains by reading (the submitter still locks the mutex after its last part), which is what the documented rule excludes |
| X1 | a part body throws | `std::terminate` (rc 134), as the `noexcept` trampoline implies; no hang. `unite`'s body is a `noexcept` lambda around `host_or` (`noexcept`) |
| G1 | 6 threads x 25 direct `unite` calls sharing the helpers **their manager owns** (`host_or_workers_of`), rotating grouping / mask / root, every 4th call without helpers | exact on every GPU; release, ASan, TSan |
| G2 | **two managers alive at once** (second built, used, destroyed 3 times while the first keeps uniting): different worker objects, helper thread count goes N -> 2N -> N -> 0, first manager's lookup unchanged | pass; release, ASan, TSan |
| G5 | 4 builders of one manager, `finish` concurrently on 4 roots (real islands and single-GPU islands), 6 rounds | exact, never degraded |
| G6 | 12 x manager destroyed right after a publication (helpers inside their polling window): helper threads back to the baseline each time | pass |

Standalone probes: `runs/xfer_r2rev/host/probe.cpp` (real `host_or.cpp` + stubs for logging / startup affinity), logs `run_{plain,asan,tsan}_ok.log`. In-tree probes: `test/cpp/operator/test_review_xfer_r2.cpp` on `review/xfer-r2`, tag `[review_r2]`.
Not done: TSan / ASan of a whole engine process (unit binaries only). A second probe of V1 with short parts crashed in the probe itself (it called `run` through the reset `unique_ptr`); it is not evidence either way.

### 2. The five "please confirm" items

1. **Static accessor `host_or_workers_of(space)`: fine.** It is the existing idiom (`host_staging_space(space)`, same registry, same lock) and the builder holds spaces, not the manager.
   It does mean the PR adds one map to a process-wide registry, so the sentence "There is no process-wide state" in PR 1's description is wrong (F1).
2. **No workers when the CPU budget is 1: fine**, with one wording slip: when thread creation fails the object exists with fewer (possibly zero) helpers, so "nullptr if ... its manager started no helper thread" is not an equivalence. Harmless (`max_parts() == 1` runs inline).
3. **Builder tests no longer check workspace numbers: coverage moved, with gaps -> T1.** S1 compared every removed assertion: `host_window_bytes`, `window_chunks`, `host_inputs`, islands after a split and per-member scratch are asserted in
   `test_dynamic_filter_unite.cpp` (oracle `expect_workspace` re-derives leader / sources / slots without `union_plan`, and is pinned by literal numbers); the mask x root x grouping matrix at builder level is not reduced. Mutation runs below.
4. **New log texts: nothing parses them.** No hit for the old or new INFO line or the DEBUG `[accumulated_bloom_builder::finish]` line in `src`, `test`, `docs`, `scripts`, `bench`, `.agents`, `.claude` (log-analyzer skill included) at the transfer head and both stack3 heads.
   (The only parser is the developer's own `runs/xfer_rr/bin/finish_lines.py`, outside the repo.) The stack changes the INFO line once more (`constructed filters published (Bloom arrays: ...)`).
5. **`std::optional<bool> bloom_crossed_host`: not the clean form -> D2.**

### 3. `try_create` validates `islands` after allocating: fine, no change needed

G4: 40 rounds x 4 bad groupings (too few ids, too many, joining GPUs of different islands, one GPU in the wrong island) on 2 and 4 GPUs: each throws `accumulation_invariant_error`, allocated bytes are back at the baseline every time, and afterwards the same
builder is created and published three times (also with the real islands under non-dense labels 250 / 247: accepted, exact). Release, ASan (leak check on), TSan. `peer_islands` itself needs the spaces only, so the size check could move before the allocation, but the path is
test-only and the unwind is the one a pool-access query failure already takes. Leave it.

### 4. The three PRs

- **Every commit builds and passes its own tests** (re-done here from scratch in `wt-review-xfer-r2`, release, targets `sirius_library sirius_unittest sirius_cuda_fault_test`):

| # | commit | build | own tests |
|---|---|---|---|
| 1 | 8c5bd4ec | rc=0 | `[peer_islands]` 3 cases |
| 2 | b76694e0 | rc=0 | `[peer_islands],[host_or],[pool_peer_access]` 19 cases / 947 assertions |
| 3 | 2d069ca7 | rc=0 | `[union_plan]` 4 cases |
| 4 | 50d92338 | rc=0 | `[unite],[union_plan],[host_or],[peer_islands]` 24 cases / 31271; fault `[unite]` 2 cases / 24396 |
| 5 | 4761b752 | rc=0 | `[unite],[union_transfer],[host_or],[accumulation_workspace],[multi_partition],[in_task_publication]` 109 cases / 79796; fault 27 cases / 26828 |
| 6 | e7c52e04 | rc=0 | docs only |

- **Public symbols** (S1, spot-verified): everything PR 1 and PR 2 add has a test in its own PR and a production caller by e7c52e04, except the `islands` parameter of `try_create` (test seam, see D-notes) and `islands_from_access` (pure function, public for its tests; fine).
  After PR 1 alone a multi-island engine starts up to 7 idle `host-or` threads nothing uses until PR 3: stated in the draft, acceptable for a stack that merges bottom-up within days.
- **CONTRIBUTING "PR reviewability"**: motivation present (thin in PR 2: "See PR 1" — repeat two sentences so it stands alone); size: PR 1 and PR 3 fine, PR 2 is 2.6k lines with an 813-line `.cu`: add one sentence why it cannot be split further
  (the plan without the executor has no test of its own meaning; the executor without its fault tests would repeat round-1 F3); Conventional Commit titles, one author, no co-author trailer (verified on all 6 + 25 commits).
  Branch names must be `stacked/...` on `origin`, pushed by a maintainer (CONTRIBUTING "Stacked PRs"); the drafts name `prod/xfer-*`.
- **Draft accuracy -> F1.**

### 5. Interface width after the cleanup

Gone and not referenced anywhere (grep at e7c52e04, 9ce6a052, 6a613171 over src / test / docs / skills): `shared()`, `finish_impl`, `accumulated_bloom_test_access`, `accumulated_bloom_finish_options`, `builder_access`, `host_or_executor`,
`inline_host_or_executor`, `union_or_runner`, `or_job`, `publication_route`, `route_text`, `peer_copies`, `use_process_cpus`, the old log texts. `accumulated_bloom_builder.hpp` no longer includes `union_transfer.hpp` / `host_or.hpp`;
the manager header only forward-declares `host_or_workers`.

Still wider than a production caller needs (none blocks):
- `try_create(..., islands = {})`: test-only parameter plus 14 lines of validation only tests reach. It is the narrowest of the seams tried so far (one optional argument, validated once) and the tests it enables are the ones that cover
  no-peer and many-island machines on this hardware. Keep; say in PR 3's text that it is a test hook.
- `helper_cpus` -> D1.
- `union_report`: `host_or_ms`, `host_wait_ms`, `islands`, `window_chunks`, `host_window_bytes`, `device_scratch_bytes` are read in production only by the DEBUG line; tests assert all but the two timings. Fine.
- `union_transfer.cu` still includes `accumulated_bloom_builder.hpp` for the exception types (`accumulation_invariant_error`, `unjoined_gpu_work`): the leaf depends on its caller's header. Nit; moving the two types next to `check_cuda` in `accumulation_cuda.cuh` would cut it.
- Leftover text -> F3.

### 6. stack3

- **Same stack** (S2 checked all 25 commit pairs, not a sample): subjects, bodies, authors, committers and both dates byte-identical; no trailer; per pair, `diff(stack2_i, stack3_i)` equals `diff(X', X'')` file by file except the named adaptations
  (`islands` threaded through the per-key `try_create` and the private `create`; `route` -> `bloom_crossed_host`; publisher log 5 texts -> 3; test utils; the union transfer test with per-key shapes and `[construction]` tags; the doc phrases).
  REQUIRE / CHECK count deltas stack2 -> stack3 equal X' -> X'' in every touched test file. No deleted name in any of the 25 trees.
- **Builds and tests (this review):** 2569 head 9ce6a052 built from scratch (`build-2569`, rc=0): unit tag set 753 cases / 215804 assertions pass, fault set 27 cases / 26830 assertions pass. 2570 head (`wt-stack3`): unit 777 cases / 221062 assertions, fault 26 cases / 26703 assertions pass.
  Same counts as the developer reports.
- **Shadow rule on the 2570 head** (DEBUG log, 2 iterations, unmodified config): q21: `[dynamic_filter_shadow] ... decision=skip` 2 (one per iteration), `reason=shadowed` 2; q8: `decision=skip` 2, `reason=shadowed` 2. Fires as before.
  The same logs show the new line: `constructed filters published (Bloom arrays: none)` and `(... through pinned HOST memory)`.
- Stale in the stack (not introduced by the rebuild): `accumulated_bloom_builder.hpp:362` "both `try_create` forms" from commit 17 on; `dynamic-filters.md:132` heading "Bloom transport" beside "Bloom transfer workspace".

### 7. Timing — reproduced

`main` f1595eb3 (`wt-main`) vs e7c52e04 (`wt-xfer`), fresh process per query, 9 iterations (1 warm + 8 hot, first hot dropped), one lock hold per query, block t1 = ABBA, block t2 = BAAB, n = 28 per arm, medians in ms.
All 32 processes rc=0, results identical between arms. The timed binary logs the new line (`accumulated Bloom published (through pinned HOST memory)`), so the new path ran.

| q | main | e7c52e04 | delta | t1 / t2 deltas | process medians main / head | developer |
|---|---|---|---|---|---|---|
| 6 | 377.6 | 377.5 | **-0.1** | -0.1 / -0.1 | 378 378 378 377 / 378 378 377 377 | 0 |
| 7 | 742.6 | 705.7 | **-36.9** (-5.0%) | -37.8 / -36.5 | 744 743 740 742 / 706 705 708 703 | -36 |
| 10 | 906.9 | 882.8 | **-24.0** (-2.7%) | -22.5 / -25.9 | 907 910 906 912 / 885 883 882 882 | -23 |
| 21 | 1421.0 | 1242.3 | **-178.7** (-12.6%) | -175.6 / -189.2 | 1418 1419 1426 1428 / 1240 1245 1237 1238 | -181 |

`python3 runs/xfer_r2rev/bin/table.py main xfer t1 t2`; raw under `runs/xfer_r2rev/t{1,2}_{main,xfer}{A,B}`.

## Production findings

### F1 — [P2] The PR descriptions and one commit body say things the code does not do
All verified against the code unless marked (S2).
1. PR 1: "There is no process-wide state." The lookup is a new map in the process-wide `gpu_tracking_scope_registry` (`sirius_memory_reservation_manager.cpp:50-64`, `host_or` member). Say: "no process-wide thread pool; the lookup uses the existing per-space registry".
2. PR 1: "no behaviour change" stands in bold next to "the only runtime effect ...". Also not said: the manager constructor now calls `peer_islands` at every start.
3. PR 3 item 2 **and the body of commit 4761b752**: "Refused device scratch no longer skips the filter." On `main` a refused direct scratch already falls back to HOST staging (`sirius_dynamic_bloom_filter.cu:1166-1173` at f1595eb3: `catch (rmm::out_of_memory const&) { ... direct = false; }`).
   What changes: the host route no longer needs device scratch, and the event is now counted (`accumulation_publications_degraded`). The commit body needs the same correction before the PR opens (squash-merge takes the PR text, but the commit is what a reviewer reads).
4. PR 3 item 3 and docs: "only that being refused skips the filter": `unite` also returns nullopt for any other `std::bad_alloc` during preparation (`union_transfer.hpp` `@return`).
5. PR 3: "net -399 lines in `sirius_dynamic_bloom_filter.cu`": PR 3 alone is +86 / -462 = -376; -399 is PR 2 + PR 3.
6. PR 2: "About two thirds of the lines are tests": 1378 / 2623 = 53%.
7. PR 2: `accumulation_cuda.cuh` "moved ... unchanged": bodies unchanged, but the helpers are now `inline` in `sirius::op::detail` (were in an anonymous namespace) and lost two doc lines (S2).
8. 186 ms/GiB (PR 1, commit 4761b752) vs 190 ms/GiB (PR 3).
9. PR 3 "none on a one-island machine: the OR then never runs" and the manager's doc comment "the one case in which accumulated-filter publication ORs on the host": an island whose merge scratch is refused is split, and then a one-island machine does OR on the host,
   on the calling thread alone (no helpers exist). Correct behaviour, wrong sentence.
10. PR 3 should name the `islands` parameter as a test hook, the two hidden `[.][union_transfer_bench]` cases, and carry `Refs #2569 / #2570`.
11. Plain wording (owner's rule): replace or define "leaf pieces", "ABBA", "D2H, H2D", "oracle", "fan-out", "contribution mask", "elected PARTITION task", "non-temporal stores"; define "island" and "leader" at first use in PR 3.
The numbers in PR 3's table are right (this review: -178.7 / -36.9 / -24.0 / -0.1); the sizes of all three PRs are right.

### D1 — [P3] `helper_cpus` repeats the ambient startup affinity
- `SiriusContext::initialize` holds `scoped_thread_affinity startup_affinity(config_.get_worker_startup_cpus())` (`sirius_context.cpp:1004, 1028`) while it builds the manager (`:1059`). With `helper_cpus = {}` the manager already takes
  "the CPUs of the constructing thread" = the worker startup CPUs, and the thread count from the same list. The second argument changes nothing in the engine today.
- The other users of `scoped_startup_affinity` pass a list because they start threads lazily, later, from arbitrary callers; the manager starts its helpers inside its constructor.
- Property wanted: helpers on the worker startup CPUs, count from that list. Two ways to have it: (a) as now, explicit, at the cost of a parameter + default on `sirius_memory_reservation_manager` and on `host_or_workers` and a `<span>` include in the manager header;
  (b) delete both parameters and state the rule in one comment ("helpers inherit the constructing thread's CPUs; the engine constructs the manager under its startup affinity"). (b) is less interface and puts `sirius_context.cpp` back to main; (a) does not break
  if someone later builds the manager outside the affinity scope. Not measured: (b) on the engine (static argument only). Owner's call; either is acceptable.

### D2 — [P3, stack] `std::optional<bool> bloom_crossed_host`
- Three states: nullopt = no key planned a Bloom filter, false, true. Readers (6a613171): the counter uses `.value_or(false)` (`dynamic_filter_publisher.cpp:665`); only the log tells nullopt from false (`:737` `!constructed->bloom_crossed_host ? "none"`),
  where `!x` reads as "did not cross". The sibling `bool bloom_degraded` uses false for "no Bloom". No test reads either field.
- Cleaner, same size: carry the publication's two flags as one optional value next to each other, absent when there are no Bloom arrays:
  `struct bloom_transfer { bool crossed_host; bool degraded; }; std::optional<bloom_transfer> bloom;` Writer: `result.bloom = {blooms->crossed_host, blooms->degraded};` counters: `bloom && bloom->crossed_host`, `bloom && bloom->degraded`; log: `!bloom ? "none" : bloom->crossed_host ? ... : ...`.
  "Absent" then means one thing for both flags. (An enum `NONE / DIRECT / THROUGH_HOST` also works but leaves `bloom_degraded` separate.)

### F2 — [P3] Docs
- "island" and "leader" are new domain words in code, logs and `dynamic-filters.md:115-117`; `docs/glossary.md` has neither, and the limits bullet (`dynamic-filters.md:334`) and `multi-gpu-architecture.md:199, 253` say "group". Use one word and add it to the glossary.
- `memory-management.md` does not say that the memory manager owns and starts the `host-or` threads. PR 1 lands that behaviour; its checklist box "Update human and agent documentation" is ticked with "docs arrive with PR 3". Move one paragraph into PR 1 or untick the box.
- `multi-gpu-architecture.md:199` "retried at half its size" vs `dynamic-filters.md` "at one chunk in flight": same thing, two wordings.

## Test findings and coverage gaps

### T1 — [P3] Three small coverage holes (mutation runs)
Method: 17 single mutations compiled into one release build of the head and selected at run time (`REVIEW_MUT`, branch `review/xfer-r2` commit 3373c3e9, `runs/xfer_r2rev/probes/apply_mut.py`); each run = `sirius_unittest
"[unite],[union_plan],[union_transfer],[multi_partition],[in_task_publication],[accumulation_workspace],[publisher]"` (138 cases) + `sirius_cuda_fault_test "[cuda_status_fault]~[.],[unite]"` (27 cases). Unmutated: all pass.
"builder" = failing assertions in the builder / publisher level files (`test_dynamic_filter_union_transfer`, `_accumulation`, `_accumulation_fault`, `test_in_task_publication`, the integration test); "unite" = `test_dynamic_filter_unite{,_fault}`, `_union_plan`.

| Mutation | 4 GPUs (two islands of two) | GPUs 0,1 only (one island) |
|---|---|---|
| builder groups every GPU alone (`sep`) | killed: builder 31 | killed: builder 25 |
| builder ignores the caller's islands (`ignore_islands`) | killed: builder 10 | killed: builder 11 |
| builder reports `crossed_host` always false / always true | killed: builder 19 / 22 | killed: builder 11 / - |
| builder drops `degraded` (`b_nodeg`) | killed: builder 7 | killed: builder 5 |
| `unite`: no `degraded` after a split | killed: builder 6, unite 26 | killed: builder 4 |
| `unite`: no `degraded` after a halved window | killed: builder 1, unite 20 | killed: builder 1, unite 2 |
| `unite`: always `degraded` | killed: builder 14, unite 664 | - |
| cross stage skipped | killed: builder 9, unite 1889 | killed: builder 5, unite 68 |
| fan-out missing outside the root's island | killed: builder 8, unite 3560 | survives (needs an island of 2 that is not the root's: 3+ GPUs; not reachable with 2) |
| fan-out missing for the last member's last chunk | killed: builder 15, unite 4598 | - |
| plan: wrong leader | killed: unite 558 (no builder test: result still exact) | - |
| plan: islands 0 and 1 merged | killed: builder 2, unite 3768 | - |
| publisher drops `host_staged` / `degraded` counter | killed: builder 6 / 2 | - / killed: builder 2 |
| **builder hands no helper threads to `unite`** (`b_noworkers`) | **survives** | - |

Single GPU visible (`CUDA_VISIBLE_DEVICES=0`): 45 cases skip; `b_nodeg`, `nodeg_split`, `ignore_islands` all survive (3 of 3 tried).

Reading:
- Round-1 coverage was not lost: every behaviour mutation is killed at builder level too (except the wrong leader, which only changes roles, and is killed by the workspace oracle of the unite tests and by `union_plan` tests).
  The numeric workspace assertions did move (S1: `host_window_bytes`, `window_chunks`, `host_inputs`, islands after a split, per-member scratch, each with a line in `test_dynamic_filter_unite.cpp`; literal numbers only when the islands are exactly `{0,0,1,1}`).
- Hole 1: nothing asserts that `finish` passes the manager's helpers on. It is a speed-only property (the OR is the same on one thread), so no correctness test can see it; today only the benchmark would. The lookup itself is tested (`test_host_or_ownership.cpp`).
  Cheapest guard without widening the builder: none found; accept, or log the helper count in the existing DEBUG line and leave it to the timing gate. Not blocking.
- Hole 2: the "islands are rejected" test (`test_dynamic_filter_union_transfer.cpp:300-309`) returns early when every GPU reaches every other, so the wrong-size rejection, which does not depend on topology, never runs on such a machine. Fix: do the size checks before the skip. (Probe G4 does this and passes on 2 and 4 GPUs.)
- Hole 3: on a one-GPU runner the whole transfer is covered by `union_plan`, `host_or`, `peer_islands` tests only. Inherent to the feature; say in PR 2 / PR 3 that the tests need 2+ GPUs (4 for the literal-number cases).
- Builder tests run with helpers or without by hardware (this machine: with, for 3-4 GPUs; a one-island machine: never); `unite` tests cover both explicitly, which is the right level.

### T2 — [P3] `test_host_or_ownership.cpp` counts threads by name in `/proc/self/task`
- The developer's first full `make test` failed on exactly this (a helper of an earlier test still listed). The fix compares against a "settled" baseline; `settled_helper_threads()` loops until two listings 5 ms apart agree, with no deadline.
- The tests assume no other `host-or` thread appears or disappears in the process while they run. True today (Catch2 runs cases one after another, shards are processes). It stops being true the day any fixture keeps a multi-island manager alive across cases.
- Cheapest robust form: assert on the object, not on the process: `host_or_workers_of(space) == nullptr` (already there) and `workers->max_parts() == budget` (already there) carry the ownership claims; keep one `/proc` check for "threads are gone after the manager" with a deadline on every wait.

## Optional nits (F3)
- `test_dynamic_filter_accumulation.cpp:626` test name "a refused direct scratch allocation uses the smaller bounded HOST workspace"; `:419` comment "Without pool grants the same ordering comes from staging on each partial's stream": old transport wording.
- Tag `[accumulation_workspace]` on builder tests that no longer assert workspace numbers; `test_dynamic_filter_union_transfer.cpp:378` "concurrent publications share the host OR workers" is only true on a multi-island machine.
- `dynamic_filter_publisher.cpp:460` local `host_staged` now holds `crossed_host`.
- `union_plan.hpp:22` (commit 2d069ca7) cites `union_transfer.hpp`, which arrives one commit later.
- `host_or_workers_of` doc: "nullptr if ... started no helper thread" (see question 2.2).

## Pre-existing concerns
- TSan `[unite]`: one report, a write/write in DuckDB's bundled jemalloc (`duckdb_je_base_alloc_edata`, DuckDB `TaskScheduler` threads); no Sirius frame. Not this PR.
- Round-1 items unchanged: stream destruction without the GPU current in `~memory_space`; `join_on_failure` synchronizing other GPUs' streams with the root current.

## Validation summary
Logs `runs/xfer_r2rev/logs/` (and `host/` for the standalone probes); chronological record with every command result in the checkpoint log at the end of this file.

| Check | Result |
|---|---|
| 6 commits: build + own tests (release) | all rc=0, all pass (table in question 4) |
| Probes G1-G6 (`[review_r2]`, 5 cases, 3360 assertions) | pass: release, ASan, LSan (leak check on), TSan |
| TSan (clang, `ignore_noninstrumented_modules`): `[review_r2],[host_or]` 15 cases | pass, 0 reports |
| TSan `[unite]` 7 cases / 30475; `[union_transfer]` 7 cases / 42491 | pass; 1 report each, both in DuckDB's jemalloc (no Sirius frame) |
| TSan `[multi_partition]~[union_transfer],[in_task_publication]` 85 cases | pass; 8 reports: 7 jemalloc, 1 cuCascade `bump_ticket` (`fs_cache`), all known from the S6 review, none with a frame of this PR |
| ASan `[review_r2],[host_or],[unite]` 22 cases / 34591; `[union_transfer],[multi_partition],[in_task_publication]` 92 cases / 48565; fault `[unite]` 2 cases / 24396 | pass, 0 reports |
| LSan (leaks on, explicit check before `quick_exit`) `[review_r2],[host_or],[unite]` | pass, 0 reports |
| Standalone `host_or_workers` probes L1-L7 | pass: plain, ASan+UBSan+leaks, TSan |
| Mutation runs | 17 here + 10 on GPUs 0,1 + 4 on GPU 0 (T1) |
| stack3: 2569 head built from scratch + tag sets; 2570 head tag sets; shadow rule q21 / q8 | pass (question 6) |
| Timing ABBA + BAAB, 4 queries | question 7 |

Not run: full `make test` (developer's run trusted for nothing here; the tag sets above were re-run); whole-engine sanitizer runs; Compute Sanitizer (no CUDA code changed since round 1's memcheck except the removed trampoline); pre-commit; stack3 per-commit builds (only the two heads);
TSan of `main` to prove the 10 third-party reports pre-exist (file locations are outside the diff).

## Residual risk
- Hardware: only two islands of two exist here. One island (full peer access), no peer access, islands of three or more are covered by dividing the real islands in tests and by `union_plan` tests; none was run or timed on such a machine. On a one-island machine PR 1-3 start no thread and `unite` never touches the host unless scratch is refused.
- Whole-engine sanitizer runs were not done; the helper threads' interaction with engine shutdown rests on the teardown order read in `sirius_context.cpp` and on G2 / G6.
- A real "stream cannot be joined" case (`unjoined_gpu_work`) is still only reachable by injection (round 1).
- D1 (b) was argued from the code, not run.
- The timing is one machine, one configuration; q4 (-13.7 in an earlier developer session) was not re-timed here.

## Design and efficiency notes
- Read for this round: Ousterhout 5.7 (defaults: "do the right thing without being asked") and 7.5 (pass-through variables) for D1; Core Guidelines CP.25 / CP.26 (joining thread, no detach) for the `jthread` switch. Iglberger, Agner Fog and the CUDA guide were not re-read: the restructure changes ownership and signatures, not the algorithm or the kernel (round 1 covered those).
- Sound choices worth keeping: one owner with a forward-declared type; submitter always works on its own job (a job never waits for a helper, so helper loss only costs speed); stop token instead of a flag; null pointer instead of a second executor type;
  roles fixed before submission; the report struct kept only for the DEBUG line and tests.
- Efficiency: nothing new on the hot path versus round 1 (same kernel, same split rule `min(max_parts, 2 * inputs)` capped by 128 KiB parts); the timing above is the end-to-end check. No microbenchmark was warranted by the restructure.
