| q | join | site | kinds | n | Publishing Task ms med | site union ms med | pub @ms med | site start -> first primary scan created ms med | consumer scans: min(created - pub) ms / min(first start - pub) ms / tasks started before pub (sum over iters) |
|---|---|---|---|---|---|---|---|---|---|
| 2 | 7 | PARTITION(1) | small_in_list | 4 | 0.2 | 0.2 | 1 | 0.5 | GPU_SCAN(3): +0.3 / +0.3 / 0 |
| 2 | 15 | PARTITION(9) | small_in_list | 4 | 0.2 | 0.2 | 3 | 0.7 | GPU_SCAN(11): +0.3 / +0.4 / 0 |
| 2 | 25 | PARTITION(19) | hash_in_list | 4 | 1.6 | 1.6 | 75 | 3.3 | GPU_SCAN(21): +1.7 / +1.7 / 0 |
| 2 | 28 | PARTITION(16) | hash_in_list | 4 | 3.2 | 3.2 | 38 | 41.2 | GPU_SCAN(21): +37.5 / +37.6 / 0 |
| 2 | 42 | PARTITION(32) | none+none | 4 | 4.2 | 4.2 | 129 | - |  |
| 3 | 8 | PARTITION(2) | bloom | 4 | 2.9 | 2.9 | 9 | 14.4 | GPU_SCAN(4): +11.3 / +11.4 / 0 |
| 3 | 15 | PARTITION(9) | bloom | 4 | 20.0 | 20.1 | 139 | 131.1 | GPU_SCAN(11): +107.7 / +107.7 / 0 |
| 4 | 9 | BUILD_FILTER(1) | bloom | 4 | 7.1 | 7.1 | 48 | 26.2 | GPU_SCAN(4): +18.9 / +18.9 / 0 |
| 5 | 10 | PARTITION(4) | small_in_list | 4 | 0.3 | 0.3 | 11 | 0.5 | GPU_SCAN(6): +0.3 / +0.3 / 0 |
| 5 | 18 | PARTITION(12) | small_in_list | 4 | 0.3 | 0.3 | 12 | 0.7 | GPU_SCAN(14): +0.4 / +0.4 / 0 |
| 5 | 25 | PARTITION(19) | bloom | 4 | 2.9 | 2.9 | 25 | 51.9 | GPU_SCAN(21): +48.4 / +48.5 / 0 |
| 5 | 32 | PARTITION(26) | bloom | 4 | 5.3 | 5.3 | 186 | 61.2 | GPU_SCAN(28): +50.5 / +50.6 / 0 |
| 7 | 9 | PARTITION(3) | small_in_list | 4 | 0.3 | 0.3 | 2 | 0.7 | GPU_SCAN(5): +0.4 / +0.4 / 0 |
| 7 | 21 | PARTITION(15) | small_in_list | 4 | 0.3 | 0.3 | 16 | 0.7 | GPU_SCAN(17): +0.4 / +0.4 / 0 |
| 7 | 28 | PARTITION(22) | hash_in_list | 4 | 1.5 | 1.5 | 20 | 2.9 | GPU_SCAN(24): +1.4 / +1.4 / 0 |
| 7 | 35 | PARTITION(29) | bloom | 4 | 26.7 | 26.7 | 540 | 79.7 | GPU_SCAN(31): +50.7 / +50.7 / 0 |
| 7 | 38 | PARTITION(10) | bloom | 4 | 3.2 | 3.2 | 11 | 585.0 | GPU_SCAN(17)*: +5.8 / +5.9 / 0; GPU_SCAN(24)*: +10.4 / +10.4 / 0; GPU_SCAN(31): +580.2 / +580.3 / 0 |
| 8 | 19 | PARTITION(13) | small_in_list | 4 | 0.3 | 0.3 | 18 | 0.5 | GPU_SCAN(15): +0.2 / +0.3 / 0 |
| 8 | 27 | PARTITION(21) | small_in_list | 4 | 0.3 | 0.3 | 20 | 0.6 | GPU_SCAN(23): +0.3 / +0.3 / 0 |
| 8 | 34 | PARTITION(28) | bloom | 4 | 2.9 | 2.9 | 29 | 31.8 | GPU_SCAN(30): +28.7 / +28.7 / 0 |
| 8 | 44 | PARTITION(10) | hash_in_list | 4 | 2.3 | 2.3 | 17 | 243.6 | GPU_SCAN(15)*: +1.9 / +1.9 / 0; GPU_SCAN(23)*: +3.4 / +3.4 / 0; GPU_SCAN(30)*: +41.0 / +41.1 / 0; GPU_SCAN(37): +237.3 / +237.3 / 0 |
| 9 | 19 | PARTITION(13) | bloom | 4 | 1.9 | 1.9 | 376 | 4.7 | GPU_SCAN(15): +2.4 / +2.5 / 0 |
| 9 | 29 | PARTITION(23) | bloom+bloom | 4 | 9.9 | 9.9 | 442 | 61.4 | GPU_SCAN(25): +50.5 / +50.5 / 0 |
| 10 | 10 | PARTITION(4) | bloom | 4 | 7.8 | 7.8 | 92 | 17.0 | GPU_SCAN(6): +8.4 / +8.5 / 0 |
| 10 | 21 | PARTITION(15) | bloom | 4 | 6.2 | 6.2 | 409 | 6.9 | GPU_SCAN(17): +0.7 / +0.7 / 0 |
| 11 | 7 | PARTITION(1) | small_in_list | 4 | 0.2 | 0.2 | 1 | 0.6 | GPU_SCAN(3): +0.3 / +0.3 / 0 |
| 11 | 14 | PARTITION(8) | hash_in_list | 4 | 0.9 | 0.9 | 4 | 1.5 | GPU_SCAN(10): +0.7 / +0.7 / 0 |
| 11 | 28 | PARTITION(22) | small_in_list | 4 | 0.2 | 0.2 | 64 | 0.5 | GPU_SCAN(24): +0.2 / +0.3 / 0 |
| 11 | 35 | PARTITION(29) | hash_in_list | 4 | 0.8 | 0.8 | 66 | 1.5 | GPU_SCAN(31): +0.6 / +0.6 / 0 |
| 12 | 8 | PARTITION(2) | bloom | 4 | 3.4 | 3.8 | 615 | 34.0 | GPU_SCAN(4): +30.0 / +30.1 / 0 |
| 16 | 11 | PARTITION(5) | bloom | 4 | 3.3 | 3.3 | 57 | 66.3 | GPU_SCAN(7): +60.9 / +60.9 / 0 |
| 17 | 7 | PARTITION(1) | hash_in_list | 4 | 0.6 | 0.6 | 9 | 1.1 | GPU_SCAN(3): +0.4 / +0.5 / 0 |
| 18 | 14 | PARTITION(8) | hash_in_list | 4 | 1.0 | 1.3 | 796 | 3.6 | GPU_SCAN(10): +2.3 / +2.3 / 0 |
| 18 | 24 | PARTITION(18) | hash_in_list | 4 | 0.5 | 0.5 | 949 | 2.1 | GPU_SCAN(20): +1.6 / +1.6 / 0 |
| 19 | 9 | PARTITION(2) | hash_in_list | 4 | 1.1 | 1.1 | 34 | 3.1 | GPU_SCAN(4): +1.9 / +1.9 / 0 |
| 20 | 7 | PARTITION(1) | small_in_list | 4 | 0.3 | 0.3 | 2 | 0.6 | GPU_SCAN(3): +0.3 / +0.3 / 0 |
| 20 | 18 | PARTITION(12) | bloom | 4 | 0.6 | 0.6 | 124 | 1.6 | GPU_SCAN(14): +0.8 / +0.9 / 0 |
| 20 | 31 | PARTITION(25) | hash_in_list+hash_in_list | 4 | 1.4 | 1.4 | 183 | 1.9 | GPU_SCAN(27): +0.5 / +0.6 / 0 |
| 20 | 46 | PARTITION(38) | none+none | 4 | 0.0 | 0.0 | 730 | - |  |
| 20 | 50 | BUILD_FILTER(8) | hash_in_list | 4 | 0.9 | 0.9 | 16 | 110.6 | GPU_SCAN(14): +84.4 / +84.4 / 0; GPU_SCAN(27)*: +148.8 / +148.8 / 0 |
| 21 | 7 | PARTITION(1) | small_in_list | 4 | 0.3 | 0.3 | 3 | 0.6 | GPU_SCAN(3): +0.3 / +0.3 / 0 |
| 21 | 21 | PARTITION(8) | hash_in_list | 4 | 0.9 | 0.9 | 15 | 121.6 | GPU_SCAN(13): +117.2 / +117.3 / 0 |
| 21 | 33 | PARTITION(27) | bloom | 4 | 8.6 | 8.6 | 599 | 37.3 | GPU_SCAN(29): +26.9 / +27.0 / 0 |
| 22 | 28 | PARTITION(22) | bloom | 4 | 2.4 | 2.4 | 190 | 6.3 | GPU_SCAN(24): +3.8 / +3.9 / 0 |

join-instances 176, consumer scan tasks started before publication: 0
