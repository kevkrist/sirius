## 6. Review resolution (2026-11-29; answers REVIEW_S6_PR.md)

New base `prod/stack2-2570-on-xfer` 3de4ff90 (the old base 67aeb069 was rewritten). The 9 old commits rebased without a conflict. Old heads kept: `prod/s6-pre-review` b25915b4, `prod/s6-contract-2570-pre-review` 9f411000. New heads: section 6.1. All fixes are folded into the commits that own the text (`$R/runs/s6v/bin/fold.py`, per file 3-way: a change lands in the first commit that has the text it changes); no fixup commit is left.

### 6.1 New heads

| Branch | Head | Content |
|---|---|---|
| `prod/s6-contract-2570` | **c110a38d** | base 3de4ff90 + C2 + C1 (to be moved into #2570) |
| `prod/s6` | **61ba7deb** | contract branch + 7 commits |
| `prod/s6-pre-review`, `prod/s6-contract-2570-pre-review` | b25915b4, 9f411000 | the reviewed heads on the old base 67aeb069 |

Series (author and committer = identity of `pr2570`, no trailer):
- `97350d6c feat(dynamic-filter): read channel and session terminal state without a lock`
- `c110a38d test(dynamic-filter): guarantee a finalized construction site leaves its session terminal`
- `ccf72229 feat(pipeline): request operators when a pipeline finishes`
- `c4a3b398 feat(hash-join): decide Early Probe Activation and its Memory Admission`
- `7c0fa8a3 feat(hash-join): find a probe side's Started Consumers and latch one early activation`
- `eea0c79c feat(hash-join): activate the probe side early, off by default`
- `95e385b5 feat(hash-join): activate the probe side early for joins that publish dynamic filters`
- `ac375646 feat(hash-join): activate the probe side early for every eligible BUILD_PROBE join`
- `61ba7deb docs(hash-join): document Early Probe Activation`

Worktrees: `$R/wt-s6` (prod/s6, full build, timed binary), `$R/wt-s6-split` (per-commit walk + full suite), `$R/wt-review-s6-tsan` (branch `san/s6` = head + 2 san-only commits). Scripts and raw output: `$R/runs/s6v/`.

### 6.2 Per finding

**F1 (P2) Build-Progress Demand dropped to zero while a CONCAT task held the batch. FIXED by counting held batches, plus "a refusal is final".**
- Why not "a refusal is final" alone: the undercount is not limited to a second evaluation. Memory Admission is first read when every other condition holds, and that moment can be mid-CONCAT without any earlier refusal: (a) a join held by `channels_pending` or `session_pending` is first measured when the other Producer's Construction Site finishes; (b) the Closure Wake of Build Layout Completion is only queued before the downstream notification that starts the build CONCAT, so the CONCAT's claim can run before the join's hint. A final refusal does not make that first reading right. The property "a batch's demand never decreases before its hash table is built" needs the held batches in the sum.
- What changed: `sirius_physical_concat` records, under its existing mutex, the decoded bytes its tasks have claimed per partition (`claimed_input_bytes()`, monotone; `plan_pull_for_partition` now returns the group with its byte sum, which it computed already). `early_probe_activation::memory_admitted` charges every batch still in the build CONCAT's input (landing + 2 copies, as before) and then every claimed byte as landing + 2 copies (residency of a claimed batch can no longer be read, so it is charged as not resident). The repository is read first, the claimed bytes second: a batch claimed in between is counted twice, never missed. The join's build port is no longer read and `deposited_build_copies` is gone: no hash table is built while the latch is armed (the latch closes at the first `schedule_build`), so every claimed byte is still owed its copies; the copy that has turned into usage by then is over-counted, i.e. the rule errs towards refusing. One constant `build_copies = 2`, `charge_build_batch` lost its `copies` parameter.
- "A refusal is final" was adopted as well, for a different reason (reviewer F5 d): with a stable demand a later reading can only differ through `used`, and re-reading on every hint pass repeats repository scans and per-batch try-locks under `op_state_mutex` for a join that is short of memory. Now there is exactly one Memory Admission reading per join; `claim` closes the latch on `memory_refused` (log line `closed verdict=memory_refused` with the demand and headroom of that reading).
- Cost of the choice: `claimed_input_bytes()` is one mutex + one small vector copy per join per query; the CONCAT's claim adds one saturating add under a lock it already holds. Lock order `op_state_mutex` -> CONCAT `lock` (the CONCAT never calls into the join under its mutex).
- Exception to "final" (reviewer F5 c, subagent finding E; small and clearly correct, so fixed): a reading that meets a build batch a writer holds (`try_to_read_only` fails, e.g. the downgrade executor during a spill copy) decides nothing. The latch stays armed with verdict `memory_refused` and the reading is repeated at the next request; only a complete reading can close the latch. Without this, "final" would have turned one overlapping spill copy into a lost activation.
- Tests: the developer test that pinned the wrong behaviour ("once its CONCAT claimed it the join is admitted") is replaced in `test_early_probe_activation.cpp` "Memory Admission refuses a join whose build would not leave room, for good": pending batch needs two copies; exact fit admits; **a batch its CONCAT task holds is still owed its copies** (refused with room for 2 copies, admitted with room for landing + 2); **a refusal is final** (the repository emptied afterwards does not activate; Ordinary Probe Activation follows at the deposit); writer-held batch leaves the join armed and it is activated once the writer is gone; no GPU refused. `test_physical_concat.cpp` "sirius_physical_concat records the bytes its tasks have claimed per partition". `charge_build_batch` unit sections updated.

**F3 (P2) header / docs said `claim` reads only lock-free state and repository sizes. FIXED by telling the truth; locking not removed.**
- `early_probe_activation.hpp` @file and `task-creator.md` now state: no lock while a condition other than Memory Admission is pending; the one Memory Admission reading takes, one at a time and always after `op_state_mutex`, the input repository's mutex, a shared try-lock per waiting batch, and the build CONCAT's mutex; cost linear in the number of waiting build batches.
- Why the locking stays: sizes and residency of a batch are only readable through a batch accessor (`get_batch_rows_and_bytes` itself takes `to_read_only()`), and the repository offers no lock-free listing. Removing them would need a per-partition byte and residency ledger maintained by PARTITION and the downgrade executor: a larger change with its own races. With one reading per join the cost is bounded.

**F4 (P2) clang-format churn in `sirius_plan_comparison_join.cpp`. REMOVED.** S6's diff in that file is the one line `join->early_probe = params.early_probe;`. Item for #2570: the base is not clang-format clean at `sirius_plan_comparison_join.cpp:734` (`discovery_runs` alignment) and `:901-912` (`make_hash_join` call); pre-commit reformats them whenever the file is touched (commit with the two hunks unstaged, or fix in #2570).

**F6 (P3) `_build_first` defaulted to true.** The join now stores `input_order {unbound, build_first, probe_first}` (private), set by `note_partition_inputs`; `build_first()` is false for an unbound join, so `started_consumers` follows all its ports (the over-approximating direction) and `bind_early_probe` does not arm it. Test: T3 section "a lower join that was never told which side starts first contributes both sides" (`partitioned_join_options::bind_inputs`). The operator kinds in `consumed_channel` / `wire_early_probe_activation` stay hard-coded (not requested; a new Consumer kind has to be added there, as in the scan-binding code).

**F7 (P3) admission-spaces helper.** Moved out of `sirius_engine.cpp` into the module as `op::memory_admission_spaces(gpu_spaces, configs, active_gpu_ids)` and tested ("memory_admission_spaces lists every GPU of the query or none"). An active GPU without a memory space or without a configuration is no longer dropped: a WARN line names it and the result is empty, so every armed join is refused Memory Admission and keeps Ordinary Probe Activation (dropping only that GPU would admit builds against GPUs that were never measured). `request_on_pipeline_close` "before start" debug check: NOT added (an operator has no cheap, race-free view of "the query has started"; the header keeps the contract sentence).

**F8 (P3) docs.** `dynamic-filters-implementation-plan.md` records the third accepted deviation (criterion 6: validated by unit tests and one forced refusal with a test-only memory configuration; bounds the build only). GLOSSARY and the header carry "or that Consumer's pipeline has finished". Bare "admission" removed from identifiers: `early_probe_activation::memory_admission_space`, `memory_admission_spaces`. GLOSSARY "Build-Progress Demand" says it counts a batch a running CONCAT task holds. `memory-management.md`: new demand formula, one reading, final refusal, and the explicit statement that the rule bounds the build only and reserves nothing.

**F2 (P2) sanitizers / race tests. ADOPTED + RUN.**
- The reviewer's 10 cases (`review/s6-tsan` 2f9fce0b) were rewritten into the files and commits they belong to (no "review" wording, tags inside the existing selections, iteration counts and assertions kept): 3 terminal-state race cases in the contract commit C2 (`test_sirius_dynamic_filter.cpp` x2, `test_dynamic_filter_publisher.cpp` x1, tags `[dynamic_filter][channel_lifecycle|publication_lifecycle][concurrent]`); 2 Closure Wake cases in c3 (`test_pipeline_closure_wake.cpp`: wake racing query retirement; non-standard exception from `schedule`); 5 join-level cases in c6 as `test/cpp/operator/test_early_probe_activation_races.cpp` (`[early_probe][race]`: closure vs ordinary request, finalize vs closure, many concurrent requests, finalize between a wake's check and its answer, undelivered wake leaves the join armed). Shared helpers: `test/cpp/utils/thread_race_test_utils.hpp` (C2), fixture `test/cpp/operator/early_probe_test_utils.hpp` (c6; `test_early_probe_activation.cpp` uses it).
- Found while adopting: `sirius_pipeline::post_closure_wakes` caught only `std::exception`; anything else escaped `update_pipeline_status` before the downstream notification and the completion. Now `catch (...)` as well, reported to the query the same way; the two tests assert `CHECK_NOTHROW` (c3, c6).
- Clang sanitizer build fix 5634c746: NOT adopted. It is an environment-variable hook (`SIRIUS_REVIEW_INC` pointing at copies of `duckdb/third_party`) in `cmake/sirius-duckdb-provider.cmake`, not a fix. Follow-up outside S6: the `clang-tsan` / `clang-asan` presets do not build at the base because conda clang keeps `-isystem $CONDA_PREFIX/include` ahead of DuckDB's third-party include directories (re2, thrift, fmt); a real fix orders those directories in `sirius_duckdb_dependency`. Same for the LeakSanitizer hole: `test/cpp/unittest.cpp:214` ends with `std::quick_exit`, which skips the leak check (09af3e90 adds an explicit `__lsan_do_leak_check()` behind an env var; not adopted).
- Sanitizer runs on the final head: branch `san/s6` = final head + those two san-only commits, worktree `$R/wt-review-s6-tsan`, scripts `$R/runs/s6v/bin/{sbuild,srun}.sh`. Results: section 6.3. ASan and LeakSanitizer: 0 reports. TSan: 0 reports on the 82 unit-level cases (run on the head before the engine-level test was added, `tsan_s6.log`); with the two engine-level cases (a real engine in the test process) 14 reports whose racing accesses are all inside DuckDB's bundled jemalloc (`base.c:545`, `tcache.c:382/401`, the family the reviewer saw) and one inside cuCascade's `cuda_event_completion_poll.hpp:71` (`bump_ticket`); none of the racing accesses is in code this work adds or changes. Pre-existing, not S6; listed as a follow-up with the clang preset.

**F9 (P3) per-commit build evidence.** Every commit of both branches was built (`sirius_library sirius_unittest sirius_cuda_fault_test`, release) and ran its own tests: section 6.3.

**Item 8, "memory refusal is unreachable in an engine run": CORRECTED, and now an engine test.** Sections 4.1 (Pressure row), 4.4 and 5.3 above are wrong on this point: the reviewer reproduced `[early_probe] join 15 closed verdict=memory_refused` on q3 with a TEST config with a low stop fraction (`$R/runs/s6r/pressure/test_config_stop05.yaml`), and with the corrected demand q9 join 32 is refused at the 20 GB TEST config (demand 10.48 > headroom 6.32 GiB). Engine-level test added in c6: `test/cpp/operator/test_early_probe_memory_refusal.cpp` (`[early_probe][hash_join][gpu_execution]`, harness `mgpu_test_utils.hpp`, generated parquet 400k-row build / 8M-row probe, own single-GPU yaml with `downgrade_stop_fraction: 0.000001`): (1) refused: 0 activations, >= 1 closed, log line `verdict=memory_refused`, GPU result = DuckDB CPU with `all_joins` and with `off`; (2) control with the default stop fraction: activated, no refusal line. Mutation check (stop 0.6 in case 1) fails as expected.

### 6.3 Gates on the final head

**Per-commit build + own tests** (`$R/runs/s6v/bin/walk.sh`, one lock hold per build and per test run, targets `sirius_library sirius_unittest sirius_cuda_fault_test`, release; `$R/runs/s6v/walk.status`, logs `$R/runs/s6v/logs/walk_<n>_*.log`). Test spec grows with the series: 1 `[dynamic_filter][channel_lifecycle]`; 2 + `[dynamic_filter][publication_lifecycle]`; 3 + `[closure_wake]`; 4-9 + `[early_probe],[physical_concat]` (from 6 on this includes the engine-level refusal test).

```
1 97350d6c build=0 test=0 [All tests passed (400 assertions in 11 test cases)] 03:27:31 | feat(dynamic-filter): read channel and session terminal state without a lock
2 c110a38d build=0 test=0 [All tests passed (570 assertions in 19 test cases)] 03:49:12 | test(dynamic-filter): guarantee a finalized construction site leaves its session terminal
3 ccf72229 build=0 test=0 [All tests passed (610 assertions in 25 test cases)] 04:08:54 | feat(pipeline): request operators when a pipeline finishes
4 c4a3b398 build=0 test=0 [All tests passed (16035 assertions in 65 test cases)] 04:25:31 | feat(hash-join): decide Early Probe Activation and its Memory Admission
5 7c0fa8a3 build=0 test=0 [All tests passed (16084 assertions in 68 test cases)] 04:34:34 | feat(hash-join): find a probe side's Started Consumers and latch one early activation
6 eea0c79c build=0 test=0 [All tests passed (40652 assertions in 84 test cases)] 04:36:49 | feat(hash-join): activate the probe side early, off by default
7 95e385b5 build=0 test=0 [All tests passed (40652 assertions in 84 test cases)] 04:41:46 | feat(hash-join): activate the probe side early for joins that publish dynamic filters
8 ac375646 build=0 test=0 [All tests passed (40652 assertions in 84 test cases)] 04:43:23 | feat(hash-join): activate the probe side early for every eligible BUILD_PROBE join
9 61ba7deb build=0 test=0 [All tests passed (40652 assertions in 84 test cases)] 04:43:52 | docs(hash-join): document Early Probe Activation
```

**Full suite** (`flock $R/machine.lock pixi run make test` in `$R/wt-s6-split`, log `$R/logs/s6v_make_test2.log`): make_test rc=0 04:52:35 head=61ba7deb

```
shard-0        exit 0      288s  All tests passed (2376104 assertions in 821 test cases)
shard-1        exit 0       65s  test cases:   820 |   819 passed | 1 failed as expected
shard-2        exit 0       87s  All tests passed (4351264 assertions in 820 test cases)
shard-3        exit 0      211s  All tests passed (35696592 assertions in 820 test cases)
shard-4        exit 0      142s  All tests passed (5483898 assertions in 820 test cases)
shard-5        exit 0       44s  All tests passed (126197 assertions in 820 test cases)
shard-6        exit 0      234s  All tests passed (1143185 assertions in 820 test cases)
shard-7        exit 0       68s  All tests passed (512850 assertions in 820 test cases)
context        exit 0       41s  All tests passed (51 assertions in 5 test cases)
cuda_fault     exit 0        2s  All tests passed (558 assertions in 8 test cases)
fault_mgpu     exit 0       25s  All tests passed (26152 assertions in 18 test cases)
multi_gpu      exit 0      147s  All tests passed (5738555 assertions in 166 test cases)
late_mat       exit 0       19s  All tests passed (818214 assertions in 167 test cases)
late_mat_fused exit 0        6s  All tests passed (117 assertions in 2 test cases)
```

**Sanitizers** (S6 tests incl. the adopted race tests and the engine-level test; spec `[early_probe],[closure_wake],[dynamic_filter][channel_lifecycle],[dynamic_filter][publication_lifecycle],[physical_concat]`; logs `$R/runs/s6v/logs/{tsan,asan,lsan}_s6c.log`):

```
san run tsan '' rc=0 04:41:34 log=/opt/dlami/nvme/dfperf/runs/s6v/logs/tsan_s6c.log reports=14
san run asan '' rc=0 04:42:04 log=/opt/dlami/nvme/dfperf/runs/s6v/logs/asan_s6c.log reports=0
san run lsan '' rc=0 04:43:11 log=/opt/dlami/nvme/dfperf/runs/s6v/logs/lsan_s6c.log reports=0
tsan: All tests passed (40652 assertions in 84 test cases)
asan: All tests passed (40652 assertions in 84 test cases)
lsan (explicit leak check before quick_exit): All tests passed (40652 assertions in 84 test cases)
TSan report sites (racing access):
1 cucascade::exec::detail::bump_ticket(CUstream_st*, cudaError, void*)
      6 duckdb_je_base_alloc_edata
      7 tcache_bin_flush_impl_small
```

**pre-commit** on the S6 range: every hook passes on all files the two branches change (`pixi run pre-commit run --files <files of 3de4ff90..prod/s6>`), with `src/planner/sirius_plan_comparison_join.cpp` left out: its two unformatted hunks belong to #2570 (F4).

**Result identity and timing** (session `t2`, `$R/runs/s6v/`, tables `out/t2_*.md`): 22 TPC-H SF1000 queries, per query ONE lock hold with five fresh processes in the order all_joins, off, off, all_joins, base; all_joins / off = the same binary (`$R/wt-s6`) with `SET sirius_test_early_probe_activation` under `SIRIUS_ENABLE_TEST_OPTIONS=1`; base = `$R/wt-stack2` (3de4ff90). 1 warm + 8 hot per process, first hot dropped, 14 samples per arm, medians. Config `/home/ubuntu/sirius/specific_config.yaml` unmodified (md5 30cb0741). 110 processes, all rc 0. Results identical 22/22 in all three arms (q11 after sorting).

| q | off ms | all_joins ms | delta | % | base ms | all - base | result |
|---|---|---|---|---|---|---|---|
| 1 | 466.1 | 465.2 | -1.0 | -0.2 | 467.1 | -2.0 | same |
| 2 | 154.5 | 130.0 | -24.5 | -15.8 | 154.7 | -24.6 | same |
| 3 | 620.0 | 577.1 | -42.9 | -6.9 | 619.9 | -42.7 | same |
| 4 | 308.4 | 308.0 | -0.4 | -0.1 | 308.1 | -0.0 | same |
| 5 | 683.1 | 629.8 | -53.2 | -7.8 | 683.9 | -54.1 | same |
| 6 | 377.4 | 377.5 | +0.2 | +0.0 | 377.7 | -0.2 | same |
| 7 | 705.5 | 684.2 | -21.3 | -3.0 | 706.9 | -22.7 | same |
| 8 | 896.6 | 845.9 | -50.6 | -5.6 | 898.7 | -52.8 | same |
| 9 | 1420.8 | 1312.6 | -108.2 | -7.6 | 1418.9 | -106.3 | same |
| 10 | 880.9 | 874.6 | -6.3 | -0.7 | 882.1 | -7.5 | same |
| 11 | 176.2 | 174.9 | -1.2 | -0.7 | 177.3 | -2.3 | same |
| 12 | 688.6 | 681.9 | -6.7 | -1.0 | 687.9 | -6.0 | same |
| 13 | 1271.0 | 1272.1 | +1.1 | +0.1 | 1270.1 | +2.0 | same |
| 14 | 685.7 | 651.3 | -34.5 | -5.0 | 695.4 | -44.2 | same |
| 15 | 531.0 | 530.5 | -0.5 | -0.1 | 531.5 | -1.0 | same |
| 16 | 299.2 | 284.2 | -15.1 | -5.0 | 306.1 | -22.0 | same |
| 17 | 497.0 | 496.9 | -0.1 | -0.0 | 497.3 | -0.4 | same |
| 18 | 1099.0 | 1017.5 | -81.4 | -7.4 | 1094.6 | -77.1 | same |
| 19 | 867.2 | 867.4 | +0.2 | +0.0 | 867.3 | +0.1 | same |
| 20 | 770.7 | 767.9 | -2.9 | -0.4 | 770.4 | -2.5 | same |
| 21 | 1115.0 | 1055.4 | -59.6 | -5.3 | 1109.9 | -54.6 | same |
| 22 | 382.0 | 366.6 | -15.4 | -4.0 | 382.0 | -15.4 | same |
| sum | 14896 | 14372 | -524 | -3.52 | 14908 | -536 |  |


## 7. Awaiting human decision

Status of this section: written before the last code change. Option E below is IMPLEMENTED on the final head (an unreadable batch leaves the join armed; section 6.2, F1). The default mode is unchanged (`all_joins`). Nothing else in this section was acted on. Benchmark-config margin on the final head: the tightest admitted join is q9 join 32, demand 19.7 GiB against 46.4 GiB of headroom (the demand is higher than the 9.7 GiB of section 4.3 because batches a CONCAT task already holds are now counted, and charged as not resident).

### F5: what Memory Admission of Early Probe Activation covers under memory pressure

Default mode stays `all_joins` (decided). The question is how much of the gap below to close before merge, and how much to record as a known limit.

**The four gaps**

- (a) The rule sets aside the build's demand only. Early probe output is limited by ordinary reservations and downgrade.
- (b) Nothing is reserved. Several joins of one query, or joins of concurrent queries, are each admitted against the same free memory.
- (c) `data_batch::try_to_read_only` fails while the downgrade executor holds a batch during a spill copy. `early_probe_activation::memory_admitted` then returns false, which reads as `memory_refused`.
- (d) Repeated evaluation while refused. Removed by "a refusal is final".

**Interaction to decide with this (new):** with "a refusal is final", gap (c) changes from "refused on this pass, read again on the next" to "closed for good because one batch was locked for a moment". It costs speed only, never correctness, and only happens while a spill is running. See option E.

**Pressure evidence that exists (all TEST configs, never benchmark numbers)**

| source | config | what was compared | result |
|---|---|---|---|
| developer, `$R/runs/s6/out/pressure.md`, IMPL 4.4 | 20 / 16 / 12 / 11 / 10 GB per GPU | `all_joins` vs base binary (S6 absent), 3 iterations, 1 process per arm | 15/15 results equal; 150 activations, 0 refusals. OOM reschedule lines base -> all: q9@20 2 -> 10, q18@20 2 -> 0, q18@16 0 -> 6, all others 0 -> 0 (q14@10: 603 in both). Downgrade lines go both ways (q3@20 84 -> 62, q7@20 150 -> 260, q8@16 112 -> 606). Hot times equal or better with `all_joins` in every row but q18@16 (2.22 1.92 -> 2.39 1.96 s) |
| reviewer agent B, `$R/runs/s6r/stop05_*` | benchmark memory, `downgrade_stop_fraction: 0.05` | q3 `all_joins` vs `off`, same binary | join 15 `memory_refused` (demand 2.054 GiB) in every iteration; result equal to `off`; no hang |
| reviewer agent B, 12 / 16 / 20 GB `all_joins` vs `off` | - | - | **never run**: configs written (`$R/runs/s6r/pressure/test_config_{12g,16g,20g}.yaml`), no output directories |
| this note, `$R/runs/s6r/b20g_{allset,off}` | 20 GB per GPU | q9, q18; `all_joins` vs `off` by setting, same binary (the `$R/wt-s6` extension built 29 Nov 00:39, which already has "a refusal is final"); 1 cold + 2 hot iterations, 1 process per arm | below |

| q | arm | hot s (median) | OOM reschedule / OOM / downgrade lines | early probe | result |
|---|---|---|---|---|---|
| 9 | off | 1.92 2.25 (2.09) | 6 / 9 / 668 | - | 3c0ffa71 |
| 9 | all_joins | 2.00 1.84 (1.92) | 0 / 0 / 634 | 4 joins activated; join 32 `memory_refused` (demand 10.48 > headroom 6.32 GiB) in all 3 iterations | same |
| 18 | off | 2.36 2.49 (2.43) | 4 / 6 / 402 | - | 0143cbef |
| 18 | all_joins | 2.37 2.07 (2.22) | 4 / 6 / 334 | 3 joins activated, 0 refused | same |

What the data supports, and what it does not:

- Supported: under 10 - 20 GB caps every query finished with the base's / `off`'s result, and `all_joins` was not slower in any hot median but one (q18 at 16 GB, +0.1 s, n = 2).
- Supported: the OOM reschedule count is noise at this sample size. The same `off`-like arm gave 2 (developer, base) and 6 (here) on q9 at 20 GB; `all_joins` gave 10 (developer) and 0 (here). The developer's "10 vs 2" is not evidence of a regression, and "0 vs 6" is not evidence of an improvement.
- Changed since the developer's run: join 32 of q9 was admitted then (demand read as 3.49 GiB) and is refused now (10.48 GiB, since CONCAT-claimed batches are counted). The one join behind the "10 vs 2" worry is no longer activated early at 20 GB.
- Not measured at all: two or more queries running at once; any run where gap (b) or (c) was shown to bind (no log line tells them apart from an ordinary refusal or OOM retry); 12 and 16 GB with the current binary; more than 2 hot samples per arm.

**Options**

| | A. Keep the rule, document the limits | B. Shared ledger of admitted demand | C. Charge an estimate of early probe output | D. Default `filter_joins` |
|---|---|---|---|---|
| What changes | Nothing in code. `docs/super-sirius/memory-management.md` "Memory Admission of Early Probe Activation" already states (a) and (b); add (c) and the table above to `dynamic-filters-implementation-plan.md` as "validated by unit tests, one engine test and TEST-config runs only" | New small class (per-GPU atomic byte counters) owned by `SiriusContext` beside `dynamic_filter_stats`, passed through `op::memory_admission_spaces` into `early_probe_activation::wiring`. `memory_admitted` tests `used + ledger + demand <= stop` and adds `demand` on admission; the join subtracts it when its last hash table is built or it finalizes (`sirius_physical_hash_join`). Owned by the context, it covers concurrent queries too; owned by the query, only one query | `memory_admitted` adds a probe-side term to `demand`. Needs a size for the probe side at Build Layout Completion: planner cardinality x row width from `sirius_plan_comparison_join.cpp`, since measured ratios (`estimate_port_total_input_bytes`) do not exist yet at that point | `sirius_config.hpp`: `early_probe = filter_joins`; docs; benchmark tables re-measured |
| Size | docs only | about 150 lines + unit tests; no new lock | about 200 lines + a new planner-to-join value; tuning | 1 line + docs |
| Runtime cost | none | 1 atomic add per admitted join, 1 subtract per join | none at run time | gives up the gain of joins without a Publication Plan (design Q1: about 190 of 500 ms of the suite gain) |
| Risk | (b) stays open: N joins can each pass against the same headroom, then rely on downgrade / OOM retry. Seen to be survivable, not shown to be cheap with concurrent queries | Counts demand twice while a build is in progress (bytes already in `used` stay in the ledger until release), so it refuses more than needed: fewer early activations under pressure, none lost without pressure. A missed release would refuse every later join, so the release must sit in the join's teardown path | Estimates are planner numbers: an overestimate refuses joins on the benchmark config and loses the measured gain; an underestimate protects nothing. Design 6.2 rejected this for that reason | Removes the joins whose gain rests only on this rule; does not fix (a) - (c) for joins with a filter |
| What the pressure data says | Consistent with A: no wrong result, no hang, no slower median at 20 GB, refusal works in an engine run | (b) is visible in the logs but not shown to cost anything: joins of one query were admitted with summed demand above the smallest headroom logged (developer q9@20: 6.76 vs 4.19 GiB, the run with 10 reschedule lines; q3@12: 6.04 vs 5.84 GiB), and those runs returned the same result at equal or better time. Headroom is read at different moments per join, so these sums overstate the overlap. Concurrent queries, where B matters most, were never run | No measurement shows early probe output causing a loss: downgrade lines were lower with `all_joins` in both same-binary rows here (634 vs 668, 334 vs 402); against the base binary they went both ways | Not supported: `all_joins` was as fast or faster than `off` under pressure in both queries |

**E (independent of A - D, small): an unreadable batch should not be a final refusal.** In `early_probe_activation::memory_admitted`, when `try_to_read_only` fails, either charge the batch from a size that needs no lock (as CONCAT-claimed batches already are, through `sirius_physical_concat::claimed_input_bytes`) or return "not decided" so the join stays armed for the next request. About 20 lines + one unit test. Without it, "a refusal is final" turns a spill copy that happens to overlap the single evaluation into a lost activation; this is a speed loss under pressure only.

**Recommendation**

1. Merge with A + E: keep `all_joins`, state (a) - (c) and the evidence table in the docs, and fix the unreadable-batch case so that "final" applies to real refusals only.
2. Open B as a follow-up issue, context-owned, gated on a measurement that shows it matters: 2 concurrent streams of q9 + q18 at the 20 GB TEST config, `all_joins` vs `off`, at least 5 hot samples per arm, counting OOM reschedules and wall time. Do B if `all_joins` loses there; close the issue if it does not.
3. Not C (no usable estimate at decision time). Not D (the data does not ask for it, and the default is decided).

**Decision needed:** accept 1 and 2, or require B before merge.

