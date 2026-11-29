# HYBRID_FULL: one-shot for whole-arriving builds vs PARTITION-only, with the transfer change and eager scans, in ONE binary

2026-11-28. Worktree `$R/wt-hybrid-full`, branch `proto/hybrid-full`. Scripts `$R/runs/hybridfull/bin/`, raw runs
`$R/runs/hybridfull/<tag>_<arm>_{a,b}/`, Quent `$R/telemetry/hybridfull_<label>/q<N>/`, tables `$R/runs/hybridfull/out/`.

## 0. Verdict (block m2, 2026-11-28 22:35 - 11-29 04:33, one build of 905b9ade, all 17 DF queries)

- **Without eager: tie.** HX - X = **-32 ms** on the suite (11386 vs 11419 ms, -0.28%); HXF - X = **-37 ms** (-0.33%).
  No query is outside noise (largest: q10 -8, q3 -6..-10, q9 -4..-8 ms; all under 3% / 10 ms or with a CI that spans 0).
- **With eager: hybrid is slower.** EHX - EX = **+105 ms** (11234 vs 11129 ms, +0.94%); EHXF - EX = **+56 ms** (+0.50%).
  Outside noise: **q3 +34 / +30 ms** and **q5 +25 / +22 ms** (both halves agree, CI excludes 0). Positive but inside noise:
  q9 +17 (EHX only), q12 +8, q16 +8, q21 +8. No query is faster with hybrid outside noise.
- Fast replication (F) changes nothing outside noise (HXF - HX = -5 ms; EHXF - EHX = -49 ms, of which q9 -25 and q10 -11,
  both under 3% of the query).
- Best arm of the block = **EX** (PARTITION-site only + transfer + eager): -479 ms vs S, -811 ms vs T.
- Eager was applied fairly to one-shot joins: in EHX / EHXF the probe scan starts at the moment the one-shot filter is
  published (section 3: first scan start = filter ready at every one-shot site). The loss is that the one-shot filter itself
  is ready later (it is built when the whole build arrives at CONCAT) than the PARTITION-site filter:
  q3 j15 247 vs 133 ms, q5 j32 224 vs 173, q16 j11 112 vs 59, q9 j29 458 vs 406, q21 j33 576 vs 551, q12 j8 648 vs 617.
  Without eager the scan waits for the build CONCAT anyway, so the later filter costs nothing (tie).

## 1. Arms and switches (ONE binary `$R/wt-hybrid-full` 905b9ade, except T)

| arm | meaning | env |
|---|---|---|
| T | tip binary `$R/repo` ae939824 | none |
| S | shadow rule only (= PR heads) | none |
| X | S + transfer | `SIRIUS_PROTO_XFER_D2D=pipe` |
| HX | X + one-shot at CONCAT for whole-arriving builds | X + `SIRIUS_PROTO_ONESHOT=1` |
| HXF | HX + fast one-shot replication | HX + `SIRIUS_PROTO_ONESHOT_FASTREP=1` |
| EX | X + eager scans | X + `SIRIUS_EAGER_PROBE=1` |
| EHX | EX + one-shot, eager release right after the one-shot publication | EX + `SIRIUS_PROTO_ONESHOT=1 SIRIUS_VERIFY_EAGER_ONESHOT=1` |
| EHXF | EHX + fast replication | EHX + `SIRIUS_PROTO_ONESHOT_FASTREP=1` |

Protocol: config `/home/ubuntu/sirius/specific_config.yaml` (untouched), TPC-H SF1000 parquet, `--pin host --pin-compression`,
fresh process per (arm, query), 7 iterations = 1 warm + 6 hot, first hot dropped, two processes per arm and query = 10 hot
kept, median. Per query ONE hold of `machine.lock`, arm order T S X HX HXF EX EHX EHXF then reversed (palindrome).
Noise rule: outside noise = bootstrap 95% CI excludes 0 AND |delta| > max(10 ms, 3%).

## 2. Timing

### 2.1 Medians per arm (ms, 10 hot each)

| q | T | S | X | HX | HXF | EX | EHX | EHXF |
|---|---|---|---|---|---|---|---|---|
| 2 | 149.3 | 147.9 | 147.1 | 144.3 | 144.3 | 121.5 | 120.7 | 122.5 |
| 3 | 664.4 | 662.3 | 624.6 | 619.0 | 614.8 | 582.6 | 616.9 | 612.7 |
| 4 | 324.6 | 326.0 | 311.5 | 311.2 | 310.5 | 310.4 | 312.0 | 311.9 |
| 5 | 702.1 | 701.4 | 689.6 | 684.8 | 685.7 | 636.4 | 661.0 | 658.5 |
| 7 | 745.5 | 747.9 | 707.6 | 708.4 | 706.5 | 686.3 | 688.4 | 683.5 |
| 8 | 936.2 | 901.4 | 899.6 | 897.1 | 897.3 | 866.6 | 864.8 | 866.4 |
| 9 | 1418.2 | 1414.5 | 1391.7 | 1387.3 | 1383.5 | 1378.5 | 1395.0 | 1369.9 |
| 10 | 851.9 | 853.6 | 831.4 | 823.4 | 824.1 | 823.8 | 828.9 | 817.6 |
| 11 | 175.6 | 173.3 | 172.3 | 173.4 | 172.8 | 175.2 | 173.7 | 169.7 |
| 12 | 699.9 | 700.0 | 695.8 | 694.7 | 693.7 | 685.8 | 693.6 | 692.5 |
| 16 | 314.4 | 313.8 | 305.2 | 306.0 | 304.8 | 284.7 | 292.3 | 290.9 |
| 17 | 497.6 | 497.8 | 497.1 | 497.6 | 497.1 | 497.0 | 496.9 | 496.9 |
| 18 | 1090.4 | 1094.3 | 1089.1 | 1091.4 | 1096.6 | 1087.5 | 1088.2 | 1093.9 |
| 19 | 879.8 | 879.7 | 882.0 | 879.2 | 880.0 | 879.1 | 880.4 | 879.0 |
| 20 | 719.4 | 720.6 | 719.3 | 715.2 | 717.8 | 719.7 | 716.4 | 718.4 |
| 21 | 1432.9 | 1135.0 | 1121.3 | 1120.0 | 1120.3 | 1063.2 | 1071.5 | 1068.3 |
| 22 | 337.9 | 338.4 | 333.5 | 333.1 | 332.0 | 330.8 | 332.9 | 332.0 |
| **suite** | **11940** | **11608** | **11419** | **11386** | **11382** | **11129** | **11234** | **11185** |

### 2.2 Stage 1, without eager: HX - X

| q | n/arm | pooled | halves | 95% CI | outside noise (CI excludes 0 and |d| > max(10 ms, 3%)) |
|---|---|---|---|---|---|
| 2 | 10 | -2.8 | -4.1 / -1.4 | [-4.3, +0.3] |  |
| 3 | 10 | -5.6 | -7.7 / -6.0 | [-51.0, +0.3] |  |
| 4 | 10 | -0.3 | -1.0 / +0.5 | [-2.8, +2.8] |  |
| 5 | 10 | -4.8 | -3.4 / -6.2 | [-29.0, +19.1] |  |
| 7 | 10 | +0.8 | +2.5 / -0.8 | [-1.9, +5.9] |  |
| 8 | 10 | -2.5 | -1.5 / -3.3 | [-6.0, +0.4] |  |
| 9 | 10 | -4.4 | -7.3 / -1.6 | [-27.1, +15.3] |  |
| 10 | 10 | -7.9 | -5.3 / -12.0 | [-14.7, -0.7] |  |
| 11 | 10 | +1.2 | +0.4 / +1.6 | [-5.7, +6.3] |  |
| 12 | 10 | -1.0 | -2.2 / -1.3 | [-3.7, +1.3] |  |
| 16 | 10 | +0.7 | -0.3 / +2.6 | [-3.6, +6.4] |  |
| 17 | 10 | +0.5 | +0.9 / +0.1 | [-5.9, +6.1] |  |
| 18 | 10 | +2.3 | +4.1 / -3.2 | [-5.4, +7.7] |  |
| 19 | 10 | -2.8 | -2.4 / -4.1 | [-6.8, +2.4] |  |
| 20 | 10 | -4.1 | -2.8 / -4.1 | [-16.6, +12.2] |  |
| 21 | 10 | -1.3 | +6.4 / -5.7 | [-16.3, +8.8] |  |
| 22 | 10 | -0.3 | -0.6 / -0.2 | [-1.4, +0.5] |  |
| sum (17q) | | -32 | | (sum of bounds [-202, +95]) | outside-noise queries only: +0 |

### 2.3 Stage 1: HXF - X

| q | n/arm | pooled | halves | 95% CI | outside noise (CI excludes 0 and |d| > max(10 ms, 3%)) |
|---|---|---|---|---|---|
| 2 | 10 | -2.8 | -3.9 / -2.6 | [-4.3, -0.9] |  |
| 3 | 10 | -9.8 | -9.1 / -8.5 | [-53.9, -2.1] |  |
| 4 | 10 | -1.1 | -1.9 / +0.3 | [-3.5, +1.4] |  |
| 5 | 10 | -3.9 | -2.9 / -5.0 | [-28.7, +18.5] |  |
| 7 | 10 | -1.1 | +0.8 / -4.0 | [-5.2, +5.1] |  |
| 8 | 10 | -2.3 | -2.5 / -2.0 | [-4.5, +0.6] |  |
| 9 | 10 | -8.3 | -7.9 / -8.3 | [-32.9, +8.3] |  |
| 10 | 10 | -7.3 | -12.3 / -3.4 | [-15.5, +2.9] |  |
| 11 | 10 | +0.5 | +1.0 / -0.8 | [-2.2, +5.1] |  |
| 12 | 10 | -2.1 | -0.8 / -3.1 | [-4.5, +1.0] |  |
| 16 | 10 | -0.4 | -3.2 / +6.4 | [-3.0, +5.5] |  |
| 17 | 10 | -0.0 | +0.3 / -0.3 | [-5.9, +5.6] |  |
| 18 | 10 | +7.4 | +10.8 / +4.9 | [-7.4, +12.7] |  |
| 19 | 10 | -2.0 | -2.5 / -1.6 | [-4.8, +5.6] |  |
| 20 | 10 | -1.5 | -2.1 / -0.9 | [-15.5, +13.5] |  |
| 21 | 10 | -1.0 | +1.9 / -2.3 | [-23.3, +5.5] |  |
| 22 | 10 | -1.5 | -1.8 / -0.9 | [-2.4, -0.6] |  |
| sum (17q) | | -37 | | (sum of bounds [-217, +88]) | outside-noise queries only: +0 |

### 2.4 Stage 2, with eager: EHX - EX

| q | n/arm | pooled | halves | 95% CI | outside noise (CI excludes 0 and |d| > max(10 ms, 3%)) |
|---|---|---|---|---|---|
| 2 | 10 | -0.8 | -1.4 / -0.2 | [-2.9, +0.6] |  |
| 3 | 10 | +34.3 | +31.8 / +36.8 | [+25.5, +46.9] | YES |
| 4 | 10 | +1.7 | +1.8 / +1.5 | [-2.4, +3.4] |  |
| 5 | 10 | +24.5 | +24.6 / +24.5 | [+10.6, +33.6] | YES |
| 7 | 10 | +2.1 | -0.9 / +1.6 | [-5.0, +4.6] |  |
| 8 | 10 | -1.8 | -0.7 / -3.0 | [-3.8, +3.7] |  |
| 9 | 10 | +16.5 | +12.4 / +15.0 | [+4.3, +31.2] |  |
| 10 | 10 | +5.1 | +6.4 / -2.7 | [-2.7, +13.6] |  |
| 11 | 10 | -1.5 | -7.7 / +5.7 | [-9.0, +9.3] |  |
| 12 | 10 | +7.8 | +9.6 / +6.9 | [+6.6, +10.3] |  |
| 16 | 10 | +7.7 | +5.9 / +10.9 | [+4.2, +14.3] |  |
| 17 | 10 | -0.0 | +0.7 / -0.8 | [-6.2, +5.8] |  |
| 18 | 10 | +0.7 | -0.5 / +2.0 | [-8.0, +8.9] |  |
| 19 | 10 | +1.3 | -0.4 / +2.6 | [-5.1, +4.7] |  |
| 20 | 10 | -3.3 | -4.0 / -2.5 | [-15.2, +12.1] |  |
| 21 | 10 | +8.3 | +7.1 / +5.3 | [+1.4, +18.1] |  |
| 22 | 10 | +2.0 | +0.8 / +2.2 | [+0.9, +2.8] |  |
| sum (17q) | | +105 | | (sum of bounds [-7, +224]) | outside-noise queries only: +59 |

### 2.5 Stage 2: EHXF - EX

| q | n/arm | pooled | halves | 95% CI | outside noise (CI excludes 0 and |d| > max(10 ms, 3%)) |
|---|---|---|---|---|---|
| 2 | 10 | +1.1 | -0.8 / +1.9 | [-1.5, +2.4] |  |
| 3 | 10 | +30.1 | +29.7 / +30.5 | [+19.8, +42.8] | YES |
| 4 | 10 | +1.5 | +1.8 / +1.3 | [-2.7, +4.3] |  |
| 5 | 10 | +22.1 | +23.1 / +21.2 | [+9.3, +32.1] | YES |
| 7 | 10 | -2.8 | -1.8 / -3.7 | [-4.2, +0.4] |  |
| 8 | 10 | -0.2 | +1.4 / -1.6 | [-4.3, +4.6] |  |
| 9 | 10 | -8.6 | -3.3 / -12.7 | [-16.3, -0.7] |  |
| 10 | 10 | -6.2 | -3.1 / -8.1 | [-13.5, +0.7] |  |
| 11 | 10 | -5.4 | -10.9 / +1.9 | [-13.8, +4.5] |  |
| 12 | 10 | +6.7 | +9.8 / +5.1 | [+4.5, +9.3] |  |
| 16 | 10 | +6.2 | +8.2 / +9.2 | [+3.6, +12.7] |  |
| 17 | 10 | -0.1 | +0.5 / -0.7 | [-6.2, +6.1] |  |
| 18 | 10 | +6.4 | +7.3 / +5.4 | [+2.1, +16.7] |  |
| 19 | 10 | -0.1 | -0.6 / +1.0 | [-6.5, +2.8] |  |
| 20 | 10 | -1.3 | -3.3 / +1.0 | [-15.2, +12.7] |  |
| 21 | 10 | +5.1 | +6.9 / +1.1 | [+0.3, +15.8] |  |
| 22 | 10 | +1.2 | +1.0 / +1.3 | [+0.6, +2.0] |  |
| sum (17q) | | +56 | | (sum of bounds [-44, +169]) | outside-noise queries only: +52 |

### 2.6 Reference: deltas vs S, all arms (and result identity)

| q | n S | S ms | S proc spread | T-S | X-S | HX-S | HXF-S | EX-S | EHX-S | EHXF-S | results |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 2 | 10 | 147.9 | 1.0 | +1.4 | -0.8 | -3.6 | -3.6 | -26.4 | -27.2 | -25.4 | identical (16) |
| 3 | 10 | 662.3 | 5.5 | +2.2 | -37.6 | -43.3 | -47.5 | -79.7 | -45.4 | -49.6 | identical (16) |
| 4 | 10 | 326.0 | 0.9 | -1.4 | -14.5 | -14.8 | -15.6 | -15.6 | -14.0 | -14.1 | identical (16) |
| 5 | 10 | 701.4 | 0.2 | +0.6 | -11.9 | -16.6 | -15.8 | -65.0 | -40.5 | -42.9 | identical (16) |
| 7 | 10 | 747.9 | 2.5 | -2.3 | -40.3 | -39.5 | -41.4 | -61.6 | -59.5 | -64.3 | identical (16) |
| 8 | 10 | 901.4 | 0.1 | +34.8 | -1.9 | -4.4 | -4.1 | -34.8 | -36.6 | -35.0 | identical (16) |
| 9 | 10 | 1414.5 | 17.3 | +3.7 | -22.8 | -27.2 | -31.0 | -36.0 | -19.5 | -44.6 | identical (16) |
| 10 | 10 | 853.6 | 2.0 | -1.7 | -22.2 | -30.2 | -29.5 | -29.8 | -24.7 | -36.0 | identical (16) |
| 11 | 10 | 173.3 | 0.8 | +2.3 | -1.0 | +0.2 | -0.5 | +1.9 | +0.4 | -3.5 | tie order only (15 procs) (16) |
| 12 | 10 | 700.0 | 0.5 | -0.0 | -4.2 | -5.2 | -6.3 | -14.2 | -6.4 | -7.5 | identical (16) |
| 16 | 10 | 313.8 | 1.0 | +0.7 | -8.5 | -7.8 | -8.9 | -29.1 | -21.4 | -22.9 | identical (16) |
| 17 | 10 | 497.8 | 0.4 | -0.1 | -0.6 | -0.1 | -0.7 | -0.8 | -0.8 | -0.9 | identical (16) |
| 18 | 10 | 1094.3 | 7.1 | -3.9 | -5.2 | -2.9 | +2.2 | -6.8 | -6.1 | -0.4 | identical (16) |
| 19 | 10 | 879.7 | 0.0 | +0.0 | +2.3 | -0.5 | +0.3 | -0.6 | +0.7 | -0.7 | identical (16) |
| 20 | 10 | 720.6 | 3.1 | -1.3 | -1.3 | -5.4 | -2.9 | -1.0 | -4.2 | -2.3 | identical (16) |
| 21 | 10 | 1135.0 | 10.1 | +297.9 | -13.7 | -15.0 | -14.7 | -71.8 | -63.4 | -66.7 | identical (16) |
| 22 | 10 | 338.4 | 0.7 | -0.6 | -5.0 | -5.3 | -6.5 | -7.6 | -5.6 | -6.4 | identical (16) |
| sum | | | | +332 (17q) | -189 (17q) | -222 (17q) | -226 (17q) | -479 (17q) | -374 (17q) | -423 (17q) | |

S - T = -332 ms (q21 -298, q8 -35; rest inside noise). X - S = -189. EX - X = -290 (eager on top of the transfer).
More pairs (HXF-HX, EHXF-EHX, EX-S, EX-X, EHX-HX, S-T): `$R/runs/hybridfull/out/table_m2.md`.

## 3. Why: filter ready and first scan start per site (Quent + logs, medians of the same runs, ms from query start)

| q | site (join; build PARTITION / probe scan) | arm | n | wall | PARTITION end | filter ready | one-shot ms | first scan start | scan end | build CONCAT end |
|---|---|---|---|---|---|---|---|---|---|---|
| 3 | j8; PARTITION(2) / GPU_SCAN(4) | X | 10 | 615.0 | 10 | 10 | - | 22 | 107 | 22 |
| 3 | j8; PARTITION(2) / GPU_SCAN(4) | HX | 10 | 609.6 | 7 | 14 | 6.7 | 21 | 105 | 21 |
| 3 | j8; PARTITION(2) / GPU_SCAN(4) | EX | 10 | 572.9 | 10 | 10 | - | 11 | 99 | 94 |
| 3 | j8; PARTITION(2) / GPU_SCAN(4) | EHX | 10 | 607.4 | 7 | 15 | 6.7 | 14 | 103 | 97 |
| 3 | j8; PARTITION(2) / GPU_SCAN(4) | EHXF | 10 | 603.2 | 7 | 14 | 5.9 | 13 | 102 | 96 |
| 3 | j15; PARTITION(9) / GPU_SCAN(11) | X | 10 | 615.0 | 141 | 141 | - | 255 | 571 | 255 |
| 3 | j15; PARTITION(9) / GPU_SCAN(11) | HX | 10 | 609.6 | 119 | 250 | 37.9 | 249 | 566 | 249 |
| 3 | j15; PARTITION(9) / GPU_SCAN(11) | EX | 10 | 572.9 | 133 | 133 | - | 133 | 469 | 530 |
| 3 | j15; PARTITION(9) / GPU_SCAN(11) | EHX | 10 | 607.4 | 117 | 247 | 37.8 | 247 | 563 | 247 |
| 3 | j15; PARTITION(9) / GPU_SCAN(11) | EHXF | 10 | 603.2 | 116 | 244 | 33.2 | 243 | 559 | 243 |
| 5 | j25; PARTITION(19) / GPU_SCAN(21) | X | 10 | 678.0 | 25 | 25 | - | 74 | 176 | 74 |
| 5 | j25; PARTITION(19) / GPU_SCAN(21) | HX | 10 | 673.5 | 21 | 31 | 8.9 | 72 | 175 | 72 |
| 5 | j25; PARTITION(19) / GPU_SCAN(21) | EX | 10 | 624.7 | 24 | 24 | - | 24 | 132 | 157 |
| 5 | j25; PARTITION(19) / GPU_SCAN(21) | EHX | 10 | 649.8 | 20 | 30 | 8.9 | 29 | 134 | 163 |
| 5 | j25; PARTITION(19) / GPU_SCAN(21) | EHXF | 10 | 647.3 | 21 | 30 | 8.9 | 30 | 136 | 162 |
| 5 | j32; PARTITION(26) / GPU_SCAN(28) | X | 10 | 678.0 | 193 | 193 | - | 253 | 651 | 253 |
| 5 | j32; PARTITION(26) / GPU_SCAN(28) | HX | 10 | 673.5 | 186 | 236 | 9.5 | 249 | 647 | 248 |
| 5 | j32; PARTITION(26) / GPU_SCAN(28) | EX | 10 | 624.7 | 173 | 173 | - | 174 | 580 | 601 |
| 5 | j32; PARTITION(26) / GPU_SCAN(28) | EHX | 10 | 649.8 | 174 | 224 | 9.5 | 223 | 623 | 378 |
| 5 | j32; PARTITION(26) / GPU_SCAN(28) | EHXF | 10 | 647.3 | 174 | 222 | 7.9 | 221 | 621 | 435 |
| 8 | j34; PARTITION(28) / GPU_SCAN(30) | X | 10 | 884.8 | 31 | 31 | - | 60 | 146 | 60 |
| 8 | j34; PARTITION(28) / GPU_SCAN(30) | HX | 10 | 882.6 | 26 | 36 | 8.8 | 58 | 143 | 57 |
| 8 | j34; PARTITION(28) / GPU_SCAN(30) | EX | 10 | 852.1 | 30 | 30 | - | 31 | 123 | 132 |
| 8 | j34; PARTITION(28) / GPU_SCAN(30) | EHX | 10 | 850.3 | 26 | 36 | 8.9 | 36 | 128 | 137 |
| 8 | j34; PARTITION(28) / GPU_SCAN(30) | EHXF | 10 | 852.0 | 26 | 36 | 8.9 | 35 | 128 | 137 |
| 8 | j41; PARTITION(35) / GPU_SCAN(37) | X | 10 | 884.8 | 159 | 159 | - | 259 | 855 | 259 |
| 8 | j41; PARTITION(35) / GPU_SCAN(37) | HX | 10 | 882.6 | 157 | 157 | 0.0 | 257 | 853 | 257 |
| 8 | j41; PARTITION(35) / GPU_SCAN(37) | EX | 10 | 852.1 | 144 | 144 | - | 144 | 763 | 824 |
| 8 | j41; PARTITION(35) / GPU_SCAN(37) | EHX | 10 | 850.3 | 149 | 149 | 0.0 | 222 | 821 | 551 |
| 8 | j41; PARTITION(35) / GPU_SCAN(37) | EHXF | 10 | 852.0 | 149 | 149 | 0.0 | 225 | 823 | 526 |
| 9 | j19; PARTITION(13) / GPU_SCAN(15) | X | 10 | 1378.4 | 347 | 347 | - | 350 | 396 | 350 |
| 9 | j19; PARTITION(13) / GPU_SCAN(15) | HX | 10 | 1374.3 | 345 | 349 | 1.9 | 348 | 394 | 348 |
| 9 | j19; PARTITION(13) / GPU_SCAN(15) | EX | 10 | 1365.0 | 343 | 343 | - | 343 | 389 | 386 |
| 9 | j19; PARTITION(13) / GPU_SCAN(15) | EHX | 10 | 1381.8 | 349 | 354 | 2.0 | 353 | 398 | 353 |
| 9 | j19; PARTITION(13) / GPU_SCAN(15) | EHXF | 10 | 1356.8 | 341 | 344 | 1.7 | 344 | 390 | 348 |
| 9 | j29; PARTITION(23) / GPU_SCAN(25) | X | 10 | 1378.4 | 412 | 412 | - | 464 | 1183 | 464 |
| 9 | j29; PARTITION(23) / GPU_SCAN(25) | HX | 10 | 1374.3 | 402 | 452 | 15.4 | 457 | 1177 | 457 |
| 9 | j29; PARTITION(23) / GPU_SCAN(25) | EX | 10 | 1365.0 | 406 | 406 | - | 406 | 1105 | 1118 |
| 9 | j29; PARTITION(23) / GPU_SCAN(25) | EHX | 10 | 1381.8 | 405 | 458 | 15.7 | 457 | 1177 | 597 |
| 9 | j29; PARTITION(23) / GPU_SCAN(25) | EHXF | 10 | 1356.8 | 396 | 446 | 14.3 | 446 | 1164 | 668 |
| 16 | j11; PARTITION(5) / GPU_SCAN(7) | X | 10 | 298.7 | 59 | 59 | - | 129 | 179 | 129 |
| 16 | j11; PARTITION(5) / GPU_SCAN(7) | HX | 10 | 299.5 | 55 | 112 | 6.8 | 129 | 179 | 129 |
| 16 | j11; PARTITION(5) / GPU_SCAN(7) | EX | 10 | 278.1 | 59 | 59 | - | 59 | 113 | 158 |
| 16 | j11; PARTITION(5) / GPU_SCAN(7) | EHX | 10 | 285.9 | 56 | 112 | 7.2 | 112 | 164 | 165 |
| 16 | j11; PARTITION(5) / GPU_SCAN(7) | EHXF | 10 | 284.4 | 56 | 110 | 7.9 | 110 | 162 | 164 |
| 21 | j18; PARTITION(11) / GPU_SCAN(13) | X | 10 | 1103.5 | 51 | 51 | - | 134 | 509 | 134 |
| 21 | j18; PARTITION(11) / GPU_SCAN(13) | HX | 10 | 1102.0 | 50 | 50 | - | 134 | 511 | 134 |
| 21 | j18; PARTITION(11) / GPU_SCAN(13) | EX | 10 | 1045.3 | 49 | 49 | - | 50 | 457 | 467 |
| 21 | j18; PARTITION(11) / GPU_SCAN(13) | EHX | 10 | 1053.5 | 49 | 49 | - | 49 | 459 | 466 |
| 21 | j18; PARTITION(11) / GPU_SCAN(13) | EHXF | 10 | 1050.4 | 52 | 52 | - | 52 | 463 | 468 |
| 21 | j33; PARTITION(27) / GPU_SCAN(29) | X | 10 | 1103.5 | 596 | 596 | - | 624 | 1003 | 624 |
| 21 | j33; PARTITION(27) / GPU_SCAN(29) | HX | 10 | 1102.0 | 590 | 624 | 16.7 | 624 | 1001 | 623 |
| 21 | j33; PARTITION(27) / GPU_SCAN(29) | EX | 10 | 1045.3 | 551 | 551 | - | 551 | 943 | 894 |
| 21 | j33; PARTITION(27) / GPU_SCAN(29) | EHX | 10 | 1053.5 | 543 | 576 | 15.9 | 576 | 955 | 576 |
| 21 | j33; PARTITION(27) / GPU_SCAN(29) | EHXF | 10 | 1050.4 | 542 | 574 | 13.4 | 574 | 952 | 574 |
| 2 | j25; PARTITION(19) / GPU_SCAN(21) | X | 10 | 136.0 | 66 | 66 | - | 68 | 113 | 68 |
| 2 | j25; PARTITION(19) / GPU_SCAN(21) | HX | 10 | 133.1 | 63 | 66 | 1.1 | 65 | 110 | 65 |
| 2 | j25; PARTITION(19) / GPU_SCAN(21) | EX | 10 | 110.1 | 41 | 41 | - | 41 | 88 | 87 |
| 2 | j25; PARTITION(19) / GPU_SCAN(21) | EHX | 10 | 109.4 | 38 | 41 | 1.2 | 40 | 87 | 40 |
| 2 | j25; PARTITION(19) / GPU_SCAN(21) | EHXF | 10 | 111.3 | 37 | 41 | 1.2 | 40 | 86 | 40 |
| 12 | j8; PARTITION(2) / GPU_SCAN(4) | X | 10 | 687.1 | 617 | 617 | - | 648 | 670 | 648 |
| 12 | j8; PARTITION(2) / GPU_SCAN(4) | HX | 10 | 686.3 | 613 | 648 | 5.2 | 648 | 669 | 648 |
| 12 | j8; PARTITION(2) / GPU_SCAN(4) | EX | 10 | 677.1 | 617 | 617 | - | 617 | 640 | 663 |
| 12 | j8; PARTITION(2) / GPU_SCAN(4) | EHX | 10 | 685.3 | 613 | 648 | 5.3 | 648 | 670 | 648 |
| 12 | j8; PARTITION(2) / GPU_SCAN(4) | EHXF | 10 | 684.1 | 613 | 647 | 4.4 | 647 | 668 | 647 |
| 22 | j28; PARTITION(22) / GPU_SCAN(24) | X | 10 | 325.0 | 141 | 141 | - | 145 | 267 | 145 |
| 22 | j28; PARTITION(22) / GPU_SCAN(24) | HX | 10 | 324.7 | 139 | 145 | 3.2 | 145 | 266 | 145 |
| 22 | j28; PARTITION(22) / GPU_SCAN(24) | EX | 10 | 322.4 | 141 | 141 | - | 141 | 264 | 264 |
| 22 | j28; PARTITION(22) / GPU_SCAN(24) | EHX | 10 | 324.5 | 139 | 145 | 3.2 | 145 | 266 | 145 |
| 22 | j28; PARTITION(22) / GPU_SCAN(24) | EHXF | 10 | 323.7 | 139 | 144 | 2.5 | 144 | 266 | 144 |

Caveat: q8 j41 in EHX / EHXF shows first scan start 222-225 vs ready 149 (EX 144); q8 wall is equal (850 vs 852), not chased.

## 4. Checks

- rc: 272 processes (8 arms x 17 queries x 2), **all rc=0**; 0 fallback / error lines in the per-query sirius logs.
- Results: identical to T in every process for 16 queries; q11 differs in tie order only (same sorted rows), as before.
- Build: `pixi run make` rc=0 at 22:21, HEAD 905b9ade, clean tree, submodules complete.
- Not redone on this build: unit gate (`bin/unit.sh`), non-DF identity and debug log pass (`bin/gate.sh`). The morning
  build of the same commit passed the unit gate (expected by-design failures only).
- m1 (morning, different build, 3 queries) is not pooled.

## 5. Files

Tables `$R/runs/hybridfull/out/{table_m2.md,abs_m2.md,sites_m2.md}`; raw `$R/runs/hybridfull/m2_<arm>_{a,b}/`;
Quent `$R/telemetry/hybridfull_m2_<arm>_{a,b}/q<N>/`; scripts `$R/runs/hybridfull/bin/` (`drive2.sh` -> `chunk.sh` ->
`abba.sh` -> `arm.sh` -> `one_query.sh`; `table.py`, `hsites.py`).

## Checkpoint log
- 04:47 build ok (interrupted run's uncommitted edits compiled unchanged; its "build failed" was only an interrupted ninja).
  Committed 905b9ade. Unit gate + q5 debug smoke of all arms queued.
- 06:05 unit gate done (expected by-design failures only), smoke ok, m1 chunk 1 done (q3 5 8), chunk 2 running
- 14:36 NVMe WIPED + restored (instance stop). Worktree, build, telemetry and the m1 block of the morning are gone as a
  usable set (only small files of m1 chunk 1 = q3 5 8 survive under runs/hybridfull/m1_*; a different build). Restart:
  new worktree + ONE fresh build of 905b9ade, new block `m2` = 8 arms (T S X HX HXF EX EHX EHXF) x 17 DF queries, 10 hot/arm
  (`bin/drive2.sh`), gates redone (`bin/unit.sh`, `bin/gate.sh nondf|logpass`). m1 is NOT pooled into the tables.
- 15:10 worktree created; first build attempt failed only because the recursive submodule checkout was still running.
- 22:12 resumed by a fresh agent: submodules now complete; rebuild of 905b9ade started (bin/build.sh, waits on the machine lock). abba.sh changed to ONE lock hold per query (forward then reversed arms). T binary $R/repo ae939824 is built (14:50).
- 22:21 build rc=0 at 22:21, HEAD 905b9ade clean. m2 chunk 1 started (drive2.sh).
- 22:43 m2 q3 done (1/17, all 16 rc=0, results identical). Per query ~7 min of lock + ~15 min lock wait (4+ other agents queue).
- 01:49 chunk 1 ended: 2/17 done, all rc=0. drive2.sh now checkpoints per query.
- 02:16 m2 q8 done (3/17 queries; non-zero rc so far: 0). Resume: rerun bin/drive2.sh
- 02:30 m2 q9 done (4/17 queries; non-zero rc so far: 0). Resume: rerun bin/drive2.sh
- 02:34 m2 q16 done (5/17 queries; non-zero rc so far: 0). Resume: rerun bin/drive2.sh
- 02:44 m2 q21 done (6/17 queries; non-zero rc so far: 0). Resume: rerun bin/drive2.sh
- 02:52 m2 q2 done (7/17 queries; non-zero rc so far: 0). Resume: rerun bin/drive2.sh
- 03:02 m2 q12 done (8/17 queries; non-zero rc so far: 0). Resume: rerun bin/drive2.sh
- 03:16 m2 q22 done (9/17 queries; non-zero rc so far: 0). Resume: rerun bin/drive2.sh
- 03:25 m2 q4 done (10/17 queries; non-zero rc so far: 0). Resume: rerun bin/drive2.sh
- 03:36 m2 q7 done (11/17 queries; non-zero rc so far: 0). Resume: rerun bin/drive2.sh
- 03:46 m2 q10 done (12/17 queries; non-zero rc so far: 0). Resume: rerun bin/drive2.sh
- 03:54 m2 q11 done (13/17 queries; non-zero rc so far: 0). Resume: rerun bin/drive2.sh
- 04:06 m2 q17 done (14/17 queries; non-zero rc so far: 0). Resume: rerun bin/drive2.sh
- 04:14 m2 q18 done (15/17 queries; non-zero rc so far: 0). Resume: rerun bin/drive2.sh
- 04:25 m2 q19 done (16/17 queries; non-zero rc so far: 0). Resume: rerun bin/drive2.sh
- 04:33 m2 q20 done (17/17 queries; non-zero rc so far: 0). Resume: rerun bin/drive2.sh
- 04:40 (11-29) m2 complete 17/17, tables written, sections 0-5 filled. DONE.
