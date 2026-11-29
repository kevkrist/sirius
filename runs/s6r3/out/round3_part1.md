## 10. Round 3 (2026-11-29; answers REVIEW_S6_PR_R2.md; rebased onto the restructured stack; all gates)

### 10.1 Heads and base

| Branch | Round 2 (kept as `<branch>-round2`) | Round 3 |
|---|---|---|
| `prod/s6` | f8be56a3 (9 commits on 3de4ff90) | **@HEAD@** (10 commits on 6a613171) |
| `prod/s6-contract-2570` | c110a38d | **@CONTRACT@** (same two commits, rebased) |

Base used: `prod/stack3-2570-on-xfer` **6a613171be5f24a3f3c78ae0ead59a63fb6a44a6**. The 9 round-2 commits rebased onto it without a conflict (`git rebase --onto 6a613171 3de4ff90 prod/s6`) and needed no adaptation: S6 touches none of the names the transfer PR replaced (`publication_route`, `finish_impl`, the host-OR workers). One-to-one commits, plus the one new commit F3 asks for. Author and committer of every commit = identity of `pr2570`, no trailer, no fixup commit. Trailing blank lines that the earlier fold tools had left in the commit messages are removed.

Series (oldest first):

@SERIES@

How the history was made (reproducible): `runs/s6r3/bin/split_record.sh` inserts the routing-record commit (the three PARTITION files as of the old "Started Consumers" commit) after the Closure Wake commit, all later trees unchanged; `runs/s6r3/bin/fold.py wip/s6-r3-split wip/s6-r3-tested-tree <branch> runs/s6r3/fold.json` then folds the round-3 changes into the commits that own the text (per file 3-way; hand overrides only for the interim `@file` comment of `early_probe_activation.hpp` in two commits, `runs/s6r3/ovr/`). The folded tip is asserted equal to the tested tree `wip/s6-r3-tested-tree`.

Worktrees: `$R/wt-s6` (prod/s6, full build = the timed binary), `$R/wt-s6-split` (per-commit walk, full suite), `$R/wt-review-s6-tsan` (branch `san/s6-r3` = head + the 2 san-only commits), `$R/wt-review-s6-r2` (detached head + the temporary `[r3_dbg]` logging `runs/s6r3/out/r3dbg_patch.diff`, used for the charge validation only; the reviewer's uncommitted lines are saved in `runs/s6r3/out/review_r2_worktree_uncommitted_backup.diff`). Scripts, logs, tables: `$R/runs/s6r3/{bin,logs,out}`.

### 10.2 Per finding

**F1 (P2) the 3x charge under-counted narrow builds. FIXED: the charge is now the engine's own cost model of a BUILD_PROBE build, applied to the bytes and rows really routed.**

- How the build's GPU need arises (read from the code): (1) the partition's batches land on the GPU, `bytes`; (2) the build CONCAT writes them into one table of the same size and then releases them, `2 x bytes` while it runs (`sirius_physical_concat::execute`: one concatenation per partition; a partition of a single batch is forwarded without a copy); (3) `sirius_physical_hash_join::execute` builds one of `cudf::hash_join`, `cudf::distinct_hash_join`, `cudf::filtered_join` over that table and keeps table and build batch in the partition's slot, `bytes + rows x 16`. MARK joins (three tables) are not eligible for Early Probe Activation, so one table per row is the case to cover.
- The charge: `build_partition_demand(bytes, rows) = bytes + max(bytes, rows x config::BUILD_PROBE_HASH_TABLE_BYTES_PER_ROW)` per partition (`src/op/early_probe_activation.hpp`), summed per GPU by `charge_build_partition`. `build_copies` and `charge_build_bytes` are gone. The 16 is not a second copy: it is the constant `compute_hash_join_partition_strategy` uses to select BUILD_PROBE. The hash-table cap (`max_build_hash_table_bytes`) is not used: the cap bounds a per-GPU average and does not bound hash skew, while the record has each partition's own rows, so nothing has to be capped.
- The routing record therefore carries rows as well as bytes: `routing_record::destinations` is a vector of `routed_total{bytes, rows}`. A batch whose rows cannot be read (a representation `representation_num_rows` does not know) counts as the largest value, like an unreadable size, so its join is refused.
- "Never too low": the absolute sentence is deleted from the header and from `memory-management.md`. What they state instead, and what holds: the charge is never below the engine's cost model for the build, i.e. `max(2 x bytes, bytes + rows x 16)` with the real bytes and rows of every partition. What that model leaves out is named in both places: the slots cuDF adds when it rounds a hash table's capacity (the constant's own comment in `sirius_config.hpp` says "capacity rounding and auxiliary allocations are excluded"; measured: 512 B to 1 KiB on a table of a few rows, see the table below), and a key column that `prepare_join_keys` restores from a compressed carrier and the slot keeps beside its hash table (`built_table_cast_columns`; did not occur on any of the 55 benchmark joins). See 10.5 for the decision this leaves open.
- Not grossly too high: for a build that stays on the GPU and has no STRING column the charge equals the measured need (ratio 1.00); see the table.
- Tests: `build_partition_demand ...` (narrow / equal / wide / empty / saturation), `charge_build_partition ...`; "Memory Admission sets aside what the routed build needs until its hash table is built" runs every engine-free Memory Admission case for a 4 B/row, an 8 B/row and a 32 B/row build and turns the verdict at exactly `max(2 x bytes, bytes + rows x 16)` and one byte below it (this is the regression test the review proposed, in all four fates of the batch). Mutant check by construction: the old 3x passes only the 8 B/row shape.
