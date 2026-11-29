# Unattended plan (owner go 2026-11-29: "Continue for 8 hours unattended"). Index: fork issue #38.
Limits: no push to sirius-db, no PRs, config untouched. Everything to fork dfperf/*.
1. RUNNING: S6 round 2 (memory reading) in wt-s6 -> IMPL_S6_PR.md "Round 2: memory reading". Heads before: prod/s6 61ba7deb, contract c110a38d.
2. RUNNING: transfer PR structure round (F2, F4 x3, 3-PR split) in wt-xfer -> IMPL_TRANSFER_PR.md "Round 2: structure"; new prod/xfer-{1,2,3}-*, prod/stack3-*.
3. After each: reviewer agent on the delta (REVIEW_*_R2.md), then developer fixes.
4. Rebase S6 (contract + s6) onto prod/stack3-2570-on-xfer; every commit builds; full gates.
5. One side-by-side run: origin/main vs full stack head (22 queries, ABBA) to pin total gain (~6% expected).
6. PR description drafts for 2569, 2570 (updated), S6 into notes/pr_descriptions/.
7. Update ISSUE.md -> gh issue edit 38 after every step.
If restarted: restore per README.md, relaunch unfinished step from the checkpoint log in its notes file.
