# REVIEW_TRANSFER_PR (in progress)

## Checkpoint log
- 2026-11-28: review started. Head prod/xfer-main 8c99539f, base origin/main f1595eb3. Scripts: $R/runs/review_xfer/bin.
  Timing blocks r1 (abba) + r2 (baab), q21 q7 q10 q6, 6 iters, launched in background -> $R/runs/review_xfer/r{1,2}_{main,xfer}{A,B}.
- Worktree $R/wt-review-xfer (branch review/xfer = 8c99539f + probes test/cpp/operator/review_unite_{common.hpp,direct.cpp,fault.cpp}, cmake registration). Build log runs/review_xfer/logs/build_wt-review-xfer.log.
- Host probe (TSan / ASan+UBSan / plain) runs/review_xfer/host/{host_probe.cpp,build_run.sh}; logs run_*.log there.
- Subagent (stack rebase, read-only, nothing built): head trees of stack-2569-on-xfer / stack-2570-on-xfer FAITHFUL (3 files outside the transfer PR differ from control: accumulation_partial.cuh dedup of check_cuda/cuda_event, build_filter_construction.{hpp,cpp} transport->route+bloom_degraded; no markers; unite sole finish transport).
  History NOT clean (by reading, unbuilt): commits 8-14 use publication_transport removed earlier (fixed by F1 91dbc27f); commits 18-26 revert F1's test adaptation (fixed by F2 67aeb069). Fold F1/F2. Nothing asserts construction::result::bloom_degraded.
- Subagent (design/docs/hygiene, by inspection): no P1. P2: host_or_workers singleton owned by manager default member init (threads on every manager); 3 stacked erasures (union_or_runner/concept/inline executor);
  test-only params in finish_impl + union_report overexposed; "unite knows nothing about filters" false (includes builder header); per-array union_shape unused generality; publication_route 4 values collapsed to bool, log wording;
  commit 5cc01079 adds unite with no test/caller; PR 3379 lines, commits 1-3 natural stack. P3: stale find_pair_without_pool_access + test title "bounded HOST staging"; @throw omits cucascade::cuda_error, nullopt on any bad_alloc; docs thread cap; affinity reset; std::thread vs jthread.
- Timing r1 (abba) + r2 (baab) DONE, all rc=0, results identical: q6 377.8/377.7 (-0.0), q7 741.0/705.2 (-35.8), q10 909.7/879.8 (-29.9), q21 1428.0/1237.4 (-190.6); n=16/arm. `python3 runs/review_xfer/bin/table.py main xfer r1 r2`.
- Host probe TSan: OK, 0 ThreadSanitizer warnings (run_tsan.log). ASan/plain pending. Review build rc=0 17:40 (after 2 probe compile fixes). R5/R6 fault sweeps queued (logs/r5.log, r6.log), then R1-R4 (sirius_unittest "[review_xfer]").
- Debug pass (runs/review_xfer/dbg_xferA, q21 q7 q10, 3 iters, untimed): finish 1393.9 MiB 74.1-76.6 ms (54-56 ms/GiB, host OR 31-32 ms, wait 15-17 ms); 278.3 MiB 14.4-15.1 ms (53-56); 109.4 MiB 6.0-6.1 (57); 84.9 MiB 4.9-5.0 (59-60); 22.9 MiB pass-through 1.0 ms (44-46). 0 degraded.
- Host probe ASan+UBSan (detect_leaks=1) and plain: OK.
- GPU probes (logs runs/review_xfer/logs/r*.log; summary tests.txt): R1 pass (322 direct unite calls, mixed shapes incl. empty arrays, 16-byte chunks x37, 2.5-block slots, every refinement/mask/root, devices 1-4, content pending on streams); R2 pass (59757 assertions; 0/1/2/3-word arrays, non-64 multiples);
  R3 pass (root scratch refused x other lease refused x window 1, 8 masks, 2 roots); R4 pass (6 threads x 40 concurrent unites, shared workers); R6 pass (4 ms delay at every copy_peer/wait_event/record_event/enqueue_copy_batch call, 6 plans: 0 inexact);
  R5 first run: all 8 ops x 6 plans clean (every call index: joined, idle, no leak, second unite completes union); 1 failed assertion = my misuse of harness (acquire_stream requires skip==0) -> probe fixed, rerun r5b queued. create_event failure escapes as cucascade cuda_error, not accumulation_cuda_error (doc gap).
- Queued: r5b, Compute Sanitizer memcheck on R1 (logs/memcheck_r1.log), author gates on wt-xfer binaries (author_unit, author_fault).
