# Simpatico plan coverage for packed-read expression kernels

Date: 2026-12-18. Repo state: branch `spike/nvrtc-packed-loads`, HEAD 759e2a0f3. Read-only research.

## Summary

- Simpatico plans exist only for **pinned** tables (and spills). The reference SF1000 TPC-H setup
  (`bench/sf1000-repro/run.sh:43-52`) and the TPC-DS runner (`test/performance/run_tpcds.sh:20-23`)
  set no plan directory, so the **automatic per-chunk selector** decides. (observed, code)
- TPC-H (q1, q3, q6, q10, q12, q14, q19): every numeric/date filter and expression input gets
  `bitpack` or `bitpack_gcd` (random access). 9 of 17 distinct filter/expression columns are
  random access; the other 8 are strings stored as dictionary + bitpacked codes. None is
  delta/RLE. (predicted by emulation on real SF1000 data)
- TPC-DS (q3, q7, q9, q13, q26, q28, q48, q62, q96): all fact-table measure columns (quantity,
  prices, amounts) get `bitpack`. But per-ticket keys (`ss_sold_date_sk`, `ss_sold_time_sk`,
  `ss_cdemo_sk`, `ss_hdemo_sk`, `ss_addr_sk`, `ss_customer_sk`, and the `cs_`/`ws_` equivalents)
  get `delta -> rle -> bitpack`: no random access. This hits one expression input in the set
  (`ws_sold_date_sk` in q62) and most fact-side join keys. (predicted by emulation on SF1 data)
- Yes, plans vary per chunk: the selector runs independently on each pinned chunk. (observed, code)
- Not observed from the engine itself: a tiny GPU run to read the real per-chunk routes was
  prepared but could not be started (a repo pre-commit hook kept rejecting the shell call).
  Command is in section (e).

Labels used below:
- **observed** = read from code, docs or a checked-in file (source given).
- **predicted (emulated)** = a Python port of the selector and of pin-time narrowing, run on the
  first 65,536 rows of real chunks (the same sample the selector uses).
- **predicted** = reasoning only.

## (a) How Simpatico picks a plan

### Where the plan comes from (observed)

1. Explicit plan file, if `pin_table_input_compression_plan_dir` holds a readable `<table>.txt`:
   one DSL block per table column, same plan for every chunk
   (`src/pin_table.cpp:691`, `src/compression/plan_utils.cpp:24-35`,
   `docs/super-sirius/compressed-pinning.md:12-21,48-51`).
2. Otherwise the automatic selector, `default_pin_plan`, per column and **per chunk**
   (`src/pin_table.cpp:689-699`, `src/compression/spill_compression.cpp:326-363`).
3. Unpinned parquet scans do not use Simpatico at all.

A chunk is one scan batch at pin time (`src/pin_table.cpp:287-330`; sized by
`scan_task_batch_size`, default 800 MiB at `src/sirius_config.hpp:57`, 8 GB in
`bench/sf1000-repro/sirius-sf1000.yaml:40`).

### Carrier narrowing runs first (observed)

With `enable_compressed_materialization` (default true, `src/sirius_config.hpp:378`) each chunk's
columns are cast to the narrowest exact type for that chunk's min/max before plan selection
(`src/pin_table.cpp:152-180,484-489`; `src/helper/numeric_narrowing.cpp:386-421`;
`docs/super-sirius/compressed-materialization.md:31-47`):

| Logical type | Stored as |
|---|---|
| INTEGER / BIGINT | INT8, INT16 or INT32 if the chunk's range fits, else native |
| DECIMAL (64- or 128-bit native) | DECIMAL32 or DECIMAL64, same scale |
| DATE | INT8 or INT16 (epoch days), else TIMESTAMP_DAYS |
| DOUBLE, strings, other temporal | unchanged |

So **decimals are stored as scaled integers**, and the kernel must handle a carrier width that can
differ per chunk.

### Types in the TPC-H parquet we use (observed)

`test_datasets/tpch_parquet_sf1000/metadata.json` (`decimal_column_type: decimal128`,
`date_column_type: date32`) and the parquet schema of `lineitem/part.0.parquet`:
`l_quantity`, `l_extendedprice`, `l_discount`, `l_tax` are `decimal128(15,2)`; dates are `date32`;
`l_orderkey` is int64; other keys int32. No float/double column exists in TPC-H or TPC-DS data.
After narrowing (predicted, emulated): the four decimals are DECIMAL32, dates are INT16.

### Selector rules (observed, `src/compression/spill_compression.cpp`)

| Column kind | Rule | Lines |
|---|---|---|
| Integer-valued, at most 64 bits (ints, decimals, dates/times) | Estimate sizes on the first 65,536 rows for three shapes: `bitpack`, `delta -> bitpack`, `delta -> rle -> bitpack`. Take delta if it is under 90% of bitpack. Take delta-RLE only if it saves at least 25% of the column's uncompressed bytes beyond the better of the other two. Otherwise bitpack. | 254-324 (pin branch 314-320), constants 127-136 |
| `bitpack` vs `bitpack_gcd` | Each bitpack stream uses the per-chunk divisor variant (divisor = 2^a * 5^b) only if that shrinks the estimate by at least 5%. | 139-159, 211-231 |
| String, at least 4,096 rows | Dictionary with bitpacked codes if at most 10% of the first 65,536 values are distinct. Otherwise `str_split`: raw chars plus delta-bitpacked offsets. | 328-340, constants 118-122 |
| String, under 4,096 rows | Stored as is (`identity`). | 329 |
| Other fixed width (double, float, bool, 128-bit decimal that did not narrow) | Plain `bitpack` on the raw bits. No ALP. | 341-350 |
| Fixed-width column over 8 GiB in one chunk; non-fixed-width non-string | Stored as is. | 341-344, 125 |

Bitpack size model: 1,024-value chunks, each packed at the bit width of its own `max - min`, plus
a 16-byte header (`spill_compression.cpp:129,211-216`). The bitpack leaf stores `chunk_min`,
`chunk_count`, `chunk_bits`, `packed`, and `chunk_divisors` for the gcd variant
(`src/compression/simpatico_codegen/src/plan/operator_registry.cpp:49`). That matches the planned
read `chunk_min + divisor * unpack(packed, bits, idx)`.

What the automatic selector never emits: ALP, nvcomp codecs (snappy, lz4, ans, cascaded, bitcomp),
or a bare RLE root. Those appear only in hand-written plan files or spill plans (`ans` for string
chars, line 106-110).

Data properties, in short:
- Sorted or near-sorted values (surrogate keys in file order) -> delta.
- Runs of equal values on a wide column (same value repeated per ticket/order) -> delta-RLE.
- Unordered values, or narrow columns where runs cannot save 25% of the column -> bitpack.
- Values that are multiples of a power of 2 or 5 (whole quantities at scale 2) -> bitpack_gcd.
- Low-cardinality strings -> dictionary; high-cardinality strings -> str_split.

### Gates that leave a chunk uncompressed (observed)

- Chunk under 1 MiB: stored raw (`src/pin_table.cpp:685-686`, `src/sirius_config.hpp:520`).
- Compressed size over 75% of the (narrowed) chunk: stored raw (`src/sirius_config.hpp:529`,
  `src/pin_table.cpp:728`).
- GPU-tier pin under 5% of the GPUs' memory and no explicit plan: whole pin stored raw
  (`src/pin_table.cpp:623-643`, `src/sirius_config.hpp:537`). On SF1000 with GB300 this leaves
  `part`, `partsupp`, `customer`, `supplier` raw and compresses `lineitem` and `orders`
  (`docs/super-sirius/compressed-pinning.md:23-33`).
- All columns `identity`, or an encode failure (which turns compression off for the rest of the pin)
  (`src/pin_table.cpp:696-699,566-577`).

Raw chunks are plain cuDF columns, so a kernel reads them directly; they are not a problem for the
feature but they are a third storage shape next to bitpack and non-random-access plans.

### Existing evidence of chosen plans (observed)

Checked-in hand-picked SF1000 plans, `src/compression/simpatico_codegen/plans/tpch_sf1000/`
(only `lineitem.txt` and `orders.txt` are active; the other files end in `_disabled.txt`). They are
used only when the plan directory is set (`docs/README.md:229-230`), which the reference runs do not do.

| Column | Checked-in plan | Random access |
|---|---|---|
| l_quantity, l_extendedprice, l_discount, l_tax (dtype t26 = DECIMAL64) | bitpack | yes |
| l_shipdate, l_commitdate, l_receiptdate (t12 = TIMESTAMP_DAYS), o_orderdate | bitpack | yes |
| l_partkey, l_suppkey, l_linenumber, o_custkey, o_shippriority, o_totalprice | bitpack | yes |
| l_orderkey, o_orderkey | delta -> bitpack | no |
| l_returnflag, l_linestatus, l_shipinstruct, o_orderstatus, o_orderpriority, o_clerk | dictionary, bitpacked codes | codes only |
| l_shipmode | str_split, bitpacked offsets | no |
| l_comment | str_split, snappy chars, ans offsets | no |
| o_comment | identity | raw |

No plan dumps, logs or notes with per-column chosen plans were found in `docs/`, `test/`,
`benchmarks.yaml`, or the memory notes. No TPC-DS dataset and no TPC-H dataset smaller than
SF1000 exists under `test_datasets/`.

## (b) Per-column tables

Method (predicted, emulated): `<scratch>/plancov/emulate.py`
ports `integer_plan`, the string rule and narrowing. Inputs:
- TPC-H: real SF1000 row groups (about 1.06 M rows each). lineitem: 4 row groups from files 0, 30,
  59; orders: 3; customer: 3; part: 2. Narrowing range taken over the row group.
- TPC-DS: SF1 generated with DuckDB `dsdgen` (the repo's generator,
  `test/performance/generate_tpcds_data.sh`), 2-3 slices of 300-400 k rows per fact table,
  whole dimension tables. Keys are INTEGER, prices DECIMAL(7,2).
- "Est. ratio" is the selector's own size estimate on the sample (stored width / estimated width).
- Where several values are separated by " / ", chunks disagreed.

Limits of the emulation: null slots were filled with 0 (the engine's actual null-slot content is
unknown; two columns flip, marked "depends on null slots"); TPC-DS key ranges at SF1 are smaller
than at large scale (carriers would be wider, plan roots should not change); the 1 MiB, 75% and
5% gates are not applied in the tables.

### TPC-H

| Query | Column | Stored type | Role | Plan | Random access | Est. ratio |
|---|---|---|---|---|---|---|
| q1 | l_shipdate | INT16 | filter | bitpack | yes | 1.32 |
| q1 | l_quantity | DECIMAL32 | expression input | bitpack_gcd | yes | 5.20 |
| q1 | l_extendedprice | DECIMAL32 | expression input | bitpack | yes | 1.33 |
| q1 | l_discount | DECIMAL32 | expression input | bitpack | yes | 7.76 |
| q1 | l_tax | DECIMAL32 | expression input | bitpack | yes | 7.76 |
| q1 | l_returnflag | STRING | group key | dictionary->bitpack(codes) | codes only (dictionary) | - |
| q1 | l_linestatus | STRING | group key | dictionary->bitpack(codes) | codes only (dictionary) | - |
| q3 | c_mktsegment | STRING | filter | dictionary->bitpack(codes) | codes only (dictionary) | - |
| q3 | c_custkey | INT32 | join key | delta->bitpack / delta->bitpack_gcd | no | 132.92 |
| q3 | o_orderdate | INT16 | filter | bitpack | yes | 1.32 |
| q3 | o_custkey | INT32 | join key | bitpack | yes | 1.14 |
| q3 | o_orderkey | INT32 / INT64 | join key | delta->bitpack_gcd | no | 17.17 |
| q3 | o_shippriority | INT8 | output only | bitpack | yes | 64.00 |
| q3 | l_shipdate | INT16 | filter | bitpack | yes | 1.32 |
| q3 | l_orderkey | INT32 / INT64 | join key | delta->bitpack | no | 8.79 |
| q3 | l_extendedprice | DECIMAL32 | expression input | bitpack | yes | 1.33 |
| q3 | l_discount | DECIMAL32 | expression input | bitpack | yes | 7.76 |
| q6 | l_shipdate | INT16 | filter | bitpack | yes | 1.32 |
| q6 | l_discount | DECIMAL32 | filter + expression input | bitpack | yes | 7.76 |
| q6 | l_quantity | DECIMAL32 | filter | bitpack_gcd | yes | 5.20 |
| q6 | l_extendedprice | DECIMAL32 | expression input | bitpack | yes | 1.33 |
| q10 | c_custkey | INT32 | join key | delta->bitpack / delta->bitpack_gcd | no | 132.92 |
| q10 | c_nationkey | INT8 | join key | bitpack | yes | 1.56 |
| q10 | c_name | STRING | output only | str_split(raw chars)+delta offsets | no | - |
| q10 | c_acctbal | DECIMAL32 | output only | bitpack | yes | 1.51 |
| q10 | c_address | STRING | output only | str_split(raw chars)+delta offsets | no | - |
| q10 | c_phone | STRING | output only | str_split(raw chars)+delta offsets | no | - |
| q10 | c_comment | STRING | output only | str_split(raw chars)+delta offsets | no | - |
| q10 | o_orderdate | INT16 | filter | bitpack | yes | 1.32 |
| q10 | o_custkey | INT32 | join key | bitpack | yes | 1.14 |
| q10 | o_orderkey | INT32 / INT64 | join key | delta->bitpack_gcd | no | 17.17 |
| q10 | l_returnflag | STRING | filter | dictionary->bitpack(codes) | codes only (dictionary) | - |
| q10 | l_orderkey | INT32 / INT64 | join key | delta->bitpack | no | 8.79 |
| q10 | l_extendedprice | DECIMAL32 | expression input | bitpack | yes | 1.33 |
| q10 | l_discount | DECIMAL32 | expression input | bitpack | yes | 7.76 |
| q12 | o_orderkey | INT32 / INT64 | join key | delta->bitpack_gcd | no | 17.17 |
| q12 | o_orderpriority | STRING | expression input | dictionary->bitpack(codes) | codes only (dictionary) | - |
| q12 | l_shipmode | STRING | filter | dictionary->bitpack(codes) | codes only (dictionary) | - |
| q12 | l_commitdate | INT16 | filter | bitpack | yes | 1.32 |
| q12 | l_receiptdate | INT16 | filter | bitpack | yes | 1.32 |
| q12 | l_shipdate | INT16 | filter | bitpack | yes | 1.32 |
| q12 | l_orderkey | INT32 / INT64 | join key | delta->bitpack | no | 8.79 |
| q14 | l_shipdate | INT16 | filter | bitpack | yes | 1.32 |
| q14 | l_partkey | INT32 | join key | bitpack | yes | 1.14 |
| q14 | l_extendedprice | DECIMAL32 | expression input | bitpack | yes | 1.33 |
| q14 | l_discount | DECIMAL32 | expression input | bitpack | yes | 7.76 |
| q14 | p_partkey | INT32 | join key | delta->bitpack / delta->bitpack_gcd | no | 165.93 |
| q14 | p_type | STRING | expression input | dictionary->bitpack(codes) | codes only (dictionary) | - |
| q19 | l_partkey | INT32 | join key | bitpack | yes | 1.14 |
| q19 | l_quantity | DECIMAL32 | filter | bitpack_gcd | yes | 5.20 |
| q19 | l_extendedprice | DECIMAL32 | expression input | bitpack | yes | 1.33 |
| q19 | l_discount | DECIMAL32 | expression input | bitpack | yes | 7.76 |
| q19 | l_shipinstruct | STRING | filter | dictionary->bitpack(codes) | codes only (dictionary) | - |
| q19 | l_shipmode | STRING | filter | dictionary->bitpack(codes) | codes only (dictionary) | - |
| q19 | p_partkey | INT32 | join key | delta->bitpack / delta->bitpack_gcd | no | 165.93 |
| q19 | p_brand | STRING | filter | dictionary->bitpack(codes) | codes only (dictionary) | - |
| q19 | p_container | STRING | filter | dictionary->bitpack(codes) | codes only (dictionary) | - |
| q19 | p_size | INT8 | filter | bitpack | yes | 1.31 |

#### TPC-H shares

| Query | Filter+expression inputs: random access / dictionary / total | Not random access (filter+expression inputs) | All listed columns: random access / dictionary / total | Fixed-width stored bytes per row: random access / total | Fixed-width compressed bytes per row: random access / total |
|---|---|---|---|---|---|
| q1 | 5 / 0 / 5 | none | 5 / 2 / 7 | 18 / 18 (100%) | 6.3 / 6.3 (100%) |
| q3 | 4 / 1 / 5 | none | 6 / 1 / 10 | 17 / 29 (59%) | 10.1 / 10.8 (93%) |
| q6 | 4 / 0 / 4 | none | 4 / 0 / 4 | 14 / 14 (100%) | 5.8 / 5.8 (100%) |
| q10 | 3 / 1 / 4 | none | 6 / 1 / 14 | 19 / 31 (61%) | 11.8 / 12.6 (94%) |
| q12 | 3 / 2 / 5 | none | 3 / 2 / 7 | 6 / 14 (43%) | 4.5 / 5.2 (87%) |
| q14 | 3 / 1 / 4 | none | 4 / 1 / 6 | 14 / 18 (78%) | 8.5 / 8.6 (100%) |
| q19 | 4 / 4 / 8 | none | 5 / 4 / 10 | 17 / 21 (81%) | 8.6 / 8.6 (100%) |
| **distinct filter+expression input columns** | 9 / 8 / 17 | | | 25 / 25 (100%) | 11.6 / 11.6 (100%) |
| **distinct columns, all roles** | 14 / 9 / 31 | | | 39 / 55 (71%) | 22.0 / 22.7 (97%) |

### TPC-DS

| Query | Column | Stored type | Role | Plan | Random access | Est. ratio |
|---|---|---|---|---|---|---|
| q3 | ss_sold_date_sk | INT32 | join key | delta->rle->bitpack | no | 4.27 |
| q3 | ss_item_sk | INT16 | join key | bitpack | yes | 1.06 |
| q3 | ss_ext_sales_price | DECIMAL32 | expression input | bitpack | yes | 1.51 |
| q3 | d_date_sk | INT32 | join key | delta->bitpack | no | 68.27 |
| q3 | d_moy | INT8 | filter | delta->rle->bitpack | no | 13.09 |
| q3 | d_year | INT16 | group key | delta->bitpack | no | 12.49 |
| q3 | i_item_sk | INT16 | join key | delta->bitpack | no | 125.00 |
| q3 | i_manufact_id | INT16 | filter | bitpack | yes | 1.58 |
| q3 | i_brand_id | INT32 | group key | bitpack | yes | 1.33 |
| q3 | i_brand | STRING | group key | dictionary->bitpack(codes) | codes only (dictionary) | - |
| q7 | ss_sold_date_sk | INT32 | join key | delta->rle->bitpack | no | 4.27 |
| q7 | ss_item_sk | INT16 | join key | bitpack | yes | 1.06 |
| q7 | ss_cdemo_sk | INT32 | join key | delta->rle->bitpack | no | 4.47 |
| q7 | ss_promo_sk | INT16 | join key | bitpack | yes | 1.75 |
| q7 | ss_quantity | INT8 | expression input | bitpack | yes | 1.12 |
| q7 | ss_list_price | DECIMAL32 | expression input | bitpack | yes | 2.12 |
| q7 | ss_coupon_amt | DECIMAL32 | expression input | bitpack | yes | 1.57 |
| q7 | ss_sales_price | DECIMAL32 | expression input | bitpack | yes | 2.12 |
| q7 | cd_demo_sk | INT32 | join key | delta->bitpack / delta->bitpack_gcd | no | 221.09 |
| q7 | cd_gender | STRING | filter | dictionary->bitpack(codes) | codes only (dictionary) | - |
| q7 | cd_marital_status | STRING | filter | dictionary->bitpack(codes) | codes only (dictionary) | - |
| q7 | cd_education_status | STRING | filter | dictionary->bitpack(codes) | codes only (dictionary) | - |
| q7 | d_date_sk | INT32 | join key | delta->bitpack | no | 68.27 |
| q7 | d_year | INT16 | filter | delta->bitpack | no | 12.49 |
| q7 | i_item_sk | INT16 | join key | delta->bitpack | no | 125.00 |
| q7 | i_item_id | STRING | group key | str_split(raw chars)+delta offsets | no | - |
| q9 | ss_quantity | INT8 | filter | bitpack | yes | 1.12 |
| q9 | ss_ext_discount_amt | DECIMAL32 | expression input | bitpack | yes | 1.57 |
| q9 | ss_net_paid | DECIMAL32 | expression input | bitpack | yes | 1.51 |
| q13 | ss_store_sk | INT8 | join key | bitpack (if null slots repeat the previous value: delta->rle->bitpack) | depends on null slots | 1.94 |
| q13 | ss_sold_date_sk | INT32 | join key | delta->rle->bitpack | no | 4.27 |
| q13 | ss_hdemo_sk | INT16 | join key | delta->rle->bitpack | no | 3.22 |
| q13 | ss_cdemo_sk | INT32 | join key | delta->rle->bitpack | no | 4.47 |
| q13 | ss_addr_sk | INT32 | join key | delta->rle->bitpack | no | 5.55 |
| q13 | ss_sales_price | DECIMAL32 | filter | bitpack | yes | 2.12 |
| q13 | ss_net_profit | DECIMAL32 | filter | bitpack | yes | 1.51 |
| q13 | ss_quantity | INT8 | expression input | bitpack | yes | 1.12 |
| q13 | ss_ext_sales_price | DECIMAL32 | expression input | bitpack | yes | 1.51 |
| q13 | ss_ext_wholesale_cost | DECIMAL32 | expression input | bitpack | yes | 1.59 |
| q13 | cd_demo_sk | INT32 | join key | delta->bitpack / delta->bitpack_gcd | no | 221.09 |
| q13 | cd_marital_status | STRING | filter | dictionary->bitpack(codes) | codes only (dictionary) | - |
| q13 | cd_education_status | STRING | filter | dictionary->bitpack(codes) | codes only (dictionary) | - |
| q13 | hd_demo_sk | INT16 | join key | delta->bitpack | no | 112.50 |
| q13 | hd_dep_count | INT8 | filter | delta->rle->bitpack | no | 38.71 |
| q13 | ca_address_sk | INT32 | join key | delta->bitpack | no | 255.10 |
| q13 | ca_country | STRING | filter | dictionary->bitpack(codes) | codes only (dictionary) | - |
| q13 | ca_state | STRING | filter | dictionary->bitpack(codes) | codes only (dictionary) | - |
| q13 | d_date_sk | INT32 | join key | delta->bitpack | no | 68.27 |
| q13 | d_year | INT16 | filter | delta->bitpack | no | 12.49 |
| q26 | cs_sold_date_sk | INT32 | join key | delta->rle->bitpack (if null slots repeat the previous value: bitpack / delta->bitpack) | depends on null slots | 52.06 |
| q26 | cs_item_sk | INT16 | join key | bitpack / bitpack_gcd | yes | 1.09 |
| q26 | cs_bill_cdemo_sk | INT32 | join key | delta->rle->bitpack | no | 5.22 |
| q26 | cs_promo_sk | INT16 | join key | bitpack | yes | 1.75 |
| q26 | cs_quantity | INT8 | expression input | bitpack | yes | 1.12 |
| q26 | cs_list_price | DECIMAL32 | expression input | bitpack | yes | 2.12 |
| q26 | cs_coupon_amt | DECIMAL32 | expression input | bitpack | yes | 1.53 |
| q26 | cs_sales_price | DECIMAL32 | expression input | bitpack | yes | 2.12 |
| q26 | cd_demo_sk | INT32 | join key | delta->bitpack / delta->bitpack_gcd | no | 221.09 |
| q26 | cd_gender | STRING | filter | dictionary->bitpack(codes) | codes only (dictionary) | - |
| q26 | cd_marital_status | STRING | filter | dictionary->bitpack(codes) | codes only (dictionary) | - |
| q26 | cd_education_status | STRING | filter | dictionary->bitpack(codes) | codes only (dictionary) | - |
| q26 | d_date_sk | INT32 | join key | delta->bitpack | no | 68.27 |
| q26 | d_year | INT16 | filter | delta->bitpack | no | 12.49 |
| q26 | i_item_sk | INT16 | join key | delta->bitpack | no | 125.00 |
| q26 | i_item_id | STRING | group key | str_split(raw chars)+delta offsets | no | - |
| q28 | ss_quantity | INT8 | filter | bitpack | yes | 1.12 |
| q28 | ss_list_price | DECIMAL32 | filter + expression input | bitpack | yes | 2.12 |
| q28 | ss_coupon_amt | DECIMAL32 | filter | bitpack | yes | 1.57 |
| q28 | ss_wholesale_cost | DECIMAL32 | filter | bitpack | yes | 2.27 |
| q48 | ss_store_sk | INT8 | join key | bitpack (if null slots repeat the previous value: delta->rle->bitpack) | depends on null slots | 1.94 |
| q48 | ss_sold_date_sk | INT32 | join key | delta->rle->bitpack | no | 4.27 |
| q48 | ss_cdemo_sk | INT32 | join key | delta->rle->bitpack | no | 4.47 |
| q48 | ss_addr_sk | INT32 | join key | delta->rle->bitpack | no | 5.55 |
| q48 | ss_sales_price | DECIMAL32 | filter | bitpack | yes | 2.12 |
| q48 | ss_net_profit | DECIMAL32 | filter | bitpack | yes | 1.51 |
| q48 | ss_quantity | INT8 | expression input | bitpack | yes | 1.12 |
| q48 | cd_demo_sk | INT32 | join key | delta->bitpack / delta->bitpack_gcd | no | 221.09 |
| q48 | cd_marital_status | STRING | filter | dictionary->bitpack(codes) | codes only (dictionary) | - |
| q48 | cd_education_status | STRING | filter | dictionary->bitpack(codes) | codes only (dictionary) | - |
| q48 | ca_address_sk | INT32 | join key | delta->bitpack | no | 255.10 |
| q48 | ca_country | STRING | filter | dictionary->bitpack(codes) | codes only (dictionary) | - |
| q48 | ca_state | STRING | filter | dictionary->bitpack(codes) | codes only (dictionary) | - |
| q48 | d_date_sk | INT32 | join key | delta->bitpack | no | 68.27 |
| q48 | d_year | INT16 | filter | delta->bitpack | no | 12.49 |
| q62 | ws_ship_date_sk | INT32 | join key + expression input | bitpack | yes | 2.34 |
| q62 | ws_sold_date_sk | INT32 | expression input | delta->rle->bitpack | no | 7.38 |
| q62 | ws_warehouse_sk | INT8 | join key | bitpack | yes | 2.56 |
| q62 | ws_ship_mode_sk | INT8 | join key | bitpack | yes | 1.56 |
| q62 | ws_web_site_sk | INT8 | join key | bitpack | yes | 1.56 |
| q62 | d_date_sk | INT32 | join key | delta->bitpack | no | 68.27 |
| q62 | d_month_seq | INT16 | filter | delta->bitpack | no | 14.22 |
| q96 | ss_sold_time_sk | INT32 | join key | delta->rle->bitpack | no | 5.26 |
| q96 | ss_hdemo_sk | INT16 | join key | delta->rle->bitpack | no | 3.22 |
| q96 | ss_store_sk | INT8 | join key | bitpack (if null slots repeat the previous value: delta->rle->bitpack) | depends on null slots | 1.94 |
| q96 | hd_demo_sk | INT16 | join key | delta->bitpack | no | 112.50 |
| q96 | hd_dep_count | INT8 | filter | delta->rle->bitpack | no | 38.71 |
| q96 | t_time_sk | INT32 | join key | delta->bitpack | no | 227.56 |
| q96 | t_hour | INT8 | filter | bitpack | yes | 19.69 |
| q96 | t_minute | INT8 | filter | delta->rle->bitpack | no | 20.22 |

#### TPC-DS shares

| Query | Filter+expression inputs: random access / dictionary / total | Not random access (filter+expression inputs) | All listed columns: random access / dictionary / total | Fixed-width stored bytes per row: random access / total | Fixed-width compressed bytes per row: random access / total |
|---|---|---|---|---|---|
| q3 | 2 / 0 / 3 | d_moy | 4 / 1 / 10 | 12 / 25 (48%) | 8.8 / 10.1 (88%) |
| q7 | 4 / 3 / 8 | d_year | 6 / 3 / 16 | 17 / 37 (46%) | 10.2 / 12.3 (83%) |
| q9 | 3 / 0 / 3 | none | 3 / 0 / 3 | 9 / 9 (100%) | 6.1 / 6.1 (100%) |
| q13 | 5 / 4 / 11 | hd_dep_count, d_year | 5 / 4 / 20 | 17 / 49 (35%) | 10.6 / 14.6 (73%) |
| q26 | 4 / 3 / 8 | d_year | 6 / 3 / 16 | 17 / 37 (46%) | 10.3 / 11.3 (90%) |
| q28 | 4 / 0 / 4 | none | 4 / 0 / 4 | 13 / 13 (100%) | 7.1 / 7.1 (100%) |
| q48 | 3 / 4 / 8 | d_year | 3 / 4 / 15 | 9 / 36 (25%) | 5.4 / 8.7 (62%) |
| q62 | 1 / 0 / 3 | ws_sold_date_sk, d_month_seq | 4 / 0 / 7 | 7 / 17 (41%) | 3.4 / 4.1 (82%) |
| q96 | 1 / 0 / 3 | hd_dep_count, t_minute | 1 / 0 / 8 | 1 / 16 (6%) | 0.1 / 2.1 (2%) |
| **distinct filter+expression input columns** | 17 / 5 / 28 | | | 57 / 68 (84%) | 32.3 / 33.3 (97%) |
| **distinct columns, all roles** | 25 / 6 / 52 | | | 72 / 130 (55%) | 43.0 / 49.4 (87%) |

Notes on the share tables:
- "Fixed-width bytes per row" adds the stored widths of the listed numeric/date columns, mixing fact
  and dimension tables, so it is only a rough guide. Strings are excluded from the byte columns.
- TPC-H, distinct filter/expression inputs: 9 of 17 random access (all 9 numeric/date ones, 100% of
  fixed-width bytes), 8 of 17 dictionary codes, 0 on delta/RLE.
- TPC-DS, distinct filter/expression inputs: 17 of 28 random access, 5 dictionary codes, 6 not
  (`ws_sold_date_sk`, `d_moy`, `d_year`, `d_month_seq`, `hd_dep_count`, `t_minute`). Counting
  fact-table columns only: 15 of 16 (the miss is `ws_sold_date_sk`). About 84% of stored and 97%
  of compressed fixed-width bytes.
- The five dimension misses sit in tables that are tiny: `date_dim`, `time_dim` and
  `household_demographics` pins are under 1 MiB for the columns used, so they are stored raw at any
  scale factor (predicted from the 1 MiB gate).

## (c) Per-query verdicts

All verdicts are predicted (emulated) unless noted. "Qualifies" means every numeric/date filter and
expression input the scan reads has a `bitpack`/`bitpack_gcd` plan.

### TPC-H

| Query | Verdict | Detail |
|---|---|---|
| q1 | Qualifies fully | `l_shipdate` filter and the four decimals are bitpack (`l_quantity` is bitpack_gcd). Group keys `l_returnflag`, `l_linestatus` are dictionary codes. |
| q3 | Qualifies | `l_shipdate`, `o_orderdate`, `l_extendedprice`, `l_discount` bitpack. `c_mktsegment` is dictionary. Join keys `l_orderkey`, `o_orderkey`, `c_custkey` are delta. |
| q6 | Qualifies fully | All four columns bitpack. Cleanest case. |
| q10 | Qualifies for numeric | `o_orderdate`, `l_extendedprice`, `l_discount` bitpack. `l_returnflag` filter is dictionary. Customer output strings are str_split, and that customer pin is likely stored raw (75% rule; 5% rule on GPU tier). |
| q12 | Partly | Three date columns bitpack, all INT16, so the column-to-column date comparisons qualify. `l_shipmode IN (...)` and the `o_orderpriority` CASE need dictionary-code support. |
| q14 | Qualifies for lineitem | `l_shipdate`, `l_extendedprice`, `l_discount` bitpack. `p_type LIKE` is dictionary (part is raw on GPU tier at SF1000). |
| q19 | Partly | `l_quantity` (bitpack_gcd), `l_extendedprice`, `l_discount`, `p_size` bitpack. `l_shipinstruct`, `l_shipmode`, `p_brand`, `p_container` are dictionary. |

### TPC-DS

| Query | Verdict | Detail |
|---|---|---|
| q3 | Qualifies on fact side | `ss_ext_sales_price` bitpack. `d_moy` (delta-RLE) is in a raw-stored tiny table. `ss_sold_date_sk` join key is delta-RLE. |
| q7 | Qualifies on fact side | `ss_quantity`, `ss_list_price`, `ss_coupon_amt`, `ss_sales_price` bitpack. `cd_*` filters are dictionary. Join keys `ss_sold_date_sk`, `ss_cdemo_sk` delta-RLE. |
| q9 | Qualifies fully | `ss_quantity`, `ss_ext_discount_amt`, `ss_net_paid` bitpack. Single-table scan. |
| q13 | Qualifies on fact side | `ss_sales_price`, `ss_net_profit`, `ss_quantity`, `ss_ext_sales_price`, `ss_ext_wholesale_cost` bitpack. Four of five fact join keys delta-RLE. `cd_*`, `ca_*` strings dictionary. |
| q26 | Qualifies on fact side | Same shape as q7 on catalog_sales; four measures bitpack. |
| q28 | Qualifies fully | `ss_quantity`, `ss_list_price`, `ss_coupon_amt`, `ss_wholesale_cost` bitpack. Pure scan-filter query. |
| q48 | Qualifies on fact side | `ss_sales_price`, `ss_net_profit`, `ss_quantity` bitpack. Join keys delta-RLE. |
| q62 | Does not qualify | The expression `ws_ship_date_sk - ws_sold_date_sk` needs `ws_sold_date_sk`, which is delta-RLE. `ws_ship_date_sk` is bitpack. |
| q96 | Nothing to gain | No fact filter or expression input. Fact join keys `ss_sold_time_sk`, `ss_hdemo_sk` delta-RLE. |

Caveat for the design (predicted): in q3, q10, q14, q19 and the TPC-DS join queries the arithmetic
expressions run after a join, on gathered rows, not on the scan's packed chunk. Only q1, q6, q12's
filter, and TPC-DS q9 and q28 evaluate their filter and expression directly on scan output. Whether
packed reads can reach post-join expressions was not investigated.

## (d) Do plans vary per batch?

Yes.

- Observed (code): with automatic selection, each pinned chunk plans every column independently
  from its own first 65,536 rows (`src/pin_table.cpp:689-699`). Narrowing is also per chunk
  (`src/pin_table.cpp:152-180`). The raw-vs-compressed gates are per chunk too, and an encode
  failure turns compression off for all later chunks (`src/pin_table.cpp:566-577`).
- Observed (code): with an explicit plan file, the plan is the same for every chunk, but each chunk
  can still fall back to raw.
- Predicted (emulated), cases seen in the samples:
  - Carrier width: `l_orderkey` and `o_orderkey` are INT32 in early chunks and INT64 later (keys pass
    2^31); `ws_order_number` INT16 then INT32.
  - `bitpack` vs `bitpack_gcd` on the same column: `cs_item_sk`, `cd_dep_count`; under delta:
    `c_custkey`, `p_partkey`, `cd_demo_sk`.
  - Plan root: `cs_sold_date_sk` came out `delta -> bitpack` in one chunk and `bitpack` in another
    under the "null slots repeat the previous value" assumption.
- For the TPC-H filter/expression columns the plan root was the same in every sampled chunk.

A kernel therefore has to choose its read path per chunk (bitpack, bitpack with divisor, raw,
or fall back to decode), and per-chunk carrier width.

## (e) Not determined, and the cheapest way to find out

1. **Real plans from the engine.** Nothing in the engine prints the chosen plan string. The nearest
   thing is the fused-scan trace, which logs each projected column's stored type and decode route
   per batch (`src/compression/compressed_scan.cpp:184-195`; route codes at
   `src/compression/simpatico_codegen/src/codegen/selection/selection.hpp:129-135`: 0 full, 1 bitpack,
   2 delta, 3 dictionary codes, 4 str_split). Route 0 covers delta-RLE and identity.
   A tiny run was prepared but not executed: the GPU was idle, but the shell call was rejected
   three times by the repo's pre-commit cleanliness hook, so I stopped. To run it (seconds, SF1,
   4% of one GPU; untested):

   ```bash
   cd <scratch>/plancov/run
   SIRIUS_CONFIG_FILE=$PWD/sirius.yaml SIRIUS_LOG_DIR=$PWD/log SIRIUS_LOG_LEVEL=info \
     sirius-duckdb/build/release/duckdb -no-agent -unsigned -f ss.sql
   grep -h "decompression-pushdown\] config col" log/*.log | sort | uniq -c
   ```

   `ss.sql` pins TPC-DS SF1 `store_sales` on the GPU tier with the 5% gate off and sums every column
   under a `ss_quantity` range filter. The same pattern works for the SF1000-derived TPC-H samples in
   `<scratch>/plancov/tpch_sample/` (lineitem, orders, customer,
   part; 2-6 M rows each). The scratchpad is temporary; the generator scripts are `mk_sample.py`
   and `emulate.py` in `<scratch>/plancov/`.
   A durable fix would be one debug log line of `column_plan` at `src/pin_table.cpp:695`.
2. **What null slots hold after decode.** The selector reads the raw data buffer, nulls included.
   This flips `ss_store_sk` (bitpack vs delta-RLE) and `cs_sold_date_sk` (delta-RLE vs
   bitpack/delta). The run above answers it for `ss_store_sk`.
3. **TPC-DS at large scale.** Only SF1 was emulated. Run-structured keys should stay delta-RLE
   (run lengths per ticket do not depend on scale), and measures should stay bitpack, but this is a
   prediction. Cheapest check: `test/performance/generate_tpcds_data.sh 10 --format parquet`, then
   `emulate.py` on it (CPU only).
4. **Which chunks end up raw** under the 1 MiB / 75% / 5% gates for each query's pinned column
   set. The pin logs it at INFO: `[pin_table] pin '<name>': N/M chunk(s) compressed`
   (`src/pin_table.cpp:615`) and the size gate line (`src/pin_table.cpp:636`). Any existing SF1000
   run log has these.
5. **Pin chunk boundaries at SF1000.** The emulation used single row groups (about 1 M rows) as
   chunks; real chunks follow `scan_task_batch_size` (8 GB in the reference config) and span many
   row groups. This affects narrowing only where a range grows across the chunk (order keys).
6. **Float/double columns.** None in either benchmark. By the rule they get plain `bitpack` on raw
   bits (random access, little compression); not exercised.
7. **Other TPC-H queries** (q2, q4, q5, q7-q9, q11, q13, q15-q18, q20-q22) and `supplier`,
   `partsupp`, `nation`, `region` were not tabulated. One finding outside the set: `p_retailprice`
   comes out delta-RLE.

Raw emulation output:
`<scratch>/plancov/tpch_lineitem.txt`,
`<scratch>/plancov/tpch_other.txt`,
`<scratch>/plancov/tpcds_zero.txt`,
`<scratch>/plancov/tpcds_ffill.txt`.

Side effect to know about: generating TPC-DS ran `INSTALL tpcds` in the repo's DuckDB shell, which
downloaded the extension into `~/.duckdb/extensions/v2.0.1/`.
