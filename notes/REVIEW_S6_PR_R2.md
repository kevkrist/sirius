# Review - S6 Early Probe Activation, round 2 (memory reading)  [IN PROGRESS - checkpoints at the bottom]

Head prod/s6 f8be56a3, delta prod/s6-round1 61ba7deb -> f8be56a3. Review worktree $R/wt-review-s6-r2 (branch review/s6-r2), scripts/logs $R/runs/s6r2.

## Checkpoints
- 00 setup: worktree + scripts created; release build `build_head` started.
- 01 (07:25) release build of head rc=0 (`runs/s6r2/logs/build_head.log`); probes `test/cpp/operator/test_review_s6_r2.cpp` (branch review/s6-r2, commit 3c2e4850) pass in release: P1 concurrent sinks (8 threads x 40, reader: record never behind repository), P2 hint racing deposits (4 variants), P3 host-resident forwarded batch sized at decoded size, P5 record cost +551 ns per deposit of 4 batches, routing() 26 ns.
- 02 P4 (hash table bytes): cudf hash_join / distinct_hash_join / filtered_join all keep exactly 16.0 B/row, no transient above it. need = B + 16*rows. int32 key only (4 B/row): 5.0 B vs charge 3 B -> UNDER by 67% of the charge; int64 key only: 3.0 B = charge (zero margin); 16 B/row: 2 B; 32 B/row: 1.5 B; 64 B/row: 1.25 B. Log `runs/s6r2/logs/ut_probes_release.log`.
- 03 stability 16g clean head (wt-s6 f8be56a3, no debug): q3 j8 0.335 / j15 6.163, q9 0.000/0.421/0.121/2.804 + j32 build_layout_pending ev=0, q18 3.143(4)/0.001/0.007 - identical in 5/5 iterations and equal to the developer's table. `python3 runs/s6r2/bin/parse.py st16g_allset`.
- 04 running: 20g stability, p22_rall (22 queries, benchmark config, instrumented review build = head + read-only [r2_dbg] lines, `runs/s6r2/bin/apply_dbg.py`), TSan build (branch san/s6-r2 in wt-review-s6-tsan), 12g/13g/14g q18 pressure.
- 05 (07:36) TSan (clang-tsan, branch san/s6-r2 6c00138d = f8be56a3 + 2 san-only commits + probes): probes P1-P3 pass, PR tests `[early_probe],[routing_record],[closure_wake]` pass (25166 assertions / 37 cases). 16 reports total, 0 in S6 code: 15 inside DuckDB's bundled jemalloc (base.c:545, tcache.c:382/401, edata.h:498), 1 in cucascade `cuda_event_completion_poll.hpp:71 bump_ticket`. Logs `runs/s6r2/logs/tsan_{probes,author,probes_rep*}.log`.
- 06 stability 20g clean head: q3 0.335/6.163, q9 0.000/0.421/0.121/2.804 + j32 memory_refused 10.477, q18 3.143/0.001/0.007; 5/5 identical, = developer table. `parse.py st20g_allset`.
- 07 engine instrumentation check on q2 (benchmark config): routed bytes == build table bytes (8 bytes apart on a 2-batch concat), placed GPU == GPU the hash table was built on, table = 16.0 B/row.
