| q | join | site | kinds | n | Publishing Task ms med | site union ms med | pub @ms med | site start -> first primary scan created ms med | consumer scans: min(created - pub) ms / min(first start - pub) ms / tasks started before pub (sum over iters) |
|---|---|---|---|---|---|---|---|---|---|
| 2 | 7 | PARTITION(1) | small_in_list | 4 | 0.2 | 0.2 | 1 | 0.3 | GPU_SCAN(3): +0.1 / +0.1 / 0 |
| 2 | 15 | PARTITION(9) | small_in_list | 4 | 0.2 | 0.2 | 3 | 0.3 | GPU_SCAN(11): +0.1 / +0.1 / 0 |
| 2 | 25 | PARTITION(19) | hash_in_list | 4 | 1.8 | 1.8 | 49 | 1.9 | GPU_SCAN(21): +0.1 / +0.1 / 0 |
| 2 | 28 | PARTITION(16) | hash_in_list | 4 | 3.2 | 3.2 | 38 | 14.7 | GPU_SCAN(21): +11.4 / +11.4 / 0 |
| 2 | 42 | PARTITION(32) | none+none | 4 | 4.3 | 4.3 | 104 | - |  |
| 3 | 8 | PARTITION(2) | bloom | 4 | 2.9 | 2.9 | 8 | 3.0 | GPU_SCAN(4): +0.0 / +0.1 / 0 |
| 3 | 15 | PARTITION(9) | bloom | 4 | 20.0 | 20.1 | 127 | 20.1 | GPU_SCAN(11): +0.1 / +0.1 / 0 |
| 4 | 9 | BUILD_FILTER(1) | bloom | 4 | 7.0 | 7.0 | 48 | 26.4 | GPU_SCAN(4): +18.5 / +18.5 / 0 |
| 5 | 10 | PARTITION(4) | small_in_list | 4 | 0.6 | 0.6 | 4 | 0.7 | GPU_SCAN(6): +0.1 / +0.2 / 0 |
| 5 | 18 | PARTITION(12) | small_in_list | 4 | 0.3 | 0.3 | 7 | 0.4 | GPU_SCAN(14): +0.1 / +0.1 / 0 |
| 5 | 25 | PARTITION(19) | bloom | 4 | 2.9 | 2.9 | 20 | 2.9 | GPU_SCAN(21): +0.0 / +0.1 / 0 |
| 5 | 32 | PARTITION(26) | bloom | 4 | 5.3 | 5.3 | 159 | 5.4 | GPU_SCAN(28): +0.1 / +0.1 / 0 |
| 7 | 9 | PARTITION(3) | small_in_list | 4 | 0.3 | 0.3 | 2 | 0.4 | GPU_SCAN(5): +0.1 / +0.2 / 0 |
| 7 | 21 | PARTITION(15) | small_in_list | 4 | 0.3 | 0.3 | 12 | 0.5 | GPU_SCAN(17): +0.1 / +0.2 / 0 |
| 7 | 28 | PARTITION(22) | hash_in_list | 4 | 1.6 | 1.6 | 16 | 1.8 | GPU_SCAN(24): +0.1 / +0.2 / 0 |
| 7 | 35 | PARTITION(29) | bloom | 4 | 26.3 | 26.3 | 534 | 26.4 | GPU_SCAN(31): +0.1 / +0.1 / 0 |
| 7 | 38 | PARTITION(10) | bloom | 4 | 3.2 | 3.2 | 11 | 527.1 | GPU_SCAN(17)*: +1.4 / +1.4 / 0; GPU_SCAN(24)*: +5.2 / +5.2 / 0; GPU_SCAN(31): +523.1 / +523.2 / 0 |
| 8 | 19 | PARTITION(13) | small_in_list | 4 | 0.2 | 0.2 | 15 | 0.3 | GPU_SCAN(15): +0.1 / +0.1 / 0 |
| 8 | 27 | PARTITION(21) | small_in_list | 4 | 0.2 | 0.2 | 16 | 0.3 | GPU_SCAN(23): +0.1 / +0.1 / 0 |
| 8 | 34 | PARTITION(28) | bloom | 4 | 2.9 | 2.9 | 25 | 2.9 | GPU_SCAN(30): +0.0 / +0.1 / 0 |
| 8 | 44 | PARTITION(10) | hash_in_list | 4 | 2.3 | 2.3 | 14 | 127.6 | GPU_SCAN(15)*: +1.2 / +1.3 / 0; GPU_SCAN(23)*: +2.5 / +2.5 / 0; GPU_SCAN(30)*: +11.4 / +11.4 / 0; GPU_SCAN(37): +125.2 / +125.2 / 0 |
| 9 | 19 | PARTITION(13) | bloom | 4 | 7.4 | 7.4 | 253 | 7.4 | GPU_SCAN(15): +0.0 / +0.1 / 0 |
| 9 | 29 | PARTITION(23) | bloom+bloom | 4 | 16.7 | 16.7 | 341 | 16.7 | GPU_SCAN(25): +0.0 / +0.1 / 0 |
| 10 | 10 | PARTITION(4) | bloom | 4 | 7.9 | 7.9 | 92 | 8.0 | GPU_SCAN(6): +0.1 / +0.1 / 0 |
| 10 | 21 | PARTITION(15) | bloom | 4 | 6.2 | 6.2 | 404 | 6.3 | GPU_SCAN(17): +0.1 / +0.1 / 0 |
| 11 | 7 | PARTITION(1) | small_in_list | 4 | 0.3 | 0.3 | 2 | 0.4 | GPU_SCAN(3): +0.1 / +0.2 / 0 |
| 11 | 14 | PARTITION(8) | hash_in_list | 4 | 0.8 | 0.8 | 4 | 1.0 | GPU_SCAN(10): +0.1 / +0.2 / 0 |
| 11 | 28 | PARTITION(22) | small_in_list | 4 | 0.2 | 0.2 | 63 | 0.3 | GPU_SCAN(24): +0.1 / +0.1 / 0 |
| 11 | 35 | PARTITION(29) | hash_in_list | 4 | 0.9 | 0.9 | 66 | 1.0 | GPU_SCAN(31): +0.1 / +0.1 / 0 |
| 12 | 8 | PARTITION(2) | bloom | 4 | 3.4 | 3.8 | 615 | 4.0 | GPU_SCAN(4): +0.2 / +0.2 / 0 |
| 16 | 11 | PARTITION(5) | bloom | 4 | 3.2 | 3.2 | 57 | 3.3 | GPU_SCAN(7): +0.1 / +0.1 / 0 |
| 17 | 7 | PARTITION(1) | hash_in_list | 4 | 0.6 | 0.6 | 9 | 0.8 | GPU_SCAN(3): +0.1 / +0.2 / 0 |
| 18 | 14 | PARTITION(8) | hash_in_list | 4 | 1.0 | 1.3 | 714 | 1.5 | GPU_SCAN(10): +0.2 / +0.3 / 0 |
| 18 | 24 | PARTITION(18) | hash_in_list | 4 | 0.6 | 0.6 | 867 | 0.7 | GPU_SCAN(20): +0.1 / +0.2 / 0 |
| 19 | 9 | PARTITION(2) | hash_in_list | 4 | 1.2 | 1.2 | 34 | 1.3 | GPU_SCAN(4): +0.1 / +0.2 / 0 |
| 20 | 7 | PARTITION(1) | small_in_list | 4 | 0.3 | 0.3 | 2 | 0.3 | GPU_SCAN(3): +0.1 / +0.1 / 0 |
| 20 | 18 | PARTITION(12) | bloom | 4 | 0.6 | 0.6 | 123 | 0.7 | GPU_SCAN(14): +0.0 / +0.1 / 0 |
| 20 | 31 | PARTITION(25) | hash_in_list+hash_in_list | 4 | 1.4 | 1.4 | 182 | 1.5 | GPU_SCAN(27): +0.1 / +0.2 / 0 |
| 20 | 46 | PARTITION(38) | none+none | 4 | 0.0 | 0.0 | 727 | - |  |
| 20 | 50 | BUILD_FILTER(8) | hash_in_list | 4 | 0.9 | 0.9 | 16 | 108.2 | GPU_SCAN(14): +83.4 / +83.5 / 0; GPU_SCAN(27)*: +147.5 / +147.5 / 0 |
| 21 | 7 | PARTITION(1) | small_in_list | 4 | 0.2 | 0.2 | 3 | 0.3 | GPU_SCAN(3): +0.1 / +0.1 / 0 |
| 21 | 21 | PARTITION(8) | hash_in_list | 4 | 0.9 | 0.9 | 14 | 42.6 | GPU_SCAN(13): +41.5 / +41.6 / 0 |
| 21 | 33 | PARTITION(27) | bloom | 4 | 8.7 | 8.7 | 552 | 8.7 | GPU_SCAN(29): +0.1 / +0.1 / 0 |
| 22 | 28 | PARTITION(22) | bloom | 4 | 2.4 | 2.4 | 189 | 2.4 | GPU_SCAN(24): +0.0 / +0.1 / 0 |

join-instances 176, consumer scan tasks started before publication: 0
