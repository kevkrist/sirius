# IMPL_S6_PR: production implementation of S6 (early probe release, issue #1825)

Spec: `DESIGN_S6_PR.md` (all section-14 recommendations accepted by the user). Base: `prod/stack-2570-on-xfer` 67aeb069.
Branches: `prod/s6-contract-2570` (C1 + C2, to be moved into #2570), `prod/s6` (S6 proper, on top). Worktree `$R/wt-s6`.

Status: IN PROGRESS. Sections below are filled as the work proceeds; the checkpoint log at the end is the resume point.

## Checkpoint log (chronological; newest last)

- 2026-11-28 17:20 start. Required reading done (design in full, issues, prototype notes 6-8, recipe). Worktree
  `$R/wt-s6` created on new branch `prod/s6-contract-2570` from 67aeb069; submodule init running. No code yet.
