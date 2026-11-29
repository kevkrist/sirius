# 22 TPC-H SF1000 queries, benchmark config, mode all_joins, instrumented head (f8be56a3 + read-only [r2_dbg] lines), iteration 2 of 2

## q1-q17 (label p22_rall)
| q | join | type/table | verdict | ev | parts | rows/part | B/row | routed GiB/GPU (max) | charge 3B | measured need (B + table) | need/B | charge - need | routed==build bytes | placed GPU == build GPU | used+demand vs stop (worst GPU) |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 2 | 7 | INNER/distinct | activated open | 1 | 1 | 1 | 4.0 | 0.000 | 0.000 | 0.000 | 129.00 | -0.000 | max dev 0.00% | True | g2: 0.0+0.00 vs 51.3 (cap 85.5) |
| 2 | 15 | INNER/distinct | activated open | 1 | 1 | 5 | 20.8 | 0.000 | 0.000 | 0.000 | 5.92 | -0.000 | max dev 0.00% | True | g3: 0.0+0.00 vs 51.3 (cap 85.5) |
| 2 | 28 | INNER/distinct | activated open | 1 | 4 | 1999643 | 156.5 | 0.291 | 0.874 | 0.321 | 1.10 | +0.553 | max dev 0.00% | True | g0: 0.3+0.87 vs 51.3 (cap 85.5) |
| 2 | 25 | INNER/distinct | activated open | 1 | 4 | 799927 | 22.0 | 0.016 | 0.049 | 0.028 | 1.73 | +0.021 | max dev 0.00% | True | g2: 0.9+0.05 vs 51.3 (cap 85.5) |
| 2 | 42 | - | closed build_layout_pending | 0 | - | - | - | 0.000 | 0.000 | no BUILD_PROBE table built | - | - | - | - |  |
| 3 | 8 | INNER/distinct | activated open | 1 | 4 | 30003569 | 4.0 | 0.112 | 0.335 | 0.559 | 5.00 | -0.224 | max dev 0.00% | True | g1: 0.2+0.34 vs 51.3 (cap 85.5) |
| 3 | 15 | INNER/distinct | activated open | 1 | 4 | 147060214 | 15.0 | 2.054 | 6.163 | 4.246 | 2.07 | +1.917 | max dev 0.00% | True | g0: 0.9+6.16 vs 51.3 (cap 85.5) |
| 5 | 35 | INNER/distinct | activated open | 1 | 4 | 10000000 | 8.0 | 0.075 | 0.224 | 0.224 | 3.00 | -0.000 | max dev 0.00% | True | g3: 0.1+0.22 vs 51.3 (cap 85.5) |
| 5 | 10 | INNER/distinct | activated open | 2 | 1 | 1 | 4.0 | 0.000 | 0.000 | 0.000 | 129.00 | -0.000 | max dev 0.00% | True | g0: 0.1+0.00 vs 51.3 (cap 85.5) |
| 5 | 18 | INNER/distinct | activated open | 1 | 1 | 5 | 20.8 | 0.000 | 0.000 | 0.000 | 5.92 | -0.000 | max dev 0.00% | True | g1: 0.1+0.00 vs 51.3 (cap 85.5) |
| 5 | 25 | INNER/distinct | activated open | 1 | 4 | 29997971 | 20.0 | 0.559 | 1.676 | 1.006 | 1.80 | +0.671 | max dev 0.00% | True | g2: 0.7+1.68 vs 51.3 (cap 85.5) |
| 5 | 32 | INNER/distinct | activated open | 1 | 4 | 45508350 | 24.0 | 1.017 | 3.051 | 1.695 | 1.67 | +1.356 | max dev 0.00% | True | g3: 0.5+3.05 vs 51.3 (cap 85.5) |
| 7 | 9 | INNER/distinct | activated open | 1 | 1 | 2 | 19.0 | 0.000 | 0.000 | 0.000 | 14.47 | -0.000 | max dev 0.00% | True | g3: 0.0+0.00 vs 51.3 (cap 85.5) |
| 7 | 38 | INNER/distinct | activated open | 1 | 4 | 3000991 | 17.0 | 0.048 | 0.143 | 0.092 | 1.94 | +0.050 | max dev 0.00% | True | g0: 0.2+0.14 vs 51.3 (cap 85.5) |
| 7 | 21 | INNER/distinct | activated open | 1 | 1 | 2 | 19.0 | 0.000 | 0.000 | 0.000 | 14.47 | -0.000 | max dev 0.00% | True | g2: 0.2+0.00 vs 51.3 (cap 85.5) |
| 7 | 28 | INNER/distinct | activated open | 1 | 4 | 800280 | 17.0 | 0.013 | 0.038 | 0.025 | 1.94 | +0.013 | max dev 0.00% | True | g2: 0.1+0.04 vs 51.3 (cap 85.5) |
| 7 | 35 | INNER/hash | activated open | 1 | 4 | 36478917 | 31.0 | 1.053 | 3.159 | 1.597 | 1.52 | +1.562 | max dev 0.00% | True | g3: 1.5+3.16 vs 51.3 (cap 85.5) |
| 8 | 6 | INNER/distinct | activated open | 1 | 1 | 25 | 19.4 | 0.000 | 0.000 | 0.000 | 2.58 | +0.000 | max dev 0.00% | True | g0: 0.0+0.00 vs 51.3 (cap 85.5) |
| 8 | 47 | INNER/distinct | activated open | 1 | 4 | 2501911 | 15.1 | 0.035 | 0.105 | 0.072 | 2.06 | +0.033 | max dev 0.00% | True | g1: 0.1+0.11 vs 51.3 (cap 85.5) |
| 8 | 44 | INNER/distinct | activated open | 2 | 4 | 1332415 | 4.0 | 0.005 | 0.015 | 0.025 | 5.00 | -0.010 | max dev 0.00% | True | g2: 0.1+0.01 vs 51.3 (cap 85.5) |
| 8 | 19 | INNER/distinct | activated open | 2 | 1 | 1 | 4.0 | 0.000 | 0.000 | 0.000 | 129.00 | -0.000 | max dev 0.00% | True | g3: 0.1+0.00 vs 51.3 (cap 85.5) |
| 8 | 27 | INNER/distinct | activated open | 1 | 1 | 5 | 8.0 | 0.000 | 0.000 | 0.000 | 13.80 | -0.000 | max dev 0.00% | True | g3: 0.1+0.00 vs 51.3 (cap 85.5) |
| 8 | 34 | INNER/distinct | activated open | 1 | 4 | 30002171 | 12.0 | 0.335 | 1.006 | 0.782 | 2.33 | +0.224 | max dev 0.00% | True | g2: 0.5+1.01 vs 51.3 (cap 85.5) |
| 8 | 41 | INNER/distinct | activated open | 1 | 4 | 91139462 | 22.0 | 1.867 | 5.602 | 3.225 | 1.73 | +2.377 | max dev 0.00% | True | g0: 0.7+5.60 vs 51.3 (cap 85.5) |
| 9 | 32 | INNER/distinct | activated open | 1 | 4 | 375018132 | 10.0 | 3.493 | 10.478 | 9.081 | 2.60 | +1.397 | max dev 0.00% | True | g0: 4.9+10.48 vs 51.3 (cap 85.5) |
| 9 | 9 | INNER/distinct | activated open | 1 | 1 | 25 | 19.4 | 0.000 | 0.000 | 0.000 | 2.58 | +0.000 | max dev 0.00% | True | g0: 10.6+0.00 vs 51.3 (cap 85.5) |
| 9 | 22 | INNER/distinct | activated open | 1 | 4 | 10000000 | 15.1 | 0.140 | 0.421 | 0.289 | 2.06 | +0.132 | max dev 0.00% | True | g0: 10.6+0.42 vs 51.3 (cap 85.5) |
| 9 | 19 | INNER/distinct | activated open | 2 | 4 | 10870459 | 4.0 | 0.040 | 0.121 | 0.202 | 5.00 | -0.081 | max dev 0.00% | True | g3: 7.2+0.12 vs 51.3 (cap 85.5) |
| 9 | 29 | INNER/hash | activated open | 1 | 4 | 43481836 | 23.1 | 0.935 | 2.804 | 1.583 | 1.69 | +1.221 | max dev 0.00% | True | g3: 7.5+2.80 vs 51.3 (cap 85.5) |
| 10 | 25 | INNER/distinct | activated open | 1 | 4 | 25 | 19.4 | 0.000 | 0.000 | 0.000 | 2.58 | +0.000 | max dev 0.00% | True | g0: 0.0+0.00 vs 51.3 (cap 85.5) |
| 10 | 10 | INNER/distinct | activated open | 1 | 4 | 14343159 | 12.0 | 0.160 | 0.481 | 0.374 | 2.33 | +0.107 | max dev 0.00% | True | g1: 0.3+0.48 vs 51.3 (cap 85.5) |
| 10 | 21 | INNER/distinct | activated open | 1 | 4 | 11133249 | 20.0 | 0.207 | 0.622 | 0.373 | 1.80 | +0.249 | max dev 0.00% | True | g1: 0.4+0.62 vs 51.3 (cap 85.5) |
| 11 | 7 | INNER/distinct | activated open | 1 | 1 | 1 | 4.0 | 0.000 | 0.000 | 0.000 | 129.00 | -0.000 | max dev 0.00% | True | g2: 0.0+0.00 vs 51.3 (cap 85.5) |
| 11 | 14 | INNER/distinct | activated open | 1 | 4 | 399948 | 12.0 | 0.004 | 0.013 | 0.010 | 2.33 | +0.003 | max dev 0.00% | True | g3: 0.0+0.01 vs 51.3 (cap 85.5) |
| 11 | 28 | INNER/distinct | activated open | 1 | 1 | 1 | 4.0 | 0.000 | 0.000 | 0.000 | 129.00 | -0.000 | max dev 0.00% | True | g0: 0.0+0.00 vs 51.3 (cap 85.5) |
| 11 | 35 | INNER/distinct | activated open | 1 | 4 | 399948 | 12.0 | 0.004 | 0.013 | 0.010 | 2.33 | +0.003 | max dev 0.00% | True | g2: 0.0+0.01 vs 51.3 (cap 85.5) |
| 12 | 8 | INNER/hash | activated open | 1 | 4 | 31165956 | 18.0 | 0.522 | 1.567 | 0.987 | 1.89 | +0.581 | max dev 0.00% | True | g1: 0.2+1.57 vs 51.3 (cap 85.5) |
| 14 | 6 | INNER/distinct | activated open | 1 | 4 | 50010448 | 28.6 | 1.461 | 3.996 | 2.077 | 1.56 | +1.918 | max dev 9.67% | True | g3: 4.2+4.38 vs 51.3 (cap 85.5) |
| 15 | 13 | INNER/hash | activated open | 1 | 4 | 1 | 16.0 | 0.000 | 0.000 | 0.000 | 65.00 | -0.000 | max dev 0.00% | True | g3: 0.0+0.00 vs 51.3 (cap 85.5) |
| 15 | 19 | INNER/hash | activated open | 1 | 1 | 1 | 36.0 | 0.000 | 0.000 | 0.000 | 29.44 | -0.000 | max dev 0.00% | True | g1: 0.0+0.00 vs 51.3 (cap 85.5) |
| 16 | 11 | INNER/distinct | activated open | 1 | 2 | 29700215 | 41.7 | 1.152 | 3.457 | 1.595 | 1.38 | +1.862 | max dev 0.00% | True | g3: 0.6+3.46 vs 51.3 (cap 85.5) |
| 17 | 7 | INNER/distinct | activated open | 1 | 4 | 200585 | 4.0 | 0.001 | 0.002 | 0.004 | 5.00 | -0.001 | max dev 0.00% | True | g1: 0.0+0.00 vs 51.3 (cap 85.5) |
| 17 | 21 | - | closed build_layout_pending | 0 | - | - | - | 0.000 | 0.000 | no BUILD_PROBE table built | - | - | - | - |  |

totals: {'iters': 17, 'fail': 0, 'activated open': 41, 'closed build_layout_pending': 2, 'under>1MiB': 4}

## q15-q22 (label p22b_rall; q15-17 are a second sample)
| q | join | type/table | verdict | ev | parts | rows/part | B/row | routed GiB/GPU (max) | charge 3B | measured need (B + table) | need/B | charge - need | routed==build bytes | placed GPU == build GPU | used+demand vs stop (worst GPU) |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 15 | 13 | INNER/hash | activated open | 1 | 4 | 1 | 16.0 | 0.000 | 0.000 | 0.000 | 65.00 | -0.000 | max dev 0.00% | True | g3: 0.0+0.00 vs 51.3 (cap 85.5) |
| 15 | 19 | INNER/hash | activated open | 1 | 1 | 1 | 36.0 | 0.000 | 0.000 | 0.000 | 29.44 | -0.000 | max dev 0.00% | True | g1: 0.0+0.00 vs 51.3 (cap 85.5) |
| 16 | 11 | INNER/distinct | activated open | 1 | 2 | 29700215 | 41.7 | 1.152 | 3.457 | 1.595 | 1.38 | +1.862 | max dev 0.00% | True | g3: 0.6+3.46 vs 51.3 (cap 85.5) |
| 17 | 7 | INNER/distinct | activated open | 1 | 4 | 200585 | 4.0 | 0.001 | 0.002 | 0.004 | 5.00 | -0.001 | max dev 0.00% | True | g1: 0.0+0.00 vs 51.3 (cap 85.5) |
| 17 | 21 | - | closed build_layout_pending | 0 | - | - | - | 0.000 | 0.000 | no BUILD_PROBE table built | - | - | - | - |  |
| 18 | 17 | INNER/distinct | activated open | 1 | 4 | 37504585 | 30.0 | 1.048 | 3.144 | 1.607 | 1.53 | +1.536 | max dev 0.00% | True | g1: 4.2+3.14 vs 51.3 (cap 85.5) |
| 18 | 14 | SEMI/filtered | activated open | 1 | 4 | 63430 | 8.0 | 0.000 | 0.001 | 0.001 | 3.00 | -0.000 | max dev 0.00% | True | g2: 1.0+0.00 vs 51.3 (cap 85.5) |
| 18 | 24 | INNER/distinct | activated open | 1 | 4 | 63430 | 40.0 | 0.002 | 0.007 | 0.003 | 1.40 | +0.004 | max dev 0.00% | True | g0: 0.0+0.01 vs 51.3 (cap 85.5) |
| 19 | 9 | INNER/distinct | activated open | 1 | 4 | 480774 | 27.8 | 0.012 | 0.037 | 0.020 | 1.58 | +0.018 | max dev 0.00% | True | g3: 0.0+0.04 vs 51.3 (cap 85.5) |
| 20 | 7 | INNER/distinct | activated open | 1 | 1 | 1 | 4.0 | 0.000 | 0.000 | 0.000 | 129.00 | -0.000 | max dev 0.00% | True | g3: 0.0+0.00 vs 51.3 (cap 85.5) |
| 20 | 18 | SEMI/filtered | activated open | 1 | 3 | 2174140 | 4.0 | 0.008 | 0.024 | 0.040 | 5.00 | -0.016 | max dev 0.00% | True | g2: 0.0+0.02 vs 51.3 (cap 85.5) |
| 20 | 31 | SEMI/filtered | activated open | 1 | 4 | 347054 | 8.0 | 0.003 | 0.008 | 0.008 | 3.00 | -0.000 | max dev 0.00% | True | g2: 0.0+0.01 vs 51.3 (cap 85.5) |
| 20 | 46 | - | closed build_layout_pending | 0 | - | - | - | 0.000 | 0.000 | no BUILD_PROBE table built | - | - | - | - |  |
| 21 | 7 | INNER/distinct | activated open | 1 | 1 | 1 | 4.0 | 0.000 | 0.000 | 0.000 | 129.00 | -0.000 | max dev 0.00% | True | g1: 0.0+0.00 vs 51.3 (cap 85.5) |
| 21 | 21 | INNER/distinct | activated open | 1 | 4 | 399867 | 30.0 | 0.011 | 0.034 | 0.017 | 1.53 | +0.016 | max dev 0.00% | True | g2: 0.0+0.03 vs 51.3 (cap 85.5) |
| 21 | 18 | INNER/distinct | activated open | 1 | 4 | 182706545 | 8.0 | 1.361 | 4.084 | 4.084 | 3.00 | -0.000 | max dev 0.00% | True | g3: 2.2+4.08 vs 51.3 (cap 85.5) |
| 21 | 33 | SEMI/filtered | activated open | 1 | 4 | 69665236 | 8.0 | 0.519 | 1.557 | 1.557 | 3.00 | -0.000 | max dev 0.00% | True | g3: 0.8+1.56 vs 51.3 (cap 85.5) |
| 21 | 42 | LEFT/hash | activated open | 1 | 4 | 17421911 | 32.0 | 0.519 | 1.558 | 0.779 | 1.50 | +0.778 | max dev 0.00% | True | g3: 1.2+1.56 vs 51.3 (cap 85.5) |
| 22 | 28 | SEMI/filtered | activated open | 1 | 2 | 19092648 | 4.0 | 0.071 | 0.213 | 0.356 | 5.00 | -0.142 | max dev 0.00% | True | g0: 0.6+0.21 vs 51.3 (cap 85.5) |
| 22 | 33 | ANTI/filtered | activated open | 1 | 4 | 47772855 | 4.0 | 0.178 | 0.534 | 0.890 | 5.00 | -0.356 | max dev 0.00% | True | g0: 0.6+0.53 vs 51.3 (cap 85.5) |

totals: {'iters': 8, 'fail': 0, 'activated open': 18, 'under>1MiB': 4, 'closed build_layout_pending': 2}

## iteration 1
totals: {'iters': 17, 'fail': 0, 'activated open': 41, 'closed build_layout_pending': 2, 'under>1MiB': 4}
totals: {'iters': 8, 'fail': 0, 'activated open': 18, 'under>1MiB': 4, 'closed build_layout_pending': 2}
