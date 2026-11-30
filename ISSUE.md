# Dynamic-filter performance campaign — index

Living index of the campaign. Everything needed to rebuild the work is on this fork under `dfperf/*` (branch names below omit the `dfperf/` prefix).

_Last update: 2026-11-30_

## 1. Summary

- **Goal:** make Sirius faster on TPC-H SF1000 by improving the dynamic-filter (DF) code of the upstream stack `2569` (S5B1) → `2570` (S5B2), which moves filter construction from CONCAT to PARTITION.
- **Result:** upstream main **15,317 ms → 14,363 ms per 22-query pass = −954 ms (−6.2%)**. No query slower. Results identical on all 22 queries.
- **State:** all code written, reviewed, fixed and re-verified. **Pushed upstream as one stack of 6 draft PRs** (2026-11-30, owner-approved). Nothing is merged; none is marked ready for review.
- **Setup:** 4 GPUs (direct GPU-to-GPU copies only inside pairs 0-1 and 2-3), one fixed config (`specific_config.yaml`, never edited).

## 2. Upstream PRs (repo `sirius-db/sirius`, stack `2788`, all draft)

Each PR is based on the one above it; they merge in table order (row 1 first).

| # | PR | What it does | Upstream branch | Head | Fork branch | Size |
|---|---|---|---|---|---|---|
| 1 | `2784` | Transfer 1/3: group GPUs into "islands" (sets that can copy to each other directly); CPU OR of filters with helper threads owned by the memory manager | `stacked/df/xfer-1-islands-hostor` | bfce460b | `prod/xfer-1-islands-hostor` | 2 commits, +1152/−2 |
| 2 | `2785` | Transfer 2/3: `unite`, one routine that makes the filter copy on every GPU equal to the OR of all copies. Not called yet | `stacked/df/xfer-2-unite` | 0e9150b9 | `prod/xfer-2-unite` | 2 commits, +2623/−27 |
| 3 | `2786` | Transfer 3/3: switch filter publication to `unite`; remove the old paths | `stacked/df/xfer-3-switch` | 4eef9fc6 | `prod/xfer-3-switch` (= `prod/xfer-main`) | 2 commits, +1003/−776 |
| 4 | `2569` | S5B1: build filters from a certified build inventory + shadow-rule policy (not wired) | `stacked/df/05b-construction` | e46b1b69 | `prod/stack4-2569-on-xfer` | 14 commits, +10828/−595 |
| 5 | `2570` | S5B2: build every filter at the build PARTITION; shadow rule wired; 2 small commits S6 needs (lock-free "final" check) | `stacked/df/05b-switch` | c5ce3262 | `prod/s6-contract-2570` (11 commits `prod/stack4-2570-on-xfer` 3aec80e0 + 2) | 13 commits, +3947/−2802 |
| 6 | `2787` | S6 (upstream issue `1825`): start a join's probe-side scans as soon as the build side is fully routed and its filters are final | `stacked/df/06-early-probe-activation` | 16d7c50c | `prod/s6` | 8 commits, +4227/−19 |

- Base of the stack: upstream main f1595eb3.
- Before this push the upstream heads were `2569` 08963d79 and `2570` 317e0cfc (kept as `apply/2569`, `apply/2570`); before the shadow-rule push a2d6bd5a / ae939824 (`backup/pr2569-a2d6bd5a`, `backup/pr2570-ae939824`).
- The old upstream stack (`2569`, `2570`, closed `2604`) was dissolved and replaced by stack `2788`.
- PR descriptions posted on all six (2026-11-30); exact texts: `notes/pr_final/posted/<PR number>.md` on `notes`.

**Shadow rule** (in `2569`/`2570`): the planner does not build a filter that the scan would throw away anyway by its fixed keep/drop rules. Fires on q21 and q8.

## 3. Performance

Protocol for every number: TPC-H SF1000, fresh process per query, 1 warm + hot runs, first hot run dropped, medians, arms alternated. Noise: ±3% / ±10 ms per query.

### 3.1 Headline: upstream main vs full stack (through S6)

main f1595eb3 vs `prod/s6` 16d7c50c, default settings, n = 14 per arm. Raw table: `notes:runs/s6r4/table_main_all.md`.

| Query | main (ms) | full stack (ms) | Δ ms | Δ % |
|---|---|---|---|---|
| q1 | 466.7 | 465.8 | -1.0 | -0.2 |
| q2 | 157.4 | 130.0 | -27.5 | -17.5 |
| q3 | 595.5 | 576.2 | -19.3 | -3.2 |
| q4 | 322.4 | 307.5 | -14.9 | -4.6 |
| q5 | 682.0 | 629.1 | -53.0 | -7.8 |
| q6 | 377.3 | 377.6 | +0.3 | +0.1 |
| q7 | 742.5 | 683.1 | -59.3 | -8.0 |
| q8 | 894.3 | 848.7 | -45.6 | -5.1 |
| q9 | 1428.3 | 1313.2 | -115.0 | -8.1 |
| q10 | 906.2 | 873.4 | -32.8 | -3.6 |
| q11 | 175.5 | 175.3 | -0.2 | -0.1 |
| q12 | 703.9 | 681.6 | -22.3 | -3.2 |
| q13 | 1270.7 | 1270.6 | -0.2 | -0.0 |
| q14 | 695.3 | 647.0 | -48.4 | -7.0 |
| q15 | 531.6 | 531.1 | -0.4 | -0.1 |
| q16 | 304.7 | 283.5 | -21.1 | -6.9 |
| q17 | 496.7 | 496.5 | -0.2 | -0.0 |
| q18 | 1102.0 | 1018.9 | -83.0 | -7.5 |
| q19 | 867.0 | 867.5 | +0.4 | +0.0 |
| q20 | 767.3 | 768.5 | +1.3 | +0.2 |
| q21 | 1419.6 | 1052.2 | -367.5 | -25.9 |
| q22 | 410.2 | 365.9 | -44.3 | -10.8 |
| **sum** | **15317** | **14363** | **-954** | **-6.23** |

### 3.2 Where the gain comes from

| Piece | Measurement | Gain |
|---|---|---|
| Transfer (PRs 1-3) alone vs main | n = 14 per arm, alternating order, heads above | q21 **−182.6 ms**, q7 −37.6, q10 −23.2, q6 0.0 |
| Transfer, earlier wider run | 10 queries, earlier round of the same design | −258 ms total (q21 −193, q7 −40, q10 −23) |
| Shadow rule alone | measured on the earlier main base | **−343 ms** per pass |
| Stack with vs without transfer | 17 DF queries, control `prod/ctl-stack-25xx-on-main` | −194 ms |
| S6 on vs off, same binary | 22 queries, previous round (S6 code unchanged since) | **−539 ms (−3.6%)**, no query slower |
| S6 activity per pass | same run | 55 joins start early, 0 refused for memory, 0 held, 3 never asked |

The pieces overlap (a filter that is skipped needs no transfer), so they do not add up exactly to the headline.

### 3.3 Reference totals (ms per 22-query pass, earlier runs)

DF off 16,627 · DF on, before this work 15,225 · old upstream stack head ≈ 15,310 · previous headline run 15,309 → 14,380 (−929).

### 3.4 Measured and rejected

- **Hybrid one-shot** (build the filter once at CONCAT for some joins): tie without early probe start (−32 ms, noise); **slower** with it (+105 ms). Dropped. Details in section 7.
- CPU OR vs GPU OR for the cross-pair merge: tie; CPU OR kept (simpler).
- Earlier ideas (`proto/op1-*`, `proto/op2-dead-filters`, `proto/op4-filter-kind`, `proto/single-gpu-build`): results in `notes/OPPORTUNITIES.md`.

## 4. Verification (final round, all pass)

| Check | Transfer `4eef9fc6` | `2569` `e46b1b69` | `2570` `c5ce3262` | S6 `16d7c50c` |
|---|---|---|---|---|
| Every commit builds (+ own tests where changed) | 6/6 | 14/14 | 13/13 | 8/8 |
| Full unit suite (`make test`) | pass | pass | pass | pass |
| Formatting / lint (`pre-commit`) | clean | clean | clean | clean |
| TPC-H results identical to main, 22/22 | yes | — | — | yes |

Reviews:
- Transfer: 2 rounds. Round 2 found no correctness, race, lifetime or leak defect (address/leak/thread checkers on targeted tests; 16 of 17 deliberately broken variants caught, the 17th now caught too). `notes/REVIEW_TRANSFER_PR.md`, `REVIEW_TRANSFER_PR_R2.md`.
- S6: 3 rounds, incl. race/memory/leak checkers and low-memory runs on a separate test config (stable, no hang, no wrong result). `notes/REVIEW_S6_PR*.md`.
- Shadow rule: `notes/REVIEW_SHADOW_RULE.md`.

## 5. Open items

1. **Conflict with newer upstream main.** Main moved one commit (cf6613f5, PR `2726`) after the stack base. PRs 1-4 merge cleanly; `2570` conflicts in `src/sirius_extension.cpp` and `test/cpp/config/test_context.cpp` (and S6 inherits it). Needs a rebase of `2570` + S6 and a re-run of the checks before merge.
   - `src/sirius_extension.cpp`: main added three Iceberg options next to the `enable_dynamic_filter_multi_partition` option that `2570` deletes. Keep main's three options, drop that option's block.
   - `test/cpp/config/test_context.cpp`: the test reads settings by column position. Keep our line (position 20 = 9 MiB check + Bloom-budget comment), drop main's bool check at position 20, keep main's Iceberg checks with positions shifted down by one (26/27/28 → likely 25/26/27; **not run — confirm with the config tests**).
   - Resolve inside `2570` (commit that removes the option); S6 has no conflict of its own. Repo way: `gh stack rebase`, then `gh stack submit`.
2. Headline not yet re-measured against the newer main.
3. Not re-measured in the last round (code unchanged): S6 on/off table, low-memory runs.
4. Never measured: memory accounting with several queries at once.
5. Left as is by owner decision (S6): a rare extra allocation (restored key column) is in neither the engine's cost model nor S6's (0 cases on the benchmark); charge short by under 1 KiB on 35 joins from allocator rounding; one doc sentence on that rounding is slightly narrow.
6. Small follow-ups outside these PRs: sanitizer build fix for clang; a debug log line for a failed query with a join still waiting; moving two exception types out of a header.
7. PRs are drafts: not yet checked against upstream CI results; not marked ready for review.

## 6. Decisions (owner)

1. Landing order: transfer → `2569` → `2570` → S6.
2. Transfer: memory manager owns the helper threads (started only when GPUs can't all reach each other); 3 stacked PRs; full cleanup of the publish function.
3. Hybrid one-shot: dropped. PARTITION-site construction only, no flag.
4. S6 default: early start for all joins. Test-only switch `sirius_test_early_probe_activation = off | filter_joins | all_joins`.
5. S6 leftovers (open item 5): leave all three.
6. 2026-11-30: push the stack upstream and open the PRs as drafts.
7. Standing rules: config never edited; commits carry only the owner's identity.

Full log: `notes/OPPORTUNITIES.md` (top).

## 7. Closed measurements

### Hybrid one-shot

One binary (`proto/hybrid-full` 905b9ade), 8 arms × 17 DF queries, 10 hot runs per arm. `notes/HYBRID_FULL.md`.
- Without eager scans: tie (hybrid −32 ms, inside noise).
- With eager scans: hybrid **slower** by +105 ms (+56 with fast replication); q3 +34, q5 +25 outside noise. Reason: one-shot filter is ready later (whole build must reach CONCAT), so the eager scan starts later.
- Best arm: PARTITION-site only + transfer + eager (−811 vs old tip on these 17 queries).
- Not independently re-run; agrees with the two earlier verified partial measurements.

## 8. Branch map (fork, prefix `dfperf/`)

**Notes + scripts** — `notes` (start at `RESUME.md`, then `STATUS.md`; restore procedure in `README.md`, `scripts/setup.sh`).

**Current (= what is upstream)** — see section 2.

**History of each piece**
- Transfer: `prod/xfer-{1,2,3}-round2` (before last fix round), `prod/xfer-main-round1` (single-PR form), `prod/xfer-main-pre-review`, `prod/xfer-main-fixups`.
- `2569`/`2570` rebuilt over transfer: `prod/stack4-*` (current), `prod/stack3-*`, `prod/stack2-*`, `prod/stack-25xx-on-xfer` (older). Control without transfer: `prod/ctl-stack-25xx-on-main`.
- S6: `prod/s6-round3`, `prod/s6-contract-2570-round3`, `prod/s6-round2`, `prod/s6-round1`, `prod/s6-pre-review`.
- Upstream snapshots: `apply/2569`, `apply/2570`, `backup/pr2569-a2d6bd5a`, `backup/pr2570-ae939824`.
- Superseded: `prod/shadow-25xx`, `prod/xfer`, `prod/xfer-on-shadow`, `prod/old-a94d/*`.

**Review probes** (extra adversarial tests, checker builds) — `review/xfer`, `review/xfer-r2`, `review/s6`, `review/s6-tsan`, `review/s6-r2`.

**Prototypes (measured, throwaway)**
- `proto/combined` — shadow + transfer + early probe in one binary (−786).
- `proto/eager-probe`, `proto/eager-opt2` — S6 prototypes (−497..−512).
- `proto/xfer-host`, `proto/xfer-d2d`, `proto/xfer-compose` — transfer variants (−370..−410).
- `proto/hybrid-oneshot`, `proto/hybrid-full` — hybrid one-shot.
- `proto/op1-*`, `proto/op2-dead-filters`, `proto/op4-filter-kind`, `proto/single-gpu-build` — earlier ideas.

**Microbenchmarks** — `mb/bloom`, `mb/lifecycle`, `mb/transfer`.

## 9. Document map (in `dfperf/notes:notes/`)

| Topic | Design | Implementation | Review / verification |
|---|---|---|---|
| Overall | `OPPORTUNITIES.md` (decisions log at top), `DECISION.md`, `HYPOTHESES.md` | `BASELINE_SUITE.md`, `PROFILE_SUITE.md` | `VERIFY_methodology.md` |
| Shadow rule | `DESIGN_SHADOW_RULE.md` | `IMPL_SHADOW_RULE.md` | `REVIEW_SHADOW_RULE.md` |
| Transfer PR | `DESIGN_TRANSFER_PR.md` | `IMPL_TRANSFER_PR.md` (rebase recipe sec 5, numbers sec 6, review resolution) | `REVIEW_TRANSFER_PR.md` |
| S6 | `DESIGN_S6_PR.md`, `ISSUE_1825_S6.md` | `IMPL_S6_PR.md` | `REVIEW_S6_PR.md`, `REVIEW_S6_PR_agentA.md` |
| Prototypes | — | `PROTO_*.md`, `COMBINED.md`, `HYBRID_FULL.md` | `VERIFY_PROTO_*.md` |
| Microbenchmarks | — | `MB_*.md` | `VERIFY_transfer.md` |

Raw run tables: `dfperf/notes:runs/`.

PR texts: `pr_final/` (as posted), drafts in `pr_descriptions/`, `xfer_pr_descriptions/`. Rebuild scripts for the stack: `xfer_rebase/` (`build_stack4.py`, `stack4/rebase_s6.sh`).

## 10. How to resume on a fresh machine

1. Clone this fork, check out `dfperf/notes`, read `RESUME.md`.
2. Run `scripts/setup.sh` (clones upstream, fetches all `dfperf/*` branches, generates SF1000 data, builds).
3. Timing protocol: section 3.

## 11. Log

- 2026-11-30: owner said push. Six branches pushed upstream; draft PRs `2784`, `2785`, `2786`, `2787` opened; `2569`, `2570` updated; all six linked as stack `2788`. Found a conflict of `2570` with newer main (open item 1).
- 2026-11-29: transfer round 3 done (review R2 resolved: PR text corrected, redundant CPU parameters dropped, `bloom_transfer{crossed_host, degraded}` replaces the bool, test gaps closed, docs). Stack rebuilt (`stack4`), S6 rebased; all gates pass at every head; headline −954 ms (−6.2%). Details: `notes/IMPL_TRANSFER_PR.md` ("Round 3"), `notes/IMPL_S6_PR.md` (section 11).
- 2026-11-29: transfer review R2 done: no correctness/race/leak defect; ready as 3 draft PRs after text fixes; timing confirmed (q21 −179 ms). Fix round + restack started.
- 2026-11-29: PR text drafts for `2569` and `2570` written (`notes/pr_descriptions/2569.md`, `2570.md`); each has a draft-notes block listing unverified claims.
- 2026-11-29: S6 round 3 done, all gates green (main 15,309 ms → full stack 14,380 ms, −6.1%). Owner: leave the three S6 leftovers. Transfer restructure review still running; PR text drafts for `2569`/`2570` started.
- 2026-11-29: S6 memory side-check back: estimate unstable, needs another round. Leak/race side-check clean.
- 2026-11-29: hybrid one-shot measured: tie without eager, slower with eager → recommend PARTITION-site only.
- 2026-11-29: S6 review round 1 resolved (61ba7deb): −524 ms, all gates green; round 2 (memory estimate) started.
- 2026-11-29: S6 round 3 done (cb764adc): memory charge from the engine's cost model, all gates green; headline main → full stack −929 ms (−6.1%).
- 2026-11-29: transfer PR restructure done (helper threads owned by memory manager, narrower interfaces, 3 PRs: +1131/+2623/+934 lines); full tests pass, 22/22 identical, q21 −181 ms; review started.
- 2026-11-29: S6 round 2 reviewed (no serious finding; charge too low for narrow builds) → round 3 started. Transfer PR restructured into `prod/xfer-{1,2,3}-*`, stack rebuilt as `prod/stack3-*` (gates still running).
- 2026-11-29: S6 round 2 coded (f8be56a3), review started.
- 2026-11-29: owner approved all recommendations; transfer PR structure round started.
- 2026-11-29: index created. Transfer PR review fixes done; stack rebuilt (`stack2`); S6 reviewed, fixes running; hybrid measurement running.
