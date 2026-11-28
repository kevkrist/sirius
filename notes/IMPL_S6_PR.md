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
