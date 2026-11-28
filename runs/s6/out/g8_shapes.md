base: concurrent statements 16, not ok / result differs from the sequential pass: 0 []
| shape | base s (hot) | all: result = base / s (hot) / status | filter: result = base / s (hot) / status | off: result = base / s (hot) / status |
|---|---|---|---|---|
all: concurrent statements 16, not ok / result differs from the sequential pass: 0 []
filter: concurrent statements 16, not ok / result differs from the sequential pass: 0 []
off: concurrent statements 16, not ok / result differs from the sequential pass: 0 []
| nofilter_plan | 0.663 | same / 0.496 / ok,ok | same / 0.661 / ok,ok | same / 0.664 / ok,ok |
| declined_domain | 0.607 | same / 0.562 / ok,ok | same / 0.558 / ok,ok | same / 0.607 / ok,ok |
| selective | 0.264 | same / 0.251 / ok,ok | same / 0.253 / ok,ok | same / 0.265 / ok,ok |
| empty_build | 0.168 | same / 0.166 / ok,ok | same / 0.165 / ok,ok | same / 0.166 / ok,ok |
| empty_build_left | 0.014 | same / 0.015 / ok,ok | same / 0.014 / ok,ok | same / 0.014 / ok,ok |
| one_row_build | 0.179 | same / 0.221 / ok,ok | same / 0.176 / ok,ok | same / 0.175 / ok,ok |
| empty_probe | 0.046 | same / 0.046 / ok,ok | same / 0.046 / ok,ok | same / 0.047 / ok,ok |
| multi_filter_scan | 0.135 | same / 0.132 / ok,ok | same / 0.134 / ok,ok | same / 0.134 / ok,ok |
| multi_filter_3 | 0.166 | same / 0.179 / ok,ok | same / 0.179 / ok,ok | same / 0.185 / ok,ok |
| stacked4 | 0.358 | same / 0.267 / ok,ok | same / 0.269 / ok,ok | same / 0.36 / ok,ok |
| self_join | 0.057 | same / 0.057 / ok,ok | same / 0.057 / ok,ok | same / 0.056 / ok,ok |
| self_join_orders | 0.232 | same / 0.234 / ok,ok | same / 0.239 / ok,ok | same / 0.233 / ok,ok |
| limit10 | 0.291 | same / 0.282 / ok,ok | same / 0.284 / ok,ok | same / 0.292 / ok,ok |
| limit0 | 0.005 | same / 0.005 / ok,ok | same / 0.004 / ok,ok | same / 0.005 / ok,ok |
| limit_plain | 0.231 | same / 0.226 / ok,ok | same / 0.223 / ok,ok | same / 0.229 / ok,ok |
| limit_multi | 0.131 | same / 0.129 / ok,ok | same / 0.129 / ok,ok | same / 0.131 / ok,ok |
| semi_in | 0.21 | same / 0.208 / ok,ok | same / 0.209 / ok,ok | same / 0.211 / ok,ok |
| anti_notexists | 0.099 | same / 0.099 / ok,ok | same / 0.099 / ok,ok | same / 0.104 / ok,ok |
| mark_or | 0.046 | same / 0.047 / ok,ok | same / 0.047 / ok,ok | same / 0.071 / ok,ok |
| left_join | 0.238 | same / 0.232 / ok,ok | same / 0.24 / ok,ok | same / 0.253 / ok,ok |
| right_join | 0.204 | same / 0.21 / ok,ok | same / 0.228 / ok,ok | same / 0.263 / ok,ok |
| full_join | 0.089 | same / 0.101 / ok,ok | same / 0.088 / ok,ok | same / 0.087 / ok,ok |
| target_in_lower_build | 0.341 | same / 0.345 / ok,ok | same / 0.341 / ok,ok | same / 0.392 / ok,ok |
| union_probe | 0.4 | same / 0.393 / ok,ok | same / 0.468 / ok,ok | same / 0.405 / ok,ok |
| cte_shared | 0.234 | same / 0.23 / ok,ok | same / 0.234 / ok,ok | same / 0.231 / ok,ok |
| bushy | 0.319 | same / 0.319 / ok,ok | same / 0.319 / ok,ok | same / 0.333 / ok,ok |
| ineq_residual | 0.296 | same / 0.289 / ok,ok | same / 0.289 / ok,ok | same / 0.292 / ok,ok |
| agg_build | 0.195 | same / 0.194 / ok,ok | same / 0.196 / ok,ok | same / 0.197 / ok,ok |
| corr_scalar_delim | 0.072 | same / 0.071 / ok,ok | same / 0.071 / ok,ok | same / 0.072 / ok,ok |
| corr_exists_ineq | 0.066 | same / 0.067 / ok,ok | same / 0.066 / ok,ok | same / 0.067 / ok,ok |
| corr_agg_join | 1.483 | same / 1.141 / ok,ok | same / 1.217 / ok,ok | same / 1.488 / ok,ok |
| star4 | 0.172 | same / 0.164 / ok,ok | same / 0.163 / ok,ok | same / 0.17 / ok,ok |
| topn_join | 0.225 | same / 0.219 / ok,ok | same / 0.222 / ok,ok | same / 0.225 / ok,ok |
| window_probe | 0.299 | same / 0.279 / ok,ok | same / 0.275 / ok,ok | same / 0.283 / ok,ok |
| two_keys | 0.174 | same / 0.176 / ok,ok | same / 0.176 / ok,ok | same / 0.178 / ok,ok |
| null_keys_left_chain | 0.063 | same / 0.062 / ok,ok | same / 0.061 / ok,ok | same / 0.062 / ok,ok |
| string_key | 0.113 | same / 0.112 / ok,ok | same / 0.111 / ok,ok | same / 0.113 / ok,ok |
| zero_row_build_agg | 0.252 | same / 0.26 / ok,ok | same / 0.25 / ok,ok | same / 0.253 / ok,ok |
| zero_row_build_join | 0.209 | same / 0.215 / ok,ok | same / 0.201 / ok,ok | same / 0.213 / ok,ok |
| stacked_nofilter | 0.157 | same / 0.152 / ok,ok | same / 0.156 / ok,ok | same / 0.156 / ok,ok |
all: interrupts {'interrupted': 13, 'finished_before_interrupt': 2}; queries after an interrupt correct 16/16 (s: [0.256, 0.473, 0.268, 0.254, 0.464, 0.271, 0.253, 0.471, 0.272, 0.254, 0.467, 0.268, 0.254, 0.469, 0.276, 0.253]); HANG records []; closed True
filter: interrupts {'interrupted': 13, 'finished_before_interrupt': 2}; queries after an interrupt correct 16/16 (s: [0.254, 0.518, 0.262, 0.256, 0.516, 0.268, 0.254, 0.517, 0.265, 0.255, 0.518, 0.267, 0.255, 0.516, 0.263, 0.253]); HANG records []; closed True
off: interrupts {'interrupted': 13, 'finished_before_interrupt': 2}; queries after an interrupt correct 16/16 (s: [0.266, 0.518, 0.29, 0.266, 0.518, 0.286, 0.267, 0.521, 0.284, 0.265, 0.518, 0.287, 0.265, 0.517, 0.287, 0.264]); HANG records []; closed True
