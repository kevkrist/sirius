| cfg | q | arm | hot iters s | median | md5 | verdicts (all windows) | last window | resched/oom/downgr/err | peak GPU GiB |
|---|---|---|---|---|---|---|---|---|---|
| 20g | 3 | off | 0.75 0.75 0.74 0.74 | 0.75 | 1006f63e | {} | - | 0/0/198/0 | 17.9 |
| 20g | 3 | allset | 0.74 0.57 0.73 0.73 | 0.73 | 1006f63e | {'open': 6, 'memory_refused': 4} | j8:A(open,ev 1,dem 0.559,head 11.008) j15:C(memory_refused,ev 1,dem 11.872,head 10.313) | 0/0/200/0 | 17.9 |
| 20g | 9 | off | 1.91 2.02 1.86 1.78 | 1.89 | 3c0ffa71 | {} | - | 2/3/1228/0 | 18.6 |
| 20g | 9 | allset | 1.90 1.89 1.79 1.92 | 1.89 | 3c0ffa71 | {'memory_refused': 5, 'open': 20} | j32:C(memory_refused,ev 1,dem 20.195,head 6.323) j9:A(open,ev 1,dem 0.000,head 7.683) j22:A(open,ev 1,dem 0.421,head 7.543) j19:A(open,ev 1,dem 0.121,head 7.522) j29:A(open,ev 1,dem 5.527,head 7.421) | 2/3/1114/0 | 18.6 |
| 20g | 18 | off | 2.94 1.89 2.21 2.02 | 2.11 | 0143cbef | {} | - | 8/12/734/0 | 18.6 |
| 20g | 18 | allset | 2.54 2.08 2.02 1.98 | 2.05 | 0143cbef | {'open': 15} | j17:A(open,ev 1,dem 6.287,head 6.985) j14:A(open,ev 1,dem 0.003,head 11.174) j24:A(open,ev 1,dem 0.014,head 11.171) | 4/6/530/0 | 18.6 |
| 16g | 3 | off | 0.78 0.76 0.77 0.77 | 0.77 | 1006f63e | {} | - | 0/0/444/0 | 14.8 |
| 16g | 3 | allset | 0.77 0.76 0.76 0.76 | 0.76 | 1006f63e | {'open': 5, 'memory_refused': 5} | j8:A(open,ev 1,dem 0.335,head 8.773) j15:C(memory_refused,ev 1,dem 11.872,head 8.077) | 0/0/396/0 | 14.8 |
| 16g | 9 | off | 1.86 1.88 1.91 1.84 | 1.87 | 3c0ffa71 | {} | - | 0/0/431/0 | 14.9 |
| 16g | 9 | allset | 1.71 1.89 1.83 1.89 | 1.86 | 3c0ffa71 | {'open': 20, 'build_layout_pending': 5} | j9:A(open,ev 1,dem 0.000,head 5.215) j22:A(open,ev 1,dem 0.421,head 5.215) j19:A(open,ev 1,dem 0.121,head 5.053) j29:A(open,ev 1,dem 5.323,head 4.953) j32:C(build_layout_pending,ev 0,dem 0.000,head 0.000) | 0/0/501/0 | 14.9 |
| 16g | 18 | off | 2.14 2.01 1.98 2.02 | 2.01 | 0143cbef | {} | - | 6/9/1436/0 | 14.9 |
| 16g | 18 | allset | 2.32 2.12 2.13 2.03 | 2.13 | 0143cbef | {'open': 15} | j17:A(open,ev 1,dem 3.144,head 4.750) j14:A(open,ev 1,dem 0.003,head 8.939) j24:A(open,ev 1,dem 0.014,head 8.936) | 8/12/1474/0 | 14.9 |
| 12g | 3 | off | 0.81 0.81 0.79 0.78 | 0.80 | 1006f63e | {} | - | 0/0/852/0 | 11.2 |
| 12g | 3 | allset | 0.85 0.79 0.79 0.78 | 0.79 | 1006f63e | {'open': 6, 'memory_refused': 4} | j8:A(open,ev 1,dem 0.335,head 6.538) j15:C(memory_refused,ev 1,dem 11.872,head 5.842) | 0/0/646/0 | 11.2 |
| 12g | 9 | off | 1.99 1.94 1.98 1.99 | 1.98 | 3c0ffa71 | {} | - | 2/3/1063/0 | 11.2 |
| 12g | 9 | allset | 1.86 1.95 1.90 2.06 | 1.92 | 3c0ffa71 | {'open': 16, 'memory_refused': 4, 'build_layout_pending': 5} | j9:A(open,ev 1,dem 0.000,head 2.980) j22:A(open,ev 1,dem 0.421,head 2.840) j19:A(open,ev 1,dem 0.121,head 2.818) j29:C(memory_refused,ev 1,dem 5.527,head 2.718) j32:C(build_layout_pending,ev 0,dem 0.000,head 0.000) | 4/6/1131/0 | 11.2 |
| 12g | 18 | off | 17.24 17.12 17.54 17.44 | 17.34 | 0143cbef | {} | - | 1005/1530/2312/15 | 11.2 |
| 12g | 18 | allset | 17.69 17.55 17.63 17.76 | 17.66 | 0143cbef | {'open': 5} | j17:A(open,ev 1,dem 0.000,head 6.706) | 1005/1530/2320/15 | 11.2 |
| stop05 | 3 | off | 0.63 0.62 0.62 0.62 | 0.62 | 1006f63e | {} | - | 0/0/0/0 | 34.2 |
| stop05 | 3 | allset | 0.61 0.62 0.62 0.69 | 0.62 | 1006f63e | {'open': 5, 'memory_refused': 5} | j8:A(open,ev 1,dem 0.335,head 4.106) j15:C(memory_refused,ev 1,dem 5.709,head 3.410) | 0/0/0/0 | 34.2 |
| stop05 | 9 | off | 1.40 1.42 1.42 1.43 | 1.42 | 3c0ffa71 | {} | - | 0/0/0/0 | 38.6 |
| stop05 | 9 | allset | 1.43 1.42 1.40 1.41 | 1.42 | 3c0ffa71 | {'memory_refused': 12, 'open': 13} | j32:C(memory_refused,ev 1,dem 19.741,head 0.000) j9:A(open,ev 1,dem 0.000,head 0.781) j22:A(open,ev 1,dem 0.421,head 0.641) j19:A(open,ev 1,dem 0.121,head 0.601) j29:C(memory_refused,ev 1,dem 5.323,head 0.314) | 0/0/0/0 | 38.6 |
| stop05 | 18 | off | 1.17 1.10 1.10 1.10 | 1.10 | 0143cbef | {} | - | 0/0/0/0 | 46.2 |
| stop05 | 18 | allset | 1.10 1.11 1.10 1.09 | 1.10 | 0143cbef | {'memory_refused': 5, 'open': 10} | j17:C(memory_refused,ev 1,dem 3.144,head 0.083) j14:A(open,ev 1,dem 0.003,head 3.224) j24:A(open,ev 1,dem 0.014,head 4.269) | 0/0/0/0 | 44.1 |
