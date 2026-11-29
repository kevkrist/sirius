# Review - S6 eager probe scheduling (issue #1825), pre-PR

Base 67aeb069. Contract commits 96cae353, 9f411000 (`prod/s6-contract-2570`, for #2570). S6 head `prod/s6` b25915b4 (7 commits). Date 2026-11-28/29.
Reviewer branches: `review/s6` ($R/wt-review-s6, probe commit on top of b25915b4), `review/s6-tsan` ($R/wt-review-s6-tsan, new tests + sanitizer build fixes).
Environment: benchmark box, config /home/ubuntu/sirius/specific_config.yaml unmodified (md5 30cb0741) for all timing; TEST configs only under $R/runs/s6r/pressure.
Independence: main reviewer + 3 delegated passes (A sanitizers/races, B memory, C static design/docs). Raw logs $R/runs/s6r/, checkpoints $R/notes/REVIEW_S6_PR_checkpoints.md, agent logs $R/notes/REVIEW_S6_PR_agent{A,B}.md.

**Decision: changes requested (small, no P0/P1) + one human decision + incomplete validation.**
- Correctness of activation, ordering and the headline gain held up under every probe I ran.
- Fix F1-F4 before the PR; they are small.
- Human decision (F5): ship `all_joins` as default although behaviour under memory pressure is only partly validated, or ship `filter_joins`.
- Incomplete at the time of writing: leak-check result (agent A, positive control only just made to fire) and the pressure differential table (agent B). Both agents were still running; their results land in the agent log files above.

## Ranked issues
| Rank | ID / title | Priority | Category | Group | Reachability | Evidence | Impact |
|---|---|---|---|---|---|---|---|
| 1 | F1 Build-Progress Demand drops to zero while a CONCAT task holds the batch | P2 | oom-retry | production | supported-nondefault (only on a re-evaluation after a refusal) | static + developer's own test pins it | admission granted exactly while the build is using most memory |
| 2 | F5 Memory Admission bounds the build only; pressure behaviour partly validated | P2 | oom-retry | production | supported-nondefault (small memory / concurrent queries) | reproduced refusal (TEST config); rest static | default `all_joins` rests on it for joins without filters |
| 3 | F2 No sanitizer evidence from the developer; clang sanitizer presets do not build at the base | P2 | test-rigor | tests | default | reproduced | race/teardown claims were reasoning only; now covered by reviewer runs |
| 4 | F3 Header and docs say `claim` reads only lock-free state and repository sizes | P2 | documentation | production | default | static | lock set under `op_state_mutex` misdescribed |
| 5 | F4 Unrelated clang-format churn in 31ce1984 | P2 | config-build | production | default | static | diff noise in a planner file; belongs in #2570 |
| 6 | F6 `_build_first` defaults to true; consumer / site operator kinds hard-coded | P3 | design | production | not reachable today | static | a future unbound join or new consumer kind is silently omitted from Started Consumers |
| 7 | F7 `early_probe_admission_spaces` untested, drops an unmatched GPU silently; `request_on_pipeline_close` has no "before start" check | P3 | design | production | supported-nondefault | static | silent loss of the feature / unsynchronized vector |
| 8 | F8 Docs: third accepted deviation not recorded; GLOSSARY/header omit "or the Consumer's pipeline finished"; bare "admission" in identifiers | P3 | documentation | production | default | static | docs drift |
| 9 | F9 Per-commit build evidence missing for 96cae353, 9f411000, f8784aea | P3 | test-rigor | tests | default | static (`$R/runs/s6/split.status`) | "each commit builds" unproven for 3 of 9 |

## Production findings
### F1 - [P2] Demand ignores build batches claimed by a running CONCAT task
- Location: `src/op/early_probe_activation.cpp:224-225` charges the build CONCAT's input repository (2 copies) and the join's build port (1 copy). A batch popped by a CONCAT task is in neither. `test/cpp/operator/test_early_probe_activation.cpp:858-871` pins it: refused, then `pop_next_data_batch_with_position` and the join is admitted.
- Effect: demand goes 2x -> 0 -> 1x; lowest while the build works. Partly offset because the popped data is still resident and the task's reservation raises `used`, but the hash-table copy is not counted. Contradicts memory-management.md and the GLOSSARY ("until every hash table is built").
- Reach: only when a first evaluation refused and a later one runs mid-CONCAT. Benchmark config never refuses (headroom >= 40 GiB).
- Property to establish: a batch's demand never decreases before its hash table is built. Cheapest: on refusal, do not re-admit until the pending repository is empty and charges come from the build port only; or simply make a refusal final (Ordinary Probe Activation follows at the first deposit anyway; design 6.4 says a refused join costs about the tip).

### F5 - [P2] Memory Admission: what is and is not shown
- Reproduced (agent B, TEST config `$R/runs/s6r/pressure/test_config_stop05.yaml`, q3): `[early_probe] join 15 closed verdict=memory_refused evaluations=4 ... demand_gib=2.054` in every iteration (`$R/runs/s6r/stop05_allset/tpch_20261128_222734_*/log_dir/`); result md5 equal to mode off. So the refusal path works in the engine and falls back without a hang. The developer's claim "refusal cannot be reached in an engine run" is wrong for a low stop fraction.
- Static: (a) the rule reserves build demand only; early probe output is limited by ordinary reservations/downgrade, nothing else. (b) No accounting across joins: several joins of one query (or of concurrent queries) are admitted against the same headroom. (c) `try_to_read_only` fails while the downgrade executor holds a batch mutable during a spill copy -> spurious `memory_refused` under pressure (perf only). (d) Admission can run on every hint pass while refused: repository mutexes, per-batch try-lock, 3+ vector allocations under `op_state_mutex`.
- G7 (+3.9 GiB vs 3.5 bound on q18): not re-run. No pressure at 19.6 of 85.5 GiB; I treat the bound as a soft expectation, not a defect.
- Not finished: all_joins vs off differential under 12/16/20 GB TEST configs (developer saw q9 10 vs 2 OOM reschedules at 20 GB).
- Remedy (scope first): if the pressure differential shows a regression, ship `filter_joins` as default (design Q1 already names this fallback); joins without a filter are the only ones whose gain rests purely on this rule.

### F3 - [P2] Lock set misdescribed
`src/op/early_probe_activation.hpp:37-40` and task-creator.md say `claim` "reads only lock-free state and repository sizes". Code (`cpp:197-209`) takes each repository's mutex (`get_batch_ids`, `get_data_batch_by_id`) and try-locks every batch, under the join's `op_state_mutex`. State the real lock order and cost.

### F4 - [P2] Format churn
`src/planner/sirius_plan_comparison_join.cpp:734, 901-912` in 31ce1984 are whitespace only (the base is not clang-format clean). Move to #2570; S6's diff in that file is one line (`:102`).

### F6-F8 - [P3]
- F6: `sirius_physical_hash_join.hpp:582` `_build_first = true` before `note_partition_inputs`; the walk then skips the probe port (the omitting direction; docs say "never omits one"). Every planner join is bound today. Property: unknown => follow all ports. Operator kinds hard-coded at `early_probe_activation.cpp:51-61, 282-291`.
- F7: `src/sirius_engine.cpp:256-280` no test; unmatched GPU dropped without a log line. `sirius_physical_operator.hpp:832` no debug assert that the query has not started.
- F8: record "criterion 6 validated by unit tests + one TEST-config refusal only" in dynamic-filters-implementation-plan.md; GLOSSARY/header omit the finished-pipeline clause that code (`cpp:168-169`) has; GLOSSARY bans bare "admission" (`admission_space`).

## Test findings and coverage gaps
### F2 - [P2] Sanitizers (developer deviation D9: not acceptable as delivered; now covered by the reviewer)
- `make clang-tsan` / `clang-asan` do not build at the base: clang keeps `$CONDA_PREFIX/include` ahead of duckdb/third_party (re2, thrift, fmt). Pre-existing, not S6. Review-only fix: commit 5634c746 on `review/s6-tsan`.
- New tests, commit 2f9fce0b, `test/cpp/operator/test_review_s6_races.cpp`, tag `[review_s6]` (closure vs concurrent request both interleavings, many-thread hint, lock-free `terminal()` vs locked snapshot, teardown, throwing post): TSan `All tests passed (42038 assertions in 10 test cases)`, `$R/runs/s6r/logs/tsan_review_s6.log`. One TSan report, inside DuckDB's jemalloc (`base.c:545` via `Allocator::ThreadIdle`), unrelated to S6.
- Existing S6 tests under TSan: `All tests passed (915 assertions in 34 test cases)`, 0 reports (`tsan_existing_s6.log`).
- ASan, existing + new: `All tests passed (42953 assertions in 44 test cases)`, 0 reports (`asan_all_s6.log`).
- Leaks: the unit binary ends with `std::quick_exit` (`test/cpp/unittest.cpp:214`), which skips LeakSanitizer; the first "clean" leak run is void. Positive control fires only after an explicit leak check was added (commit 09af3e90). Leak result on the S6 tests: NOT available yet.
- Suggest the developer adopt `test_review_s6_races.cpp` (it is design test T12).
### F9 - [P3] `$R/runs/s6/split.status` has no build+test line for 96cae353, 9f411000, f8784aea.

## Validation and new probes (all reviewer-run)
| Probe | Command / data | Result |
|---|---|---|
| P1 ordering, shapes | `SUFFIX=_v2 $R/runs/s6r/bin/shapes.sh roff|rall nointerrupt noconcurrent` (review binary counts `snapshot()` reads of non-Terminal Channels) | 80 channels each arm; non-Terminal reads 182 / 182, Terminal 652 / 652, identical channel by channel |
| P2 ordering, TPC-H | `$R/runs/s6r/bin/probe_tpch.sh 2 3 5 7 8 9 18 21` | non-Terminal reads off / all: 58/58, 168/168, 180/180, 201/201, 201/201, 210/210, 117/117, 210/210 |
| P3 shapes results | 4 runs (off / all x unpinned / pinned), 40 statements x 2 | 80/80 ok each, 0 hangs, 40/40 equal to DuckDB CPU; all: 92 activated, 8 closed per run |
| P4 refusal in engine | TEST config stop05, q3 | `memory_refused` fired, result equal |
| P5 sanitizers | see F2 | TSan + ASan clean; leak pending |
| Not run | Compute Sanitizer (no CUDA code changed: N/A); `[multi_gpu]` suite; interrupts and concurrent connections (developer's G8 only); pressure differential (in progress) |

Static conclusions (item 1, 2, 4 of the brief):
- A probe-side scan cannot start before its filter is published through this path. Targets come from `trace_probe_key(*left, ...)` (probe child only), so every Producer of a scan's Channel is a probe-path ancestor; each ancestor's activation (early or ordinary) implies its session is Terminal; `complete()` finishes the channel producers before storing the flag (`dynamic_filter_publisher.cpp:390-398`). Lower joins answer `wait_build` before `wait_probe` in STANDARD/MIXED too (`join_cross_schedule.cpp:180`). The walk and the hint chain both use ports of pipeline heads; the walk follows all ports.
- Lost wake: `task_creator::schedule` does not coalesce (`task_creator.cpp:443`); the wake is posted after `pipeline_finished` is stored and the lock released. Double activation: latch only under `op_state_mutex`. Teardown: same lifetime footing as the consumer scheduling next to it; ASan clean.
- Cross-producer wake and `channels_pending` never fired in any engine run of mine either. They are a safety net for non-build-first / STANDARD upper joins; unit-tested only. Residual risk, not a defect.

## Re-measured numbers (benchmark config, same binary wt-s6 b25915b4, `SET sirius_test_early_probe_activation` all_joins vs off, fresh process per query, 1 warm + 8 hot, first hot dropped, 2 processes per arm ABBA/BAAB in one lock hold, 14 samples per arm, 24 processes rc 0, results identical)
| q | off ms | all_joins ms | delta | % | developer (all vs base) |
|---|---|---|---|---|---|
| 5 | 684.9 | 629.8 | -55.2 | -8.1 | -49.9 |
| 7 | 706.5 | 683.8 | -22.7 | -3.2 | -21.2 |
| 8 | 896.4 | 847.7 | -48.7 | -5.4 | -46.2 |
| 9 | 1407.2 | 1320.9 | -86.3 | -6.1 | -111.7 |
| 18 | 1105.0 | 1017.0 | -87.9 | -8.0 | -76.9 |
| 21 | 1111.8 | 1050.0 | -61.8 | -5.6 | -69.1 |
| sum | 5912 | 5549 | **-363** | -6.13 | -375 |
The headline is confirmed on this subset (developer's 22-query -546 ms not re-run in full). q9 is smaller here.

## Developer deviations
D1 names, D2 DYNAMIC_FILTER operators as Started Consumers, D3 wiring pass in `sirius_engine` (see F7), D4 capacity from config (matches cuCascade arithmetic), D6 wake before downstream notify, D7 log line, D8 one commit for steps 6-8 (642 lines): accept. D5 deposited batches: incomplete (F1). D9 no sanitizers: not acceptable; closed by reviewer runs except leaks. D10 T7 in parts: accept if the PR says build progress after the redirect is engine evidence. T12 missing: reviewer test supplies it. T15 via TEST configs: accept.

## Design
Module is reasonably deep: three calls from the join, pure policy functions, no header cycle, no callback, test switch gated like the other ~55 internal options (unreachable without `SIRIUS_ENABLE_TEST_OPTIONS=1`). Test-only accessors: `armed()`, `activated()`, `last_verdict()`. Commits are coherent and carry their tests; the two default-flip commits change one line each. Size +2286 lines over the contract commits: large for one sitting; Closure Wake (33675a0d, 274 lines, generic) can be its own PR.

## Residual risk
- Memory pressure with `all_joins` (F5); concurrent queries sharing headroom.
- Leak result outstanding; interrupts / concurrent connections not re-run by me.
- Cross-producer wake path exercised by unit tests only.
- Rollback signal: OOM-reschedule or downgrade line counts rising with the feature on; switch is `sirius_test_early_probe_activation` (test option only - there is no production off switch).
