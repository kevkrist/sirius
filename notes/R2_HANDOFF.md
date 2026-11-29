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
