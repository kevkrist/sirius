# S6 round 2 (memory reading) -- working handoff

Goal: make the Memory Admission reading of Early Probe Activation provably sound. Task text: see the "Round 2" brief (findings 1-3 of `REVIEW_S6_PR_agentB.md`).

## Fixed facts
- R=/opt/dlami/nvme/dfperf, repo $R/repo, worktree $R/wt-s6 (branch prod/s6). Base 3de4ff90 (prod/stack2-2570-on-xfer).
- Old heads to keep as branches: prod/s6-round1 = 61ba7deb, prod/s6-contract-2570-round1 = c110a38d.
- Commit author AND committer = `git log -1 --format='%an <%ae>' pr2570` (Kevin Kristensen <kkristensen@nvidia.com>); NO co-author trailer. No pushes, no PRs.
- Every build / GPU process under `flock $R/machine.lock`, per step. Background commands die after ~60 min: chunk.
- Timing config = /home/ubuntu/sirius/specific_config.yaml exactly, never edited. TEST configs ($R/runs/s6r/pressure/test_config_<12g|16g|20g>.yaml) only for pressure tests.
- Round-2 scripts and logs: $R/runs/s6m/{bin,logs,out}; env in bin/env.sh; bin/build.sh <worktree> <logname> [make args]; bin/one_query.sh <label> <arm> <q> <iters> (CFG=... for TEST configs); bin/pgroup.sh <prefix> <iters> <tags> <queries>.
- Round-1 scripts: $R/runs/s6v/bin (walk.sh per-commit, session.sh timing, sbuild.sh/srun.sh sanitizers, fold.py history fold, table.py), reviewer's $R/runs/s6r/bin.
- Append a checkpoint line to $R/notes/IMPL_S6_PR.md after each step.

## Design decided (rule in plain words)
Source of truth for build bytes = a ledger kept by the build PARTITION at deposit time, not a scan of batches under locks.
- `sirius_physical_partition::sink` records, for every batch it routes, the batch's decoded size (`get_uncompressed_data_size_in_bytes`) under the destination partition, BEFORE it pushes the batch (so the ledger is never behind a repository). A routed batch whose size cannot be read (null batch / no data) marks the ledger "incomplete".
- After Build Layout Completion (the PARTITION pipeline finished) the ledger is final: it does not depend on what CONCAT claimed, on spilling, or on any lock.
- Build-Progress Demand of GPU g = (1 landing + `build_copies` = 2) x routed bytes of the partitions placed on g; unpinned partition -> every GPU. Residency is not read: a host-resident batch has to land, and a GPU-resident one is an idle repository batch, the first thing the downgrade executor spills, so its residency is not a fact the build can rely on. A resident batch is therefore counted in `used` and once more as landing: over-count of at most the bytes already on the GPU (landed, concatenated), never an under-count.
- Incomplete ledger -> Memory Admission refused (final), never admitted.
- Exactly one reading per join; the "writer holds a batch -> repeat" path, `claimed_input_bytes` and the `pull_plan` change in CONCAT are deleted (CONCAT back to base).
- Log line: deciding GPU = smallest `stop - used - demand`; prints `gpu=<id> demand_gib=<that GPU> headroom_gib=<that GPU, signed>`; admitted iff demand <= headroom on that line.

## Task A results (final head 61ba7deb + debug patch `runs/s6m/out/debug_patch_round2.diff`, logs `runs/s6m/dbg12g_allset/`)
- Finding 1 REPRODUCES (12g q3 j15: 5.897 admitted vs 11.872/11.793 refused, 4 of 5). Layout is NOT the cause (always 4 partitions, placement [0->0,1->1,2->2,3->3]). Cause = double count: every reading sees the same repository (16 batches, 8.218 GiB, all GPU-resident, gone=0 locked=0 nodata=0); in the 2x readings `claimed_input_bytes` additionally reports 2.054 GiB = partition 0's group, i.e. the CONCAT was inside its claim (bytes recorded, batches not popped yet). The reading lists the repository first, then blocks on the CONCAT mutex until the claim is over, so the claimed group is charged in both places (2x as resident + 3x as claimed). 11.872 - 3*2.054 = 5.71 = the single count. Smaller spread (5.36..5.90) = residency: a batch resident on another GPU than its partition's is charged a landing.
- Finding 2 REPRODUCES (12g q18 j17 demand 0.000, 5/5) but is not a skipped batch: gone=0 locked=0 nodata=0, repository empty, nothing claimed, used=0.000 on all 4 GPUs. The GPU query had already FAILED: `task 101 (original task 1) exceeded 100 retries at operator index 0 -- terminating query: OOM at operator PARTITION` and `Error executing query` are logged immediately before each activation line (same millisecond; 5 errors, 5 activations), and no PARTITION sink ran in the whole log (0 debug sink lines; q3 has 305). The failed task still counts as completed, so the build PARTITION's pipeline is marked finished with nothing routed; `is_pipeline_finished()` was read as Build Layout Completion, the build looked empty, demand 0. (17 s runtime = CPU fallback.)
- Fix consequence: Build Layout Completion must mean "the PARTITION has routed every input it claimed" (claims == sinks), not just "its pipeline finished".
