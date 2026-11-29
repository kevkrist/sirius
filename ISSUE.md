# Dynamic-filter performance campaign — index

Living index. Updated as work lands. Everything needed to rebuild the work is on this fork under `dfperf/*`.
**Nothing here is pushed upstream or opened as a PR unless a row says so.**

_Last update: 2026-11-29 ~02:00 UTC_

## Goal

Make Sirius faster on TPC-H SF1000 by improving the dynamic-filter (DF) code of the upstream PR stack `2569` (S5B1) → `2570` (S5B2), which moves filter construction from CONCAT to PARTITION. Measured with one fixed config (`specific_config.yaml`, never edited), 4 GPUs (peer-to-peer only inside pairs 0-1, 2-3).

## Landing order (decided)

**Transfer PR → 2569 → 2570 → S6**

| # | Piece | What it does | State | Branch (`dfperf/…`) | Gain (ms per 22-query pass) |
|---|---|---|---|---|---|
| 1 | Transfer PR | One mechanism (`unite`) to merge + copy Bloom filters across GPUs; CPU OR across GPU pairs | Coded, reviewed, review fixes done. Restructured into 3 stacked PRs (owner-approved), 2 review rounds resolved (round 2: no defect), **all gates green** | `prod/xfer-1-islands-hostor` bfce460b → `prod/xfer-2-unite` 0e9150b9 → `prod/xfer-3-switch` 4eef9fc6 (on upstream main f1595eb3); PR text drafts `notes/xfer_pr_descriptions/` | −258 vs main on 10 queries (q21 −193, q7 −40, q10 −23) |
| 2 | PR 2569 | Construction at PARTITION + shadow rule | Shadow rule **pushed upstream** (head 08963d79). Rebased over transfer PR, every commit builds | `prod/stack4-2569-on-xfer` e46b1b69 | shadow rule −343 alone |
| 3 | PR 2570 | Switch to PARTITION-site construction | Shadow rule **pushed upstream** (head 317e0cfc). Rebased over transfer PR, every commit builds. Gets 2 extra contract commits from S6 | `prod/stack4-2570-on-xfer` 3aec80e0, `prod/s6-contract-2570` | stack with vs without transfer: −194 (17 DF queries) |
| 4 | S6 (upstream issue 1825) | Start probe-side scans as soon as the build side is closed and filters are final ("Early Probe Activation") | Coded; 3 review rounds resolved; rebased on `stack4`; **all gates green**. PR text draft `notes/pr_descriptions/s6.md` | `prod/s6` 16d7c50c (10 commits) on `prod/s6-contract-2570` c5ce3262 (earlier rounds: `prod/s6-round1`, `-round2`) (pre-review: `prod/s6-pre-review` b25915b4) | −539 (−3.6%) on/off in same binary, 22 queries, no query slower |

**Headline (one side-by-side run, 22 queries, results identical): upstream main 15,317 ms → full stack 14,363 ms = −954 ms (−6.2%), no query slower.** (Previous round: 15,309 → 14,380.) q21 −371, q9 −106, q18 −84. Tables: `dfperf/notes:runs/s6r3/out/`.

Reference totals (ms per pass): DF off 16,627 · base 15,225 · old stack tip ≈ 15,310 · S6 base 14,881 → 14,335 with S6.

## Decisions (owner, 2026-11-29)

1. Transfer PR: memory manager owns the helper threads (started only when GPUs can't all reach each other); split into 3 stacked PRs; full finish-function cleanup. → in progress, `prod/xfer-1-islands-hostor`, `prod/xfer-2-unite`, `prod/xfer-3-switch`; dependent stack → `prod/stack3-*`.
2. Hybrid one-shot: **dropped**. PARTITION-site only, no flag.
3. S6 default: early activation for **all joins**.
4. S6 small leftovers (restored key column not in the engine cost model; sub-KiB rounding shortfall; one narrow doc sentence): **leave all three**. S6 is closed at `prod/s6` cb764adc.

Full decision log: `dfperf/notes:notes/OPPORTUNITIES.md` (top).

## In progress

Nothing. **Clean pause point.** All four pieces coded, reviewed, fixed, re-verified (per-commit builds, full unit suite at every head, formatting clean, 22/22 identical results). Next steps need the owner: push rebuilt `2569`/`2570` upstream, open transfer and S6 PRs (branches must be named `stacked/*`).

## Results: hybrid one-shot (closed measurement)

One binary (`proto/hybrid-full` 905b9ade), 8 arms × 17 DF queries, 10 hot runs per arm. `notes/HYBRID_FULL.md`.
- Without eager scans: tie (hybrid −32 ms, inside noise).
- With eager scans: hybrid **slower** by +105 ms (+56 with fast replication); q3 +34, q5 +25 outside noise. Reason: one-shot filter is ready later (whole build must reach CONCAT), so the eager scan starts later.
- Best arm: PARTITION-site only + transfer + eager (−811 vs old tip on these 17 queries).
- Not independently re-run; agrees with the two earlier verified partial measurements.

## Not done

- No timing / full unit suite on the `stack2` heads; sanitizers only on targeted test sets.
- Upstream PR descriptions not updated after the shadow-rule push.
- Formatting check fails on `src/planner/sirius_plan_comparison_join.cpp` in the 2570 range (item for 2570).

## Branch map (all under `dfperf/` on this fork)

**Notes + scripts** — `notes` (start at `RESUME.md`, then `STATUS.md`; restore procedure in `README.md`, `scripts/setup.sh`)

**Production**
- `prod/xfer-main` — Transfer PR (6 commits on main). `prod/xfer-main-pre-review`, `prod/xfer-main-fixups` — before / during review fixes.
- `prod/xfer-1-islands-hostor`, `prod/xfer-2-unite`, `prod/xfer-3-switch` (= `prod/xfer-main`) — Transfer PR as 3 stacked PRs. `prod/xfer-main-round1` — single-PR form before restructure.
- `prod/stack4-2569-on-xfer`, `prod/stack4-2570-on-xfer` — **current** PR stack over the round-3 transfer PR, every commit builds, formatting clean. `prod/stack3-*` — previous. `prod/stack2-*` — previous rebase. `prod/stack-25xx-on-xfer` — earlier rebase (old S6 base).
- `prod/ctl-stack-25xx-on-main` — control: stack on main without transfer (for A/B).
- `prod/s6-contract-2570`, `prod/s6` — S6 (current). `prod/s6-round3`, `prod/s6-contract-2570-round3`, `prod/xfer-{1,2,3}-round2` — heads before the last fix round. `*-pre-review` — as reviewed.
- `apply/2569`, `apply/2570` — exactly what was pushed upstream (shadow rule). `backup/pr2569-a2d6bd5a`, `backup/pr2570-ae939824` — upstream heads before that push ("tip" in all notes).
- `prod/shadow-25xx`, `prod/xfer`, `prod/xfer-on-shadow`, `prod/old-a94d/*` — superseded.

**Review probes** — `review/xfer`, `review/s6`, `review/s6-tsan` (adversarial tests, sanitizer build fix).

**Prototypes (measured, throwaway)**
- `proto/combined` — shadow + transfer + eager in one binary (−786 verified).
- `proto/eager-probe`, `proto/eager-opt2` — S6 prototypes (−497..−512).
- `proto/xfer-host`, `proto/xfer-d2d`, `proto/xfer-compose` — transfer variants (−370..−410; CPU OR vs GPU OR: tie).
- `proto/hybrid-oneshot`, `proto/hybrid-full` — hybrid one-shot.
- `proto/op1-*`, `proto/op2-dead-filters`, `proto/op4-filter-kind`, `proto/single-gpu-build` — earlier ideas; results in notes.

**Microbenchmarks** — `mb/bloom`, `mb/lifecycle`, `mb/transfer`.

## Document map (in `dfperf/notes:notes/`)

| Topic | Design | Implementation | Review / verification |
|---|---|---|---|
| Overall | `OPPORTUNITIES.md` (decisions log at top), `DECISION.md`, `HYPOTHESES.md` | `BASELINE_SUITE.md`, `PROFILE_SUITE.md` | `VERIFY_methodology.md` |
| Shadow rule | `DESIGN_SHADOW_RULE.md` | `IMPL_SHADOW_RULE.md` | `REVIEW_SHADOW_RULE.md` |
| Transfer PR | `DESIGN_TRANSFER_PR.md` | `IMPL_TRANSFER_PR.md` (rebase recipe sec 5, numbers sec 6, review resolution) | `REVIEW_TRANSFER_PR.md` |
| S6 | `DESIGN_S6_PR.md`, `ISSUE_1825_S6.md` | `IMPL_S6_PR.md` | `REVIEW_S6_PR.md`, `REVIEW_S6_PR_agentA.md` |
| Prototypes | — | `PROTO_*.md`, `COMBINED.md`, `HYBRID_FULL.md` | `VERIFY_PROTO_*.md` |
| Microbenchmarks | — | `MB_*.md` | `VERIFY_transfer.md` |

Raw run tables: `dfperf/notes:runs/`.

## How to resume on a fresh machine

1. Clone this fork, check out `dfperf/notes`, read `RESUME.md`.
2. Run `scripts/setup.sh` (clones upstream, fetches all `dfperf/*` branches, generates SF1000 data, builds).
3. Timing protocol: fresh process per query, 1 warm + ≥5 hot, drop first hot, medians, alternating arm order; noise ±3% / ±10 ms.

## Log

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
