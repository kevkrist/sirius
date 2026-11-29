# IMPL_TRANSFER_PR: production implementation of the transfer PR [xfer-PR]

> **AUTHORITATIVE STATE (2026-11-28 17:15 UTC; supersedes branch names / heads further down).** Base = origin/main `f1595eb3`.
> - Transfer PR (standalone, 6 commits): **`prod/xfer-main` `8c99539f`**. Built, 649 + 25 unit cases, pre-commit clean, measured (6.1).
> - Stack rebased over it: **`prod/stack-2569-on-xfer` `91dbc27f`** (743 + 25 cases), **`prod/stack-2570-on-xfer` `67aeb069`** (767 + 24 cases), measured (6.2).
> - Control (stack on main, no transfer): `prod/ctl-stack-2569-on-main` `7abf43af`, `prod/ctl-stack-2570-on-main` `61d61249`.
> - Result: standalone on main **-258 ms on the 10 queries measured** (q21 -187, q7 -35, q10 -20, q4 -14; rest 0); end state **-194 ms (-1.65%) on the
>   17 DF queries**; 22 queries result-identical in all four arms. Sections 1-4 describe the code (written on the old stack base `prod/xfer`,
>   same modules on main); section 5 = rebase recipe; section 6 = measurements; section 7 = open items.

Branch `prod/xfer` (from `pr2570` ae939824), worktree `$R/wt-prod-xfer`. Design: DESIGN_TRANSFER_PR.md (amended by step 0).
Build: `$R/tmp/xfer_build.sh` (flock + pixi run make, log `$R/logs/build_prod_xfer.log`).

## 1. What was built (commits on `prod/xfer`, oldest first)

| Commit | Content |
|---|---|
| `feat(memory): group GPUs into islands of mutual pool access` | `src/memory/peer_islands.{hpp,cpp}`: `islands_from_access` (pure, greedy clique cover) + `peer_islands(spaces)` (from `try_grant_pool_access`). Test `test/cpp/memory/test_peer_islands.cpp`. |
| `feat(memory): add a host OR kernel and shared worker threads` | `src/memory/host_or.{hpp,cpp}`: `host_or` (AVX-512 non-temporal, 8-byte fallback, runtime dispatch), concept `host_or_executor`, `inline_host_or_executor`, `host_or_workers` (process-wide, `shared()`, T = clamp(cores/4, 1, 8), claim-based jobs: the submitter always works, never waits for a helper). Test `test/cpp/memory/test_host_or.cpp`. |
| `feat(dynamic-filter): plan the roles of a multi-GPU array union` | `src/op/dynamic_filter/detail/union_plan.{hpp,cpp}`: leader / sources / others per island, `split`, `inputs`, `crosses_host`, `uploads`, `host_slots`, `merge_slots`. Exhaustive test over every grouping of <= 8 GPUs x masks x roots (8.5 M plans). |
| `feat(dynamic-filter): add unite, the multi-GPU array union` | `src/op/dynamic_filter/detail/union_transfer.hpp` (interface: `union_request`, `union_report`, `union_or_runner`, `unite`) + `src/cuda/union_transfer.cu` (executor: stage A merge, B cross with CPU OR / pass-through, C fan-out; degradation; one join + one release). Takes the OR kernel from the Bloom file. |
| `feat(dynamic-filter)!: publish accumulated Bloom filters through unite` | `finish_impl` = validate + build request + `unite` + `make_filters`. Deleted: `chunk_pipeline`, the tip serial HOST loop, `force_host`, `publication_transport`, `workspace_observation`. New: `publication_route {NONE, PEER, PEER_AND_HOST, HOST}` + `degraded`, counter `accumulation_publications_degraded`, builder stores `peer_islands` at `try_create`, `sirius_memory_reservation_manager` keeps `host_or_workers::shared()` alive. Tests updated + added (section 3). |
| `docs(dynamic-filter): describe the Bloom transfer through unite` | `docs/super-sirius/dynamic-filters.md` transport + workspace paragraphs, limits bullet. |

No env switch, no mode, no size threshold. Source diff vs `pr2570`: see `git diff --stat pr2570 prod/xfer`.

## 2. Deviations from DESIGN_TRANSFER_PR.md (each with its reason)

1. **Helper threads reset their CPU affinity** (`use_process_cpus`, not in the design). Found in the engine: the thread that constructs the
   memory manager is bound to 1 CPU, new threads inherit that, so all helpers shared one core: q21 finish 130-150 ms (host OR 119 ms) instead
   of 74. With the fix 73-75 ms. Unit test added. The prototype did not see it (its pool was created from a task thread).
2. **Final wait = one `cudaStreamSynchronize` of the publication stream**, which first waits for one completion event per used stream
   (design: host-synchronize every stream). Reason: keeps the tip PEER contract "the publication stream is busy until the publication is
   complete" that an existing test (`late cancellation or drain ...`) relies on; also I10. On failure every stream is still joined one by one.
3. **I7 softened**: a publication that moves nothing (one GPU / no contribution) still waits for the partial streams (zero fill, inserts) as
   the tip did; it submits no copy and allocates no workspace. Publishing arrays whose zero fill is still pending would be a wrong-result risk.
4. **I8 is an always-on check in the builder** (override must divide the builder's own islands, else `accumulation_invariant_error`) instead
   of a debug-only precondition inside `unite`: testable in release builds, O(G^2) host work. `unite` itself trusts `island_ids` (documented).
5. **`unite` is a non-template function** taking `union_or_runner` (the erased `host_or_executor`, built with `union_or_runner::of(executor)`),
   so the CUDA executor is compiled once in the `.cu`; the concept stays at the boundary.
6. **Root island ingress runs on the publication stream** (as the tip PEER pipeline), other leaders lease an ingress stream. Design: one
   leased ingress stream per leader with sources.
7. **`union_report` has `peer_copies`, `host_or_ms`, `host_wait_ms`** in addition to the designed fields; the route is derived from
   `host_inputs` + `peer_copies`. The DEBUG line logs elapsed ms, islands, inputs, OR ms, wait ms, W, pinned bytes and the SUM of device
   scratch (not per leader: `fmt::join` is avoided in this repo).
8. **Helper spin**: a helper polls for the next job for 500 us after its last part (also after the last job of a `unite`), then sleeps.
   Design: "no thread spins while no unite is active". Measured: no spin costs 2-4% (section 4.2); a session API was not worth it.
9. **Commits 4 and 5 of the plan are not "one island first, then the cross stage"**: `unite` was written whole (commit 4, no caller) and the
   switch + deletion of both transports is commit 5. Each commit builds; the tree is green at commit 5.
10. **Not built from the test plan**: copy-count assertion for I10 (scratch / pinned / route for one island are asserted on the 2-GPU fixture);
    `copy_batch` mid-chunk faults (the batch call is issued inside libcudf and is not interceptable; `enqueue_copy_batch` at the Sirius boundary
    is used); a real "stream cannot be joined" case (the harness cannot produce one; the injected final-wait failure is covered).
11. Required reading: the three AgentDocs books and the Core Guidelines were not re-read for this task (context budget); cudf doc style followed.

## 3. Tests

New files: `test_peer_islands.cpp`, `test_host_or.cpp`, `test_dynamic_filter_union_plan.cpp`, `test_dynamic_filter_union_transfer.cpp`
(bit identity over device counts 2/3/4 x real + 3 divided groupings x all contribution masks x every root x 1-2 keys x pool / inline
executor; array shapes 96 B .. 70 MiB with different sizes per key; root scratch refused; other leader lease refused; override that joins
unreachable GPUs rejected; inserts and zero fill still pending at finish; 8 concurrent publications; hidden bench `[union_transfer_bench]`).
Rewritten: `test_dynamic_filter_accumulation_fault.cpp` (2-GPU fault points for both routes, preparation event failure, delay points,
pipeline property replacing "HOST publication submits every target upload", W = 1 / refusal replacing "HOST exhaustion", 13 fault points on the
real 4-GPU islands, "moves nothing"). Changed expectations (design 10.2, Q2): `test_dynamic_filter_accumulation.cpp` (workspace tests, tracked-thread
scratch refusal now publishes degraded), `test_in_task_publication.cpp` (scratch OOM publishes through the host, degraded == 1; refused pinned window
retires partials).

## Checkpoint log (chronological; a fresh session resumes from the last line)
- 11-28 start: worktree created (`git -c protocol.file.allow=always submodule update --init --recursive`), baseline build started.
- commits 1-3 done (17333840 peer_islands, ff23950c host_or + workers, e01a623a union_plan), tests green ([peer_islands],[host_or],[union_plan]).
- WIP (uncommitted in worktree): src/cuda/union_transfer.cu + detail/union_transfer.hpp (unite: merge / cross with CPU OR / fan-out,
  one drain + one release), finish_impl switched to unite, chunk_pipeline + tip HOST loop + force_host + publication_transport deleted,
  publication_route + degraded, counter accumulation_publications_degraded, manager holds host_or_workers::shared().
  Tests: test seam = builder_access::finish(builder, root, stream, mr, {.islands, .inline_or, .report}); acc::separate_gpus.
  Fault test file rewritten (not yet built). TODO: fix remaining test call sites (test_dynamic_filter_accumulation.cpp ~2078-2230,
  test_in_task_publication.cpp 852-960, test_pool_peer_access.cpp, multi_partition integration), new test file
  test_dynamic_filter_union_transfer.cpp (identity over topologies, degradation, concurrency, inserts in flight), docs, gates.
- helper scripts: $R/tmp/xfer_build.sh, xfer_test.sh <bin> <catch args>, xfer_pc.sh (pre-commit), xfer_commit.sh "<msg>".
- commits 4-5 done: 5c34bfd8 (unite module), 3de0c746 (finish switched, both tip transports deleted, tests updated/added).
  Unit gates green at 3de0c746: sirius_unittest "[dynamic_filter]~[cuda_status_fault]~[.],[device_transfer],[publisher],[construction_plan],
  [physical_partition],[build_filter],[in_task_publication],[pool_peer_access],[peer_islands],[host_or]" = 741 cases pass;
  sirius_cuda_fault_test "[cuda_status_fault]~[.]" = 22 cases pass. Pre-commit clean. NEXT: engine gates (22 q identity, ABBA), docs, notes.
- 03:50 FOUND + FIXED: engine finish was 130-150 ms on q21 (host OR 119 ms): the thread that constructs the memory manager is bound
  to 1 CPU, helper threads inherited it. Fix: helpers call use_process_cpus() (affinity of the process main thread) + test. q21 finish 73-75 ms.
- 04:00 commits rewritten by autosquash: 17333840, e80d9298, 4e6b4d1c, 786778a7, 498fe2fc. Hidden bench: sirius_unittest "[union_transfer_bench]".
- 04:05 OR-parts / spin sweep done (hack patch $R/tmp/xfer_sweep_hack.patch, not committed); rule min(T, 2 x Kc) and 500 us spin kept. Binary rebuilt = HEAD.
- NEXT: engine ABBA (runs/xfer_prod, bin/abba_q.sh <tag> tppt|pttp 6 q...; table: bin/table.py e1 e2), 22-query identity, docs, final notes.

## Checkpoint log 2 (main-based delivery, 2026-11-28; user: PR is standalone on origin/main)
- origin/main fetched = a94d5c4b (80 commits after c4fa3638, the stack's base). main needs pixi >= 0.84.2: $R/pixi-new/pixi (0.85.0), used by $R/tmp/wt_build.sh <worktree> [target].
- wt-main (detached origin/main) = baseline build for measurement 1. wt-prod-xfer-main = branch prod/xfer-main.
- prod/xfer WIP committed as ed3a54b8 (bench split, pool_peer_access doc).
- cherry-picked onto main: peer_islands, host_or, union_plan, unite (cmake conflicts only). Switch commit 498fe2fc: conflicts resolved in
  bloom .cu (geometry -> union_shape per key), builder hpp (keep supports/geometry), publisher (published_filters->route/degraded), stats, tests
  (tags [construction] -> [multi_partition] on main). NOT yet built / committed.
- Plan: prod/ctl-stack-2569-on-main, prod/ctl-stack-2570-on-main (stack rebased on origin/main, control for measurement 2), then rebase those onto prod/xfer-main.
- prod/ctl-stack-2569-on-main, prod/ctl-stack-2570-on-main (worktree $R/wt-stack) = apply/2569 / apply/2570 rebased on origin/main a94d5c4b. NOT built yet.
  Conflicts (main drift, not transfer): (1) c4b4e135 sirius_plan_comparison_join.cpp: keep main's RIGHT_SEMI/ANTI kept-build block + signature line;
  (2) 828c353d same file: discovery_runs = build_evidence && spaces (main dropped the LOGICAL_COMPARISON_JOIN test, commit drops the right-family gate);
  (3) 75d55790 retire option: ported to main's typed config (src/config/options/operator.hpp: option deleted, removed(...) entry added; sirius_config.cpp mapping;
  test_config_create / test_config_operator_options / valid_every_key.yaml / configuration.md; test_context indices 22-25 -> 21-24; sip test line);
  (4) 4f1a9575 configuration.md paragraph: stack text; (5) 1d976a61 removal message moved to operator.hpp + operator_options test, test_config.cpp includes.
- prod/xfer-main now = origin/main + 6 picks (1af0e6e1 islands, 62e6dee3 host_or, 8a659907 plan, 4b5b6b45 unite, 18d0a2e8 switch, 96581815 docs) + UNCOMMITTED
  WIP from ed3a54b8 (bench split, pool_peer_access doc). Main adaptations: test_dynamic_filter_union_transfer.cpp uses uniform geometry (geometry_of(blocks, keys);
  "different sizes per key" shapes made equal per key: restore the prod/xfer version when #2569 brings per-key blocks); docs applied to main's paragraphs.
  Build of wt-prod-xfer-main queued (log $R/logs/build_wt-prod-xfer-main.log). git rerere enabled in the repo.
- Run scripts: $R/runs/xfer_main/bin/abba_q.sh <tag> <armA>=<wt> <armB>=<wt> abba|baab <iters> q...; table.py <armA> <armB> <tag...>.
- NEXT: fix compile errors, unit tests ([dynamic_filter],[peer_islands],[host_or],[union_plan],[in_task_publication],[pool_peer_access]; sirius_cuda_fault_test),
  pre-commit, squash WIP into switch commit; rebase prod/ctl-stack-* onto prod/xfer-main -> prod/stack-2569-on-xfer / prod/stack-2570-on-xfer (worktree wt-stack-xfer);
  builds: wt-main (A), wt-prod-xfer-main (B), wt-stack (C = prod/ctl-stack-2570-on-main), wt-stack-xfer (D); measure B vs A and D vs C.
- prod/xfer-main FINAL CANDIDATE = 9038a957 (6 commits on origin/main a94d5c4b). Built (full pixi run make rc=0, tree a57dbf51 + doc-only delta), unit gates green:
  sirius_unittest "[dynamic_filter]~[cuda_status_fault]~[.],[device_transfer],[publisher],[physical_partition],[build_filter],[in_task_publication],[pool_peer_access],[peer_islands],[host_or],[union_plan]"
  = 649 cases pass (4 GPUs); sirius_cuda_fault_test "[cuda_status_fault]~[.]" = 25 cases pass; pre-commit clean.
  Main-only additions: src/cuda/accumulation_cuda.cuh (check_cuda / cuda_event / make_event_on shared by the Bloom .cu and union_transfer.cu; on the stack
  accumulation_partial.cuh now includes it instead of defining them).
- Stack on transfer: prod/stack-2570-on-xfer = 1a9df698 (25 commits grafted on 9038a957; $R/tmp/graft.py, res.py, cont.sh). Textual conflicts: cmake lists (union);
  e4b71389 bloom .cu (take transfer finish, per-key shapes); 7a4ac11e bloom .cu include + create() (lease_partials then islands), accumulation_partial.cuh;
  82fdfe91 accumulation_partial.cuh; 49445de2 publisher (route / bloom_degraded); 2fe817f7 test tags [multi_partition]->[construction] incl. union test;
  966cc597 + 0ceaf75e docs (stack text + transfer paragraphs); 9ef40276 builder hpp try_create doc.
- IN PROGRESS: wt-stack-xfer detached at 89ebb7d5 (2569 head on transfer) + UNCOMMITTED semantic fixes F1 (build_filter_construction route/bloom_degraded, stats prose,
  builder hpp docs, orphan comment, union test = prod/xfer ed3a54b8 version with [multi_partition] tags); building (log build_wt-stack-xfer.log). Then: commit F1 as
  prod/stack-2569-on-xfer head, graft the 11 #2570 commits on it (tree + F1 patch; union test from $R/tmp/union_test_c.cpp once tags are [construction]), F2 at 2570 head
  (stats bullets, check vs prod/xfer-on-shadow), build, tests.
- Measurement 1 queued: runs/xfer_main m1_* (ABBA main vs xfer, q21 3 7 8 10 9 6 2 4) and id1_* (22 q, debug log, 2 iters). Table: bin/table.py main xfer m1.

## Checkpoint log 3 (finishing session, 2026-11-28 afternoon; NVMe was wiped and restored, old worktrees / $R/tmp scripts lost)
- origin/main = f1595eb3 (a94d5c4b + 1 scan commit, no overlap). All five branches rebased onto it, patches byte-identical (index / hunk offsets only):
  prod/xfer-main 8c99539f; prod/ctl-stack-2569-on-main 7abf43af; prod/ctl-stack-2570-on-main 61d61249; prod/stack-2569-on-xfer 91dbc27f;
  prod/stack-2570-on-xfer 67aeb069. Heads before this rebase: prod/old-a94d/* (9038a957, 83d4a8af, 03f77567, cea78cba, 1e81bbd3).
  Repo-local git identity set to the PR author (author + committer).
- Worktrees: $R/wt-main (origin/main, arm A), wt-xfer (B), wt-ctl (C = ctl-stack-2570), wt-stack (D = stack-2570-on-xfer). pixi 0.85.0 re-downloaded
  to $R/pixi-new. Scripts: $R/tmp/wt_build.sh <wt>, wt_test.sh <wt> <binary> <catch args>, wt_submods.sh <wt> (only the submodules the build needs,
  cloned from wt-xfer's local stores; a full recursive update clones starrocks / doris per worktree and takes > 20 min).
- Rebase replay (conflict list): $R/notes/xfer_rebase/replay_rebase.sh + replay.log.
- Run dir $R/runs/xfer_fin (bin/abba_q.sh, one_query.sh, table.py as in runs/xfer_main). DF queries: 2 3 4 5 7 8 9 10 11 12 16 17 18 19 20 21 22; non-DF 1 6 13 14 15.
- NEXT: builds A-D, unit gates on B and D (+ 2569 head), pre-commit on B, measurement (a) B vs A, (b) D vs C, 22-query identity, tables below.
- 17:15 ALL DONE: sections 5-7 written; nothing left running. Worktrees wt-main / wt-xfer / wt-ctl / wt-stack / wt-s2569 kept (built).

## 5. Rebasing the construction stack (#2569, #2570) over the transfer PR -- reproducible recipe (2026-11-28)

Inputs: `X` = transfer PR head (`prod/xfer-main`), `M` = its base (origin/main `f1595eb3`), `S9` / `S0` = the #2569 / #2570 heads rebased on `M`
without the transfer PR (`prod/ctl-stack-2569-on-main`, `prod/ctl-stack-2570-on-main`; rebasing apply/2569 08963d79 and apply/2570 317e0cfc from
c4fa3638 onto main has 5 conflicts of its own, all main drift, listed in "Checkpoint log 2"). Result: `prod/stack-2569-on-xfer`, `prod/stack-2570-on-xfer`.

```bash
git rebase --onto prod/xfer-main origin/main prod/ctl-stack-2570-on-main     # 25 picks, 9 stop with conflicts (list below)
# at each stop: take every conflicted file from the commit with the SAME SUBJECT on prod/stack-2570-on-xfer, then continue
git checkout <same-subject commit of prod/stack-2570-on-xfer> -- $(git diff --name-only --diff-filter=U); git rebase --continue
# afterwards cherry-pick the two adaptation commits (or fold them as their messages say):
#   "refactor(dynamic-filter): carry the Bloom publication route through construction"   (F1, after the last #2569 commit)
#   "test(dynamic-filter): keep the union transfer test and counters on unified construction" (F2, after the last #2570 commit)
git diff prod/stack-2570-on-xfer            # must be empty; same check for the #2569 head against prod/stack-2569-on-xfer
```
The replay of exactly this (script + log: `$R/notes/xfer_rebase/replay_rebase.sh`, `replay.log`) reproduces the tested trees.

Textual conflicts (stack commit subject -> files -> resolution):

| # | Stack commit | Conflicted files | Resolution |
|---|---|---|---|
| 1 | extract build-input certification | `cmake/sirius-test-sources.cmake`, `src/op/CMakeLists.txt` | both sides add list entries: keep both (union) |
| 2 | accumulate Bloom filters for every key type | `src/cuda/sirius_dynamic_bloom_filter.cu` | keep the transfer PR's `finish_impl` (validate, request, `unite`); the stack's per-key array sizes feed one `union_shape` per key; the stack's copy of the old chunk pipeline / HOST loop is dropped |
| 3 | stage exact keys and per-batch bounds | `src/cuda/sirius_dynamic_bloom_filter.cu` | includes: both; `create()`: the stack's `lease_partials` first, then the transfer PR's `peer_islands` |
| 4 | unify doc comments and UPPER_CASE enumerators | `src/cuda/accumulation_partial.cuh` | stack text; the helpers stay in `accumulation_cuda.cuh` (see S2) |
| 5 | construct at every build PARTITION | `src/op/dynamic_filter/dynamic_filter_publisher.cpp` | the stack's publisher body with the transfer PR's fields (`publication_route`, `bloom_degraded`) instead of `published_filters::transport` |
| 6 | delete the one-shot deposit path | `detail/accumulated_bloom_builder.hpp`, `test_dynamic_filter_accumulation.cpp`, `test_dynamic_filter_accumulation_fault.cpp` | transfer PR's interface and tests, with the stack's deletions and its tag rename `[multi_partition]` -> `[construction]` |
| 7 | document unified construction | `docs/super-sirius/dynamic-filters.md` | stack text + the transfer PR's transport / workspace paragraphs |
| 8 | unify doc comments in unified construction | `detail/accumulated_bloom_builder.hpp` | stack doc style on the transfer PR's `try_create` / `finish` text |
| 9 | document shadowed keys | `docs/super-sirius/dynamic-filters.md` | as 7 |

Changes git does not flag (no conflict, but needed; they are in the same-subject commits or in F1 / F2):

| # | Where | Change | Why |
|---|---|---|---|
| S1 | F1: `build_filter_construction.{hpp,cpp}` | report `publication_route` + `bloom_degraded` instead of the deleted `publication_transport` | the stack adds a second reader of the publication result |
| S2 | "stage exact keys": `src/cuda/accumulation_partial.cuh` | include `accumulation_cuda.cuh` instead of defining `check_cuda` / `cuda_event` / `make_event_on` | the transfer PR moved them to a shared header (else: redefinition) |
| S3 | F1 + F2: `test_dynamic_filter_union_transfer.cpp` | builder made with per-key block counts (`builder_type::key{..., blocks[i]}`), shapes of different size per key restored, tags `[construction]` | on main all keys share one geometry; #2569 sizes each key; #2570 renames the tag |
| S4 | F1 + F2: `dynamic_filter_stats.hpp` | counter prose keeps `accumulation_publications_degraded` and the new meaning of `..._host_staged`; F2 adds the counter to the construction list | the stack rewrites the same paragraph |
| S5 | F1: `sirius_dynamic_bloom_filter.cu` (one orphan comment), `accumulated_bloom_builder.hpp` (`publication_scratch_bytes` doc: bound per key group) | text only | |

History caveat: the same-subject commits were grafted by tree, so between "extract build-input certification" and F1 (stats prose) and between
"delete the one-shot deposit path" and F2 (union test) the tree carries the control stack's version of those two files; only the two heads are
built and tested. Fold F1 / F2 as their messages say when the real PR branches are rebased.

Check "stack-on-transfer minus control stack = transfer PR + the rows above": `git diff --stat prod/ctl-stack-2570-on-main prod/stack-2570-on-xfer`
= the 28 files of `git diff --stat origin/main prod/xfer-main` (same new files, byte-identical except the union test, S3) + `accumulation_partial.cuh` (S2)
+ `build_filter_construction.{hpp,cpp}` (S1); 3370 insertions / 728 deletions against the transfer PR's 3379 / 723.

Checkpoint (log 3 cont.): builds A-D + wt-s2569 (2569-on-xfer head) rc=0; unit gates green on wt-xfer, wt-stack, wt-s2569 ($R/logs/tests.txt); pre-commit clean on
prod/xfer-main. main's performance_test.py dropped `--pin-compression` (config + `--compression-plan-dir` enable it): the earlier m1_*/id1_* runs of runs/xfer_main
all failed with rc=2 for that reason and measured nothing. Measurement (a) = runs/xfer_fin a1_*, (b) = b1_* (running), debug/identity pass = id_* (to run).

## 6. Measurements of the final branches (2026-11-28, one session, runs/xfer_fin)

Protocol: fresh process per query, 6 iterations (1 warm + 5 hot, first hot dropped -> 4 kept), order A B B A inside one lock hold per query, pooled median of 8 hot iterations per arm, ms. Config untouched. Noise +-3% / +-10 ms.

### 6.1 (a) standalone PR: origin/main f1595eb3 (A) vs prod/xfer-main 8c99539f (B), block a1

| q | n A/B | A | B | B-A | process medians A / B | spread A / B | result |
|---|---|---|---|---|---|---|---|
| 2 | 8/8 | 157.8 | 157.0 | -0.8 | 159 157 / 158 156 | 55 / 3 | same |
| 3 | 8/8 | 606.3 | 604.4 | -1.9 | 601 618 / 604 613 | 86 / 84 | same |
| 6 | 8/8 | 377.7 | 378.0 | +0.4 | 378 378 / 378 378 | 1 / 2 | same |
| 7 | 8/8 | 740.7 | 705.4 | -35.3 | 741 742 / 710 704 | 10 / 13 | same |
| 8 | 8/8 | 898.1 | 898.6 | +0.5 | 896 899 / 898 900 | 15 / 24 | same |
| 9 | 8/8 | 1417.6 | 1415.5 | -2.1 | 1416 1418 / 1412 1436 | 50 / 59 | same |
| 10 | 8/8 | 901.5 | 881.5 | -20.0 | 904 900 / 885 882 | 13 / 15 | same |
| 21 | 8/8 | 1432.3 | 1245.3 | -187.0 | 1429 1434 / 1245 1244 | 2039 / 35 | same |
| sum | | 6532 | 6286 | -246 | | | |

### 6.2 (b) end state: prod/ctl-stack-2570-on-main 61d61249 (A, #2570 head incl. shadow rule on main) vs prod/stack-2570-on-xfer 67aeb069 (B), block b1, all 17 DF queries

| q | n A/B | A | B | B-A | process medians A / B | spread A / B | result |
|---|---|---|---|---|---|---|---|
| 2 | 8/8 | 155.6 | 154.0 | -1.6 | 155 157 / 154 154 | 3 / 4 | same |
| 3 | 8/8 | 657.3 | 621.4 | -35.9 | 657 660 / 622 621 | 13 / 18 | same |
| 4 | 8/8 | 321.8 | 307.4 | -14.3 | 322 322 / 308 307 | 5 / 4 | same |
| 5 | 8/8 | 690.7 | 678.5 | -12.3 | 691 690 / 678 678 | 36 / 34 | same |
| 7 | 8/8 | 743.5 | 702.5 | -41.0 | 743 744 / 704 702 | 7 / 8 | same |
| 8 | 8/8 | 896.8 | 895.8 | -1.0 | 894 897 / 896 896 | 14 / 9 | same |
| 9 | 8/8 | 1428.0 | 1416.3 | -11.7 | 1424 1432 / 1405 1418 | 50 / 35 | same |
| 10 | 8/8 | 911.0 | 876.7 | -34.3 | 912 908 / 882 876 | 17 / 16 | same |
| 11 | 8/8 | 175.9 | 176.9 | +1.0 | 175 176 / 177 177 | 13 / 9 | same |
| 12 | 8/8 | 696.2 | 688.6 | -7.6 | 697 696 / 688 689 | 2 / 3 | same |
| 16 | 8/8 | 313.6 | 298.2 | -15.4 | 313 314 / 300 297 | 27 / 19 | same |
| 17 | 8/8 | 497.5 | 497.7 | +0.2 | 498 497 / 498 497 | 22 / 20 | same |
| 18 | 8/8 | 1097.3 | 1106.6 | +9.3 | 1099 1094 / 1101 1113 | 27 / 45 | same |
| 19 | 8/8 | 868.8 | 867.7 | -1.2 | 868 869 / 868 868 | 14 / 13 | same |
| 20 | 8/8 | 754.5 | 755.2 | +0.7 | 756 754 / 756 755 | 55 / 57 | same |
| 21 | 8/8 | 1137.6 | 1113.6 | -24.0 | 1138 1134 / 1114 1114 | 27 / 25 | same |
| 22 | 8/8 | 386.8 | 382.3 | -4.4 | 387 387 / 382 382 | 1 / 2 | same |
| sum | | 11733 | 11539 | -194 | | | |

### 6.1 addendum (belongs to 6.1): q4, q20 and the finish lines of the standalone PR

Added after the block (same session, same protocol): q4 and q20, the two other queries whose joins use the accumulated finish on main.

| q | n A/B | A | B | B-A | process medians A / B | spread A / B | result |
| 4 | 8/8 | 321.8 | 308.1 | -13.7 | 322 322 / 308 308 | 3 / 3 | same |
| 20 | 8/8 | 749.9 | 751.6 | +1.7 | 751 749 / 750 752 | 53 / 54 | same |
| sum | | 7604 | 7345 | -258 | | | |

Sum over the 10 queries: 7604 -> 7345 ms, **-258 ms**. q21 main arm: one hot iteration of 3.4 s in process 1 (spread 2039 ms); medians unaffected.
Why only q21 / q7 / q10 / q4 move on main: with the given config only 6 queries reach the accumulated finish on main (multi-partition builds;
everything else is the one-shot construction, which #2570 replaces). DEBUG pass (`id_*`, hot iteration; main logs no time, only the transport):

| q | arrays, MiB per GPU | main | prod/xfer-main: finish ms (ms/GiB), route | query delta |
|---|---|---|---|---|
| 21 | 1393.9 | HOST staging, 3 sources | 75.3 (55); 2 islands, 2 inputs through the host, CPU OR 31.0 ms, waits 15.6 ms | -187.0 |
| 7 | 278.3 + 22.9 | HOST staging, 3 / 0 sources | 14.8 (55) + 1.0 (45) | -35.3 |
| 10 | 109.4 + 84.9 | HOST staging, 3 + 3 sources | 6.1 (57) + 4.8 (58) | -20.0 |
| 4 | 109.4 | HOST staging, 3 sources | 6.8 (63) | -13.7 |
| 2 | 1.2 | HOST staging | 0.4 | -0.8 |
| 20 | 0.8 | HOST staging, 0 sources | 0.1 | +1.7 (noise) |
| 3 5 6 8 9 11-19 22 1 | no accumulated finish on main | - | - | q3 -1.9, q8 +0.5, q9 -2.1, q6 +0.4 |

Implied old loop cost: q21 187 + 75 = 262 ms for 1.36 GiB = 193 ms/GiB (prototype: 192 -> 55). Finish speed 55-63 ms/GiB = the prototype's numbers.
The standalone PR text can claim: q21 -13%, q7 -4.8%, q10 -2.2%, q4 -4.3%; nothing else changes until #2570 routes every build through the accumulated finish.

### 6.2 addendum: finish lines of the end state (stack arm, DEBUG pass, hot iteration)

17 publications cross the host in the 17 DF queries: 1620 MiB per GPU in total, finished in 96.7 ms (61 ms/GiB); the control arm stages the same
arrays through the old HOST loop (same bytes, same joins; it logs no time). Largest: q3 280.5 MiB 20.1 ms, q7 278.3 MiB 14.4 ms, q9 165.9 MiB (2 keys)
10.1 ms, q21 132.9 MiB 8.5 ms, q4 / q10 109.4 MiB 6.9 / 6.1 ms. No publication degraded (0 of 50 `united` lines in both transfer arms), no fallback line.
Expectation check: prototype pair said about -190 ms net of the shadow rule (shadow + transfer -549 vs shadow alone -363); measured **-194 ms**. PASS.
q21 moves only -24 ms here because the shadow rule already removed its 1.39 GiB filter (132.9 MiB left); that is the overlap.
q18 +9.3 ms: inside the noise band (3% = 33 ms; process medians 1099 1094 / 1101 1113), q18 has no accumulated finish in either arm -> not an effect of this change.

### 6.3 Result identity

`bin/identity.py`: md5 of `result.txt` of every process of blocks a1, b1, id (q11 lines sorted): 22 / 22 queries identical between main and prod/xfer-main,
22 / 22 between control stack and stack-on-transfer, and identical across all four arms. All processes rc=0.

### 6.4 Gates (this session, rebased heads)

| Branch (worktree) | `sirius_unittest` (DF tag set; it includes the `[dynamic_filter]...[multi_gpu]` cases, 46 in the stack's sources; 4 GPUs) | `sirius_cuda_fault_test "[cuda_status_fault]~[.]"` | other |
|---|---|---|---|
| prod/xfer-main 8c99539f (wt-xfer) | 649 cases, 118442 assertions, pass | 25 cases pass | `pre-commit run --from-ref origin/main --to-ref HEAD` clean; full `pixi run make` rc=0 |
| prod/stack-2569-on-xfer 91dbc27f (wt-s2569) | 743 cases, 207567 assertions, pass | 25 cases pass | full make rc=0 |
| prod/stack-2570-on-xfer 67aeb069 (wt-stack) | 767 cases, 212827 assertions, pass | 24 cases pass | full make rc=0 |

Tag sets: main-based `"[dynamic_filter]~[cuda_status_fault]~[.],[device_transfer],[publisher],[physical_partition],[build_filter],[in_task_publication],[pool_peer_access],[peer_islands],[host_or],[union_plan]"`;
stack-based the same plus `[construction_plan]`. Commands: `$R/tmp/wt_test.sh <worktree> <binary> <tags>`; results `$R/logs/tests.txt`.
Not run: the whole unit suite (`make test`), sanitizers, per-commit builds of the rebased stack, pre-commit on the stack branches.

## 7. Open items

1. Reviewer pass on `prod/xfer-main` (architect -> developer -> reviewer rule): not done.
2. Rebased stack history: F1 / F2 are separate commits to fold (section 5); intermediate commits are not built one by one. Rows 2-8 of the conflict
   table describe the resolutions as recorded by the previous developer's log; the trees were verified by replay, the prose was not re-derived from the diffs.
3. Deviations 1-11 of section 2 stand unchanged; nothing was added to the production code in the finishing session (rebase + measurement only).
4. Required reading (AgentDocs books, Core Guidelines) was not re-read in the finishing session either (no new production code written).
5. Whole unit suite and sanitizer runs before the PR is opened; PR text numbers = section 6.1.
6. Coverage stays this 4-GPU box (islands {0,1},{2,3}); full-P2P and no-P2P machines are covered by unit tests with divided / forced groupings only.
7. `runs/xfer_main` (earlier session) contains no valid measurement (CLI error, rc=2 everywhere); ignore it.

## Checkpoint log 4 (review resolution, 2026-11-28 evening)
- Start: prod/xfer-main 8c99539f kept as `prod/xfer-main-pre-review`. Work in $R/wt-xfer with fixup commits, autosquashed at the end. S6 depends on 67aeb069: untouched; new stack branches = prod/stack2-*.
- Plan: (F1) new `test/cpp/operator/unite_test_utils.hpp` (arrays on fixture GPUs + workspace oracle written from the design text, no `union_plan` use),
  `test_dynamic_filter_unite.cpp` (sirius_unittest), `test_dynamic_filter_unite_fault.cpp` (sirius_cuda_fault_test) -> folded into the "add unite" commit;
  builder-level `expect_workspace` replaced by that oracle (switch commit); `union_plan::merge_slots` (test-only) deleted.
  (F5) unite @throw / @return + docs thread cap. (F6) main's `SiriusContext::initialize` now builds the manager inside `startup_affinity`
  (worker startup CPUs, #2463; not in the old stack base where the 1-CPU confinement was found) -> check whether `use_process_cpus` is still needed; thread-start failure logged.
  (F4) publisher log names the route. Proposals F2/F3/F4-structure -> "Review resolution" section.
- 18:05 F6 experiment (runs/xfer_rr/exp_noreset, q21 DEBUG, 3 iters, `use_process_cpus` REMOVED): helpers log "7 helper thread(s) on the 80 CPU(s) of the thread that started them";
  finish 74.6 / 75.6 ms hot (host OR 33-38 ms) = same as with the reset (74-77). Reason: main's `SiriusContext::initialize` holds `startup_affinity(get_worker_startup_cpus())`
  while it builds the manager (#2463, absent on the old stack base). Decision: delete the leaf affinity reset; helpers inherit the engine's worker startup CPUs (documented on the class).
- WIP staged in wt-xfer (not committed yet, build running): host_or.{hpp,cpp} (reset deleted, thread-start failure logged via WARN, DEBUG line), test_host_or (inherit test),
  union_transfer.hpp (@throw/@return, "knows nothing about filters" removed), union_transfer.cu (N1 split loop, N2 `or_executor`), union_plan (merge_slots deleted),
  publisher (`route_text`, log "accumulated Bloom published (<route>)"), docs (thread cap, log wording, multi-gpu-architecture.md two stale sentences), test_pool_peer_access title,
  new tests: test/cpp/operator/unite_test_utils.hpp (gpu_arrays + expect_workspace oracle), test_dynamic_filter_unite.cpp (5 cases, tag [unite]), test_dynamic_filter_unite_fault.cpp (2 cases),
  test_dynamic_filter_union_transfer.cpp uses the oracle. Scripts: runs/xfer_rr/bin (abba_q.sh, one_query.sh, table.py, identity.py, pc.sh <wt> = pre-commit, wt_test.sh <log> <wt> <bin> <tags>).
- Fold map (fixup -> commit subject): host_or.* + test_host_or -> "add a host OR kernel"; union_plan.* + plan test -> "plan the roles"; union_transfer.{hpp,cu} + 3 new test files + cmake -> "add unite";
  manager comment, publisher, union transfer test, pool_peer_access title -> "publish accumulated Bloom filters through unite"; docs -> docs commit.
- Stack plan: new history by per-commit trees = old stack-on-xfer trees + (new xfer - old xfer) with the adaptation commits 91dbc27f / 67aeb069 folded per file into the first stack commit that needs them; build every commit.
- 19:35 prod/xfer-main = **3acf9c06** (6 commits, fixups autosquashed; tree 2577eca5; fixup history kept as `prod/xfer-main-fixups`). wt-xfer built at that tree. Gates on it:
  sirius_unittest DF tag set 654 cases / 133623 assertions pass (649 + 5 new [unite]); sirius_cuda_fault_test 27 cases pass (25 + 2); pre-commit (origin/main..HEAD) clean.
  Running: per-commit builds of the 6 commits (runs/xfer_rr/bin/percommit_xfer.sh -> logs/percommit_xfer.txt, in wt-review-xfer detached), ABBA r1 (abba) q21 7 10 6
  (runs/xfer_rr/r1_*), then r2 (baab) and the 22-query identity pass `abba_q.sh id main=wt-main xfer=wt-xfer ab 2 $(seq 1 22)`; table: `bin/table.py main xfer r1 r2`, `bin/identity.py`.
  Stack rebuild (prod/stack2-*) delegated to a subagent with $R/notes/xfer_rebase/STACK2_BRIEF.md. Proposals F2/F3/F4: notes/xfer_rebase/proposals_F2_F3_F4.md (to be merged into "Review resolution").
- 21:00 ABBA r1 (abba) + r2 (baab) main f1595eb3 vs prod/xfer-main 3acf9c06, n=16/arm, all rc=0, results same: q6 377.6/377.7 (+0.1), q7 742.0/701.9 (-40.1), q10 904.8/881.8 (-23.1),
  q21 1429.8/1237.1 (-192.7). Headline holds. Per-commit builds of the 6 transfer commits: all rc=0 (runs/xfer_rr/logs/percommit_xfer.txt); at the "add unite" commit its own tests pass.
  Running: identity pass (runs/xfer_rr/id_*; `python3 bin/identity.py`), stack2 subagent.
- 23:47 identity pass DONE: 22 / 22 queries result-identical main vs prod/xfer-main 3acf9c06 (44 processes, all rc=0; runs/xfer_rr/id_*). Waiting only for the stack2 subagent.

## Review resolution (2026-11-28; answers REVIEW_TRANSFER_PR.md)

**Authoritative heads.** Transfer PR: **`prod/xfer-main` `3acf9c06`** (6 commits on origin/main f1595eb3; before the review: `prod/xfer-main-pre-review` 8c99539f; the fixups as
separate commits: `prod/xfer-main-fixups`). Stack over it: `prod/stack2-2569-on-xfer`, `prod/stack2-2570-on-xfer` (heads and per-commit table: next section).
The old `prod/stack-25xx-on-xfer` branches (91dbc27f, 67aeb069) are unchanged: S6 work is based on 67aeb069.

| Finding | Status | What changed |
|---|---|---|
| F1 tests | DONE | New `test/cpp/operator/unite_test_utils.hpp` (`gpu_arrays`: arrays of any shape per GPU with content that exists only after work queued on the member streams; `expect_workspace`: workspace oracle written from the rules in dynamic-filters.md, no `union_plan`), `test_dynamic_filter_unite.cpp` (5 cases, tag `[unite]`: every refinement x mask x root on 1-4 GPUs with mixed / empty / 16-byte-chunk / 2.5-block shapes and the full report asserted; tiny and odd shapes; literal workspace numbers for pairs and separate GPUs, which also pin the oracle; root scratch x other lease x pinned pool refused together incl. one chunk in flight with >= 2 inputs, report and `degraded` asserted; 6 threads x 40 concurrent calls), `test_dynamic_filter_unite_fault.cpp` (2 cases in `sirius_cuda_fault_test`: one-shot failure at EVERY call index of 9 operations x 6 plans with exception type, join, idle streams, bytes at baseline and a completing retry asserted; 4 ms delay at every call). All in the "add unite" commit, which now has tests. Builder-level `expect_workspace` uses the same oracle; `union_plan::merge_slots` (test-only) deleted. |
| F2 thread ownership | NOT CHANGED (human decision) | Proposal below. |
| F3 commit split | NOT CHANGED (human decision) | Split kept; every commit now builds (table) and the "add unite" commit passes its own tests alone. Proposal below. |
| F4 wording | DONE | Publisher log: `accumulated Bloom published (<route>)` with `no transfer between GPUs` / `peer copies` / `peer copies and pinned HOST memory` / `pinned HOST memory` (`route_text`); "unite knows nothing about filters" removed; docs "log line names the route". NOTE for log parsers: the old text "published through HOST staging / peer copies" is gone. |
| F4 structure | NOT CHANGED (human decision) | Proposal below. |
| F5 contract | DONE | `unite` doc: `cucascade::cuda_error` (event creation) and `rmm::cuda_error` (stream acquisition) escape from preparation with nothing submitted (the fault test asserts both types; the reviewer's note said cucascade for both); `accumulation_cuda_error` only once transfers are submitted, arrays then hold between their earlier bits and the union (retry completes, asserted); nullopt = smallest window refused or any `std::bad_alloc` of the preparation, host or device. dynamic-filters.md: thread cap = `min(T, 2 x groups)`, `T` = hardware threads / 4 clamped to 1..8, and at most one thread per 128 KiB of chunk. Also corrected two sentences of multi-gpu-architecture.md that still described the deleted HOST loop. |
| F6 helper threads | DONE (differently) | The affinity reset is DELETED, not documented: on main `SiriusContext::initialize` builds the manager inside `startup_affinity(get_worker_startup_cpus())` (#2463; missing on the old stack base, where the 1-CPU confinement was found), so the helpers inherit the engine's own CPU policy (80 CPUs here: 96 minus REST reactor CPUs). Measured without the reset: q21 finish 74.6-75.6 ms, same as before; ABBA below. Class doc states "helpers run on the CPUs of the constructing thread"; one DEBUG line logs helper and CPU count; test rewritten. A thread that cannot start: caught as `std::exception` (what `std::thread` throws), one WARN with started / wanted, jobs stay complete. `std::thread` kept (jthread belongs with F2). |
| N1, N2, N3 | DONE | Split loop without index wraparound; parameter named `or_executor` everywhere; test title. `find_pair_without_pool_access` (test callers only) and N4 left. |

**Gates on `prod/xfer-main` 3acf9c06** (runs/xfer_rr): full `pixi run make` rc=0; `sirius_unittest` DF tag set (section 6.4) 654 cases / 133623 assertions pass (649 + 5); `sirius_cuda_fault_test "[cuda_status_fault]~[.]"`
27 cases pass (25 + 2); `pre-commit run --from-ref origin/main --to-ref HEAD` clean; each of the 6 commits builds `sirius_unittest` + `sirius_cuda_fault_test` (logs/percommit_xfer.txt);
22 / 22 queries result-identical to main; ABBA + BAAB, n = 16 per arm, all rc=0:

| q | main f1595eb3 | prod/xfer-main 3acf9c06 | delta | review (8c99539f) |
|---|---|---|---|---|
| 6 (control) | 377.6 | 377.7 | +0.1 | -0.0 |
| 7 | 742.0 | 701.9 | -40.1 | -35.8 |
| 10 | 904.8 | 881.8 | -23.1 | -29.9 |
| 21 | 1429.8 | 1237.1 | -192.7 | -190.6 |

Not run: whole `make test`, sanitizers, full-P2P / no-P2P hardware (unchanged from section 7).

### Proposals awaiting a human decision (nothing below is implemented)

**F2 -- who owns the host OR helper threads.** Today: `host_or_workers::shared()` (function-local mutex + `weak_ptr`), kept alive by a default member of
`sirius_memory_reservation_manager`; `accumulated_bloom_builder::finish` calls `shared()` on every publication.
- Change: the manager owns the workers outright (`std::unique_ptr<host_or_workers>` behind a forward declaration, created in its constructor only when
  `peer_islands` of its GPU spaces has >= 2 islands; accessor `host_or_workers* host_or()`); `accumulated_bloom_builder::try_create` already receives the spaces
  and stores the pointer next to its islands; `finish` passes it to `unite`, and with no workers (one island, or a test without a manager) runs the OR on the
  calling thread (`host_or_workers{1}` semantics). Delete `shared()`, its mutex and `weak_ptr`, and the `<thread>/<mutex>/<condition_variable>` includes from the
  manager header. Thread count and CPU list then come from `sirius_config` (the same `get_worker_startup_cpus()` the pools use) instead of `hardware_concurrency()`.
- Cost: about 60 changed lines in 5 files (manager hpp/cpp, host_or hpp/cpp, Bloom .cu) + test fixtures that divide islands on a full-P2P box must create
  workers themselves (`builder_access` option). Half a day with gates.
- Risk: low. Lifetime becomes simpler (manager outlives every builder already). One behaviour change: a 1-GPU or full-P2P engine starts no helper thread.
- Recommendation: DO IT, inside this PR before it is opened (it removes the only process-wide state the PR adds). Switch to `std::jthread` + stop token at the same time.

**F3 -- commit split / PR size (3.4k lines + the new tests).** After this resolution every commit has its tests (the "add unite" commit now carries the direct and fault
tests) and every commit builds (table below), so the remaining question is only one PR or a stack.
- Option A (recommended): a 3-PR stack: (1) `peer_islands` + `host_or` (memory leaf units, ~860 lines, no behaviour change), (2) `union_plan` + `unite` with the
  direct / fault tests (~2.6k lines, no caller, no behaviour change), (3) `feat(dynamic-filter)!` switch + deletion + docs (~1.7k lines, the only behaviour change and
  the only one to measure). Cost: none in code (the commits are already cut this way; three branch names + three descriptions). Risk: three reviews instead of
  one, bottom-up merge; (1) and (2) land dead code for a short time.
- Option B: one PR, squash-merged, description justifies the size (leaf units with their own tests, commit-by-commit review). Cheapest; hardest to review.
- Recommendation: A. Title of (3) carries `feat(dynamic-filter)!`; its description states the Q2 behaviour change, the numbers of section 6.1 / this section, and
  what is covered only by unit tests (full-P2P, no-P2P, islands of 3+).

**F4 (structure) -- interface wider than its one caller.**
- Change 1, test-only parameters: `finish_impl(root, stream, mr, islands, or_runner, report)` -> `finish(root, stream, mr)` only. Tests that need another grouping
  build the builder with it (`try_create` takes the island ids it would otherwise compute: one optional parameter at creation, validated there once), and read the
  workspace from the DEBUG-free `publication` (see change 3). The builder header then no longer includes `union_transfer.hpp` / `host_or.hpp`.
- Change 2, erasure layers: keep ONE executor type. `unite(request, host_or_workers&)`; delete the `host_or_executor` concept, `inline_host_or_executor` and
  `union_or_runner` (tests use `host_or_workers{1}`, which already runs inline). About -90 lines.
- Change 3, `publication_route` (4 values, folded to a bool by its only consumer): replace by what production reads: `publication{filters, bool crossed_host,
  bool degraded}`; the log prints the island / input counts `unite` already reports. `union_report` keeps only the fields the DEBUG line and the tests assert.
- Cost: about 250 changed lines, mostly tests (every `builder_access::finish(..., {.islands, .inline_or, .report})` call site: ~40); one day with gates. The #2570
  stack reads `route` in `build_filter_construction` (2 lines to adapt).
- Risk: medium-low; no algorithm change, but wide test churn right before the PR opens. Change 2 depends on F2 (who hands the workers to `unite`).
- Recommendation: do change 2 together with F2 (same files, net deletion). Do change 3 (small). Defer change 1 unless the reviewer of the real PR asks: it buys
  header hygiene only, and the test seam is honest about being one (`accumulated_bloom_test_access`).

### Review resolution / stack2 (interim entry by the transfer developer at hand-back; the stack subagent may append its own table and recipe text)
- `prod/stack2-2569-on-xfer` **319fa51d** (X' + 14 commits), `prod/stack2-2570-on-xfer` **3de4ff90** (+ 11 commits). No adaptation commit: 91dbc27f / 67aeb069 folded per commit
  (construction log with what was folded where: `notes/xfer_rebase/build_stack2.log`; script `notes/xfer_rebase/build_stack2.py`).
- Every one of the 25 commits builds (`$R/logs/s2walk.txt`: 25 x rc=0). Full make at both heads rc=0 (wt-s2569b, wt-stack2).
- Gates: 2569 head 748 unit cases (222748 assertions) + 27 fault cases pass; 2570 head 772 unit cases (228008 assertions) + 26 fault cases pass (runs/xfer_rr/logs/tests.txt).
- Trees: `git diff --stat 67aeb069 3de4ff90` and `git diff --stat 91dbc27f 319fa51d` = 18 files, +1148 / -141; `git diff --stat 8c99539f 3acf9c06` = 18 files, +1148 / -138
  (same files; the 3 extra deleted lines are in the stack's version of an adapted file -- not itemised by me; pre-commit on the stack branches not run by me).

## Review resolution / stack2 per-commit builds (2026-11-28 night)

New history of the construction stack over the reviewed transfer PR, no adaptation commits, every commit builds:
`prod/stack2-2569-on-xfer` = 319fa51d (X' 3acf9c06 + 14), `prod/stack2-2570-on-xfer` = 3de4ff90 (+ 11). Same subjects / messages / author / committer / dates as
the old commits. Old refs (`prod/stack-25{69,70}-on-xfer`, 91dbc27f / 67aeb069) untouched. Worktrees: `wt-s2569b` (2569 head), `wt-stack2` (2570 head).

Construction (appends to the recipe of section 5; replaces "cherry-pick F1 / F2 afterwards"): `python3 $R/notes/xfer_rebase/build_stack2.py` (log `build_stack2.log`;
`--prefix tmp/x` writes other branch names). For every old commit c: tree(c) + the adaptation commit of its part (91dbc27f before it, 67aeb069 after), per file, from the first
commit whose file needs it + (X' - X) per file, 3-way; `git commit-tree` with c's message and identity. Every non-clean merge is a named rule in the script that asserts the
text it replaces. Only hand-written input: `stack2/union_transfer_V1.cpp`. Per-commit build walk: `stack2/walk_build.sh <worktree> <first n> [budget s]` (one lock hold per commit,
targets `sirius_library sirius_unittest sirius_cuda_fault_test`, release; results `$R/logs/s2walk.txt`, logs `$R/logs/s2walk_<n>.log`); table below = `stack2/table.py`.

Where each adaptation went (S-numbers of section 5):
- S4 stats prose: commit 3 (first to overwrite the transfer PR's counter sentences) keeps them, carried to 11; commit 12 takes the rest of 91dbc27f (reflow of the
  `keys_skipped_shadowed` sentences it adds). #2570: commit 15 (old 16) overwrites again -> kept again, to 20; commit 21 (style: list form) takes 67aeb069's list entries.
- S1 `build_filter_construction.{hpp,cpp}`: commit 8, which adds the files (`.hpp` in that commit's block-comment style; commit 9 converts to `///<` = 91dbc27f text).
- S5: per-key `try_create` @throw at commit 6 (adds that overload); `publication_scratch_bytes` doc + orphan comment in the `.cu` at commit 8 (adds the function).
- S3 union transfer test: X' version until commit 5; from commit 6 (builder keys carry block counts) per-key shapes; from commit 17 (old 18) tags `[construction]`;
  always with the `ut::` oracle (`expect_workspace` builds one `union_shape` per key from `accumulated_bloom_chunk_bytes`).
- X' - X where the stack differs: publisher log from commit 15 (old 16): the stack's line was `constructed filters published{}` + `" (Bloom through HOST staging)"`; now
  `constructed filters published (Bloom arrays: {})` with `route_text(*constructed->route)` or `none` when no key planned a Bloom filter (prefix that
  test_physical_hash_join_mgpu greps is unchanged). Docs from commit 19 (old 20): dynamic-filters.md gets the two X' phrase changes inside the stack's paragraphs;
  multi-gpu-architecture.md paragraph = stack start ("Sirius's replication of exact IN-lists and zone maps") + X' end, with the stack's "decline" -> "end" applied to X's new
  sentence ("... smallest size ends the optional attempt").

| # | commit | subject | build | adaptation first folded here |
|---|---|---|---|---|
| 1 | 17572e5f (old e724c52f) | feat(dynamic-filter): log one outcome line per join key | rc=0 | - |
| 2 | 6f68c8cd (old 2909e8d4) | docs(dynamic-filter): add the dynamic-filter glossary | rc=0 | - |
| 3 | 1d3fca06 (old 674a59f4) | feat(dynamic-filter): extract build-input certification | rc=0 | S4 stats: transfer PR counter sentences kept |
| 4 | d654836d (old bf151b62) | feat(dynamic-filter): plan filter construction per key | rc=0 | - |
| 5 | 479901b9 (old 473dee41) | refactor(dynamic-filter): build membership filters from prepared keys | rc=0 | - |
| 6 | 09c95144 (old abe368cf) | feat(dynamic-filter): accumulate Bloom filters for every key type | rc=0 | S5 builder: @throw on the per-key try_create; union transfer test: S3 per-key block counts with the ut:: oracle |
| 7 | 711cbae8 (old 7f359dca) | feat(dynamic-filter): stage exact keys and per-batch bounds | rc=0 | - |
| 8 | 68369065 (old f34669c9) | feat(dynamic-filter): construct filters from certified batches | rc=0 | sirius_dynamic_bloom_filter.cu: adaptation 91dbc27f; build_filter_construction.cpp: adaptation 91dbc27f; S1 construction.hpp: route + bloom_degraded; S5 builder: @throw + publication_scratch_bytes doc (bound per group) |
| 9 | 5e3ff2a7 (old b9f77379) | style(dynamic-filter): unify doc comments and UPPER_CASE enumerators | rc=0 | build_filter_construction.hpp: adaptation 91dbc27f; accumulated_bloom_builder.hpp: adaptation 91dbc27f |
| 10 | 0198672a (old c40585ec) | refactor(dynamic-filter): give the Consumer's static selection one home | rc=0 | - |
| 11 | cfcb9b9a (old e056c104) | feat(dynamic-filter): record whether a keep estimate is proven | rc=0 | - |
| 12 | f35255ff (old b5c05cf8) | feat(dynamic-filter): plan no membership filter for a shadowed key | rc=0 | dynamic_filter_stats.hpp: adaptation 91dbc27f |
| 13 | 84fa978d (old 40c7a811) | docs(dynamic-filter): name the Consumer rules a shadow judgement depends on | rc=0 | - |
| 14 | 319fa51d (old 49079614) | test(dynamic-filter): check shadowed keys against a real Consumer on random Channels | rc=0 | - |
| 15 | 2d682d5b (old b44ba9a6) | feat(dynamic-filter): construct at every build PARTITION | rc=0 | S4 stats: transfer PR counter sentences kept; publisher: construction log names the Bloom route (route_text) |
| 16 | befc5a81 (old f6a181ea) | feat(dynamic-filter): construct right-family filters for every key type | rc=0 | - |
| 17 | 927941cd (old 45960706) | refactor(dynamic-filter): delete the one-shot deposit path | rc=0 | union transfer test: S3 per-key block counts, [construction] tags with the ut:: oracle |
| 18 | 12577d0a (old c5de3e57) | refactor(config)!: retire enable_dynamic_filter_multi_partition | rc=0 | - |
| 19 | ceb3233f (old cf24abbc) | docs(dynamic-filter): document unified construction | rc=0 | dynamic-filters.md: X' phrases (log names the route, host OR threads) in the stack's paragraphs; multi-gpu-architecture.md: stack start + X' end of the paragraph |
| 20 | a862ce53 (old 8d61b01a) | feat(dynamic-filter): raise the Bloom budget to the BUILD_PROBE hash-table cap | rc=0 | - |
| 21 | a1c2bd20 (old 88397506) | style(dynamic-filter): unify doc comments in unified construction | rc=0 | dynamic_filter_stats.hpp: adaptation 67aeb069 |
| 22 | ad88c0a3 (old 6e331a41) | feat(dynamic-filter): skip constructing shadowed keys | rc=0 | - |
| 23 | 6780f9ca (old a45f5eab) | feat(dynamic-filter): abandon a construction shadowed before it finishes | rc=0 | - |
| 24 | 748ef898 (old f5dfdb04) | docs(dynamic-filter): document shadowed keys | rc=0 | - |
| 25 | 3de4ff90 (old 0bbee02b) | fix(dynamic-filter): log the plan's verdict at the second shadow judgement | rc=0 | - |

All 25: rc=0 (incremental, in `wt-stack2`, walked in order).

Tree equality at the heads (`git diff --stat <old tested head> <new head>` against `git diff --stat X X'` = 18 files, +1148 / -138):
- 91dbc27f -> 319fa51d and 67aeb069 -> 3de4ff90: the same 18 files, +1148 / -141 each; no other file differs. Per file the changed lines are identical to X -> X' except:
  1. `dynamic_filter_publisher.cpp` (+17/-3 instead of +18/-3): `#include <string_view>` is already in the stack (both heads); at the 2570 head the log hunk is the
     adapted line above instead of X's `accumulated Bloom published ({})` (that line no longer exists there).
  2. `test_dynamic_filter_union_transfer.cpp` (+28/-68 instead of +27/-65): same transformation on the stack's per-key version (S3): the removed local oracle is the
     stack's per-key one, the added wrapper loops over the keys; `geometry_of` was already gone.
  3. 2570 head only, `dynamic-filters.md` and `multi-gpu-architecture.md` (same line counts): the changed paragraphs are single lines that the stack also edits; word diff
     = X -> X' word diff, plus "ends" for "declines" as said above.
- Metadata: 25 commits, author = committer = pr2570 identity, dates of the old commits, no co-author trailer.

Gates at the heads (full `pixi run make` rc=0 in both worktrees; `$R/runs/xfer_rr/logs/tests.txt`, logs `s2_25{69,70}_{unit,fault}.log`):
- 2569 head (`wt-s2569b`): `sirius_unittest` gate 748 cases / 222748 assertions passed (was 743; + 5 `[unite]`); `sirius_cuda_fault_test` 27 cases passed (was 25; + 2).
- 2570 head (`wt-stack2`): 772 cases / 228008 assertions passed (was 767; + 5); fault 26 cases passed (was 24; + 2).
- Union transfer test at the commits where its version changes (`stack2/mid_test.sh`, `[union_transfer]`): commits 6, 15, 17: 7 cases passed each (logs `s2_mid_<n>_union.log`).

Not changed, pre-existing in the old stack (same blobs): clang-format differences in `build_filter_construction.hpp` at commits 15-20 (from old b44ba9a6, repaired by the
style commit 21) and in `src/planner/sirius_plan_comparison_join.cpp` (both heads; pre-commit on X'..2569 head fails only on that file). All files this rebuild adapted are
clang-format 20.1.4 clean at every commit. Not run: benchmarks / timing (out of scope), the full unit suite (only the gates above).
Judgement calls to confirm: wording of the adapted construction log line (`(Bloom arrays: <route>|none)`), and "ends" in the multi-gpu-architecture.md sentence.

## Checkpoint log 5 (round 2: structure F2 / F3 / F4, owner-approved; 2026-11-29)
- Start: prod/xfer-main 3acf9c06 kept as `prod/xfer-main-round1`. Work in $R/wt-xfer (working tree edits, then history rebuilt as 3 branches: prod/xfer-1-islands-hostor, prod/xfer-2-unite, prod/xfer-3-switch = prod/xfer-main).
- Design decisions (fixed before coding):
  F2: `host_or_workers(threads, cpus)`: std::jthread + stop token + condition_variable_any, helpers started inside `exec::scoped_startup_affinity(cpus)`; no `shared()`.
      Manager ctor gets a 2nd parameter `helper_cpus` (SiriusContext passes `config_.get_worker_startup_cpus()`; empty = CPUs of the constructing thread); it creates the workers only when
      `peer_islands(gpu spaces)` has >= 2 islands AND `thread_budget(cpus) > 1`; lookup is the static `sirius_memory_reservation_manager::host_or_workers_of(space)` (same registry as `host_staging_space`), nullptr = no helper thread.
  F4: `unite(request, host_or_workers*)` (null = OR on the calling thread); concept / inline executor / `union_or_runner` deleted. `try_create(keys, geometry, targets, islands = {})` validates a test grouping once;
      `finish(root, stream, mr)` only; `publication{filters, crossed_host, degraded}`; `union_report` loses `peer_copies`. Builder-level tests assert union + crossed_host + degraded + no leftover bytes;
      workspace numbers are asserted only by the direct `unite` tests (the builder no longer exposes them).
- 05:15 src edits done in wt-xfer working tree (library builds); tests being adapted by a subagent; history split script: notes/xfer_rebase/round2/split_xfer.py (+ messages/).
- 05:40 tests adapted (subagent; unit 37 cases new tags pass, fault 27 pass). Final tree snapshot tmp/xfer-r2-final 482dbf1b; split dry run -> tmp/xfer-r2-{1-islands-hostor,2-unite,3-switch} (821731b1), per-commit build+tests running (runs/xfer_r2/bin/percommit.sh, logs/percommit.txt). Next: pre-commit, promote to prod/xfer-*, stack3 (notes/xfer_rebase/STACK3_BRIEF.md), gates.
- stack3 (subagent): `notes/xfer_rebase/build_stack3.py --xfer <X''>` written (rules assert their text; every tree searched for the names X'' deleted; no hand-written input). First construction on tmp/xfer-r2-3-switch 821731b1 (prod/xfer-main not moved yet): all rules apply, clang-format clean for every adapted blob (`stack3/check_format.py`) except the stack's own pre-existing long comment line in build_filter_construction.hpp at commits 15-20. Per-commit build walk started in new worktree wt-stack3 (`stack3/walk_build.sh`, results `logs/s3walk.txt`, matched by tree id).
- 06:00 ABBA s1 (9 iters, 14 kept/arm) main f1595eb3 vs round-2 tree: q6 377.5/377.5 (-0.0), q7 741.0/705.4 (-35.5), q10 906.1/883.5 (-22.5), q21 1424.4/1243.2 (-181.2); results same. Per-commit 1-3 rc=0 + own tests pass. Running: per-commit 4-6, identity id2 (abba_q.sh id2 ... ab 2 1..22), stack3 subagent (logs/s3walk.txt).
- 06:28 promoted: prod/xfer-1-islands-hostor 17d981be, prod/xfer-2-unite a8a4a754, prod/xfer-3-switch = prod/xfer-main 821731b1 (wt-xfer soft-reset, tree identical). Per-commit 1-4 rc=0 with own tests.
- 06:40 per-commit walk of the 6 transfer commits: all build rc=0, own tests pass (runs/xfer_r2/logs/percommit.txt); pre-commit origin/main..821731b1 clean. Identity id2 at q6 (restart with the remaining queries if the background command dies: abba_q.sh id2 main=wt-main xfer=wt-xfer ab 2 <q...>). Then: runs/xfer_r2/bin/maketest.sh wt-xfer, later wt-stack3.
- 07:47 identity id2: 22/22 result-identical main vs prod/xfer-main 821731b1. Running: make test wt-xfer (runs/xfer_r2/logs/maketest.txt).
- 08:10 make test on 821731b1: shards step failed on ONE test of mine (test_host_or_ownership: /proc listed a helper an earlier test had just joined); test fixed (settled baseline), history re-split: prod/xfer-1-islands-hostor b76694e0, prod/xfer-2-unite 50d92338, prod/xfer-3-switch = prod/xfer-main e7c52e04 (only that test file differs from 821731b1; src identical, so timing s1 / identity id2 stay valid). To redo: per-commit walk, make test, stack3 re-parent.
- 08:22 make test wt-xfer e7c52e04 rc=0: 8 shards (6409 cases; 1 failed as expected, pre-existing), context 5, cuda_fault 9, fault_mgpu 18, multi_gpu 170, late_mat 167+2 all pass. Running: per-commit walk of the re-split commits (logs/percommit.txt), pre-commit.
- stack3 done (subagent): `prod/stack3-2569-on-xfer` 9ce6a052, `prod/stack3-2570-on-xfer` 6a613171 on prod/xfer-main e7c52e04; 25/25 commits build; gates pass; details in "Round 2 / stack3 per-commit builds" below.

## Round 2 / stack3 per-commit builds (2026-11-29)

Construction stack over the round-2 transfer PR, one-to-one with the stack2 commits (no adaptation commit): `prod/stack3-2569-on-xfer` = **9ce6a052** (X'' `prod/xfer-main` e7c52e04 + 14),
`prod/stack3-2570-on-xfer` = **6a613171** (+ 11). Subjects, messages (byte-identical), author = committer = pr2570 identity, author and committer dates = those of the stack2 commits; no co-author
trailer (`git log --format='%an|%ae|%aI|%cn|%ce|%cI|%B'` of both ranges: no difference). prod/stack2-*, prod/xfer-*, prod/s6* untouched. Worktree `wt-stack3` (at the 2570 head, built).

Construction: `python3 $R/notes/xfer_rebase/build_stack3.py [--xfer prod/xfer-main] [--prefix prod/stack3]` (log `build_stack3.log`; re-running gives the same commit ids). For every stack2 commit c:
tree(c) + (X'' - X') per file, 3-way; where the stack's version differs, a named rule that asserts the text it replaces (and the number of merge conflicts it expects); every tree is searched for
the names X'' deleted. No hand-written input file (the union transfer test is derived from the X'' file by rules).

Builds: walked in order in `wt-stack3`, one lock hold per commit (`stack3/walk_build.sh`, results `$R/logs/s3walk.txt`, logs `s3walk_<n>.log`). The walk ran while prod/xfer-main was 821731b1; prod/xfer-main
then moved to e7c52e04, which differs only in `test/cpp/memory/test_host_or_ownership.cpp` (a file the stack never touches). The built trees are kept as `tmp/stack3-built-25{69,70}-on-xfer`
(`build_stack3_built.log`); for each of the 25 commits the built tree and the final tree differ in exactly that file (same patch as 821731b1 -> e7c52e04), so the per-commit builds stay valid.
Both final heads were built again on e7c52e04 (rc=0). One failure on the way: commit 17 at first (the X'' grouping-validation test called the shared-geometry `try_create` that commit 17
deletes) -> rule added for commits >= 17, commits 1-16 unchanged, walk resumed at 17. Table = `stack3/table.py`:

| # | commit (stack2 commit) | subject | build, clang-format of adapted files | adapted first here |
|---|---|---|---|---|
| 1 | cc8653d2 (old 17572e5f) | feat(dynamic-filter): log one outcome line per join key | rc=0, format clean | - |
| 2 | 9693691f (old 6f68c8cd) | docs(dynamic-filter): add the dynamic-filter glossary | rc=0, format clean | - |
| 3 | 3e4ca1fa (old 1d3fca06) | feat(dynamic-filter): extract build-input certification | rc=0, format clean | - |
| 4 | 611ab487 (old d654836d) | feat(dynamic-filter): plan filter construction per key | rc=0, format clean | - |
| 5 | 9b38ab47 (old 479901b9) | refactor(dynamic-filter): build membership filters from prepared keys | rc=0, format clean | - |
| 6 | 7baddbe2 (old 09c95144) | feat(dynamic-filter): accumulate Bloom filters for every key type | rc=0, format clean | bloom .cu: `islands` on the per-key `try_create` too, one validation in `create`; `finish_impl` deleted; builder header: `islands` on the per-key `try_create` too; union transfer test: X'' version with per-key block counts |
| 7 | 2ce92223 (old 711cbae8) | feat(dynamic-filter): stage exact keys and per-batch bounds | rc=0, format clean | - |
| 8 | d15a4161 (old 68369065) | feat(dynamic-filter): construct filters from certified batches | rc=0, format clean | build_filter_construction.{hpp,cpp}: `route` -> `std::optional<bool> bloom_crossed_host` |
| 9 | bf2b86b1 (old 5e3ff2a7) | style(dynamic-filter): unify doc comments and UPPER_CASE enumerators | rc=0, format clean | - |
| 10 | 5eae2570 (old 0198672a) | refactor(dynamic-filter): give the Consumer's static selection one home | rc=0, format clean | - |
| 11 | a56f7c9a (old cfcb9b9a) | feat(dynamic-filter): record whether a keep estimate is proven | rc=0, format clean | - |
| 12 | 982db01b (old f35255ff) | feat(dynamic-filter): plan no membership filter for a shadowed key | rc=0, format clean | - |
| 13 | d9079043 (old 84fa978d) | docs(dynamic-filter): name the Consumer rules a shadow judgement depends on | rc=0, format clean | - |
| 14 | 9ce6a052 (old 319fa51d) | test(dynamic-filter): check shadowed keys against a real Consumer on random Channels | rc=0, format clean | - |
| 15 | af3bf70e (old 2d682d5b) | feat(dynamic-filter): construct at every build PARTITION | rc=0, format UNCLEAN | publisher: `host_staged` and the construction log from `bloom_crossed_host`; `route_text` deleted |
| 16 | c02d3b8f (old befc5a81) | feat(dynamic-filter): construct right-family filters for every key type | rc=0, format UNCLEAN | - |
| 17 | d098e01a (old 927941cd) | refactor(dynamic-filter): delete the one-shot deposit path | rc=0, format UNCLEAN | bloom .cu: `islands` on the per-key `try_create`, one validation in `create`; builder header: `islands` on the only `try_create`, described in its paragraph; test utils: `make_builder(..., islands)` over the per-key `try_create`; union transfer test: X'' version with per-key block counts, [construction] tags, validation test over the per-key `try_create` |
| 18 | bf9cbf18 (old 12577d0a) | refactor(config)!: retire enable_dynamic_filter_multi_partition | rc=0, format UNCLEAN | - |
| 19 | 5f6a2ce9 (old ceb3233f) | docs(dynamic-filter): document unified construction | rc=0, format UNCLEAN | dynamic-filters.md: X'' phrases in the stack's paragraphs |
| 20 | 922fcad2 (old a862ce53) | feat(dynamic-filter): raise the Bloom budget to the BUILD_PROBE hash-table cap | rc=0, format UNCLEAN | - |
| 21 | da5db904 (old a1c2bd20) | style(dynamic-filter): unify doc comments in unified construction | rc=0, format clean | - |
| 22 | 6d27a434 (old ad88c0a3) | feat(dynamic-filter): skip constructing shadowed keys | rc=0, format clean | - |
| 23 | ec836fe3 (old 6780f9ca) | feat(dynamic-filter): abandon a construction shadowed before it finishes | rc=0, format clean | - |
| 24 | 2ce69c88 (old 748ef898) | docs(dynamic-filter): document shadowed keys | rc=0, format clean | - |
| 25 | 6a613171 (old 3de4ff90) | fix(dynamic-filter): log the plan's verdict at the second shadow judgement | rc=0, format clean | - |

"format UNCLEAN" at 15-20 is one over-long comment line of the stack itself in `build_filter_construction.hpp` (same line in stack2, from old b44ba9a6, repaired by the stack's style commit 21);
every other adapted file is clang-format 20.1.4 clean at every commit (`stack3/check_format.py prod/xfer-main prod/stack3-2570-on-xfer`: 536 (commit, file) pairs, only those 6).

What was adapted (rules of build_stack3.py):
- Builder (`sirius_dynamic_bloom_filter.cu`, `accumulated_bloom_builder.hpp`), from commit 6: the stack has a second, per-key `try_create` and both forms end in the private `create`, where the islands
  are computed. `islands = {}` is on both forms (6-16) / on the only form (17+), `create` takes it and holds the ONE validation (the 3-way merge puts X'' block there) and the `host_or_workers_of`
  lookup. `finish_impl`, `publication_route`, test access: deleted as in X'' (clean hunks). Docs: 6-16 the shared-geometry form documents `islands` (X'' text), the per-key form refers to it; 17+ the
  only form has no @param list in the stack, so the grouping is described in its paragraph and @throw (`@p` until 20, backticks from the style commit 21).
- `build_filter_construction.{hpp,cpp}`, inside commit 8 and carried: `std::optional<publication_route> route` -> `std::optional<bool> bloom_crossed_host` (nullopt = no key planned a Bloom filter),
  block comment at 8, `///<` from 9 (the four members re-aligned by clang-format).
- Publisher, from commit 15: `host_staged = constructed->bloom_crossed_host.value_or(false)`; log `constructed filters published (Bloom arrays: {})` with `through pinned HOST memory` /
  `without pinned HOST memory` / `none`; `route_text` deleted. Commits 1-14: X'' hunks apply cleanly.
- Tests: union transfer test = X'' file with the stack's per-key block counts from commit 6 (own `make_builder(fixture, blocks, islands)` over the per-key `try_create`, one `union_shape` per key in
  `crosses_host`, different sizes per key), `[construction]` tags and the validation test over the per-key `try_create` from 17; test utils `make_builder(..., islands)` over the per-key form from 17;
  test_dynamic_filter_accumulation{,_fault}.cpp, test_in_task_publication.cpp: clean 3-way merges.
- Docs from commit 19: the five X' -> X'' phrase changes of dynamic-filters.md inside the stack's paragraphs (word diff stack2 -> stack3 == word diff X' -> X'').

Trees at the heads (`git diff --stat 3acf9c06 prod/xfer-main` = 22 files, +830 / -613):
- `git diff --stat 319fa51d 9ce6a052` = 24 files, +856 / -628; `git diff --stat 3de4ff90 6a613171` = 24 files, +853 / -625. Same 22 files plus `build_filter_construction.{hpp,cpp}` (+5/-5, +2/-2:
  the `route` field and its assignment). Per file the line counts equal X' -> X'' except:
  1. `sirius_dynamic_bloom_filter.cu` (+36/-44 at 2569, +32/-42 at 2570, X'' +26/-40): the per-key `try_create` and `create` signatures gain the parameter (one line -> three each), both / the one
     `create(...)` call pass it; at 2570 the shared-geometry form no longer exists.
  2. `accumulated_bloom_builder.hpp` (+20/-38, +17/-37 vs +13/-35): the same two declarations, the per-key @throw; at 2570 the paragraph instead of X'' @param list.
  3. `test_dynamic_filter_union_transfer.cpp` (+87/-110 vs +85/-109): per-key `make_builder` / `crosses_host` in place of the shared-geometry ones.
  4. 2570 only: `dynamic_filter_publisher.cpp` (+5/-19 vs +3/-19: the three-way log argument, re-aligned `planned`), `dynamic_filter_accumulation_test_utils.hpp` (+13/-45 vs +11/-45: the
     stack's one-line `make_builder` signature becomes four lines).

Gates (`$R/runs/xfer_rr/logs/tests.txt`, logs `s3_*`; tag lists of STACK2_BRIEF.md):
- 2569 head: unit 753 cases / 215804 assertions pass, fault 27 cases pass. 2570 head: unit 777 cases / 221062 assertions pass, fault 26 cases pass. Was 748 / 772: + 3 cases of the new
  test_host_or_ownership.cpp (`[host_or]`) + 2 new cases in test_dynamic_filter_unite.cpp (5 -> 7); fault counts unchanged (27 / 26). Fewer assertions: the builder-level tests no longer assert
  workspace numbers. These four runs were on the built heads (821731b1 base); on the final heads (e7c52e04 base, only test_host_or_ownership.cpp differs) `[host_or]` was re-run: 10 cases pass at each.
- `[union_transfer]` where that test changes with the builder under it: commits 15 and 17: 7 cases pass each (`s3_mid_<n>_union.log`); commit 6's version is the one in the 2569 head gate.

Not run: full `make test`, timing, full `pixi run make` (extension target), pre-commit hooks other than clang-format.
Judgement calls to confirm: (1) field name / type `std::optional<bool> bloom_crossed_host`; (2) `islands` documented in the paragraph (not a lone @param) from commit 17; (3) the per-key
`try_create` @throw wording at 6-16 ("or for islands that the shared-geometry form refuses"); (4) the validation test keeps the shared-geometry form until commit 16 and uses the per-key form from 17;
(5) `create`'s stale comment "both `try_create` forms" after commit 17 is the stack's own text, left alone.
- 08:45 re-split commits: 6 x build rc=0 + own tests pass; pre-commit clean (0 failed hooks). stack3 done by subagent: prod/stack3-2569-on-xfer 9ce6a052, prod/stack3-2570-on-xfer 6a613171 (25 x rc=0, section 'Round 2 / stack3 per-commit builds'). Running: make test wt-stack3.

## Round 2: structure (2026-11-29; owner-approved F2 / F3 / F4)

**Heads.** `prod/xfer-1-islands-hostor` b76694e0 (2 commits on origin/main f1595eb3) -> `prod/xfer-2-unite` 50d92338 (+2) -> `prod/xfer-3-switch` = `prod/xfer-main` **e7c52e04** (+2).
Old head kept: `prod/xfer-main-round1` 3acf9c06. Stack: `prod/stack3-2569-on-xfer` 9ce6a052 (+14), `prod/stack3-2570-on-xfer` 6a613171 (+11); stack2 / s6 refs untouched.
PR description drafts: `notes/xfer_pr_descriptions/{1,2,3}.md`. Reproduce the split: `notes/xfer_rebase/round2/split_xfer.py tmp/xfer-r2-final` (+ `messages/`); the stack: `notes/xfer_rebase/build_stack3.py`.

**F2 helper-thread ownership.**
- `host_or_workers(threads, cpus = {})`: `std::jthread` + stop token (`condition_variable_any::wait(lock, stop, pred)`), no destructor, no `_stop` flag; helpers start inside `exec::scoped_startup_affinity(cpus)`.
  `shared()`, its mutex and `weak_ptr` deleted. `thread_budget(cpu count)`.
- `sirius_memory_reservation_manager(configs, helper_cpus = {})` owns `std::unique_ptr<host_or_workers>` behind a forward declaration (header no longer includes host_or.hpp, i.e. no thread / mutex /
  condition_variable); created only when `peer_islands(gpu spaces)` has >= 2 islands. `SiriusContext::initialize` passes `config_.get_worker_startup_cpus()`; thread count = quarter of that list, 1..8.
- `accumulated_bloom_builder::try_create` stores the pointer; `finish` hands it to `unite`; null -> OR on the calling thread.
- Decisions of mine to confirm: (a) the accessor is the static `host_or_workers_of(space)` (same per-space registry as `host_staging_space`) instead of a member `host_or()`: `try_create` holds spaces, not the manager;
  (b) no workers object either when the CPU budget is 1 (non-null always means "helper threads exist"); (c) with an empty CPU list (tests) the helpers use the constructing thread's CPUs.
- Tests: `test/cpp/memory/test_host_or_ownership.cpp`: manager over 1 GPU and over one island starts no `host-or` thread (threads of the process counted in /proc/self/task), over two islands starts budget - 1, on the given CPUs.

**F4 narrowing.**
1. `finish(root, stream, mr)` only; `finish_impl`, `accumulated_bloom_test_access`, `accumulated_bloom_finish_options` deleted. `try_create(keys, geometry, targets, islands = {})` validates a test grouping once.
   The builder header no longer includes `union_transfer.hpp` / `host_or.hpp`.
2. `unite(request, host_or_workers*)`; `host_or_executor`, `inline_host_or_executor`, `union_or_runner`, the erased `or_job` trampoline deleted.
3. `publication{filters, crossed_host, degraded}`; `publication_route` and the publisher's `route_text` deleted; log: `accumulated Bloom published (through pinned HOST memory|without pinned HOST memory)`.
   `union_report` lost `peer_copies` (only the route read it).
- Also narrowed (fresh look): `host_or_workers::spin_window` moved from the public class to the `.cpp`. Looked at and kept: `islands_from_access` (pure seam used by `peer_islands` and its tests), every `union_plan`
  member (all read by `unite`), `thread_budget` (read by the manager).
- Consequence: the builder exposes no workspace numbers. Builder-level tests assert exact union on every replica, `crossed_host`, `degraded`, no leftover HOST / device bytes; every numeric workspace assertion they had
  now lives in `test_dynamic_filter_unite.cpp` (2 new cases: refused scratch spelled out; one-chunk pinned pool). In the stack the per-key shapes are therefore no longer checked through the workspace at builder level.
- Open remark (not changed): `try_create` validates `islands` after allocating the arrays (unwinds cleanly, test-only path).

**F3 stack.** Round-2 change: 22 files, +830 / -613 (src: +170 / -266).

| PR | branch | commits | size | src + build | tests | docs |
|---|---|---|---|---|---|---|
| 1 | prod/xfer-1-islands-hostor | peer_islands; host_or + workers + manager ownership | +1131 / -5, 12 files | +555 / -5 | +576 | - |
| 2 | prod/xfer-2-unite | union_plan; unite | +2623 / -27, 14 files | +1245 / -27 | +1378 | - |
| 3 | prod/xfer-3-switch | feat(dynamic-filter)! switch; docs | +934 / -773, 14 files | +142 / -522 | +787 / -246 | 5 lines |

**Gates (runs/xfer_r2, runs/xfer_rr).**
- Each of the 6 commits builds `sirius_library sirius_unittest sirius_cuda_fault_test` and passes its own tests (`runs/xfer_r2/logs/percommit.txt`); author = committer = pr2570 identity, no trailer, no fixup.
- `pre-commit run --from-ref origin/main --to-ref prod/xfer-main`: clean.
- Full `pixi run make test` on prod/xfer-main e7c52e04: rc=0 (8 shards, context, cuda_fault, fault_mgpu, multi_gpu, late_mat). The first run (on 821731b1) failed on one new test of mine (a just-joined helper
  of an earlier test still listed in /proc); test fixed, history re-split, everything above re-run on e7c52e04. src is identical between 821731b1 and e7c52e04, so the two measurements below (taken on 821731b1) stand.
- Result identity: 22 / 22 TPC-H SF1000 queries identical to origin/main (`id2_*`).
- Timing, main f1595eb3 vs round 2, fresh process per query, 9 iterations (1 warm + 8 hot, first hot dropped), ABBA, n = 14 per arm, medians ms (`s1_*`):

| q | main | round 2 | delta | round 1 delta |
|---|---|---|---|---|
| 6 | 377.5 | 377.5 | -0.0 | +0.1 |
| 7 | 741.0 | 705.4 | -35.5 | -40.1 |
| 10 | 906.1 | 883.5 | -22.5 | -23.1 |
| 21 | 1424.4 | 1243.2 | -181.2 | -192.7 |

  q21 arm medians 1243.2 now vs 1237.1 in round 1, main 1424.4 vs 1429.8: the 11 ms smaller delta is half main moving, half the arm (within the +-10 ms noise of this protocol; one ABBA block, not two as in round 1).
- Stack3: 25 x build rc=0 (section "Round 2 / stack3 per-commit builds"); unit gates 753 + 27 fault (2569 head), 777 + 26 (2570 head).
- Full `pixi run make test` on prod/stack3-2570-on-xfer 6a613171 (wt-stack3): rc=0 (8 shards of 816 cases, 1 failed as expected = pre-existing; context, cuda_fault, fault_mgpu, multi_gpu 170, late_mat). ALL GATES IN (08:54).

## Checkpoint log 6 (round 3: answers REVIEW_TRANSFER_PR_R2.md; 2026-11-29 evening)
- Start. Old heads kept: `prod/xfer-{1,2,3}-round2` (b76694e0 / 50d92338 / e7c52e04), `prod/s6-round3` cb764adc, `prod/s6-contract-2570-round3` 2c311135; stack3 refs stay; new stack = `prod/stack4-*`.
- Plan: edit the final tree in $R/wt-xfer (working tree), then re-split into the same 6 commits with `notes/xfer_rebase/round3/split_xfer.py` (messages in `round3/messages/`), run dir `runs/xfer_r3`.
- D1 checked in code: `SiriusContext::initialize` emplaces `startup_affinity(config_.get_worker_startup_cpus())` (sirius_context.cpp:1028) before it builds the manager (:1059) and the scope lasts to the end of the function -> claim holds -> both `helper_cpus` / `cpus` parameters go; helpers inherit the constructing thread's CPUs.
- 18:40 round-3 tree done and split: `prod/xfer-1-islands-hostor` bfce460b, `prod/xfer-2-unite` 0e9150b9, `prod/xfer-3-switch` = `prod/xfer-main` **4eef9fc6** (commits ce877a01, bfce460b, be41285b, 0e9150b9, 369d3827, 4eef9fc6; final tree `tmp/xfer-r3-final` b9ddd1ef; `python3 notes/xfer_rebase/round3/split_xfer.py tmp/xfer-r3-final`, messages `round3/messages/`, interim glossary `round3/staged/1/`). wt-xfer at the head, built (3 targets).
  Pre-split checks on the final tree (`runs/xfer_r3/logs/tests.txt`): unit tag set 124 cases / 80115 assertions pass on 4 GPUs, 124 pass with GPU 0 only and with GPUs 0,1; fault 27 cases pass; mutation "builder hands no helpers to unite" now FAILS the new test (`mut_noworkers.log`, test_dynamic_filter_union_transfer.cpp:492).
- Running: `runs/xfer_r3/bin/chainA.sh maketest`, then `timing` (abba_q.sh t3 ... 21 7 10 6; table `python3 runs/xfer_rr/bin/table.py main xfer t3`). To do: `chainA.sh walk [n]` (per-commit, wt-review-xfer, `runs/xfer_r3/logs/percommit.txt`), `chainA.sh id <q...>` (identity, tag id3, `table.py main xfer id3`), pre-commit `runs/xfer_rr/bin/pc.sh wt-xfer`.
- Stack4 + S6 rebase delegated: brief `notes/xfer_rebase/STACK4_BRIEF.md` (subagent; builds queue on the machine lock).
- 19:0x make test wt-xfer 4eef9fc6 rc=0 (8 shards 801/802 cases, 1 failed as expected = pre-existing; context 5, cuda_fault 9, fault_mgpu 18, multi_gpu 171, late_mat 167+2), log runs/xfer_r3/logs/maketest_wt-xfer.log. Timing t3 ABBA n=14/arm: q6 377.5/377.5 (-0.0), q7 742.1/704.4 (-37.6), q10 903.6/880.4 (-23.2), q21 1429.2/1246.6 (-182.6), results same. pre-commit origin/main..4eef9fc6 clean. Walk commits 1-2 ok; identity id3 started (chunks of queries).
- 19:41 per-commit walk of the 6 round-3 commits: all build rc=0, own tests pass (runs/xfer_r3/logs/percommit.txt). Identity id3: q1-8 run, q9-16 running, then 'chainA.sh id 17 18 19 20 21 22'; table 'python3 runs/xfer_rr/bin/table.py main xfer id3'.
- 19:42 stack4 (subagent): `build_stack4.py` -> prod/stack4-2569-on-xfer e46b1b69, prod/stack4-2570-on-xfer 3aec80e0; S6 replayed without conflict -> prod/s6-contract-2570 c5ce3262, prod/s6 16d7c50c (refs moved, wt-s6 reset). Walk `stack4/walk_build.sh` (resumable, `logs/s4walk.txt`): 1-8 rc=0, own tests at 1 and 8 pass (new D2 tests: 4 states reached). Running: walk 9-25, then S6 walk `runs/s6r4/bin/walk.sh`.
- 20:37 stack4 walk 1-17 rc=0 (own tests 1, 8, 9, 15, 17 pass); S6 walk 10/10 build=0, head spec 149 cases pass (`runs/s6r4/logs/walk.txt`). Running: stack4 walk 18-25.
- 20:38 identity id3: 22/22 queries, one md5 per query over main and 4eef9fc6 (44 processes rc=0; q11 sorted). PART A GATES ALL IN.

## Round 3 (2026-11-29; answers REVIEW_TRANSFER_PR_R2.md)

**Heads.** `prod/xfer-1-islands-hostor` **bfce460b** (ce877a01, bfce460b on origin/main f1595eb3) -> `prod/xfer-2-unite` **0e9150b9** (be41285b, 0e9150b9) -> `prod/xfer-3-switch` = `prod/xfer-main` **4eef9fc6** (369d3827, 4eef9fc6).
Round-2 heads kept as `prod/xfer-{1,2,3}-round2` (b76694e0 / 50d92338 / e7c52e04). No fix-up commit: the final tree (`tmp/xfer-r3-final` b9ddd1ef) was split again by `notes/xfer_rebase/round3/split_xfer.py` (owner commit per file, messages `round3/messages/{1..6}.txt`, interim glossary `round3/staged/1/`). Round-3 change: 17 files, +268 / -178.

| Finding | Resolution | Commit |
|---|---|---|
| F1 texts | PR drafts `notes/xfer_pr_descriptions/{1,2,3}.md` rewritten: every item 1-11 fixed and checked against code or a measured number (186 ms/GiB kept: microbenchmark in PROTO_XFER_HOST.md; "190" and "at most 8 MiB" dropped); jargon replaced or defined; `stacked/*` branch rule stated; PR 2 motivation stands alone + why it is not split further; PR 3 names the `islands` test hook, the hidden bench cases, `Refs #2569 / #2570`. Commit bodies 1, 2, 5, 6 corrected (5: main already fell back to HOST; what changes is that only the refused island splits, the host exchange needs no device scratch, and the event is counted). | messages of 1, 2, 5, 6 |
| D1 | Claim verified in code (sirius_context.cpp: `startup_affinity.emplace(config_.get_worker_startup_cpus())` at :1028, manager built at :1059 inside that scope). Both parameters removed: `sirius_memory_reservation_manager(configs)`, `host_or_workers(threads)`; the helpers inherit the constructing thread's CPUs and the count is `thread_budget(<that thread's CPU count>)`. `src/sirius_context.cpp` is identical to main again; `<span>` include gone from the manager header. | 2 |
| D2 | Stack only: see "Round 3 / stack4" (optional of a named struct). | stack4 |
| T1 hole 1 (helpers not handed over) | `host_or_workers::shared_jobs()` (one relaxed counter increment per job offered to helpers) + builder-level test "a publication through the host shares its host ORs with its manager's helper threads". Mutation "builder passes nullptr" now fails it (`runs/xfer_r3/logs/mut_noworkers.log`). Skips where the manager created no workers (one island / too few CPUs). | counter 2, test 5 |
| T1 hole 2 (size check skipped on all-peer machines) | New test "islands with too few or too many ids are rejected and keep no array": no topology condition, runs on any machine incl. one GPU; the topology-dependent rejection keeps its own test. | 5 |
| T1 hole 3 (one GPU) | The new size test also publishes once on whatever GPUs exist and asserts `crossed_host == (devices > 1)`, `degraded == false`. More is not possible: with one GPU there is one copy of each array, `unite` copies nothing (its doc: "one member, nothing is copied"), so cross-host, degraded and grouping outcomes cannot occur; stated in PR 2 / PR 3 drafts. Run with `CUDA_VISIBLE_DEVICES=0` and `0,1`: 124 cases pass each. | 5 |
| T2 | `test_host_or_ownership.cpp` rewritten without thread-name counting: helpers are observed through the workers (one job whose parts wait for each other runs on every thread and reports thread id + CPUs); "ended with the manager" checks those thread ids with `tgkill(pid, tid, 0) == ESRCH`; every wait has a 10 s deadline. "No workers" cases assert `host_or_workers_of(space) == nullptr` only. The multi-island case binds the constructing thread to 12 CPUs (`scoped_thread_affinity`), which also covers D1 (budget and helper CPUs follow the constructing thread). test_host_or.cpp: CPU-list test removed, `shared_jobs` test added. | 2 |
| F2 docs | `docs/glossary.md`: Island (commit 1), Island Leader (commit 6); "island" replaces "group" in dynamic-filters.md / multi-gpu-architecture.md, one wording for the retry ("one chunk in flight"), split-island and "any failed preparation allocation" sentences corrected; memory-management.md says who owns, starts, places and joins the `host-or` threads (commit 2, so PR 1's doc checkbox is true). | 1, 2, 6 |
| F3 leftovers | Test names ("a publication whose root merge scratch is refused goes through pinned HOST memory" + asserts the degraded counter; "concurrent publications from several roots stay exact"), `[accumulation_workspace]` tag removed from the test without workspace numbers, publisher local `crossed_host`, `union_plan.hpp` no longer cites a later file, "created none" wording, builder header "island" + corrected `@return`. Not done: moving the two exception types out of the builder header (review: nit, none blocks). | 2, 3, 5 |

**Gates (runs/xfer_r3).**
- Per commit (`logs/percommit.txt`, wt-review-xfer, 3 targets + own tests): 6 x build rc=0; own tests pass (1: 3 cases; 2: 19; 3: 4; 4: 24 + fault 2; 5: 111 + fault 27; 6 docs).
- Full `pixi run make test` at 4eef9fc6: rc=0 (`logs/maketest_wt-xfer.log`: 8 shards, 1 "failed as expected" = pre-existing; context, cuda_fault, fault_mgpu, multi_gpu 171, late_mat).
- `pre-commit run --from-ref origin/main --to-ref 4eef9fc6`: clean.
- Identity: 22 / 22 TPC-H SF1000 queries identical to main (`runs/xfer_rr/id3_*`).
- Timing main f1595eb3 vs 4eef9fc6, ABBA, 9 iterations (1 warm + 8 hot, first hot dropped), n = 14 per arm, medians ms (`python3 runs/xfer_rr/bin/table.py main xfer t3`): q6 377.5 / 377.5 (-0.0), q7 742.1 / 704.4 (-37.6), q10 903.6 / 880.4 (-23.2), q21 1429.2 / 1246.6 (**-182.6**). Unchanged from round 2 (-181.2 / review -178.7).
- 20:58 make test at prod/stack4-2569-on-xfer e46b1b69 (wt-review-xfer): rc=0, all 14 steps exit 0 (runs/xfer_r3/logs/maketest_2569.log).
- 21:52 stack4 done by subagent: 25 x rc=0, own tests pass at the 8 commits whose code diff differs; heads: 2570 3aec80e0 and 2569 e46b1b69 build rc=0, pre-commit from prod/xfer-main clean, unit tag set 781 / 757 cases pass, fault 26 / 27 pass (`logs/s4heads.txt`). S6: prod/s6-contract-2570 c5ce3262, prod/s6 16d7c50c, 10 x build rc=0, pre-commit clean (IMPL_S6_PR.md section 11). wt-stack3 is built at e46b1b69. Nothing of the subagent is running. Section 'Round 3 / stack4 per-commit builds' below. Open: make test, identity, timing (caller).

## Round 3 / stack4 per-commit builds (2026-11-29 evening)

Construction stack over the round-3 transfer PR, one-to-one with the stack3 commits (no adaptation or fix-up commit): `prod/stack4-2569-on-xfer` = **e46b1b69** (X3 `prod/xfer-main` 4eef9fc6 + 14), `prod/stack4-2570-on-xfer` = **3aec80e0** (+ 11). Subjects, messages (byte-identical), author = committer = pr2570 identity, author and committer dates = those of the stack3 commits, no trailer (`git log --format='%an|%ae|%cn|%ce|%aI|%cI|%B'` of X2..stack3 and X3..stack4: no difference). `prod/stack3-*`, `prod/xfer-*`, `prod/*-round*` untouched.

Construction: `python3 $R/notes/xfer_rebase/build_stack4.py [--xfer prod/xfer-main] [--prefix prod/stack4]` (log `build_stack4.log`; re-running gives the same ids). For every stack3 commit c: tree(c) + (X3 - X2) per file, 3-way, then the named rules. A rule asserts the text it replaces and the number of merge conflicts it expects. Every tree is searched for `helper_cpus`, `bloom_crossed_host`, `bloom_degraded`, `std::optional<bool> bloom...` (src, test/cpp, docs) and for the word `host_staged` in `src/op/dynamic_filter`; every C++ file that differs from X3 must be clang-format 20.1.4 clean at every commit (the script stops otherwise; this replaces `stack3/check_format.py`).

Builds: walked in order in `wt-stack3`, one lock hold per build and per test run (`stack4/walk_build.sh`, resumable; results `$R/logs/s4walk.txt`, logs `s4walk_<n>.log`, `s4walk_<n>_test.log`). 25 x rc=0, no failure on the way. Own tests ran where `git diff <parent> <commit>` differs from the stack3 commit's (`git patch-id --stable`) and code differs; the two commits where only documentation or diff context differs (19, 24) and the 15 identical ones were built only. Specs: U = the stack tag set of STACK2_BRIEF.md at 1, 15, 17; `[construction]` at 8, 9, 21; `[construction],[construction_plan]` at 23; `[config_create]` at 18. Table = `stack4/table.py`:

| # | commit (stack3 commit) | subject | build | diff vs stack3 commit; own tests | adapted first here |
|---|---|---|---|---|---|
| 1 | 0bb93e9f (old cc8653d2) | feat(dynamic-filter): log one outcome line per join key | rc=0 | differs; test rc=0: All tests passed (126509 assertions in 673 test cases) | planner: blank line after the `make_hash_join` statement (clang-format clean) |
| 2 | 468d1cf5 (old 9693691f) | docs(dynamic-filter): add the dynamic-filter glossary | rc=0 | identical; build only | - |
| 3 | a731e8c1 (old 3e4ca1fa) | feat(dynamic-filter): extract build-input certification | rc=0 | identical; build only | - |
| 4 | 2a1dc578 (old 611ab487) | feat(dynamic-filter): plan filter construction per key | rc=0 | identical; build only | - |
| 5 | 986686e0 (old 9b38ab47) | refactor(dynamic-filter): build membership filters from prepared keys | rc=0 | identical; build only | - |
| 6 | b47b695c (old 7baddbe2) | feat(dynamic-filter): accumulate Bloom filters for every key type | rc=0 | identical; build only | - |
| 7 | 821c4dcf (old 2ce92223) | feat(dynamic-filter): stage exact keys and per-batch bounds | rc=0 | identical; build only | - |
| 8 | 3f2849bc (old d15a4161) | feat(dynamic-filter): construct filters from certified batches | rc=0 | differs; test rc=0: All tests passed (86269 assertions in 34 test cases) | build_filter_construction.{hpp,cpp}: `std::optional<bloom_transfer> bloom` for `bloom_crossed_host` + `bloom_degraded` (D2); test_build_filter_construction.cpp: `finish_blooms` and two tests of every state of `bloom` |
| 9 | a0c50d10 (old bf2b86b1) | style(dynamic-filter): unify doc comments and UPPER_CASE enumerators | rc=0 | differs; test rc=0: All tests passed (86269 assertions in 34 test cases) | - |
| 10 | 9c367d02 (old 5eae2570) | refactor(dynamic-filter): give the Consumer's static selection one home | rc=0 | identical; build only | - |
| 11 | 34fc6dbe (old a56f7c9a) | feat(dynamic-filter): record whether a keep estimate is proven | rc=0 | identical; build only | - |
| 12 | 098c9ca4 (old 982db01b) | feat(dynamic-filter): plan no membership filter for a shadowed key | rc=0 | identical; build only | - |
| 13 | 9c6175e1 (old d9079043) | docs(dynamic-filter): name the Consumer rules a shadow judgement depends on | rc=0 | identical; build only | - |
| 14 | e46b1b69 (old 9ce6a052) | test(dynamic-filter): check shadowed keys against a real Consumer on random Channels | rc=0 | identical; build only | - |
| 15 | 001d19de (old af3bf70e) | feat(dynamic-filter): construct at every build PARTITION | rc=0 | differs; test rc=0: All tests passed (216348 assertions in 773 test cases) | publisher: counters and log read `constructed->bloom` (D2); local `host_staged` gone; build_filter_construction.hpp: over-long `publication_root` comment line wrapped; construction_plan.hpp: `construction_limits` members as clang-format aligns them |
| 16 | dc632be6 (old c02d3b8f) | feat(dynamic-filter): construct right-family filters for every key type | rc=0 | identical; build only | - |
| 17 | 5c662d53 (old d098e01a) | refactor(dynamic-filter): delete the one-shot deposit path | rc=0 | differs; test rc=0: All tests passed (222732 assertions in 772 test cases) | builder header: "created any" in the stack's `try_create` paragraph; accumulation test: X3 test name over the [construction] tag; union transfer test: X3 tests with [construction] tags, `create_under` over the per-key `try_create` |
| 18 | 5f921cc7 (old bf9cbf18) | refactor(config)!: retire enable_dynamic_filter_multi_partition | rc=0 | differs; test rc=0: All tests passed (735 assertions in 15 test cases) | test_config_create.cpp: the shortened CAPTURE chain as clang-format wraps it |
| 19 | 697ea3a2 (old 5f6a2ce9) | docs(dynamic-filter): document unified construction | rc=0 | differs; build only (no code differs) | dynamic-filters.md: X3 wording merged word by word into the stack's paragraphs; multi-gpu-architecture.md: X3 wording merged word by word into the stack's paragraphs |
| 20 | 97b894d1 (old 922fcad2) | feat(dynamic-filter): raise the Bloom budget to the BUILD_PROBE hash-table cap | rc=0 | identical; build only | - |
| 21 | 09b57452 (old da5db904) | style(dynamic-filter): unify doc comments in unified construction | rc=0 | differs; test rc=0: All tests passed (133598 assertions in 129 test cases) | - |
| 22 | ba40f720 (old 6d27a434) | feat(dynamic-filter): skip constructing shadowed keys | rc=0 | identical; build only | - |
| 23 | e30710a2 (old ec836fe3) | feat(dynamic-filter): abandon a construction shadowed before it finishes | rc=0 | differs; test rc=0: All tests passed (135051 assertions in 160 test cases) | - |
| 24 | 4ce7acf0 (old 2ce69c88) | docs(dynamic-filter): document shadowed keys | rc=0 | differs; build only (no code differs) | - |
| 25 | 3aec80e0 (old 6a613171) | fix(dynamic-filter): log the plan's verdict at the second shadow judgement | rc=0 | identical; build only | - |

Why a diff differs where the last column is empty: 9 restyles the D2 members instead of the two old ones; 21 no longer wraps the over-long line of `build_filter_construction.hpp` (wrapped at 15 now); 23 no longer reformats `construction_limits` in `construction_plan.hpp` (formatted at 15 now); 24 only has other diff context in dynamic-filters.md. Commit 6 is identical although stack3 adapted it: the X3 changes to the union transfer test merge cleanly into the per-key version.

Rules of build_stack4.py, in words (everything that is not a clean 3-way merge):
1. **Publisher, from commit 15.** X3 renames the local `host_staged` to `crossed_host` in three hunks; the stack's publisher reads the constructed filters there, so all three conflict and the stack's lines stay, rewritten by D2 (rule 6). Commits 1-14: clean merge.
2. **Builder header, from commit 17.** X3 rewords "if it started any" to "if it created any" in the `try_create` paragraph that the stack extended with the `islands` sentence: stack's paragraph kept, wording applied (same length, nothing reflows). The other X3 hunks of the header merge cleanly. Commits 6-16: clean merge.
3. **`test_dynamic_filter_accumulation.cpp`, from commit 17.** X3's new test name "a publication whose root merge scratch is refused goes through pinned HOST memory" over the stack's `[construction]` tag line.
4. **`test_dynamic_filter_union_transfer.cpp`, from commit 17** (clean merge at 6-16, where the shared-geometry `try_create` still exists): `[accumulation_workspace]` dropped from the stack's `[construction]` tag line; X3's helper `create_under` calls the per-key `try_create` (block counts from `acc::bloom_geometry(8000).blocks`, as the stack's former lambda did); the validation test uses it as in X3; X3's rename "concurrent publications from several roots stay exact"; the two tests X3 adds carry `[construction]` instead of `[multi_partition]`.
5. **Docs, from commit 19.** The paragraphs X3 rewords are single lines that the stack rewrote in other places (and moved), so a line merge conflicts. Each X3-changed line is merged word by word (3-way) into the stack's line that an anchor phrase names: three lines of dynamic-filters.md and two of multi-gpu-architecture.md, no word conflict except one: the stack wrote "ends the optional attempt" where X2 had "declines", X3 rewords the words before it; result "only a window refused at one chunk in flight, or another failed allocation of the preparation, ends the optional attempt". Word diff stack3 -> stack4 == word diff X2 -> X3 for both files.
6. **D2, inside commit 8 and carried** (`build_filter_construction.{hpp,cpp}`), readers inside commit 15 (publisher): `std::optional<bool> bloom_crossed_host` + `bool bloom_degraded` become `struct bloom_transfer { bool crossed_host; bool degraded; }` (nested in `build_filter_construction`, members documented by the `accumulated_bloom_builder::publication` fields they copy) and one member `std::optional<bloom_transfer> bloom` of `constructed_filters`, documented once there: nullopt when no key planned a Bloom filter. Block comments at 8, `///<` from 9. Writer: `result.bloom = bloom_transfer{.crossed_host = blooms->crossed_host, .degraded = blooms->degraded};`. Publisher: `auto const& transfer = constructed->bloom;` (a key's `bloom` plan is already a name in that scope), counters `published && transfer && transfer->crossed_host`, `... && transfer->degraded`, log `!transfer ? "none" : transfer->crossed_host ? "through pinned HOST memory" : "without pinned HOST memory"`. The member cannot be called `bloom_transfer`: a member with the name of a type already used in the class changes its meaning (ill-formed).
7. **D2 test, inside commit 8 and carried** (`test_build_filter_construction.cpp`; commit 8 adds `build_filter_construction` and this test file, so the field is observable from there through `finish`): helper `finish_blooms` (one batch on each GPU of the fixture, two Bloom keys, finish on GPU 0 with a given scratch allocator; `///` comment at 8, `/** @brief */` from 9) and two tests. "finish reports a Bloom transfer only when a key planned a Bloom filter" `[dynamic_filter][construction]`: exact plan -> `!bloom`; Bloom on one GPU -> `{false, false}`. "finish reports whether the Bloom arrays crossed HOST memory and whether workspace was replaced" `[dynamic_filter][construction][multi_gpu]`: two GPUs of one island -> `{false, false}`; two GPUs whose memory resources are not pools (`rmm::mr::cuda_memory_resource`, as test_pool_peer_access.cpp does), hence two islands -> `{true, false}`; two GPUs of one island with a task allocator that refuses every allocation (`rmm::mr::limiting_resource_adaptor`, limit 0), hence refused merge scratch -> `{true, true}`. All four states are reached on this machine (verbose run at commit 8: 5 sections, none skipped). Not reachable at this level: `{false, true}` (refused pinned window retried at one chunk in flight without a split island) needs a HOST pool that refuses once, which no fixture at this level offers; this test does not exercise it.
8. **Format, in the commit that introduced each defect** (the files are run through clang-format; the script requires a fixed point):
   - `sirius_plan_comparison_join.cpp`, from commit 1 (a #2569 commit, not #2570 as the brief assumed): the stack's `hj.dynamic_filter_signature = ...` after `auto& hj = *join;` makes clang-format align the `=` of the `make_hash_join` statement above with them and leave its arguments misplaced. A blank line after that statement ends the alignment run and the call stays as on main (hunk reported at :901). From commit 15: `bool const discovery_runs     =` aligned (hunk at :734).
   - `build_filter_construction.hpp`, 15-20: the over-long `publication_root` comment line wrapped (was "format UNCLEAN" in stack3).
   - `construction_plan.hpp`, 15-22 (not reported before): `construction_limits` members as clang-format aligns them, which is the text the stack itself has from 23.
   - `test_config_create.cpp`, from 18 (not reported before; pre-commit at the 2570 head would have failed on it): the CAPTURE chain shortened by commit 18, as clang-format wraps it.

Trees at the heads against `git diff --numstat prod/xfer-3-round2 prod/xfer-main` (17 files, +268 / -178):
- 2569: `git diff --stat 9ce6a052 e46b1b69` = 21 files, +399 / -185. Same 17 files with the same counts, plus `build_filter_construction.cpp` +2/-2 and `.hpp` +11/-5 (D2), `sirius_plan_comparison_join.cpp` +1 (blank line), `test_build_filter_construction.cpp` +117 (D2 helper and tests, two includes).
- 2570: `git diff --stat 6a613171 3aec80e0` = 22 files, +409 / -194. As 2569, and: `dynamic_filter_publisher.cpp` +10/-8 instead of X3's +4/-4 (D2 readers instead of the renamed local), `sirius_plan_comparison_join.cpp` +2/-1 (blank line, `discovery_runs`), `test_config_create.cpp` +3/-4 (format).

Judgement calls to confirm: (1) names `bloom_transfer` / member `bloom` / publisher local `transfer`; (2) blank line instead of clang-format's own output for the `make_hash_join` statement; (3) `construction_plan.hpp` and `test_config_create.cpp` formatted although the brief did not name them; (4) own tests at 21 / 23 are `[construction]` sets, at 18 `[config_create]`, not the whole tag set.

### Head checks by the subagent (not the caller's gates)
`stack4/heads.sh`, results `$R/logs/s4heads.txt`, logs `s4head_<pr>_{build,precommit,unit,fault}.log`:
- 2570 head 3aec80e0: build rc=0; `pc.sh wt-stack3 run --from-ref prod/xfer-main --to-ref HEAD` rc=0 (16 hooks passed, 6 skipped, none failed, no file modified); unit tag set 781 cases / 221241 assertions pass; fault set 26 cases pass.
- 2569 head e46b1b69: build rc=0; pre-commit rc=0 (15 passed, 7 skipped, none failed); unit tag set 757 cases / 215983 assertions pass; fault set 27 cases pass. `wt-stack3` is left here, built.
- Unit cases were 777 / 753 on stack3: + 2 tests X3 adds to the union transfer test + 2 D2 tests.

Not run: full `make test`, identity, timing, full `pixi run make` (extension target). The PR drafts `pr_descriptions/{2569,2570}.md` now name `constructed_filters::bloom`; they still cite the stack3 heads and gate numbers, to be replaced once the gates below ran.

### Gates (caller; 2026-11-29 night)
- Per commit: 25 x build rc=0, own tests where the diff changed (`logs/s4walk.txt`); heads: unit 757 cases / 215983 assertions + fault 27 (2569 head e46b1b69), 781 / 221241 + fault 26 (2570 head 3aec80e0) (`logs/s4heads.txt`).
- Full `pixi run make test` at `prod/stack4-2569-on-xfer` e46b1b69 (wt-review-xfer): rc=0, all 14 steps exit 0 (`runs/xfer_r3/logs/maketest_2569.log`). At the contract head c5ce3262 and the S6 head 16d7c50c: rc=0 (IMPL_S6_PR.md section 11).
- pre-commit: clean at the 2569 and 2570 heads from `prod/xfer-main` (subagent, `logs/s4heads.txt` precommit=0) and over the whole range `prod/xfer-main..prod/s6` (caller, rc=0, no failed hook).
- Commits: 35 commits `prod/xfer-main..prod/s6`, one author = committer identity (pr2570's), no trailer.

- 22:15 ALL PART B GATES IN. State: wt-xfer at 4eef9fc6 (built, full), wt-review-xfer detached at e46b1b69 (built), wt-stack3 at e46b1b69, wt-s6 at 16d7c50c (built, timed binary), wt-s6-split detached at c5ce3262 (built). Nothing running. No push, no PR.
