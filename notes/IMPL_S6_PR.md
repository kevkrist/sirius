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
