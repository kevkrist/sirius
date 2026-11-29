## Awaiting human decision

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
| What changes | Nothing in code. `docs/super-sirius/memory-management.md` "Memory Admission of Early Probe Activation" already states (a) and (b); add (c) and the table above to `dynamic-filters-implementation-plan.md` as "validated by unit tests, one engine test and TEST-config runs only" | New small class (per-GPU atomic byte counters) owned by `SiriusContext` beside `dynamic_filter_stats`, passed through `early_probe_admission_spaces` (`src/sirius_engine.cpp`) into `early_probe_activation::wiring`. `memory_admitted` tests `used + ledger + demand <= stop` and adds `demand` on admission; the join subtracts it when its last hash table is built or it finalizes (`sirius_physical_hash_join`). Owned by the context, it covers concurrent queries too; owned by the query, only one query | `memory_admitted` adds a probe-side term to `demand`. Needs a size for the probe side at Build Layout Completion: planner cardinality x row width from `sirius_plan_comparison_join.cpp`, since measured ratios (`estimate_port_total_input_bytes`) do not exist yet at that point | `sirius_config.hpp`: `early_probe = filter_joins`; docs; benchmark tables re-measured |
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
