| shape | cpu s (hot) | base_pinned: result = cpu / s (hot) / status | all_pinned: result = cpu / s (hot) / status |
|---|---|---|---|
base_pinned: concurrent statements 16, not ok / result differs from the sequential pass: 0 []
all_pinned: concurrent statements 16, not ok / result differs from the sequential pass: 0 []
| nofilter_plan | 2.458 | same / 0.172 / ok,ok | same / 0.161 / ok,ok |
| declined_domain | 2.667 | same / 0.172 / ok,ok | same / 0.162 / ok,ok |
| selective | 0.855 | same / 0.052 / ok,ok | same / 0.046 / ok,ok |
| empty_build | 0.084 | same / 0.017 / ok,ok | same / 0.026 / ok,ok |
| empty_build_left | 0.039 | same / 0.014 / ok,ok | same / 0.014 / ok,ok |
| one_row_build | 0.229 | same / 0.016 / ok,ok | same / 0.016 / ok,ok |
| empty_probe | 0.102 | same / 0.015 / ok,ok | same / 0.016 / ok,ok |
| multi_filter_scan | 0.46 | same / 0.017 / ok,ok | same / 0.017 / ok,ok |
| multi_filter_3 | 0.211 | same / 0.028 / ok,ok | same / 0.018 / ok,ok |
| stacked4 | 0.689 | same / 0.052 / ok,ok | same / 0.043 / ok,ok |
| self_join | 0.072 | same / 0.015 / ok,ok | same / 0.015 / ok,ok |
| self_join_orders | 0.328 | same / 0.027 / ok,ok | same / 0.024 / ok,ok |
| limit10 | 0.147 | same / 0.048 / ok,ok | same / 0.042 / ok,ok |
| limit0 | 0.004 | same / 0.004 / ok,ok | same / 0.004 / ok,ok |
| limit_plain | 0.139 | same / 0.052 / ok,ok | same / 0.045 / ok,ok |
| limit_multi | 0.286 | same / 0.017 / ok,ok | same / 0.017 / ok,ok |
| semi_in | 0.501 | same / 0.025 / ok,ok | same / 0.026 / ok,ok |
| anti_notexists | 0.086 | same / 0.054 / ok,ok | same / 0.054 / ok,ok |
| mark_or | 0.063 | same / 0.015 / ok,ok | same / 0.015 / ok,ok |
| left_join | 0.524 | same / 0.03 / ok,ok | same / 0.027 / ok,ok |
| right_join | 0.212 | same / 0.019 / ok,ok | same / 0.019 / ok,ok |
| full_join | 0.084 | same / 0.086 / ok,ok | same / 0.088 / ok,ok |
| target_in_lower_build | 1.216 | same / 0.032 / ok,ok | same / 0.029 / ok,ok |
| union_probe | 0.636 | same / 0.044 / ok,ok | same / 0.038 / ok,ok |
| cte_shared | 0.395 | same / 0.028 / ok,ok | same / 0.028 / ok,ok |
| bushy | 0.488 | same / 0.031 / ok,ok | same / 0.029 / ok,ok |
| ineq_residual | 0.657 | same / 0.05 / ok,ok | same / 0.05 / ok,ok |
| agg_build | 0.072 | same / 0.026 / ok,ok | same / 0.026 / ok,ok |
| corr_scalar_delim | 0.186 | same / 0.018 / ok,ok | same / 0.025 / ok,ok |
| corr_exists_ineq | 0.592 | same / 0.034 / ok,ok | same / 0.034 / ok,ok |
| corr_agg_join | 5.743 | same / 1.23 / ok,ok | same / 1.098 / ok,ok |
| star4 | 0.297 | same / 0.029 / ok,ok | same / 0.029 / ok,ok |
| topn_join | 0.481 | same / 0.026 / ok,ok | same / 0.023 / ok,ok |
| window_probe | 0.763 | same / 0.05 / ok,ok | same / 0.045 / ok,ok |
| two_keys | 0.453 | same / 0.016 / ok,ok | same / 0.015 / ok,ok |
| null_keys_left_chain | 0.052 | same / 0.015 / ok,ok | same / 0.015 / ok,ok |
| string_key | 0.157 | same / 0.015 / ok,ok | same / 0.015 / ok,ok |
| zero_row_build_agg | 0.477 | same / 0.057 / ok,ok | same / 0.057 / ok,ok |
| zero_row_build_join | 0.084 | same / 0.016 / ok,ok | same / 0.017 / ok,ok |
| stacked_nofilter | 0.576 | same / 0.039 / ok,ok | same / 0.035 / ok,ok |
base_pinned: interrupts {'interrupted': 5, 'finished_before_interrupt': 10}; queries after an interrupt correct 16/16 (s: [0.052, 0.172, 0.052, 0.052, 0.17, 0.052, 0.051, 0.174, 0.052, 0.051, 0.172, 0.052, 0.052, 0.173, 0.053, 0.051]); HANG records []; closed True
all_pinned: interrupts {'interrupted': 5, 'finished_before_interrupt': 10}; queries after an interrupt correct 16/16 (s: [0.046, 0.162, 0.043, 0.046, 0.162, 0.043, 0.046, 0.158, 0.043, 0.045, 0.162, 0.044, 0.045, 0.164, 0.044, 0.046]); HANG records []; closed True
