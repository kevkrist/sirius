# Review - S6 Early Probe Activation, round 2 (memory reading)

Head `prod/s6` f8be56a3 (9 commits on `prod/s6-contract-2570` c110a38d on 3de4ff90). Delta reviewed: `prod/s6-round1` 61ba7deb -> f8be56a3 (15 files, +742/-308). Date 2026-11-29.
Review worktree `$R/wt-review-s6-r2`, branch `review/s6-r2` (3c2e4850 = head + probes; plus uncommitted read-only `[r2_dbg]` log lines from `runs/s6r2/bin/apply_dbg.py`). Sanitizer branch `san/s6-r2` (6c00138d) in `$R/wt-review-s6-tsan`. `$R/wt-s6` and the `prod/*` branches were not touched. Scripts, logs, tables: `$R/runs/s6r2/{bin,logs,out}`, status log `$R/runs/s6r2/status.txt`.
Machine: 4 x RTX PRO 6000 (96 GB), shared with another agent; every build / GPU process under `flock $R/machine.lock`. Timing and the 22-query pass used `/home/ubuntu/sirius/specific_config.yaml` unmodified; pressure runs used TEST configs only (`runs/s6r/pressure/test_config_{12,16,20}g.yaml`, new `runs/s6r2/pressure/test_config_{13,14,15}g.yaml`).
Independence: single reviewer, no sub-agents; the developer's notes were read after my own probes were designed, and none of his numbers is used without my own run.

**Decision: changes requested - one P2 (F1), small. No P0/P1.** The routing record itself held up under every probe: exact, race-free under TSan, equal to the bytes the hash join really builds on, placed on the GPU that really builds. The completion rule cannot report early and does not hang a healthy query. The stability claim reproduces on 16g and 20g with the clean head. What does not hold is the one sentence the round was meant to make true: "the charge is never too low". The 3x charge is too low for every build narrower than 8 B/row and has zero margin at 8 B/row, measured in the engine on the benchmark config. No benchmark verdict changes because of it (at least 35 GiB left below the stop threshold after the demand, on every GPU of every reading), so this is a soundness fix, not a performance risk.
Not run by request: full timing gate, full `make test`, per-commit builds, pre-commit, ASan/LSan (the delta adds no ownership; round 1 covered the unchanged parts).

## Ranked issues

| Rank | ID / title | Priority | Category | Group | Reachability | Evidence | Impact |
|---|---|---|---|---|---|---|---|
| 1 | F1 3x charge is below the real build need for narrow builds | P2 | oom-retry | production | default (`all_joins`), any build < 8 B/row; verdict changes only under memory pressure | reproduced (unit + engine, benchmark config) | Memory Admission admits up to `16 B x rows - 2 x bytes` per GPU more than it sets aside (measured 0.36 GiB/GPU on q22; bound 4 GB/GPU at `max_build_hash_table_bytes` 8 GB); header and docs state the opposite |
| 2 | F2 Routed bytes are below the build table's bytes after a host round trip | P3 | correctness | production | supported-nondefault (build batch spilled before its CONCAT) | reproduced (magnitude); cause not established | +4 B/row (10-27 % of the build) not in the demand, exactly in the case the rule exists for; inside the 3x margin for wide builds, adds to F1 for narrow ones |
| 3 | T1 No concurrent test of the routing record in the PR; "record before deposit" pinned only through an error path | P3 | test-rigor | tests | default | reproduced (mutation M3) | a reorder in `sink` on the success path is caught only by a test about a null batch |
| 4 | F3 Routing record lands inside the "Started Consumers and latch" commit; per-commit builds not run | P3 | config-build | production | default | static (`git show --stat bfd90a56`, R2_HANDOFF) | history harder to review / bisect; "each commit builds" unproven for c4-c6 |
| 5 | N1 `routing_record` exposes two counters the caller must combine with the pipeline flag | Nit | design | nits | - | static | completion rule split between PARTITION and its reader |

## Production findings

### F1 - [P2] The 3x charge under-counts builds narrower than 8 B/row
- Context. Build-Progress Demand is meant to cover what the build side still needs on its GPU until the hash table exists. The rule charges `3 x routed bytes` = landing + concatenated output + "hash table with its working set", i.e. it assumes the hash table costs at most as many bytes as the build rows.
- Location. `src/op/early_probe_activation.hpp:199` (`build_copies = 2`), `:226` (`saturating_mul(build_copies + 1, partition_bytes)`), comment `:207-212` ("never too low"); `docs/super-sirius/memory-management.md:166-167,177` ("never too lenient").
- Cause. cuDF's three BUILD_PROBE tables cost a fixed 16 B per build row, whatever the row width. What the GPU holds once the table is built is the build batch plus the table, `B + 16 x rows`; before that, landing plus CONCAT output, `2 B`. The real need is `max(2 B, B + 16 x rows)`. `3 B` is below it whenever a row is narrower than 8 B, equal at 8 B, and above it by `B` (50 % of the real need) from 16 B/row up. The engine already knows the constant: `config::BUILD_PROBE_HASH_TABLE_BYTES_PER_ROW = 16` (`src/sirius_config.hpp:84`), used to choose BUILD_PROBE.
- Evidence (unit, probe P4, `runs/s6r2/logs/ut_probes_release.log`): `cudf::hash_join`, `distinct_hash_join`, `filtered_join` on 8.4 M rows each keep exactly 16.0 B/row, no transient above it. int32 key only: need 5.00 B, charge 3 B. int64 key only: 3.00 B. 16 B/row: 2.0 B. 32 B/row: 1.5 B. 64 B/row: 1.25 B.
- Evidence (engine, benchmark config, one pass of 22 queries, `runs/s6r2/out/p22_table.md`; need = decoded bytes of the batch the join builds on + bytes the build task's stream kept for the table):

| q / join | type / table | rows per partition | B/row | charge 3 B (GiB/GPU) | measured need | need / B | charge - need |
|---|---|---|---|---|---|---|---|
| 22 / 33 | ANTI / filtered | 47.8 M | 4.0 | 0.534 | 0.890 | 5.00 | -0.356 |
| 3 / 8 | INNER / distinct | 30.0 M | 4.0 | 0.335 | 0.559 | 5.00 | -0.224 |
| 22 / 28 | SEMI / filtered | 19.1 M | 4.0 | 0.213 | 0.356 | 5.00 | -0.142 |
| 9 / 19 | INNER / distinct | 10.9 M | 4.0 | 0.121 | 0.202 | 5.00 | -0.081 |
| 20 / 18, 8 / 44 | SEMI, INNER | 2.2 M, 1.3 M | 4.0 | 0.024, 0.015 | 0.040, 0.025 | 5.00 | -0.016, -0.010 |
| 21 / 18 | INNER / distinct | 182.7 M | 8.0 | 4.084 | 4.084 | 3.00 | 0.000 |
| 21 / 33, 5 / 35, 20 / 31, 18 / 14 | SEMI, INNER | 69.7 M ... | 8.0 | 1.557 ... | = charge | 3.00 | 0.000 |
| 8 / 41 | INNER / distinct | 91.1 M | 22.0 | 5.602 | 3.225 | 1.73 | +2.377 |
| 3 / 15 | INNER / distinct | 147.1 M | 15.0 | 6.163 | 4.246 | 2.07 | +1.917 |
| 9 / 32 | INNER / distinct | 375.0 M | 10.0 | 10.478 | 9.081 | 2.60 | +1.397 |

- Reach and size. Default mode, any SEMI/ANTI/INNER join whose build is a lone int32 key: 7 of the 55 joins activated in the benchmark pass (q3 j8, q8 j44, q9 j19, q17 j7, q20 j18, q22 j28, q22 j33), and 5 more sit exactly at 3.00 B. The gap per GPU is `16 x rows - 2 B`; BUILD_PROBE caps `16 x rows` at `max_build_hash_table_bytes`, so with the benchmark's 8 GB the gap is at most 4 GB per GPU (int32 key). On the benchmark config no verdict depends on it (worst GPU: used + demand 15.4 of 51.3 GiB). On a small-memory config a narrow join is admitted where its own rule, applied to the true need, would refuse.
- Why P2 and not lower: the brief of this round is a provably sound reading, and the code comment and the docs assert soundness in so many words; measurement refutes them on the default path. Not P1: bounded, no wrong result, no hang, nothing on the benchmark config.
- Fix (property, then cheapest mechanism). Property: `demand(g) >= max(2 x bytes(g), bytes(g) + 16 x rows(g))` for the partition placed on g. Cheapest: add the table at the engine's own constant instead of a third copy of the bytes, `demand = 2 x bytes + rows x BUILD_PROBE_HASH_TABLE_BYTES_PER_ROW` (an upper bound of the property; lower than today from 16 B/row up, so it also refuses less). The rows are already at hand twice: the join's measured build rows that selected BUILD_PROBE, or one more sum per destination in the routing record (the batch's row count is known where its size is read). The exact `max(...)` form additionally stops charging wide builds a third copy (it would admit 12g q3 join 15: need 4.25 GiB, headroom 5.84, refused today at 6.16).
- Regression check (proposal): the existing exact-threshold case of `test_early_probe_activation.cpp:714` with a one-column INT32 batch, asserting the verdict turns at `bytes + 16 x rows`; plus probe P4 kept as a guard on the 16 B/row constant.
- Docs to correct with it: `early_probe_activation.hpp:194-212`, `memory-management.md:166-177` (formula, "never too lenient"), GLOSSARY "Build-Progress Demand" is fine as worded.

### F2 - [P3] After a host round trip the build table is 4 B/row larger than what was routed
- Evidence (15g TEST config, `python3 runs/s6r2/bin/table.py f15g_rall`): q9 join 22: routed 0.140 GiB/GPU, built 0.178 (+27 %); q9 join 29: 0.935 vs 1.097 (+17 %); q18 join 24: partitions 0 and 3 equal, partitions 1 and 2 (the two whose batch landed inside the build task, `stream_alloc_before != 0`) +10 %. The difference is 4.0 B x rows in all three. On the benchmark config (nothing spilled) routed == built to 0.00 % on every partition of every join.
- Cause: not established. The size recorded at deposit (`get_uncompressed_data_size_in_bytes()` of the GPU representation) is smaller than the decoded size of the same batch after it went to host and back; one 4-byte-per-row column is represented more compactly before the trip.
- Impact: the demand misses 10-27 % of the build in exactly the pressure case. For builds wider than ~10 B/row the 3x margin absorbs it (q9 j29: need 1.87 x routed). For narrow builds it adds to F1.
- Property: the record holds the size the batch has when decoded on a GPU. Cheapest route: find which representation reports the smaller number and make `get_uncompressed_data_size_in_bytes()` agree across tiers (that also fixes CONCAT's group sizing, which uses the same call); no margin constant.

### F3 - [P3] Commit structure
- `bfd90a56` "find a probe side's Started Consumers and latch one early activation" also introduces the PARTITION routing record (`sirius_physical_partition.{hpp,cpp}` +92, `test_physical_partition.cpp` +196). It is an independent PARTITION feature with its own tests and belongs in its own commit before first use. CONCAT is back to base: `git diff 3de4ff90 prod/s6 -- src/op/sirius_physical_concat.* test/cpp/operator/test_physical_concat.cpp` is empty (checked).
- R2_HANDOFF: per-commit builds were not run after the fold, only `-fsyntax-only` on the TUs of c4-c6. The later gate has to walk the series.

## Test findings and coverage gaps

### T1 - [P3] The record's concurrency and ordering are untested on the success path
- The PR's new tests are single-threaded. `test_early_probe_activation_races.cpp` was not extended. Mutations (`runs/s6r2/bin/mutate.py`, results `runs/s6r2/status.txt`, `mutsum.sh`):

| Mutant | Change | PR tests | Review probes |
|---|---|---|---|
| M1 | `build_copies` 2 -> 1 | killed (15 assertions, `test_early_probe_activation.cpp:173-203,749-892`) | killed (P2) |
| M2 | Build Layout Completion = pipeline finished only | killed (`:778,791-800`) | killed (P2) |
| M3 | bytes recorded after the deposit instead of before | killed only by `test_physical_partition.cpp:1852` (null batch, error path) | survived (P1's reader never hit the window) |
| M4 | `routed_inputs` counted before the deposit | killed (`test_early_probe_activation.cpp:778`, `test_physical_partition.cpp:1854`) | killed (P2:260) |
| M5 | claims not counted | killed (117 assertions in `test_early_probe_activation.cpp`, `test_early_probe_memory_refusal.cpp`, `test_physical_partition.cpp`) | killed (P1, P2) |
| M6 | unsized batch counted as 0 | killed (`test_physical_partition.cpp:1852`, the test written for it) | not covered |

- So the 3x and the completion rule are pinned exactly (threshold tests at `3 x bytes` and `3 x bytes - 1`; the tests are good). "Never behind the repository" on the success path is pinned by nothing deterministic. Suggested: one deterministic test with a consumer hook between deposit and return (the CONCAT's `on_input_batch_pushed` observes `routing()` and must already see the bytes), and the two race probes of `test/cpp/operator/test_review_s6_r2.cpp` (P1, P2) for TSan.

## Optional nits
- N1. `routing_record::input_routed()` is only meaningful together with `is_pipeline_finished()`, and the reader has to know that (`early_probe_activation.cpp:168-173`). A single query on the PARTITION ("the bytes per destination once routing is complete, else nothing") would keep the rule in one place and make reading a partial record impossible. Not worth a redesign now.
- N2. `evaluate()` copies the record (one vector allocation, 26 ns measured) on every evaluation after the pipeline finished, also when the session or a Channel is still pending. Harmless (evaluations <= 2 in every log).

## Answers to the seven questions

1. **Record correct and race-free: yes.**
   - Concurrent tasks: probe P1 (8 threads x 40 real execute+sink rounds, hash layout of 4, a reader comparing repository contents with the record) - record equals the independently summed output sizes, `claimed == routed == 320`, never behind, never shrinking; release and TSan (4 runs). Probe P2 (48 claimed inputs, 4 depositing threads, 2 threads calling the join's hint, room set to `3 x total` or one byte less, pipeline flagged finished before or after the deposits): never activated on a partial record, verdict exact in all 4 variants; release and TSan.
   - TSan: 0 reports in S6 code. 19 reports in total over 5 runs, 18 in DuckDB's bundled jemalloc, 1 in cuCascade `cuda_event_completion_poll.hpp:71`; all pre-existing kinds.
   - Retry after OOM: a retried input is counted once. The claim happens once in the task creator (`task_creator.cpp:713`); a reschedule builds the retry task from the carried state (`gpu_pipeline_executor.cpp:533`, no second `get_next_task_input_data`); `sink` is outside the reschedule window (`gpu_pipeline_task.cpp:852-856`), so it runs at most once per claim. Static only: no engine run produced a PARTITION task that failed and then succeeded (16g/15g: no PARTITION OOM; 12-14g: fails for good).
   - Spill of an input mid-partition / forwarded host batch: probe P3 - a batch moved to host before its deposit is recorded at its decoded GPU size (but see F2 for the other direction).
   - Multi-GPU placement: on all 22 benchmark queries every built partition was built on the GPU the reading charged, and routed bytes == bytes of the batch the join built on (deviation 0.00 % on every join but q14 j6, where the routed bytes are 9.7 % above the built table, the safe direction). The placement is write-once (`set_placement` CAS) and the reading runs after Build Layout Completion.
   - Broadcast / single partition / empty: broadcast records the batch under every destination and each GPU is charged the full build (q2 j25, q18 j24: 4 identical partitions; PR test `test_physical_partition.cpp:1770`). Empty or one-row builds: demand 0, activated (q2 j7, q5 j10, q11 j7 ...). A join whose build never waits in BUILD_PROBE is closed `build_layout_pending evaluations=0` (q2 j42, q9 j32 at <=16g, q20 j46). A join without a build PARTITION or CONCAT is not armed (`bind_early_probe`).
2. **Completion.** Cannot be early: a claim and its task creation run under the pipeline's task-creation lock, `update_pipeline_status` returns while that is active, and finishing needs `tasks_created == tasks_completed`; a task completes after its `sink`. Cannot stay pending in a healthy query: PARTITION `execute` always returns an output, so every claim reaches `sink`; in all 22 benchmark queries and the 15g runs (instrumented build) no evaluation saw `claimed != routed` (debug line, 0 occurrences), and on the clean head at 16g/20g every join that waited in BUILD_PROBE was decided at its first evaluation. Only the failed query stays pending.
3. **3x.** See F1. Over-count for wide builds: `charge - need` up to +2.4 GiB/GPU (q8 j41), real need 1.5-2.6 x B for >= 10 B/row. Benchmark config, all 22 queries, both iterations: 55 joins activated (`verdict=open`), 3 closed `build_layout_pending evaluations=0` (q2 j42, q17 j21, q20 j46: never waited for a build in BUILD_PROBE), 0 `memory_refused`, 0 held with an unrouted claim, 0 failed queries; q1, q4, q6, q13 arm no join. Worst GPU of any reading: used 4.9 + demand 10.5 of 51.3 GiB (q9 j32). The over-count costs activations only on the TEST configs: 12g q3 j15 (5/5 refused at 6.163 vs 5.842; real need 4.25), 12g q9 j29 (3/5 in the developer's table), 20g q9 j32 (5/5 at 10.477 vs 6.3; real need 9.08, refusal correct).
4. **Failed query (12g/13g/14g q18): acceptable.** Join 17 is evaluated about 3 times after the failure, each time `claimed 1 routed 0`, stays armed, logs nothing; the query's failure itself is logged and the CPU answers. Three failing iterations in one process behave identically and the process exits 0. Failed q18 followed by q3 in the same process: q3's readings equal q3 alone (used 0.927 GB/GPU, join 8 activated, join 15 refused at the same numbers) - no GPU memory left behind, no stuck state. The armed object owns nothing that needs releasing.
5. **Hot path.** Per deposit: one small vector, one shared lock per output batch, two uncontended mutex sections; per claim one. Measured (P5, 4 batches per deposit, interleaved against the bare pushes): 2125 vs 1574 ns, +551 ns per deposit; `routing()` 26 ns. A PARTITION task moves 10^8-10^9 bytes; no q-level measurement needed. The added `to_read_only()` cannot block: at that point the batches are the task's own outputs (or its popped input) and in no repository.
6. **Code quality.** The record sits in the right module (PARTITION knows nothing of joins; any reader can use it). The old path is gone: no `claimed_input_bytes`, `pull_plan`, `pending_build`, `charge_build_batch`, `demand_read`, no repository or batch lock in `claim`; CONCAT identical to base. Docs and GLOSSARY match the code except the soundness sentences (F1). Log line checked by script against the per-GPU `[r2_dbg] reading` lines of every instrumented run (149 lines with a reading: 144 activated, 5 refused): the printed GPU always has the least `stop - used - demand`, its two numbers match, and the join was admitted iff `demand_gib <= headroom_gib`; 0 mismatches. Tests meaningful (T1). Commits: F3.
7. **Stability, clean head (wt-s6 f8be56a3, no debug), 5 iterations each:** 16g and 20g, q3/q9/q18 - every join's demand identical in 5/5 and equal to the developer's table (16g: 0.335, 6.163 | 0.000, 0.421, 0.121, 2.804, j32 pending | 3.143, 0.001, 0.007; 20g: same, q9 j32 refused at 10.477). `python3 runs/s6r2/bin/parse.py st16g_allset|st20g_allset`. Verdicts at 12g still differ between iterations for q9 j29 because `used` differs (2.72 vs 3.65 GiB headroom), not the demand; that is inherent to one point-in-time reading.

Sanity timing (clean head, benchmark config, same binary on/off, ABBA, n=6 hot per arm): q9 1417.2 -> 1316.6 ms (-100.6), q18 1111.6 -> 1014.0 (-97.6), q21 1119.9 -> 1057.6 (-62.4); result md5 equal.

## Design and efficiency assessment
- Consulted: Ousterhout ch. 4-5 (deep modules, information leakage), ch. 10 (define errors out of existence); Iglberger guidelines 1-4 (dependencies, testability); Core Guidelines CP.20-22, CP.43, CP.50; Agner Fog ch. 11 (synchronization cost).
- Sound choices worth keeping: one source of truth written at the only point every build byte passes; the reader takes one short lock that no task contends for after completion; the old three-lock scan and the "repeat until readable" state are gone (the class lost a state, not gained one); the unsized batch saturates instead of being skipped; the mutex is declared with the data it guards and never held across a call into another operator (CP.22, CP.50); refusal final.
- Efficiency: nothing material (question 5).

## Unverified leads (not findings)
- Cause of F2 (which representation reports 4 B/row less). Next step: size one q9 join-22 build batch with `get_uncompressed_data_size_in_bytes()` before a host conversion and after converting back, per column.
- A PARTITION task that fails once and then succeeds was never observed in the engine; a config between "fails for good" (14g) and "no PARTITION OOM" (15g) on q18, or an injected single OOM, would show `claimed == routed` after a real retry.
- Whether the pipeline can be seen finished between the destruction of a rescheduled task and the creation of its retry was not examined (pre-existing engine behaviour; the new completion rule would then answer `build_layout_pending`, the safe side).

## Residual risk
- F1/F2 as above until fixed.
- Memory Admission still bounds the build only and reserves nothing (round-1 F5, unchanged): several joins are admitted against the same free memory; early probe output is limited by ordinary reservations.
- Retry-then-success of a PARTITION task: static proof only.
- Not validated here: full timing gate, full unit suite, per-commit builds, pre-commit, ASan/LSan on the new head, queries outside TPC-H, single-GPU configs, concurrent queries.
- Rollout signal: `[early_probe] ... verdict=memory_refused` lines and OOM reschedules at HASH_JOIN / CONCAT on small-memory deployments.

## Probes and artifacts
- `test/cpp/operator/test_review_s6_r2.cpp` (branch `review/s6-r2`): P1 concurrent sinks, P2 hint vs deposits, P3 host-resident forwarded batch, P4 hash-table bytes, P5 record cost. Release: `runs/s6r2/logs/ut_probes_release.log` (245 assertions). TSan: `runs/s6r2/logs/tsan_{probes,probes_rep1..3,author}.log`.
- Engine: `runs/s6r2/{p22_rall,p22b_rall}` (22 queries, benchmark config, instrumented), `st16g_allset`, `st20g_allset` (clean head), `f12g_rall`, `f13g_rall`, `f14g_rall`, `f15g_rall`, `f12g_same` (instrumented), `t_{off,all}{1,2}` (clean head timing). Tables: `runs/s6r2/bin/{parse,table,ttable}.py`, `runs/s6r2/out/p22_table.md`.
- Mutants: `runs/s6r2/bin/{mutate.py,mutants.sh,mutsum.sh}`, logs `runs/s6r2/logs/mut_M*`.
