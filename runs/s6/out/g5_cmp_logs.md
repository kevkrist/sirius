| q | windows | DF keys tip / arm | key set equal | kept-line classes (N of M ran, complete) equal; line counts tip / arm | kept X/Y tip | kept X/Y arm | DYNAMIC_FILTER rows in/out equal | rows PRODUCED by every operator equal (inputs of CONCAT are logged per task and vary) | filtered scan pipelines whose first task precedes a later publication (tip / arm) | min gap last publication -> first task of a filtered scan started after it, ms (tip / arm) |
|---|---|---|---|---|---|---|---|---|---|---|
| 1 | ok / ok | 0 / 0 | True | True [] / [] | 0/0 | 0/0 | True (0 ops) | True | 0 / 0 | None / None |
| 2 | ok / ok | 6 / 6 | True | True [(('1', '2', 'false'), 4)] / [(('1', '2', 'false'), 4)] | 3199708/800000000 | 3199708/800000000 | True (5 ops) | True | 5 / 5 | 1 / 0 |
| 3 | ok / ok | 2 / 2 | True | True [(('1', '1', 'true'), 24)] / [(('1', '1', 'true'), 20)] | 160514096/1927817321 | 157344094/1629641168 | True (2 ops) | True | 1 / 1 | 56 / 27 |
| 4 | ok / ok | 1 / 1 | True | True [(('1', '1', 'true'), 16)] / [(('1', '1', 'true'), 16)] | 153973596/3897884974 | 153973596/3897884974 | True (1 ops) | True | 0 / 0 | 55 / 55 |
| 5 | ok / ok | 4 / 4 | True | True [(('1', '1', 'true'), 24)] / [(('1', '1', 'true'), 20)] | 146228618/2607352286 | 128617198/2049906106 | True (4 ops) | True | 3 / 3 | 0 / 0 |
| 6 | ok / ok | 0 / 0 | True | True [] / [] | 0/0 | 0/0 | True (0 ops) | True | 0 / 0 | None / None |
| 7 | ok / ok | 5 / 5 | True | True [(('1', '1', 'true'), 18), (('1', '2', 'false'), 5)] / [(('1', '1', 'true'), 16), (('1', '2', 'false'), 5)] | 182211392/2254690081 | 176265017/2180355995 | True (4 ops) | True | 3 / 3 | 8 / 9 |
| 8 | ok / ok | 5 / 5 | True | True [(('1', '1', 'true'), 24)] / [(('1', '1', 'true'), 20)] | 134654937/2563153145 | 131397067/2073807742 | True (4 ops) | True | 3 / 3 | 0 / 0 |
| 9 | ok / ok | 3 / 3 | True | True [(('1', '1', 'true'), 4), (('1', '2', 'false'), 16)] / [(('1', '1', 'true'), 4), (('1', '2', 'false'), 11)] | 1592547786/2365969860 | 1108804002/1876632025 | True (2 ops) | True | 1 / 1 | 17 / 14 |
| 10 | ok / ok | 2 / 2 | True | True [(('1', '1', 'true'), 16)] / [(('1', '1', 'true'), 12)] | 41975755/533433385 | 31483178/400068161 | True (2 ops) | True | 1 / 1 | 34 / 25 |
| 11 | ok / ok | 4 / 4 | True | True [(('1', '1', 'true'), 12)] / [(('1', '1', 'true'), 12)] | 64791576/1620000000 | 64791576/1620000000 | True (4 ops) | False diff: SORT_PARTITION(47) in 234719/233816 out 234719/233816; SORT_SAMPLE(46) in 234719/233816 out 234719/233816 | 3 / 3 | 9 / 8 |
| 12 | ok / ok | 1 / 1 | True | True [(('1', '1', 'true'), 8)] / [(('1', '1', 'true'), 8)] | 30639256/1500000000 | 30639256/1500000000 | True (1 ops) | True | 0 / 0 | 49 / 17 |
| 13 | ok / ok | 0 / 0 | True | True [] / [] | 0/0 | 0/0 | True (0 ops) | True | 0 / 0 | None / None |
| 14 | ok / ok | 0 / 0 | True | True [] / [] | 0/0 | 0/0 | True (0 ops) | True | 0 / 0 | None / None |
| 15 | ok / ok | 0 / 0 | True | True [] / [] | 0/0 | 0/0 | True (0 ops) | True | 0 / 0 | None / None |
| 16 | ok / ok | 1 / 1 | True | True [(('1', '1', 'true'), 2)] / [(('1', '1', 'true'), 2)] | 119695852/800000000 | 119695852/800000000 | True (1 ops) | False diff: SORT_PARTITION(23) in 6974/6937 out 6974/6937; SORT_SAMPLE(22) in 6974/6937 out 6974/6937 | 0 / 0 | 116 / 42 |
| 17 | ok / ok | 1 / 1 | True | True [(('1', '1', 'true'), 16)] / [(('1', '1', 'true'), 15)] | 3139534/3131945555 | 2943455/2936176688 | True (1 ops) | True | 0 / 0 | 185 / 124 |
| 18 | ok / ok | 2 / 2 | True | True [(('1', '1', 'true'), 26)] / [(('1', '1', 'true'), 22)] | 355645/5431925084 | 282656/4448958530 | True (2 ops) | True | 1 / 1 | 25 / 23 |
| 19 | ok / ok | 1 / 1 | True | True [(('1', '1', 'true'), 16)] / [(('1', '1', 'true'), 12)] | 714288/297867837 | 535761/223400647 | True (1 ops) | True | 0 / 0 | 124 / 83 |
| 20 | ok / ok | 7 / 7 | True | True [(('1', '2', 'false'), 34)] / [(('1', '2', 'false'), 34)] | 53081538/1710220849 | 53081538/1710220849 | True (6 ops) | True | 4 / 4 | 11 / 10 |
| 21 | ok / ok | 4 / 4 | True | True [(('1', '1', 'true'), 33)] / [(('1', '1', 'true'), 25)] | 307943009/6239838310 | 231044412/4682349046 | True (3 ops) | True | 2 / 2 | 15 / 15 |
| 22 | ok / ok | 1 / 1 | True | True [] / [] | 0/0 | 0/0 | True (1 ops) | True | 0 / 0 | 81 / 78 |
queries with any difference: 2
