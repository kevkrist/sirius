# IMPL_S6_PR: production implementation of S6 (early probe release, issue #1825)

Spec: `DESIGN_S6_PR.md` (all section-14 recommendations accepted by the user). Base: `prod/stack-2570-on-xfer` 67aeb069.
Branches: `prod/s6-contract-2570` (C1 + C2, to be moved into #2570), `prod/s6` (S6 proper, on top). Worktree `$R/wt-s6`.

Status: IN PROGRESS. Sections below are filled as the work proceeds; the checkpoint log at the end is the resume point.

## Checkpoint log (chronological; newest last)

- 2026-11-28 17:20 start. Required reading done (design in full, issues, prototype notes 6-8, recipe). Worktree
  `$R/wt-s6` created on new branch `prod/s6-contract-2570` from 67aeb069; submodule init running. No code yet.
- 17:30 C2 + C1 committed on `prod/s6-contract-2570` (96cae353 C2, 9f411000 C1); `[dynamic_filter][channel_lifecycle]`,
  `[dynamic_filter][publication_lifecycle]` green (16 cases). `prod/s6` branched from it. Build needs pixi 0.85:
  scripts `$R/runs/s6/bin/build.sh` (build wt-s6 under the lock) and `ut.sh '<catch spec>'`.
- Naming decision: `src/op/dynamic_filter/GLOSSARY.md` is binding and already has "Early Probe Activation",
  "Build Layout Completion", "Ordinary Probe Activation", "Memory Admission", "Consumer"; "layout stable" is an Avoid
  word. Code therefore says `early_probe_activation` / `activation_verdict::build_layout_pending` etc. Design term
  "Early Probe Release" = glossary "Early Probe Activation"; "Started Scans" = "Started Consumers" (scan Consumers AND
  DYNAMIC_FILTER-operator Consumers of the started pipelines: over-approximation, design 5.3 rule).
- ~18:00 S6 code written, first build running (uncommitted in wt-s6, branch prod/s6): Closure Wake
  (`sirius_physical_operator::request_on_pipeline_close`, `sirius_pipeline::post_closure_wakes`), module
  `src/op/early_probe_activation.{hpp,cpp}` + `early_probe_mode.hpp`, join hint change, `wire_early_probe_activation`
  called in `sirius_engine::initialize_internal` after `materialize_repository_wiring`, internal setting
  `sirius_test_early_probe_activation` (off|filter_joins|all_joins) -> `operator_params::early_probe`, 2 stats counters,
  tests `test/cpp/operator/test_early_probe_activation.cpp`, `test/cpp/pipeline/test_pipeline_closure_wake.cpp`.
  Next: get it compiling + green, split into the plan's commits, then gates.
- 18:05 engine works: q3 smoke, both joins `activated verdict=open evaluations=1`, demand 0.3 / 5.7 GiB, headroom 51.1 GiB.
  Unit: `[early_probe],[closure_wake]` 18 cases green. Fixes on the way: (1) operators learn their pipeline only in
  `planner::query` construction, so `wire_early_probe_activation` is called in `sirius_engine` between `create_query`
  and `start_query` (not in `initialize_internal`); (2) `memory_space::get_max_memory()` is the reservation limit, not
  the capacity: usage = configured capacity - available (capacity + stop threshold both from the Sirius config).
  Everything is in ONE wip commit on `prod/s6` (to be split into the per-step commits at the end; final tree must stay
  byte-identical to the measured build). Default mode already `all_joins` (final). Run scripts: `$R/runs/s6/bin/`
  (`one_query.sh <label> <arm> <q> <iters>`, arms base|all|filter|off|allset; `session.sh`; `table.py`; `g3.py`;
  `shapes.sh` / `shapes.py` / `shapes_cmp.py`). Test config for pressure: `$R/runs/s6/pressure/test_config_20g.yaml`.
  Next: gate session (4 arms, palindromic order, per query one lock hold), then G5 trace pass, G7, G8, pressure, full
  unit suite, history split.
- 18:06 measured build = wip commit 16032c29 on `prod/s6`, tree ce0c7771 (wt-s6, default all_joins). Gate session started:
  `session.sh g1 6 base,all,filter,off,off,filter,all,base <q...>` (per query one lock hold, 8 fresh processes, 1 warm +
  5 hot each; table.py drops the first hot). Chunks q1-5 (running), then 6-10, 11-15, 16-19, 20-22. Tables:
  `python3 $R/runs/s6/bin/table.py base all g1` (also `base filter g1`, `base off g1`), `g3.py $R/runs/s6/g1_all1 ...`,
  memory `python3 $R/runs/veager/bin/mem.py $R/telemetry/s6_g1_ base1 all1`.
- History split in progress in a SECOND worktree `$R/wt-s6-split` (branch `split/s6`, from 9f411000) so wt-s6 keeps the
  measured binary: c3 Closure Wake committed there (33675a0d, verification build queued: `split_step.sh '<spec>'` ->
  `$R/runs/s6/split.status`). Planned series: c3 closure wake; c4 pure policy (+ mode header, pure tests); c5 walk +
  latch + join's recorded build inputs + stats; c6 join hint + wire pass + engine + mode plumbing default off (plan
  steps 6-8 in one commit: bind happens in one post-planning pass, admission lives in the latch); c9 default
  filter_joins; c10 default all_joins; c11 docs + GLOSSARY. Final tree must equal the measured tree except comments.
  When done: `git branch -f prod/s6 split/s6` (after verifying `git diff 16032c29 split/s6` is comments/docs only).
- TODO list: G5 trace pass (`SIRIUS_LOG_LEVEL=trace session.sh lp 2 base,all 1..22`; `runs/veager/bin/cmp_logs.py
  $R/runs/s6/lp_base1 $R/runs/s6/lp_all1`; Quent: parse_df.py + quent_df.py + qdf_sum.py), G8 shapes
  (`flock .. shapes.sh base|all|filter|off|cpu [pinned]`, `shapes_cmp.py base all filter off`), shadow rule check
  (q21 j18 / q8 j41 `reason=shadowed` in DEBUG logs), pressure (`CFG=$R/runs/s6/pressure/test_config_20g.yaml`),
  full unit suite (`pixi run make test` under lock) + `[multi_gpu]`, pre-commit -a, final rebuild of final tree.
