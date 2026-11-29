# Brief: rebuild the construction stack over the round-2 transfer PR (branches prod/stack3-*)

R=/opt/dlami/nvme/dfperf, repo $R/repo (worktrees $R/wt-*). Read first: $R/notes/IMPL_TRANSFER_PR.md "Checkpoint log 5" and "Review resolution / stack2 per-commit builds";
the previous rebuild and its script: $R/notes/xfer_rebase/STACK2_BRIEF.md, build_stack2.py, stack2/ (walk_build.sh, mid_test.sh, table.py). Keep your other reading short.

## Inputs
- X' = `prod/xfer-main-round1` 3acf9c06 (old transfer head). X'' = `prod/xfer-main` (= `prod/xfer-3-switch`; new transfer head, 6 commits on origin/main f1595eb3).
- Old tested stack on X': `prod/stack2-2569-on-xfer` 319fa51d (X' + 14), `prod/stack2-2570-on-xfer` 3de4ff90 (+ 11). DO NOT move these refs, nor prod/s6*, prod/xfer-*, wt-xfer, wt-s6*.
- What X'' changes against X' (`git diff prod/xfer-main-round1 prod/xfer-main`; read it fully):
  * `host_or_workers`: no `shared()`, no executor concept / inline executor; owned by `sirius_memory_reservation_manager` (2nd ctor parameter `helper_cpus`, static `host_or_workers_of(space)`).
  * `unite(request, host_or_workers*)`; `union_or_runner` and `union_report::peer_copies` deleted.
  * `accumulated_bloom_builder`: `finish_impl` + `accumulated_bloom_test_access` deleted; `try_create(..., std::span<std::uint8_t const> islands = {})` takes a test grouping, validated there;
    `publication_route` deleted; `publication{filters, bool crossed_host, bool degraded}`. The builder exposes no `union_report`.
  * Publisher log: `accumulated Bloom published (through pinned HOST memory|without pinned HOST memory)`, `route_text` deleted.
  * Tests: `builder_access` / `accumulated_bloom_finish_options` deleted from dynamic_filter_accumulation_test_utils.hpp; builder-level tests give the grouping at creation and assert union + crossed_host + degraded
    (no workspace numbers; those live in test_dynamic_filter_unite*.cpp); new test/cpp/memory/test_host_or_ownership.cpp; docs.

## Output
- `prod/stack3-2569-on-xfer` = X'' + the 14 #2569 commits; `prod/stack3-2570-on-xfer` = that + the 11 #2570 commits. One-to-one: same subjects, messages, author and committer identity, author AND committer dates as
  the stack2 commits. NO adaptation commits, no fixups: every one of the 25 commits must build (targets sirius_library sirius_unittest sirius_cuda_fault_test, release).
- New tree N_i = tree(stack2 commit i) + (X'' - X'), per file, 3-way; where the stack's version of a file differs, apply the SAME transformation by hand-written rules that assert the text they replace
  (as build_stack2.py does). Known places:
  * `build_filter_construction.{hpp,cpp}` (added by commit 8 "construct filters from certified batches"): `std::optional<publication_route> route` -> what its consumers read:
    `std::optional<bool> bloom_crossed_host` (name it as the surrounding fields are named; nullopt = no key planned a Bloom filter) next to `bloom_degraded`; adapt INSIDE commit 8 and carry forward (commit 9 restyles the file).
  * publisher (from commit 15 "construct at every build PARTITION"): `host_staged` from that field; log `constructed filters published (Bloom arrays: {})` with
    `through pinned HOST memory` / `without pinned HOST memory` / `none`; delete `route_text` there too.
  * the per-key `try_create` overload (commit 6) and whatever else creates builders in the stack: the optional `islands` parameter goes on the overload(s) that production and tests call; keep ONE validation.
  * the stack's `finish` / `finish_impl` in sirius_dynamic_bloom_filter.cu and accumulated_bloom_builder.hpp: same deletion as X''.
  * tests: the stack's versions of dynamic_filter_accumulation_test_utils.hpp, test_dynamic_filter_union_transfer.cpp (per-key block counts from commit 6, `[construction]` tags from commit 17),
    test_dynamic_filter_accumulation.cpp, test_in_task_publication.cpp and any other user of `builder_access` / `publication_route` / `union_report` at builder level: same transformation as in X''.
  * docs (commit 19 rewrites dynamic-filters.md paragraphs): X'' phrases inside the stack's paragraphs.
- Record `git diff --stat 3de4ff90 <stack3-2570 head>` and `git diff --stat 319fa51d <stack3-2569 head>` against `git diff --stat 3acf9c06 prod/xfer-main`; explain every difference.

## Verification (mandatory)
- Script the construction (`$R/notes/xfer_rebase/build_stack3.py`, log `build_stack3.log`) so it is reproducible.
- Build EVERY commit in order in ONE new worktree `$R/wt-stack3` (`git worktree add`, then `$R/tmp/wt_submods.sh wt-stack3` if it exists, else see how wt-stack2 was set up; copy/adapt stack2/walk_build.sh; result lines `$R/logs/s3walk.txt`).
  One lock hold per commit: `flock $R/machine.lock ...`. Background commands die after ~60 min: batch (budget argument). A failing commit: fix its tree in the script, rebuild from there.
- At the two heads: the unit gates of STACK2_BRIEF.md via `$R/runs/xfer_rr/bin/wt_test.sh <log> <worktree> <binary> <tags>` (previous: 748 + 27 cases at the 2569 head, 772 + 26 at the 2570 head; counts change with the
  transfer PR's tests: explain). clang-format: every file you adapt must be clean at every commit (`$R/runs/xfer_rr/bin/pc.sh <wt> run --files ...`).
- DO NOT run the full `make test` nor timing; the caller does.
- Append to $R/notes/IMPL_TRANSFER_PR.md a section "Round 2 / stack3 per-commit builds" (table: #, new id (old id), subject, build rc, what was adapted there) and one checkpoint line to "Checkpoint log 5" after each milestone.

## Rules
Never alter /home/ubuntu/sirius/specific_config.yaml. Every build / GPU process under `flock $R/machine.lock`. Nothing large outside $R (root disk is nearly full). Never push, no PRs. No agent co-author trailer.
Foreground commands time out at 10 min; use run_in_background and wait for the notification; never end your run waiting on background work.
Report (<= 20 lines): the two heads, per-commit table location, tree-difference evidence, gate results, judgement calls, anything unresolved.
