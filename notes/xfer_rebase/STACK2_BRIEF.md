# Brief: rebuild the stack history over the fixed transfer PR (branches prod/stack2-*)

R=/opt/dlami/nvme/dfperf, repo $R/repo (worktrees $R/wt-*). Read first: $R/notes/IMPL_TRANSFER_PR.md section 5 (rebase recipe, conflict table, S1-S5) and "Checkpoint log 4".

## Inputs
- X  = `prod/xfer-main-pre-review` 8c99539f (old transfer head). X' = `prod/xfer-main` (fixed transfer head, 6 commits on origin/main f1595eb3).
- Old tested stack: `prod/stack-2570-on-xfer` 67aeb069 = X + 14 #2569 commits + adaptation A1 `91dbc27f` (= old `prod/stack-2569-on-xfer` head) + 11 #2570 commits + adaptation A2 `67aeb069`.
  (`git log --reverse --oneline prod/xfer-main-pre-review..prod/stack-2570-on-xfer`). DO NOT move/delete these refs (another developer builds on 67aeb069).
- What X' changes against X (`git diff prod/xfer-main-pre-review prod/xfer-main --stat`): new tests (unite_test_utils.hpp, test_dynamic_filter_unite{,_fault}.cpp, cmake lists),
  host_or (affinity reset deleted), union_transfer.{hpp,cu} docs/N1/N2, `union_plan::merge_slots` deleted, publisher log (`route_text`), docs, and
  test_dynamic_filter_union_transfer.cpp (local `expect_workspace`/`real_islands`/`describe` replaced by `ut::` helpers from unite_test_utils.hpp; `route_of`).

## Output
- `prod/stack2-2569-on-xfer` = X' + the 14 #2569 commits; `prod/stack2-2570-on-xfer` = that + the 11 #2570 commits. Same subjects, messages, author (identity already set repo-local:
  author + committer = `git log -1 pr2570`), NO adaptation commits: A1 / A2 content folded into the stack commits that need it, so that EVERY commit compiles.
- Head trees: stack2-2569 head == tree(91dbc27f) + (X' - X); stack2-2570 head == tree(67aeb069) + (X' - X). "+ (X' - X)" = the same change, adapted where the stack's version of a file
  differs (notably test_dynamic_filter_union_transfer.cpp, whose stack version builds per-key block counts and uses tag [construction]: apply the SAME transformation = use the `ut::` oracle,
  keep the stack's shapes/tags; and docs/super-sirius/multi-gpu-architecture.md line ~199 where the stack rewrites the start of the paragraph and X' the end: keep both).
  Record `git diff --stat tree(67aeb069) stack2-2570` vs `git diff --stat X X'` in the notes; explain every difference.

## Suggested method (tree construction; a plain rebase reorders badly)
For old commit i with tree T_i: new tree N_i = T_i + (X' - X) (3-way, per file), and for i before A1 (resp. between A1 and A2) also the A1 (resp. A2) per-file change from the first
commit where that file needs it. Facts: build_filter_construction.{hpp,cpp} appear in commit 8 "construct filters from certified batches" using `publication_transport` (deleted by the transfer PR):
A1's hunks for them belong there. dynamic_filter_stats.hpp prose: A1/A2 re-add the transfer PR's counter text that stack commits (3,4,7,8,12 / 16,18,22,24) overwrote with the control stack's
version: at each such commit keep the transfer PR's sentences (`accumulation_publications_degraded`, new meaning of `..._host_staged`). union transfer test: old history keeps X's version until A1,
then commit 18 changes it and A2 fixes it; in the new history it must compile and pass at every commit (find by building where the per-key builder API arrives; from there use the A1 shape, from
commit 18 "delete the one-shot deposit path" the A2 shape with [construction] tags), always with the X' transformation. Blob map of the 6 A1 files over the old history: run the loop in
"Checkpoint log 4" or `git rev-parse <commit>:<file>`. Create commits with `git commit-tree` (or cherry-pick + amend) preserving message/author/dates.

## Verification (mandatory, record a per-commit table in $R/notes/IMPL_TRANSFER_PR.md under "Review resolution / stack2 per-commit builds")
- Build EVERY commit of X'..stack2-2570 (25) in one worktree walked in order (incremental): at least the library + `sirius_unittest` + `sirius_cuda_fault_test` targets, release.
  New worktree: `git worktree add`, then `$R/tmp/wt_submods.sh <wt>` (NOT a full recursive submodule update). Build wrapper: `$R/tmp/wt_build.sh <wt> [make target]` (takes the lock itself).
  Check the Makefile / build dir for the cheapest way to build only those targets (e.g. `pixi run cmake --build build/release --target sirius_unittest sirius_cuda_fault_test` after one configure),
  always under `flock $R/machine.lock`, one SHORT hold per commit (other agents measure on this machine). Background commands die after 60 min: batch a few commits per command.
- Any commit that fails: fix its tree (fold the right adaptation there), rebuild from that commit.
- At the two heads: full `pixi run make` (wt-s2569 / wt-stack worktrees may be re-pointed ONLY IF they are not on a branch someone else uses: wt-stack is on prod/stack-2570-on-xfer = keep; make
  new worktrees `wt-stack2`, `wt-s2569b` instead) and the unit gates:
  `sirius_unittest "[dynamic_filter]~[cuda_status_fault]~[.],[device_transfer],[publisher],[construction_plan],[physical_partition],[build_filter],[in_task_publication],[pool_peer_access],[peer_islands],[host_or],[union_plan]"`
  and `sirius_cuda_fault_test "[cuda_status_fault]~[.]"` via `$R/runs/xfer_rr/bin/wt_test.sh <log name> <worktree> <binary> <tags>` (previous: 743+25 cases at 2569 head, 767+24 at 2570 head; expect + the new [unite] cases).
- Update `$R/notes/xfer_rebase/replay_rebase.sh` (or add `build_stack2.sh` beside it) so the construction is reproducible from X', the control branches / old stack, with a log; update the recipe text of section 5 briefly (do not rewrite history of the notes; append).

## Rules
Never alter /home/ubuntu/sirius/specific_config.yaml. Every build / GPU process under `flock $R/machine.lock`. Nothing large outside $R. Never push to sirius-db, no PRs. No agent co-author trailer.
Do not touch prod/xfer-main, wt-xfer, prod/stack-2569-on-xfer, prod/stack-2570-on-xfer, prod/s6*. Run `bash /home/ubuntu/dfperf-durable/backup.sh` after each milestone.
Do not run timing measurements. Keep outputs short (grep/tail). Report: the two heads, the per-commit table location, tree-equality evidence, gate results, anything unresolved (<= 20 lines).
