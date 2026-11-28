
### q1
windows=2 last_ok=True fallback_lines=1 error_lines=0 oom_retries=0 wired_joins=0 hot window 21:52:22.523 -> 21:52:22.996
no hash-join partition strategy / DF key lines
Compressed-scan decode outcomes (applied?, #join_filters): APP,jf=0: n=71 survivors 3157113029/5999989709
PARTITION operators (trace): id=5 tasks=71 rows_in=284 gpus=4 sum_ms=0.3 max_ms=0.0
iter0 vs hot: constructions 0 vs 0, key lines 0 vs 0, key outcomes identical=True

### q2
windows=2 last_ok=True fallback_lines=1 error_lines=0 oom_retries=0 wired_joins=5 hot window 19:54:22.641 -> 19:54:22.800

| join | type/mode | layout (parts, exch) | build rows | build bytes | constr: keys/batches/GPUs | key: cond kind size valid/rows domain(prov) bits/valid pushed reason | bloom finish: bytes root src/tgt transport | published: filters->targets, ms after final, HOST | build PARTITION (rows match): id tasks sum_ms max_ms |
|---|---|---|---|---|---|---|---|---|---|
| 7 | INNER/BUILD_PROBE | 4p broadcast [broadcast] | 1 | 4B | 1k/1b/4G | c0 small_in_list 1B 1/1 dom=5(pinned_parquet_exact,keep) bits=- pushed=1 zone=0 reason=- | - | 1->1, 0.2ms, no | id=1 1t 0.2 0.2 |
| 15 | INNER/BUILD_PROBE | 4p broadcast [broadcast] | 5 | 104B | 1k/1b/4G | c0 small_in_list 5B 5/5 dom=0(unknown,keep) bits=- pushed=1 zone=0 reason=- | - | 1->1, 0.2ms, no | id=5 1t 0.0 0.0; id=9 1t 0.2 0.2 |
| 28 | INNER/BUILD_PROBE | 4p broadcast [broadcast] | 1999643 | 298.5MB | 1k/1b/4G | c0 hash_in_list 1.9MB 1999643/1999643 dom=0(unknown,keep) bits=- pushed=1 zone=0 reason=- | - | 1->1, 3.2ms, no | id=13 1t 0.0 0.0; id=16 1t 3.2 3.2 |
| 25 | INNER/BUILD_PROBE | 4p broadcast [broadcast] | 799927 | 16.8MB | 1k/3b/4G | c0 hash_in_list 781.2KB 799927/799927 dom=200000000(pinned_parquet_exact,keep) bits=- pushed=1 zone=0 reason=- | - | 1->1, 1.7ms, no | id=19 3t 1.8 1.8 |
| 42 | INNER/MIXED_JOIN | 4p hash | 638799 | 113.7MB | 2k/4b/4G | c0 none 0B 638799/638799 dom=0(unknown,keep) bits=- pushed=0 zone=0 reason=attempt_skip_publications_skipped_targets_drained<br>c1 none 0B 638799/638799 dom=0(unknown,keep) bits=- pushed=0 zone=0 reason=attempt_skip_publications_skipped_targets_drained | - | - | id=32 4t 17.9 6.8 |

DYNAMIC_FILTER operators (trace): id=4 [GPU_SCAN (id=3) -> DYNAMIC_FILTER (id=4)] tasks=1 rows 25->5 keep=0.200 ms=0.3; id=12 [GPU_SCAN (id=11) -> DYNAMIC_FILTER (id=12)] tasks=1 rows 10000000->1999643 keep=0.200 ms=2.1; id=22 [GPU_SCAN (id=21) -> DYNAMIC_FILTER (id=22)] tasks=4 rows 3199708->3199708 keep=1.000 ms=0.6; id=34 [DYNAMIC_FILTER (id=34) -> PROJECTION (id=35) -> HASH_GROUP_BY (id=36)] tasks=4 rows 638799->638799 keep=1.000 ms=0.0; id=39 [MERGE_GROUP_BY (id=38) -> DYNAMIC_FILTER (id=39)] tasks=1 rows 471301->471301 keep=1.000 ms=0.0
Compressed-scan join-filter probes (ran of requested, complete): 1/2 complete=false: chunks=4 kept 3199708/800000000 = 0.0040
Compressed-scan decode outcomes (applied?, #join_filters): APP,jf=0: n=3 survivors 4000594/200000000; APP,jf=2: n=4 survivors 3199708/800000000
PARTITION operators (trace): id=1 tasks=1 rows_in=1 gpus=1 sum_ms=0.2 max_ms=0.2; id=5 tasks=1 rows_in=5 gpus=1 sum_ms=0.0 max_ms=0.0; id=9 tasks=1 rows_in=5 gpus=1 sum_ms=0.2 max_ms=0.2; id=13 tasks=1 rows_in=1999643 gpus=1 sum_ms=0.0 max_ms=0.0; id=16 tasks=1 rows_in=1999643 gpus=1 sum_ms=3.2 max_ms=3.2; id=19 tasks=3 rows_in=799927 gpus=3 sum_ms=1.8 max_ms=1.8; id=23 tasks=4 rows_in=3199708 gpus=4 sum_ms=0.0 max_ms=0.0; id=26 tasks=4 rows_in=3199708 gpus=4 sum_ms=0.0 max_ms=0.0; id=32 tasks=4 rows_in=638799 gpus=4 sum_ms=17.9 max_ms=6.8; id=37 tasks=4 rows_in=471301 gpus=4 sum_ms=0.0 max_ms=0.0; id=40 tasks=1 rows_in=471301 gpus=1 sum_ms=0.3 max_ms=0.3
iter0 vs hot: constructions 5 vs 5, key lines 6 vs 6, key outcomes identical=False

### q3
windows=2 last_ok=True fallback_lines=1 error_lines=0 oom_retries=0 wired_joins=2 hot window 20:09:59.073 -> 20:09:59.661

| join | type/mode | layout (parts, exch) | build rows | build bytes | constr: keys/batches/GPUs | key: cond kind size valid/rows domain(prov) bits/valid pushed reason | bloom finish: bytes root src/tgt transport | published: filters->targets, ms after final, HOST | build PARTITION (rows match): id tasks sum_ms max_ms |
|---|---|---|---|---|---|---|---|---|---|
| 8 | INNER/BUILD_PROBE | 4p broadcast [broadcast] | 30003569 | 114.5MB | 1k/1b/4G | c0 bloom 57.2MB 30003569/30003569 dom=150000000(pinned_parquet_exact,keep) bits=16.0 pushed=1 zone=0 reason=- | - | 1->1, 2.8ms, HOST | id=2 1t 2.9 2.9 |
| 15 | INNER/BUILD_PROBE | 4p broadcast [broadcast] | 147060214 | 2.1GB | 1k/4b/4G | c0 bloom 280.5MB 147060214/147060214 dom=0(unknown,keep) bits=16.0 pushed=1 zone=0 reason=- | - | 1->1, 20.2ms, HOST | id=9 4t 35.9 20.2 |

DYNAMIC_FILTER operators (trace): id=5 [GPU_SCAN (id=4) -> DYNAMIC_FILTER (id=5)] tasks=8 rows 147834473->147834473 keep=1.000 ms=6.0; id=12 [GPU_SCAN (id=11) -> DYNAMIC_FILTER (id=12)] tasks=44 rows 34116680->34116680 keep=1.000 ms=8.3
Compressed-scan join-filter probes (ran of requested, complete): 1/1 complete=true: chunks=20 kept 157344094/1629641168 = 0.0966
Compressed-scan decode outcomes (applied?, #join_filters): APP,jf=0: n=1 survivors 30003570/150000000; APP,jf=1: n=52 survivors 181951153/7499989709
PARTITION operators (trace): id=2 tasks=1 rows_in=30003569 gpus=1 sum_ms=2.9 max_ms=2.9; id=6 tasks=8 rows_in=147834473 gpus=4 sum_ms=0.1 max_ms=0.0; id=9 tasks=4 rows_in=147060214 gpus=4 sum_ms=35.9 max_ms=20.2; id=13 tasks=44 rows_in=34116680 gpus=4 sum_ms=0.0 max_ms=0.0; id=18 tasks=4 rows_in=11327255 gpus=4 sum_ms=2.8 max_ms=0.7
iter0 vs hot: constructions 2 vs 2, key lines 2 vs 2, key outcomes identical=True

### q4
windows=2 last_ok=True fallback_lines=1 error_lines=0 oom_retries=0 wired_joins=1 hot window 21:54:53.854 -> 21:54:54.161

| join | type/mode | layout (parts, exch) | build rows | build bytes | constr: keys/batches/GPUs | key: cond kind size valid/rows domain(prov) bits/valid pushed reason | bloom finish: bytes root src/tgt transport | published: filters->targets, ms after final, HOST | build PARTITION (rows match): id tasks sum_ms max_ms |
|---|---|---|---|---|---|---|---|---|---|
| 9 | RIGHT_SEMI/BUILD_PROBE | 4p hash | 57356572 | 1.1GB | 1k/10b/4G | c0 bloom 109.4MB 57356572/57356572 dom=? bits=16.0 pushed=1 zone=0 reason=- | - | 1->1, 6.9ms, HOST | id=2 10t 25.9 3.0 |

DYNAMIC_FILTER operators (trace): id=5 [GPU_SCAN (id=4) -> DYNAMIC_FILTER (id=5) -> FILTER (id=6)] tasks=25 rows 237012238->237012238 keep=1.000 ms=10.8
Compressed-scan join-filter probes (ran of requested, complete): 1/1 complete=true: chunks=16 kept 153973596/3897884974 = 0.0395
Compressed-scan decode outcomes (applied?, #join_filters): APP,jf=0: n=10 survivors 57356572/1500000000; APP,jf=1: n=25 survivors 237012238/5999989709
PARTITION operators (trace): id=2 tasks=10 rows_in=57356572 gpus=4 sum_ms=25.9 max_ms=3.0; id=7 tasks=25 rows_in=149850442 gpus=4 sum_ms=9.2 max_ms=0.4; id=11 tasks=8 rows_in=20 gpus=4 sum_ms=0.1 max_ms=0.0
iter0 vs hot: constructions 1 vs 1, key lines 1 vs 1, key outcomes identical=True

### q5
windows=2 last_ok=True fallback_lines=1 error_lines=0 oom_retries=0 wired_joins=4 hot window 20:24:35.135 -> 20:24:35.770

| join | type/mode | layout (parts, exch) | build rows | build bytes | constr: keys/batches/GPUs | key: cond kind size valid/rows domain(prov) bits/valid pushed reason | bloom finish: bytes root src/tgt transport | published: filters->targets, ms after final, HOST | build PARTITION (rows match): id tasks sum_ms max_ms |
|---|---|---|---|---|---|---|---|---|---|
| 35 | INNER/BUILD_PROBE | 4p broadcast [broadcast] | 10000000 | 76.3MB | - | - | - | - | id=1 1t 0.0 0.0 |
| 10 | INNER/BUILD_PROBE | 4p broadcast [broadcast] | 1 | 4B | 1k/1b/4G | c0 small_in_list 1B 1/1 dom=5(pinned_parquet_exact,keep) bits=- pushed=1 zone=0 reason=- | - | 1->1, 1.6ms, no | id=4 1t 1.7 1.7 |
| 18 | INNER/BUILD_PROBE | 4p broadcast [broadcast] | 5 | 104B | 1k/1b/4G | c0 small_in_list 5B 5/5 dom=0(unknown,keep) bits=- pushed=1 zone=0 reason=- | - | 1->1, 0.2ms, no | id=8 1t 0.0 0.0; id=12 1t 0.2 0.2 |
| 25 | INNER/BUILD_PROBE | 4p broadcast [broadcast] | 29997971 | 572.2MB | 1k/1b/4G | c0 bloom 57.2MB 29997971/29997971 dom=0(unknown,keep) bits=16.0 pushed=1 zone=0 reason=- | - | 1->1, 2.8ms, HOST | id=16 1t 0.0 0.0; id=19 1t 2.9 2.9 |
| 32 | INNER/BUILD_PROBE | 4p broadcast [broadcast] | 45508350 | 1.0GB | 1k/4b/4G | c0 bloom 86.8MB 45508350/45508350 dom=0(unknown,keep) bits=16.0 pushed=1 zone=0 reason=- | - | 1->1, 5.3ms, HOST | id=26 4t 6.7 5.4 |

DYNAMIC_FILTER operators (trace): id=7 [GPU_SCAN (id=6) -> DYNAMIC_FILTER (id=7)] tasks=1 rows 25->5 keep=0.200 ms=0.2; id=15 [GPU_SCAN (id=14) -> DYNAMIC_FILTER (id=15)] tasks=1 rows 29997971->29997971 keep=1.000 ms=0.6; id=22 [GPU_SCAN (id=21) -> DYNAMIC_FILTER (id=22)] tasks=7 rows 45747377->45747377 keep=1.000 ms=2.4; id=29 [GPU_SCAN (id=28) -> DYNAMIC_FILTER (id=29)] tasks=44 rows 189710493->189710493 keep=1.000 ms=14.0
Compressed-scan join-filter probes (ran of requested, complete): 1/1 complete=true: chunks=20 kept 128617198/2049906106 = 0.0627
Compressed-scan decode outcomes (applied?, #join_filters): APP,jf=1: n=52 survivors 265455841/7649989709
PARTITION operators (trace): id=1 tasks=1 rows_in=10000000 gpus=1 sum_ms=0.0 max_ms=0.0; id=4 tasks=1 rows_in=1 gpus=1 sum_ms=1.7 max_ms=1.7; id=8 tasks=1 rows_in=5 gpus=1 sum_ms=0.0 max_ms=0.0; id=12 tasks=1 rows_in=5 gpus=1 sum_ms=0.2 max_ms=0.2; id=16 tasks=1 rows_in=29997971 gpus=1 sum_ms=0.0 max_ms=0.0; id=19 tasks=1 rows_in=29997971 gpus=1 sum_ms=2.9 max_ms=2.9; id=23 tasks=7 rows_in=45747377 gpus=4 sum_ms=0.1 max_ms=0.0; id=26 tasks=4 rows_in=45508350 gpus=4 sum_ms=6.7 max_ms=5.4; id=30 tasks=44 rows_in=189710493 gpus=4 sum_ms=0.2 max_ms=0.0; id=33 tasks=4 rows_in=182053050 gpus=4 sum_ms=0.0 max_ms=0.0; id=38 tasks=4 rows_in=20 gpus=4 sum_ms=0.0 max_ms=0.0
iter0 vs hot: constructions 4 vs 4, key lines 4 vs 4, key outcomes identical=True

### q6
windows=2 last_ok=True fallback_lines=1 error_lines=0 oom_retries=0 wired_joins=0 hot window 21:59:55.955 -> 21:59:56.334
no hash-join partition strategy / DF key lines
Compressed-scan decode outcomes (applied?, #join_filters): APP,jf=0: n=44 survivors 114177066/5999989709
iter0 vs hot: constructions 0 vs 0, key lines 0 vs 0, key outcomes identical=True

### q7
windows=2 last_ok=True fallback_lines=1 error_lines=0 oom_retries=0 wired_joins=5 hot window 20:37:23.479 -> 20:37:24.181

| join | type/mode | layout (parts, exch) | build rows | build bytes | constr: keys/batches/GPUs | key: cond kind size valid/rows domain(prov) bits/valid pushed reason | bloom finish: bytes root src/tgt transport | published: filters->targets, ms after final, HOST | build PARTITION (rows match): id tasks sum_ms max_ms |
|---|---|---|---|---|---|---|---|---|---|
| 9 | INNER/BUILD_PROBE | 4p broadcast [broadcast] | 2 | 38B | 1k/1b/4G | c0 small_in_list 2B 2/2 dom=25(pinned_parquet_exact,keep) bits=- pushed=1 zone=0 reason=- | - | 1->1, 0.2ms, no | id=3 1t 0.2 0.2; id=15 1t 0.3 0.3 |
| 38 | INNER/BUILD_PROBE | 4p hash | 12000338 | 194.6MB | 1k/1b/4G | c0 bloom 22.9MB 12000338/12000338 dom=0(unknown,keep) bits=16.0 pushed=1 zone=0 reason=- | - | 1->1, 3.1ms, HOST | id=7 1t 0.0 0.0; id=10 1t 3.2 3.2 |
| 21 | INNER/BUILD_PROBE | 4p broadcast [broadcast] | 2 | 38B | 1k/1b/4G | c0 small_in_list 2B 2/2 dom=25(pinned_parquet_exact,keep) bits=- pushed=1 zone=0 reason=- | - | 1->1, 0.3ms, no | id=3 1t 0.2 0.2; id=15 1t 0.3 0.3 |
| 28 | INNER/BUILD_PROBE | 4p broadcast [broadcast] | 800280 | 13.0MB | 1k/1b/4G | c0 hash_in_list 781.5KB 800280/800280 dom=0(unknown,keep) bits=- pushed=1 zone=0 reason=- | - | 1->1, 1.5ms, no | id=19 1t 0.0 0.0; id=22 1t 1.5 1.5 |
| 35 | INNER/BUILD_PROBE | 4p hash | 145884740 | 4.2GB | 1k/4b/4G | c0 bloom 278.3MB 145884740/145884740 dom=0(unknown,keep) bits=16.0 pushed=1 zone=0 reason=- | - | 1->1, 27.0ms, HOST | id=26 50t 0.5 0.1; id=29 4t 62.3 27.0 |

DYNAMIC_FILTER operators (trace): id=6 [GPU_SCAN (id=5) -> DYNAMIC_FILTER (id=6)] tasks=1 rows 12000338->12000338 keep=1.000 ms=0.3; id=18 [GPU_SCAN (id=17) -> DYNAMIC_FILTER (id=18)] tasks=1 rows 800280->800280 keep=1.000 ms=0.2; id=25 [GPU_SCAN (id=24) -> DYNAMIC_FILTER (id=25)] tasks=50 rows 145884740->145884740 keep=1.000 ms=118.7; id=32 [GPU_SCAN (id=31) -> DYNAMIC_FILTER (id=32)] tasks=5 rows 121814490->10284847 keep=0.084 ms=8.6
Compressed-scan join-filter probes (ran of requested, complete): 1/1 complete=true: chunks=16 kept 54450527/680355995 = 0.0800; 1/2 complete=false: chunks=5 kept 121814490/1500000000 = 0.0812
Compressed-scan decode outcomes (applied?, #join_filters): APP,jf=1: n=52 survivors 158685358/6159989709; APP,jf=2: n=5 survivors 121814490/1500000000
PARTITION operators (trace): id=3 tasks=1 rows_in=2 gpus=1 sum_ms=0.2 max_ms=0.2; id=7 tasks=1 rows_in=12000338 gpus=1 sum_ms=0.0 max_ms=0.0; id=10 tasks=1 rows_in=12000338 gpus=1 sum_ms=3.2 max_ms=3.2; id=15 tasks=1 rows_in=2 gpus=1 sum_ms=0.3 max_ms=0.3; id=19 tasks=1 rows_in=800280 gpus=1 sum_ms=0.0 max_ms=0.0; id=22 tasks=1 rows_in=800280 gpus=1 sum_ms=1.5 max_ms=1.5; id=26 tasks=50 rows_in=145884740 gpus=4 sum_ms=0.5 max_ms=0.1; id=29 tasks=4 rows_in=145884740 gpus=4 sum_ms=62.3 max_ms=27.0; id=33 tasks=5 rows_in=10284847 gpus=4 sum_ms=2.1 max_ms=0.5; id=36 tasks=4 rows_in=11842566 gpus=4 sum_ms=4.0 max_ms=1.1; id=42 tasks=4 rows_in=16 gpus=4 sum_ms=0.0 max_ms=0.0
iter0 vs hot: constructions 5 vs 5, key lines 5 vs 5, key outcomes identical=True

### q8
windows=2 last_ok=True fallback_lines=1 error_lines=0 oom_retries=0 wired_joins=5 hot window 21:03:28.928 -> 21:03:29.768

| join | type/mode | layout (parts, exch) | build rows | build bytes | constr: keys/batches/GPUs | key: cond kind size valid/rows domain(prov) bits/valid pushed reason | bloom finish: bytes root src/tgt transport | published: filters->targets, ms after final, HOST | build PARTITION (rows match): id tasks sum_ms max_ms |
|---|---|---|---|---|---|---|---|---|---|
| 6 | INNER/BUILD_PROBE | 4p broadcast [broadcast] | 25 | 485B | - | - | - | - | id=1 1t 0.0 0.0 |
| 47 | INNER/BUILD_PROBE | 4p hash | 10000000 | 143.8MB | - | - | - | - | id=4 1t 0.0 0.0; id=7 1t 1.5 1.5 |
| 44 | INNER/BUILD_PROBE | 4p broadcast [broadcast] | 1332415 | 5.1MB | 1k/2b/4G | c0 hash_in_list 1.3MB 1332415/1332415 dom=200000000(pinned_parquet_exact,keep) bits=- pushed=1 zone=0 reason=- | - | 1->1, 2.4ms, no | id=10 2t 2.5 2.5 |
| 19 | INNER/BUILD_PROBE | 4p broadcast [broadcast] | 1 | 4B | 1k/1b/4G | c0 small_in_list 1B 1/1 dom=5(pinned_parquet_exact,keep) bits=- pushed=1 zone=0 reason=- | - | 1->1, 0.2ms, no | id=13 1t 0.3 0.3 |
| 27 | INNER/BUILD_PROBE | 4p broadcast [broadcast] | 5 | 40B | 1k/1b/4G | c0 small_in_list 5B 5/5 dom=0(unknown,keep) bits=- pushed=1 zone=0 reason=- | - | 1->1, 0.2ms, no | id=17 1t 0.0 0.0; id=21 1t 0.3 0.3 |
| 34 | INNER/BUILD_PROBE | 4p broadcast [broadcast] | 30002171 | 343.3MB | 1k/1b/4G | c0 bloom 57.2MB 30002171/30002171 dom=0(unknown,keep) bits=16.0 pushed=1 zone=0 reason=- | - | 1->1, 2.9ms, HOST | id=25 1t 0.0 0.0; id=28 1t 2.9 2.9 |
| 41 | INNER/BUILD_PROBE | 4p broadcast [broadcast] | 91139462 | 1.9GB | - | c0 none 0B 91139462/91139462 dom=0(unknown,keep) bits=- pushed=0 zone=0 reason=shadowed | - | - | id=35 4t 0.0 0.0 |

DYNAMIC_FILTER operators (trace): id=16 [GPU_SCAN (id=15) -> DYNAMIC_FILTER (id=16)] tasks=1 rows 25->5 keep=0.200 ms=0.1; id=24 [GPU_SCAN (id=23) -> DYNAMIC_FILTER (id=24)] tasks=1 rows 30002171->30002171 keep=1.000 ms=0.6; id=31 [GPU_SCAN (id=30) -> DYNAMIC_FILTER (id=31)] tasks=7 rows 91618588->91618588 keep=1.000 ms=4.0; id=38 [GPU_SCAN (id=37) -> DYNAMIC_FILTER (id=38)] tasks=50 rows 39957901->39957901 keep=1.000 ms=31.4
Compressed-scan join-filter probes (ran of requested, complete): 1/1 complete=true: chunks=20 kept 131397067/2073807742 = 0.0634
Compressed-scan decode outcomes (applied?, #join_filters): APP,jf=0: n=2 survivors 1332415/200000000; APP,jf=1: n=58 survivors 161578660/7649989709
PARTITION operators (trace): id=1 tasks=1 rows_in=25 gpus=1 sum_ms=0.0 max_ms=0.0; id=4 tasks=1 rows_in=10000000 gpus=1 sum_ms=0.0 max_ms=0.0; id=7 tasks=1 rows_in=10000000 gpus=1 sum_ms=1.5 max_ms=1.5; id=10 tasks=2 rows_in=1332415 gpus=2 sum_ms=2.5 max_ms=2.5; id=13 tasks=1 rows_in=1 gpus=1 sum_ms=0.3 max_ms=0.3; id=17 tasks=1 rows_in=5 gpus=1 sum_ms=0.0 max_ms=0.0; id=21 tasks=1 rows_in=5 gpus=1 sum_ms=0.3 max_ms=0.3; id=25 tasks=1 rows_in=30002171 gpus=1 sum_ms=0.0 max_ms=0.0; id=28 tasks=1 rows_in=30002171 gpus=1 sum_ms=2.9 max_ms=2.9; id=32 tasks=7 rows_in=91618588 gpus=4 sum_ms=0.1 max_ms=0.0; id=35 tasks=4 rows_in=91139462 gpus=4 sum_ms=0.0 max_ms=0.0; id=39 tasks=50 rows_in=39957901 gpus=4 sum_ms=0.3 max_ms=0.0; id=42 tasks=4 rows_in=2430345 gpus=4 sum_ms=0.0 max_ms=0.0; id=45 tasks=4 rows_in=2430345 gpus=4 sum_ms=2.6 max_ms=0.7; id=51 tasks=4 rows_in=8 gpus=4 sum_ms=0.1 max_ms=0.0
iter0 vs hot: constructions 4 vs 4, key lines 5 vs 5, key outcomes identical=True

### q9
windows=2 last_ok=True fallback_lines=1 error_lines=0 oom_retries=0 wired_joins=2 hot window 21:16:18.605 -> 21:16:19.928

| join | type/mode | layout (parts, exch) | build rows | build bytes | constr: keys/batches/GPUs | key: cond kind size valid/rows domain(prov) bits/valid pushed reason | bloom finish: bytes root src/tgt transport | published: filters->targets, ms after final, HOST | build PARTITION (rows match): id tasks sum_ms max_ms |
|---|---|---|---|---|---|---|---|---|---|
| 32 | INNER/BUILD_PROBE | 4p hash | 1500000000 | 14.0GB | - | - | - | - | id=1 5t 104.9 26.9 |
| 9 | INNER/BUILD_PROBE | 4p broadcast [broadcast] | 25 | 485B | - | - | - | - | id=4 1t 0.0 0.0 |
| 22 | INNER/BUILD_PROBE | 4p broadcast [broadcast] | 10000000 | 143.8MB | - | - | - | - | id=7 1t 0.0 0.0; id=10 1t 0.0 0.0 |
| 19 | INNER/BUILD_PROBE | 4p broadcast [broadcast] | 10870459 | 41.5MB | 1k/3b/4G | c0 bloom 20.7MB 10870459/10870459 dom=200000000(pinned_parquet_exact,keep) bits=16.0 pushed=1 zone=0 reason=- | - | 1->1, 12.4ms, HOST | id=13 3t 12.6 12.4 |
| 29 | INNER/BUILD_PROBE | 4p broadcast [broadcast] | 43481836 | 957.1MB | 2k/4b/4G | c0 bloom 82.9MB 43481836/43481836 dom=0(unknown,keep) bits=16.0 pushed=1 zone=0 reason=-<br>c1 bloom 82.9MB 43481836/43481836 dom=0(unknown,keep) bits=16.0 pushed=1 zone=0 reason=- | - | 2->1, 26.7ms, HOST | id=20 4t 0.0 0.0; id=23 4t 29.5 26.8 |

DYNAMIC_FILTER operators (trace): id=16 [GPU_SCAN (id=15) -> DYNAMIC_FILTER (id=16)] tasks=4 rows 44477640->44477640 keep=1.000 ms=1.4; id=26 [GPU_SCAN (id=25) -> DYNAMIC_FILTER (id=26)] tasks=62 rows 5999989709->326123049 keep=0.054 ms=301.4
Compressed-scan join-filter probes (ran of requested, complete): 1/1 complete=true: chunks=4 kept 44477640/800000000 = 0.0556; 1/2 complete=false: chunks=11 kept 1064326362/1076632025 = 0.9886
Compressed-scan decode outcomes (applied?, #join_filters): APP,jf=1: n=4 survivors 44477640/800000000; NOT,jf=2: n=11
PARTITION operators (trace): id=1 tasks=5 rows_in=1500000000 gpus=4 sum_ms=104.9 max_ms=26.9; id=4 tasks=1 rows_in=25 gpus=1 sum_ms=0.0 max_ms=0.0; id=7 tasks=1 rows_in=10000000 gpus=1 sum_ms=0.0 max_ms=0.0; id=10 tasks=1 rows_in=10000000 gpus=1 sum_ms=0.0 max_ms=0.0; id=13 tasks=3 rows_in=10870459 gpus=3 sum_ms=12.6 max_ms=12.4; id=17 tasks=4 rows_in=44477640 gpus=4 sum_ms=0.0 max_ms=0.0; id=20 tasks=4 rows_in=43481836 gpus=4 sum_ms=0.0 max_ms=0.0; id=23 tasks=4 rows_in=43481836 gpus=4 sum_ms=29.5 max_ms=26.8; id=27 tasks=62 rows_in=326123049 gpus=4 sum_ms=0.4 max_ms=0.0; id=30 tasks=12 rows_in=326116789 gpus=4 sum_ms=214.0 max_ms=33.6; id=35 tasks=16 rows_in=2800 gpus=4 sum_ms=0.2 max_ms=0.0
iter0 vs hot: constructions 2 vs 2, key lines 3 vs 3, key outcomes identical=True

### q10
windows=2 last_ok=True fallback_lines=1 error_lines=0 oom_retries=0 wired_joins=2 hot window 21:24:23.416 -> 21:24:24.292

| join | type/mode | layout (parts, exch) | build rows | build bytes | constr: keys/batches/GPUs | key: cond kind size valid/rows domain(prov) bits/valid pushed reason | bloom finish: bytes root src/tgt transport | published: filters->targets, ms after final, HOST | build PARTITION (rows match): id tasks sum_ms max_ms |
|---|---|---|---|---|---|---|---|---|---|
| 25 | INNER/BUILD_PROBE | 4p broadcast [broadcast] | 25 | 485B | - | - | - | - | id=1 1t 0.0 0.0 |
| 10 | INNER/BUILD_PROBE | 4p hash | 57360614 | 656.4MB | 1k/7b/4G | c0 bloom 109.4MB 57360614/57360614 dom=1500000000(pinned_parquet_exact,keep) bits=16.0 pushed=1 zone=0 reason=- | - | 1->1, 8.1ms, HOST | id=4 7t 18.7 8.2 |
| 21 | INNER/BUILD_PROBE | 4p hash | 44529913 | 849.3MB | 1k/4b/4G | c0 bloom 84.9MB 44529913/44529913 dom=0(unknown,keep) bits=16.0 pushed=1 zone=0 reason=- | - | 1->1, 6.1ms, HOST | id=15 4t 10.7 6.2; id=23 8t 0.1 0.0; id=28 8t 131.2 16.9 |

DYNAMIC_FILTER operators (trace): id=7 [GPU_SCAN (id=6) -> DYNAMIC_FILTER (id=7)] tasks=45 rows 116507446->116507446 keep=1.000 ms=0.5; id=18 [GPU_SCAN (id=17) -> DYNAMIC_FILTER (id=18)] tasks=7 rows 150000000->44668492 keep=0.298 ms=38.2
Compressed-scan join-filter probes (ran of requested, complete): 1/1 complete=true: chunks=12 kept 31483178/400068161 = 0.0787
Compressed-scan decode outcomes (applied?, #join_filters): APP,jf=0: n=7 survivors 57360614/1500000000; APP,jf=1: n=45 survivors 116507446/5999989709
Scan cached checkpoints with folded DFs: n=45 rows 116507446->116507446
PARTITION operators (trace): id=1 tasks=1 rows_in=25 gpus=1 sum_ms=0.0 max_ms=0.0; id=4 tasks=7 rows_in=57360614 gpus=4 sum_ms=18.7 max_ms=8.2; id=8 tasks=45 rows_in=116507446 gpus=4 sum_ms=20.5 max_ms=0.5; id=13 tasks=4 rows_in=48052555 gpus=4 sum_ms=5.3 max_ms=1.4; id=15 tasks=4 rows_in=44529913 gpus=4 sum_ms=10.7 max_ms=6.2; id=19 tasks=7 rows_in=44668492 gpus=4 sum_ms=50.1 max_ms=8.0; id=23 tasks=8 rows_in=44529913 gpus=4 sum_ms=0.1 max_ms=0.0; id=28 tasks=8 rows_in=44529913 gpus=4 sum_ms=131.2 max_ms=16.9
iter0 vs hot: constructions 2 vs 2, key lines 2 vs 2, key outcomes identical=True

### q11
windows=2 last_ok=True fallback_lines=1 error_lines=0 oom_retries=0 wired_joins=4 hot window 21:27:48.704 -> 21:27:48.908

| join | type/mode | layout (parts, exch) | build rows | build bytes | constr: keys/batches/GPUs | key: cond kind size valid/rows domain(prov) bits/valid pushed reason | bloom finish: bytes root src/tgt transport | published: filters->targets, ms after final, HOST | build PARTITION (rows match): id tasks sum_ms max_ms |
|---|---|---|---|---|---|---|---|---|---|
| 7 | INNER/BUILD_PROBE | 4p broadcast [broadcast] | 1 | 4B | 1k/1b/4G | c0 small_in_list 1B 1/1 dom=25(pinned_parquet_exact,keep) bits=- pushed=1 zone=0 reason=- | - | 1->1, 0.2ms, no | id=1 1t 0.3 0.3; id=19 1t 0.0 0.0; id=22 1t 0.2 0.2 |
| 14 | INNER/BUILD_PROBE | 4p broadcast [broadcast] | 399948 | 4.6MB | 1k/1b/4G | c0 hash_in_list 390.6KB 399948/399948 dom=0(unknown,keep) bits=- pushed=1 zone=0 reason=- | - | 1->1, 0.8ms, no | id=5 1t 0.0 0.0; id=8 1t 0.9 0.9; id=26 1t 0.0 0.0; id=29 1t 0.9 0.9 |
| 28 | INNER/BUILD_PROBE | 4p broadcast [broadcast] | 1 | 4B | 1k/1b/4G | c0 small_in_list 1B 1/1 dom=25(pinned_parquet_exact,keep) bits=- pushed=1 zone=0 reason=- | - | 1->1, 0.2ms, no | id=1 1t 0.3 0.3; id=19 1t 0.0 0.0; id=22 1t 0.2 0.2 |
| 35 | INNER/BUILD_PROBE | 4p broadcast [broadcast] | 399948 | 4.6MB | 1k/1b/4G | c0 hash_in_list 390.6KB 399948/399948 dom=0(unknown,keep) bits=- pushed=1 zone=0 reason=- | - | 1->1, 0.8ms, no | id=5 1t 0.0 0.0; id=8 1t 0.9 0.9; id=26 1t 0.0 0.0; id=29 1t 0.9 0.9 |

DYNAMIC_FILTER operators (trace): id=4 [GPU_SCAN (id=3) -> DYNAMIC_FILTER (id=4)] tasks=1 rows 399948->399948 keep=1.000 ms=0.2; id=11 [GPU_SCAN (id=10) -> DYNAMIC_FILTER (id=11)] tasks=5 rows 31995840->31995840 keep=1.000 ms=1.2; id=25 [GPU_SCAN (id=24) -> DYNAMIC_FILTER (id=25)] tasks=1 rows 399948->399948 keep=1.000 ms=0.2; id=32 [GPU_SCAN (id=31) -> DYNAMIC_FILTER (id=32)] tasks=5 rows 31995840->31995840 keep=1.000 ms=1.5
Compressed-scan join-filter probes (ran of requested, complete): 1/1 complete=true: chunks=12 kept 64791576/1620000000 = 0.0400
Compressed-scan decode outcomes (applied?, #join_filters): APP,jf=1: n=12 survivors 64791576/1620000000
PARTITION operators (trace): id=1 tasks=1 rows_in=1 gpus=1 sum_ms=0.3 max_ms=0.3; id=5 tasks=1 rows_in=399948 gpus=1 sum_ms=0.0 max_ms=0.0; id=8 tasks=1 rows_in=399948 gpus=1 sum_ms=0.9 max_ms=0.9; id=12 tasks=5 rows_in=31995840 gpus=4 sum_ms=0.0 max_ms=0.0; id=19 tasks=1 rows_in=1 gpus=1 sum_ms=0.0 max_ms=0.0; id=22 tasks=1 rows_in=1 gpus=1 sum_ms=0.2 max_ms=0.2; id=26 tasks=1 rows_in=399948 gpus=1 sum_ms=0.0 max_ms=0.0; id=29 tasks=1 rows_in=399948 gpus=1 sum_ms=0.9 max_ms=0.9; id=33 tasks=5 rows_in=31995840 gpus=4 sum_ms=0.0 max_ms=0.0; id=38 tasks=4 rows_in=30129021 gpus=4 sum_ms=9.3 max_ms=4.2; id=41 tasks=4 rows_in=30129021 gpus=4 sum_ms=0.0 max_ms=0.0
iter0 vs hot: constructions 4 vs 4, key lines 4 vs 4, key outcomes identical=True

### q12
windows=2 last_ok=True fallback_lines=1 error_lines=0 oom_retries=0 wired_joins=1 hot window 21:27:29.415 -> 21:27:30.099

| join | type/mode | layout (parts, exch) | build rows | build bytes | constr: keys/batches/GPUs | key: cond kind size valid/rows domain(prov) bits/valid pushed reason | bloom finish: bytes root src/tgt transport | published: filters->targets, ms after final, HOST | build PARTITION (rows match): id tasks sum_ms max_ms |
|---|---|---|---|---|---|---|---|---|---|
| 8 | INNER/BUILD_PROBE | 4p broadcast [broadcast] | 31165956 | 535.0MB | 1k/44b/4G | c0 bloom 59.4MB 31165956/31165956 dom=5999989709(pinned_parquet_exact,keep) bits=16.0 pushed=1 zone=0 reason=- | - | 1->1, 3.4ms, HOST | id=2 44t 5.2 3.4 |

DYNAMIC_FILTER operators (trace): id=5 [GPU_SCAN (id=4) -> DYNAMIC_FILTER (id=5)] tasks=8 rows 30639256->30639256 keep=1.000 ms=6.2
Compressed-scan join-filter probes (ran of requested, complete): 1/1 complete=true: chunks=8 kept 30639256/1500000000 = 0.0204
Compressed-scan decode outcomes (applied?, #join_filters): APP,jf=0: n=44 survivors 886317625/5999989709; APP,jf=1: n=8 survivors 30639256/1500000000
PARTITION operators (trace): id=2 tasks=44 rows_in=31165956 gpus=4 sum_ms=5.2 max_ms=3.4; id=6 tasks=8 rows_in=30639256 gpus=4 sum_ms=0.1 max_ms=0.0; id=11 tasks=4 rows_in=8 gpus=4 sum_ms=0.0 max_ms=0.0
iter0 vs hot: constructions 1 vs 1, key lines 1 vs 1, key outcomes identical=True

### q13
windows=2 last_ok=True fallback_lines=1 error_lines=0 oom_retries=0 wired_joins=0 hot window 21:34:53.534 -> 21:34:54.809
no hash-join partition strategy / DF key lines
PARTITION operators (trace): id=1 tasks=1 rows_in=150000000 gpus=1 sum_ms=4.2 max_ms=4.2; id=3 tasks=25 rows_in=1483831048 gpus=4 sum_ms=276.4 max_ms=13.3; id=7 tasks=4 rows_in=120 gpus=4 sum_ms=0.0 max_ms=0.0
iter0 vs hot: constructions 0 vs 0, key lines 0 vs 0, key outcomes identical=True

### q14
windows=2 last_ok=True fallback_lines=1 error_lines=0 oom_retries=0 wired_joins=0 hot window 21:33:55.157 -> 21:33:55.780

| join | type/mode | layout (parts, exch) | build rows | build bytes | constr: keys/batches/GPUs | key: cond kind size valid/rows domain(prov) bits/valid pushed reason | bloom finish: bytes root src/tgt transport | published: filters->targets, ms after final, HOST | build PARTITION (rows match): id tasks sum_ms max_ms |
|---|---|---|---|---|---|---|---|---|---|
| 6 | INNER/BUILD_PROBE | 4p hash | 200000000 | 5.8GB | - | - | - | - | id=1 2t 48.5 36.1 |
Compressed-scan decode outcomes (applied?, #join_filters): APP,jf=0: n=37 survivors 77333931/5999989709
PARTITION operators (trace): id=1 tasks=2 rows_in=200000000 gpus=2 sum_ms=48.5 max_ms=36.1; id=4 tasks=37 rows_in=77333931 gpus=4 sum_ms=79.3 max_ms=47.4
iter0 vs hot: constructions 0 vs 0, key lines 0 vs 0, key outcomes identical=True

### q15
windows=2 last_ok=True fallback_lines=1 error_lines=0 oom_retries=0 wired_joins=0 hot window 21:47:24.263 -> 21:47:24.796

| join | type/mode | layout (parts, exch) | build rows | build bytes | constr: keys/batches/GPUs | key: cond kind size valid/rows domain(prov) bits/valid pushed reason | bloom finish: bytes root src/tgt transport | published: filters->targets, ms after final, HOST | build PARTITION (rows match): id tasks sum_ms max_ms |
|---|---|---|---|---|---|---|---|---|---|
| 13 | INNER/BUILD_PROBE | 4p broadcast [broadcast] | 1 | 16B | - | - | - | - | id=9 1t 0.0 0.0; id=14 4t 0.0 0.0 |
| 19 | INNER/BUILD_PROBE | 4p broadcast [broadcast] | 1 | 36B | - | - | - | - | id=9 1t 0.0 0.0; id=14 4t 0.0 0.0 |
Compressed-scan decode outcomes (applied?, #join_filters): APP,jf=0: n=37 survivors 229420935/5999989709
PARTITION operators (trace): id=3 tasks=37 rows_in=167196286 gpus=4 sum_ms=79.7 max_ms=2.9; id=9 tasks=1 rows_in=1 gpus=1 sum_ms=0.0 max_ms=0.0; id=11 tasks=4 rows_in=10000000 gpus=4 sum_ms=0.1 max_ms=0.0; id=14 tasks=4 rows_in=1 gpus=4 sum_ms=0.0 max_ms=0.0; id=17 tasks=1 rows_in=10000000 gpus=1 sum_ms=0.0 max_ms=0.0
iter0 vs hot: constructions 0 vs 0, key lines 0 vs 0, key outcomes identical=True

### q16
windows=2 last_ok=True fallback_lines=1 error_lines=0 oom_retries=0 wired_joins=1 hot window 21:46:43.695 -> 21:46:44.022

| join | type/mode | layout (parts, exch) | build rows | build bytes | constr: keys/batches/GPUs | key: cond kind size valid/rows domain(prov) bits/valid pushed reason | bloom finish: bytes root src/tgt transport | published: filters->targets, ms after final, HOST | build PARTITION (rows match): id tasks sum_ms max_ms |
|---|---|---|---|---|---|---|---|---|---|
| 14 | MARK/BUILD_PROBE | 4p broadcast [broadcast] | 4898 | 19.1KB | - | - | - | - | id=1 1t 0.0 0.0 |
| 11 | INNER/BUILD_PROBE | 4p broadcast [broadcast] | 29700215 | 1.2GB | 1k/3b/4G | c0 bloom 56.6MB 29700215/29700215 dom=200000000(pinned_parquet_exact,keep) bits=16.0 pushed=1 zone=0 reason=- | - | 1->1, 3.4ms, HOST | id=5 3t 3.8 3.5 |

DYNAMIC_FILTER operators (trace): id=8 [GPU_SCAN (id=7) -> DYNAMIC_FILTER (id=8)] tasks=2 rows 800000000->119695852 keep=0.150 ms=7.6
Compressed-scan join-filter probes (ran of requested, complete): 1/1 complete=true: chunks=2 kept 119695852/800000000 = 0.1496
Compressed-scan decode outcomes (applied?, #join_filters): NOT,jf=1: n=2
PARTITION operators (trace): id=1 tasks=1 rows_in=4898 gpus=1 sum_ms=0.0 max_ms=0.0; id=5 tasks=3 rows_in=29700215 gpus=3 sum_ms=3.8 max_ms=3.5; id=9 tasks=2 rows_in=119695852 gpus=2 sum_ms=0.0 max_ms=0.0; id=12 tasks=2 rows_in=118800860 gpus=2 sum_ms=0.0 max_ms=0.0; id=19 tasks=2 rows_in=55680 gpus=2 sum_ms=9.7 max_ms=4.9
iter0 vs hot: constructions 1 vs 1, key lines 1 vs 1, key outcomes identical=True

### q17
windows=2 last_ok=True fallback_lines=1 error_lines=0 oom_retries=0 wired_joins=1 hot window 21:17:48.857 -> 21:17:49.355

| join | type/mode | layout (parts, exch) | build rows | build bytes | constr: keys/batches/GPUs | key: cond kind size valid/rows domain(prov) bits/valid pushed reason | bloom finish: bytes root src/tgt transport | published: filters->targets, ms after final, HOST | build PARTITION (rows match): id tasks sum_ms max_ms |
|---|---|---|---|---|---|---|---|---|---|
| 7 | INNER/BUILD_PROBE | 4p broadcast [broadcast] | 200585 | 783.5KB | 1k/2b/4G | c0 hash_in_list 195.9KB 200585/200585 dom=200000000(pinned_parquet_exact,keep) bits=- pushed=1 zone=0 reason=- | - | 1->1, 0.6ms, no | id=1 2t 0.8 0.8; id=16 1t 0.0 0.0 |
| 21 | INNER/MIXED_JOIN | 1p hash | 200585 | 2.3MB | - | - | - | - | id=1 2t 0.8 0.8; id=16 1t 0.0 0.0 |

DYNAMIC_FILTER operators (trace): id=4 [GPU_SCAN (id=3) -> DYNAMIC_FILTER (id=4)] tasks=31 rows 6013896->6013896 keep=1.000 ms=17.4
Compressed-scan join-filter probes (ran of requested, complete): 1/1 complete=true: chunks=15 kept 2943455/2936176688 = 0.0010
Compressed-scan decode outcomes (applied?, #join_filters): APP,jf=0: n=2 survivors 200585/200000000; APP,jf=1: n=31 survivors 6013896/5999989709
PARTITION operators (trace): id=1 tasks=2 rows_in=200585 gpus=2 sum_ms=0.8 max_ms=0.8; id=5 tasks=31 rows_in=6013896 gpus=4 sum_ms=0.1 max_ms=0.0; id=13 tasks=4 rows_in=802198 gpus=4 sum_ms=0.0 max_ms=0.0; id=16 tasks=1 rows_in=200585 gpus=1 sum_ms=0.0 max_ms=0.0; id=19 tasks=4 rows_in=6013896 gpus=4 sum_ms=0.0 max_ms=0.0
iter0 vs hot: constructions 1 vs 1, key lines 1 vs 1, key outcomes identical=True

### q18
windows=2 last_ok=True fallback_lines=1 error_lines=0 oom_retries=0 wired_joins=2 hot window 21:51:39.600 -> 21:51:40.627

| join | type/mode | layout (parts, exch) | build rows | build bytes | constr: keys/batches/GPUs | key: cond kind size valid/rows domain(prov) bits/valid pushed reason | bloom finish: bytes root src/tgt transport | published: filters->targets, ms after final, HOST | build PARTITION (rows match): id tasks sum_ms max_ms |
|---|---|---|---|---|---|---|---|---|---|
| 17 | INNER/BUILD_PROBE | 4p hash | 150000000 | 4.2GB | - | - | - | - | id=1 1t 36.8 36.8 |
| 14 | SEMI/BUILD_PROBE | 4p broadcast [broadcast] | 63430 | 495.5KB | 1k/36b/4G | c0 hash_in_list 61.9KB 63430/63430 dom=5999989709(pinned_parquet_exact,keep) bits=- pushed=1 zone=0 reason=- | - | 1->1, 1.0ms, no | id=8 36t 2.6 1.0; id=12 10t 0.0 0.0; id=15 4t 2.7 0.7; id=18 4t 0.6 0.5; id=28 4t 0.0 0.0 |
| 24 | INNER/BUILD_PROBE | 4p broadcast [broadcast] | 63430 | 2.4MB | 1k/4b/4G | c0 hash_in_list 61.9KB 63430/63430 dom=0(unknown,keep) bits=- pushed=1 zone=0 reason=- | - | 1->1, 0.5ms, no | id=8 36t 2.6 1.0; id=12 10t 0.0 0.0; id=15 4t 2.7 0.7; id=18 4t 0.6 0.5; id=28 4t 0.0 0.0 |

DYNAMIC_FILTER operators (trace): id=11 [GPU_SCAN (id=10) -> DYNAMIC_FILTER (id=11)] tasks=10 rows 63430->63430 keep=1.000 ms=1.7; id=21 [GPU_SCAN (id=20) -> DYNAMIC_FILTER (id=21)] tasks=25 rows 444010->444010 keep=1.000 ms=3.5
Compressed-scan join-filter probes (ran of requested, complete): 1/1 complete=true: chunks=22 kept 282656/4448958530 = 0.0001
Compressed-scan decode outcomes (applied?, #join_filters): APP,jf=1: n=35 survivors 507440/7499989709
PARTITION operators (trace): id=1 tasks=1 rows_in=150000000 gpus=1 sum_ms=36.8 max_ms=36.8; id=5 tasks=25 rows_in=1500000000 gpus=4 sum_ms=1225.8 max_ms=80.5; id=8 tasks=36 rows_in=63430 gpus=4 sum_ms=2.6 max_ms=1.0; id=12 tasks=10 rows_in=63430 gpus=4 sum_ms=0.0 max_ms=0.0; id=15 tasks=4 rows_in=63430 gpus=4 sum_ms=2.7 max_ms=0.7; id=18 tasks=4 rows_in=63430 gpus=4 sum_ms=0.6 max_ms=0.5; id=22 tasks=25 rows_in=444010 gpus=4 sum_ms=0.1 max_ms=0.0; id=28 tasks=4 rows_in=63430 gpus=4 sum_ms=0.0 max_ms=0.0
iter0 vs hot: constructions 2 vs 2, key lines 2 vs 2, key outcomes identical=True

### q19
windows=2 last_ok=True fallback_lines=1 error_lines=0 oom_retries=0 wired_joins=1 hot window 21:25:25.354 -> 21:25:26.230

| join | type/mode | layout (parts, exch) | build rows | build bytes | constr: keys/batches/GPUs | key: cond kind size valid/rows domain(prov) bits/valid pushed reason | bloom finish: bytes root src/tgt transport | published: filters->targets, ms after final, HOST | build PARTITION (rows match): id tasks sum_ms max_ms |
|---|---|---|---|---|---|---|---|---|---|
| 9 | INNER/BUILD_PROBE | 4p broadcast [broadcast] | 480774 | 12.7MB | 1k/2b/4G | c0 hash_in_list 469.5KB 480774/480774 dom=200000000(pinned_parquet_exact,keep) bits=- pushed=1 zone=0 reason=- | - | 1->1, 1.1ms, no | id=2 2t 1.3 1.3 |

DYNAMIC_FILTER operators (trace): id=5 [GPU_SCAN (id=4) -> DYNAMIC_FILTER (id=5) -> FILTER (id=6)] tasks=81 rows 2229241->2229241 keep=1.000 ms=1.5
Compressed-scan join-filter probes (ran of requested, complete): 1/1 complete=true: chunks=12 kept 535761/223400647 = 0.0024
Compressed-scan decode outcomes (applied?, #join_filters): APP,jf=1: n=81 survivors 3597127/5999989709
Scan cached checkpoints with folded DFs: n=81 rows 3597127->2229241
PARTITION operators (trace): id=2 tasks=2 rows_in=480774 gpus=2 sum_ms=1.3 max_ms=1.3; id=7 tasks=81 rows_in=319311 gpus=4 sum_ms=0.1 max_ms=0.0
iter0 vs hot: constructions 1 vs 1, key lines 1 vs 1, key outcomes identical=True

### q20
windows=2 last_ok=True fallback_lines=1 error_lines=0 oom_retries=0 wired_joins=5 hot window 20:42:27.060 -> 20:42:27.805

| join | type/mode | layout (parts, exch) | build rows | build bytes | constr: keys/batches/GPUs | key: cond kind size valid/rows domain(prov) bits/valid pushed reason | bloom finish: bytes root src/tgt transport | published: filters->targets, ms after final, HOST | build PARTITION (rows match): id tasks sum_ms max_ms |
|---|---|---|---|---|---|---|---|---|---|
| 7 | INNER/BUILD_PROBE | 4p broadcast [broadcast] | 1 | 4B | 1k/1b/4G | c0 small_in_list 1B 1/1 dom=0(unknown,keep) bits=- pushed=1 zone=0 reason=- | - | 1->1, 0.2ms, no | id=1 1t 0.3 0.3 |
| 50 | RIGHT_SEMI/BUILD_PROBE | 1p hash | 399302 | 22.5MB | 1k/1b/4G | c0 hash_in_list 389.9KB 399302/399302 dom=? bits=- pushed=2 zone=0 reason=- | - | 2->2, 0.9ms, no | id=5 1t 0.0 0.0; id=9 1t 0.0 0.0 |
| 18 | SEMI/BUILD_PROBE | 4p broadcast [broadcast] | 2174140 | 8.3MB | 1k/3b/4G | c0 bloom 4.1MB 2174140/2174140 dom=200000000(pinned_parquet_exact,keep) bits=16.0 pushed=1 zone=0 reason=- | - | 1->1, 0.6ms, HOST | id=12 3t 0.8 0.7 |
| 31 | SEMI/BUILD_PROBE | 4p broadcast [broadcast] | 347054 | 2.6MB | 2k/1b/4G | c0 hash_in_list 338.9KB 347054/347054 dom=0(unknown,keep) bits=- pushed=1 zone=0 reason=-<br>c1 hash_in_list 338.9KB 347054/347054 dom=0(unknown,keep) bits=- pushed=1 zone=0 reason=- | - | 2->1, 1.4ms, no | id=23 3t 0.0 0.0; id=25 1t 1.4 1.4; id=44 3t 0.0 0.0 |
| 46 | INNER/MIXED_JOIN | 1p hash | 132209 | 3.0MB | 2k/1b/4G | c0 none 0B 132209/132209 dom=5999989709(pinned_parquet_exact,keep) bits=- pushed=0 zone=0 reason=attempt_skip_publications_skipped_targets_drained<br>c1 none 0B 132209/132209 dom=5999989709(pinned_parquet_exact,keep) bits=- pushed=0 zone=0 reason=attempt_skip_publications_skipped_targets_drained | - | - | id=38 1t 0.0 0.0 |

DYNAMIC_FILTER operators (trace): id=4 [GPU_SCAN (id=3) -> DYNAMIC_FILTER (id=4)] tasks=1 rows 10000000->399302 keep=0.040 ms=0.6; id=15 [GPU_SCAN (id=14) -> DYNAMIC_FILTER (id=15)] tasks=3 rows 31944160->388843 keep=0.012 ms=0.8; id=28 [GPU_SCAN (id=27) -> DYNAMIC_FILTER (id=28)] tasks=31 rows 21137378->395501 keep=0.019 ms=26.5; id=40 [DYNAMIC_FILTER (id=40) -> DYNAMIC_FILTER (id=41) -> DYNAMIC_FILTER (id=42) -> PROJECTION (id=43)] tasks=3 rows 347054->347054 keep=1.000 ms=0.8; id=41 [DYNAMIC_FILTER (id=40) -> DYNAMIC_FILTER (id=41) -> DYNAMIC_FILTER (id=42) -> PROJECTION (id=43)] tasks=3 rows 347054->347054 keep=1.000 ms=0.0; id=42 [DYNAMIC_FILTER (id=40) -> DYNAMIC_FILTER (id=41) -> DYNAMIC_FILTER (id=42) -> PROJECTION (id=43)] tasks=3 rows 347054->347054 keep=1.000 ms=0.0
Compressed-scan join-filter probes (ran of requested, complete): 1/2 complete=false: chunks=34 kept 53081538/1710220849 = 0.0310
Compressed-scan decode outcomes (applied?, #join_filters): APP,jf=2: n=34 survivors 53081538/6799989709
PARTITION operators (trace): id=1 tasks=1 rows_in=1 gpus=1 sum_ms=0.3 max_ms=0.3; id=5 tasks=1 rows_in=399302 gpus=1 sum_ms=0.0 max_ms=0.0; id=9 tasks=1 rows_in=399302 gpus=1 sum_ms=0.0 max_ms=0.0; id=12 tasks=3 rows_in=2174140 gpus=3 sum_ms=0.8 max_ms=0.7; id=16 tasks=3 rows_in=388843 gpus=3 sum_ms=0.0 max_ms=0.0; id=23 tasks=3 rows_in=347054 gpus=3 sum_ms=0.0 max_ms=0.0; id=25 tasks=1 rows_in=347054 gpus=1 sum_ms=1.4 max_ms=1.4; id=29 tasks=31 rows_in=395501 gpus=4 sum_ms=0.2 max_ms=0.0; id=35 tasks=4 rows_in=281916 gpus=4 sum_ms=0.0 max_ms=0.0; id=38 tasks=1 rows_in=132209 gpus=1 sum_ms=0.0 max_ms=0.0; id=44 tasks=3 rows_in=347054 gpus=3 sum_ms=0.0 max_ms=0.0; id=48 tasks=1 rows_in=131751 gpus=1 sum_ms=0.0 max_ms=0.0
iter0 vs hot: constructions 5 vs 5, key lines 7 vs 7, key outcomes identical=True

### q21
windows=2 last_ok=True fallback_lines=1 error_lines=0 oom_retries=0 wired_joins=4 hot window 20:29:55.069 -> 20:29:56.145

| join | type/mode | layout (parts, exch) | build rows | build bytes | constr: keys/batches/GPUs | key: cond kind size valid/rows domain(prov) bits/valid pushed reason | bloom finish: bytes root src/tgt transport | published: filters->targets, ms after final, HOST | build PARTITION (rows match): id tasks sum_ms max_ms |
|---|---|---|---|---|---|---|---|---|---|
| 7 | INNER/BUILD_PROBE | 4p broadcast [broadcast] | 1 | 4B | 1k/1b/4G | c0 small_in_list 1B 1/1 dom=25(pinned_parquet_exact,keep) bits=- pushed=1 zone=0 reason=- | - | 1->1, 0.2ms, no | id=1 1t 0.2 0.2 |
| 21 | INNER/BUILD_PROBE | 4p broadcast [broadcast] | 399867 | 11.4MB | 1k/1b/4G | c0 hash_in_list 390.5KB 399867/399867 dom=0(unknown,keep) bits=- pushed=1 zone=0 reason=- | - | 1->1, 0.9ms, no | id=5 1t 0.0 0.0; id=8 1t 0.9 0.9 |
| 18 | INNER/BUILD_PROBE | 4p hash | 730806711 | 5.4GB | - | c0 none 0B 730806711/730806711 dom=1500000000(pinned_parquet_exact,keep) bits=- pushed=0 zone=0 reason=shadowed | - | - | id=11 5t 42.6 12.0 |
| 33 | SEMI/BUILD_PROBE | 4p broadcast [broadcast] | 69665236 | 531.5MB | 1k/4b/4G | c0 bloom 132.9MB 69665236/69665236 dom=0(unknown,keep) bits=16.0 pushed=1 zone=0 reason=- | - | 1->1, 8.7ms, HOST | id=25 4t 4.0 1.1; id=27 4t 13.4 8.7; id=36 8t 27.8 5.5; id=38 4t 10.7 2.7 |
| 42 | LEFT/BUILD_PROBE | 4p hash | 69665236 | 2.1GB | - | - | - | - | id=25 4t 4.0 1.1; id=27 4t 13.4 8.7; id=36 8t 27.8 5.5; id=38 4t 10.7 2.7 |

DYNAMIC_FILTER operators (trace): id=4 [GPU_SCAN (id=3) -> DYNAMIC_FILTER (id=4)] tasks=1 rows 399867->399867 keep=1.000 ms=0.2; id=14 [GPU_SCAN (id=13) -> DYNAMIC_FILTER (id=14) -> FILTER (id=15)] tasks=31 rows 239905061->239905061 keep=1.000 ms=104.8; id=30 [GPU_SCAN (id=29) -> DYNAMIC_FILTER (id=30)] tasks=31 rows 352473750->352473750 keep=1.000 ms=74.8
Compressed-scan join-filter probes (ran of requested, complete): 1/1 complete=true: chunks=25 kept 231044412/4682349046 = 0.0493
Compressed-scan decode outcomes (applied?, #join_filters): APP,jf=1: n=63 survivors 592778678/12009979418; NOT,jf=0: n=5
PARTITION operators (trace): id=1 tasks=1 rows_in=1 gpus=1 sum_ms=0.2 max_ms=0.2; id=5 tasks=1 rows_in=399867 gpus=1 sum_ms=0.0 max_ms=0.0; id=8 tasks=1 rows_in=399867 gpus=1 sum_ms=0.9 max_ms=0.9; id=11 tasks=5 rows_in=730806711 gpus=4 sum_ms=42.6 max_ms=12.0; id=16 tasks=31 rows_in=151663502 gpus=4 sum_ms=108.5 max_ms=40.3; id=19 tasks=4 rows_in=73243004 gpus=4 sum_ms=0.1 max_ms=0.1; id=25 tasks=4 rows_in=69665236 gpus=4 sum_ms=4.0 max_ms=1.1; id=27 tasks=4 rows_in=69665236 gpus=4 sum_ms=13.4 max_ms=8.7; id=31 tasks=31 rows_in=352473750 gpus=4 sum_ms=0.2 max_ms=0.0; id=36 tasks=8 rows_in=69665236 gpus=4 sum_ms=27.8 max_ms=5.5; id=38 tasks=4 rows_in=69665236 gpus=4 sum_ms=10.7 max_ms=2.7; id=40 tasks=4 rows_in=73243004 gpus=4 sum_ms=18.0 max_ms=4.6; id=45 tasks=4 rows_in=1403585 gpus=4 sum_ms=0.0 max_ms=0.0
iter0 vs hot: constructions 3 vs 3, key lines 4 vs 4, key outcomes identical=True

### q22
windows=2 last_ok=True fallback_lines=1 error_lines=0 oom_retries=0 wired_joins=1 hot window 21:07:24.537 -> 21:07:24.921

| join | type/mode | layout (parts, exch) | build rows | build bytes | constr: keys/batches/GPUs | key: cond kind size valid/rows domain(prov) bits/valid pushed reason | bloom finish: bytes root src/tgt transport | published: filters->targets, ms after final, HOST | build PARTITION (rows match): id tasks sum_ms max_ms |
|---|---|---|---|---|---|---|---|---|---|
| 28 | SEMI/BUILD_PROBE | 4p broadcast [broadcast] | 19092648 | 72.8MB | 1k/4b/4G | c0 bloom 36.4MB 19092648/19092648 dom=0(unknown,keep) bits=16.0 pushed=1 zone=0 reason=- | - | 1->1, 2.4ms, HOST | id=20 2t 0.9 0.6; id=22 4t 2.8 2.5; id=31 2t 18.5 11.2 |
| 33 | ANTI/BUILD_PROBE | 4p hash | 190939598 | 728.4MB | - | - | - | - | id=29 2t 5.5 3.5 |

DYNAMIC_FILTER operators (trace): id=25 [GPU_SCAN (id=24) -> DYNAMIC_FILTER (id=25)] tasks=2 rows 1500000000->192658340 keep=0.128 ms=19.9
Compressed-scan decode outcomes (applied?, #join_filters): NOT,jf=0: n=2
PARTITION operators (trace): id=7 tasks=1 rows_in=1 gpus=1 sum_ms=0.0 max_ms=0.0; id=13 tasks=2 rows_in=41998078 gpus=2 sum_ms=0.0 max_ms=0.0; id=20 tasks=2 rows_in=19092648 gpus=2 sum_ms=0.9 max_ms=0.6; id=22 tasks=4 rows_in=19092648 gpus=4 sum_ms=2.8 max_ms=2.5; id=26 tasks=2 rows_in=192658340 gpus=2 sum_ms=0.0 max_ms=0.0; id=29 tasks=2 rows_in=190939598 gpus=2 sum_ms=5.5 max_ms=3.5; id=31 tasks=2 rows_in=19092648 gpus=2 sum_ms=18.5 max_ms=11.2; id=36 tasks=4 rows_in=28 gpus=4 sum_ms=0.0 max_ms=0.0
iter0 vs hot: constructions 1 vs 1, key lines 1 vs 1, key outcomes identical=True
