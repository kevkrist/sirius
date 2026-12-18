# Code seams check: NVRTC kernels over Simpatico packed data

Checked against the working tree of `~/Code/sirius` (branch
`spike/nvrtc-packed-loads`, 2026-12-18). Read-only. Paths relative to `src/` unless noted.
Status per seam: **matches** / **moved** / **wrong**.

---

## A. NVRTC evaluator (`expression_evaluator/nvrtc/`)

### A1. `produce_reference` — `translation_context.cpp:454-535` — matches
- Reads `_input.column(expr.column_index)` (a `cudf::column_view` out of the `cudf::table_view`
  the context was built with). Binds the column once via `get_or_bind_input_column` (`:396-411`).
- Emits prelude lines: `is_bit_set(in_N_mask, in_N_bit_offset + row)` if nullable,
  `in_N_data[row]` cast to the restored type, or a `str_view` from `in_N_offsets`/`in_N_chars`.
- Nullability is decided **per batch** (`:404`: `col_view.nullable() && col_view.null_count() != 0`)
  and changes the generated source. Physical carrier type also goes into the source.
- Every load is indexed by the bare identifier `row`. A packed load would be emitted here.
- Other callers of `produce_reference`: `:667`, `:1035` (raw reference fast paths), `:1641`, `:1648`
  (Materialization Boundary columns, with a poison mask).

### A2. Kernel ABI — `kernel_abi.hpp` — moved
- `class kernel_abi` at `:79`; `enum class source` at **`:124-138`** (handoff said 65-79; lines
  65-78 are the doc comment listing the parameter rows). Values: `INPUT_DATA, INPUT_OFFSETS,
  INPUT_CHARS, INPUT_MASK, INPUT_BIT_OFFSET, INPUT_POISON, LIKE_PATTERN, CONSTANT_*, SINK`.
- `kernel_arguments::input_storage` at `:214-221` (data/offsets/chars/mask ptr, bit_offset, poison).
- Parameter budget: `max_parameter_bytes = 32'764` (`:121`), checked by `fits_parameter_budget()`.

### A3. `kernel_abi.cpp` — moved
- Parameter rows are declared in the constructor, **`:82-107`** (per input column: data or
  offsets+chars, then mask, bit_offset, optional poison).
- Argument values are bound in `kernel_arguments::kernel_arguments`, `:185-209`, straight from
  `cudf::table_view input` (`col_view.head() + offset`, `null_mask()`, `offset()`).
- Handoff's `:200-218` lands inside that binding loop and the constant pool code; the slot ->
  pointer switch is `:271-306`. All three places need a packed case.
- Launch: `void**` array handed to `cuLaunchKernel` (`sink_launch.cpp:337-352`).

### A4. Supportability reference check — `supportability.cpp:296-319` — matches
- `is_node_supported(expr, cudf::table_view const& input, boundaries)`; reference branch checks
  the `column_view` type (fixed width or string with supported offsets) and narrow-carrier restore.
- Takes a `table_view`; a packed column has no `column_view`, so this signature must change or get
  a schema-only stand-in.

### A5. `sink_launch.cpp` — partly moved
- `compile_sink_kernel` at `:296-322` — matches. Compiles with `embedded_headers = false`
  (`:300`), source = `nvrtc_device_runtime_source()` + kernel body.
- Cache key: `compiled_sink_table::key` at `:141-151` = compile options + entry name + **kernel
  body text**; second level is Simpatico's `KernelCache::get_or_compile_plain` (source hash, disk
  cache). So "the source is the key" is right.
- Translation (codegen to string) runs on **every batch** (`filter_sink.cpp:377`,
  `translation_context ctx(input, ...)`); only the compile is cached.

### A6. Entry points — `expression_evaluator.cpp` — matches (533-604)
- Projection: `evaluate_roots` NVRTC branch `:533-550` -> `try_evaluate_nvrtc_with_boundaries`
  `:440-465` -> `nvrtc::evaluate_project_sink` (`project_sink.cpp:185`).
- Filter: `try_select_nvrtc_with_boundaries` `:562-602` -> `nvrtc::evaluate_filter_sink`
  (`filter_sink.cpp:361`). Public: `select(input)`, `select(input, indices)`,
  `select_with_survivors`, `compute_mask` (`:604`, goes through the **project** sink and returns a
  BOOL8 column, not mask words).
- Materialization Boundaries: sub-expressions NVRTC cannot compile are evaluated by the cuDF path
  first and appended as synthetic columns (`:360-385`, `run_compile_plan :430-437`). Roots NVRTC
  cannot compile at all fall back per root (`:541-545`). **Both need decoded cuDF columns.**

### A7. Filter output — `filter_sink.cpp:361-498`
- Predicate kernel, tile = 256 threads x 16 items = 4096 rows (`:45`). Each warp ballots 32 rows
  into a register word.
- Single tile: kernel writes survivor row indices directly; ballots are never stored.
- Multi tile: kernel stores ballot words + per-tile counts, a fixed scatter kernel
  (`sirius_nvrtc_filter_scatter_kernel`, `:122-192`) writes ascending INT32 survivor indices.
- Host sync to read status words + survivor count (`:458`), then `cudf::gather(projected_input,
  survivors)` (`:488-491`); 100 % selectivity skips the gather.
- No public way to get the ballot words out; layout is `ceil(rows/32)` words, not Simpatico's
  32-words-per-1024-rows strips.

### A8. Nulls and strings
- Nulls: cuDF bitmask + bit offset per input; null rows load `T{}`. Poison mask is a second
  bitmask indexed by `row`.
- Strings: offsets (INT32 or INT64) + chars pointers; `in_N_chars_end` computed in the kernel
  prelude from `offsets[num_rows]` (`kernel_abi.cpp:171-180`).

### A9. Callers of the evaluator (all pass `cudf::table_view`)
| Caller | Call |
|---|---|
| `op/sirius_physical_filter.cpp:64,88,90` | `select(view)` / `select(view, indices)` |
| `op/sirius_physical_projection.cpp:118,145` | `evaluate(input_view)` |
| `op/sirius_physical_nested_loop_join.cpp:777,784` | `evaluate(table)` |
| `op/sirius_physical_table_scan.cpp:197,204` | `select(...)`, Filter Set predicate (legacy scan) |
| `op/scan/shared_materializer.cpp:160-182` | scan residual: `select` / `select_with_survivors` |
| `op/scan/parquet_scan_core.cpp:3280` | residual built here, evaluated via the materializer |
| `op/scan/dynamic_filter_merge.cpp:974,982` | `evaluate(input)` |
| `op/scan/arrow/arrow_import_ingestible.cpp:540,548` | `select(view)` |
| `expression_evaluator/selective_evaluation.cpp:134`, `specializations/function.cpp:549` | child evaluators |
- NVRTC is opt-in: default strategy is `AST_INTERPRET` (`query_policy.hpp:26`).

---

## B. Simpatico (`compression/simpatico_codegen/src/`)

### B1. Bit-unpack prelude — `decode/jit/renderer.cpp` — matches, with detail
- `kPrelude` raw string literal at `:541-626` (`simpatico_bitunpack_one :554`,
  `simpatico_bitunpack_one_128 :575`, `simpatico_bp_at :605`), plus a second literal
  `kNarrowUnpackPrelude` at `:628-660` (`simpatico_bp_field32 :632`, `simpatico_bp_at32 :645`),
  pasted only when `narrow_unpack_` is set (`:507-508`).
- Only the decode renderer uses these. The encode renderer has its own `kPrelude`
  (`encode/jit/renderer.cpp:345`). Tests grep the rendered source for the names
  (`tests/test_jit_kernel_cache.cpp:74`, `tests/test_masked_decode_variants.cpp:1368-1387`).
- The prelude `#include`s `<cuda/std/type_traits>` (for `make_unsigned`) and wraps everything in
  an anonymous namespace.
- Read safety depends on 5 zeroed guard words after every `packed` buffer
  (`bridge/codegen_runtime.cpp:223-229`); index is chunk-local `int32_t`.

### B2. Embedded headers — exists, but not shared with the evaluator
- `CompileOptions::embedded_headers` (`codegen/jit/nvrtc_compiler.hpp:35`), applied at
  `jit/nvrtc_compiler.cpp:238-259`. All-or-nothing: two project headers (`stdint_shim.hpp`,
  `rle_block.cuh`, listed in `CMakeLists.txt:21-37`) plus the whole CCCL bundle. Off means NVRTC
  `--minimal` (`jit/compilation_request.hpp:34`). The header bundle hash is part of the cache
  identity (`cmake/jit_header_manifest.cmake`, `jit/cache_identity.cpp:66`).
- The evaluator compiles with `embedded_headers = false` on purpose (saves a few ms per compile)
  and uses a **different** mechanism: `.cuh` fragments under
  `expression_evaluator/nvrtc/device_runtime/` concatenated into one string at build time
  (`cmake/sirius-nvrtc-device-runtime.cmake`, `cmake/embed_nvrtc_device_runtime.cmake`), with
  `optional/` fragments pasted per kernel (`device_runtime.hpp:39-49`). Rule in
  `device_runtime.cuh:29`: fragments must not `#include` anything NVRTC has to resolve.

### B3. Decompress APIs — `api/simpatico_codegen.hpp` — matches
- `decompress_column_rows :303`, `decompress_column_compacted :319`, `decompress_column_full :330`,
  `column_validity :284`, `column_null_count :292`, `decompress_scan_filter :337` and `:393`.
- `decompress_column_compacted` already takes a caller-held `selection_mask` (device words, must be
  counted: `chunk_offsets` + `survivor_count`).
- **No per-row random-access view API exists.** Random access is reachable only through
  `decompress_column_rows` (a `chunk_row_set`, one block per touched chunk).
- "Random access" today = plan whose root value producer is a `bitpack` node
  (`plan/decompress.cpp:1454-1458`, `probe_column :1554-1580`). Delta, dictionary, str_split,
  nvcomp roots are not.

### B4. `keep_bitpack_word_offsets` — `api/compressed_table_io.hpp:143`, impl
`bridge/codegen_runtime.cpp:346-393` — matches
- Fills `codegen_fused_representation::word_offsets` (`int32[num_chunks+1]`) for bitpack nodes of
  a re-read table. Called once, at pin time (`pin_table.cpp:1070`).
- Skips nodes whose `chunk_count` or `chunk_bits` channel is routed to a child plan (those
  buffers exist only while a decode runs).

### B5. `codegen_fused_representation` — `codegen/plan/representation.hpp:831-858` — matches
- `buffers`: vector of (manifest field name, `cudf::column`), e.g. `chunk_min`, `chunk_bits`,
  `packed`, `chunk_divisors`. `word_offsets`: `rmm::device_buffer`.
- Kernel-side names and types for a bitpack leaf are set in `bitpack_value_source`
  (`decode/jit/renderer.cpp:678-735`): `chunk_min` (element type), `chunk_bits` (uint8),
  `packed` (uint32), optional `chunk_divisors`, `bp_offsets` (int32). Chunk = 1024 rows
  (`codegen/jit/fused_tree.hpp:32`).

### B6. Validity of a compressed column — `codegen/plan/validity.hpp:33-51`
- Stripped before compression into `PlanTree::validity` (`validity_sidecar`): kind `all_valid`,
  `all_null` (nothing stored) or `mask` (device bitmask, bit i = row i, cuDF convention),
  plus `null_count`.
- `probe_column` reports route `full` for any nullable column (`plan/decompress.cpp:1560-1566`),
  and both `decompress_column_rows` (`simpatico_codegen.cpp:1154`) and
  `decompress_column_compacted` (`:1190-1194`) refuse on that. So the documented
  `stripped_validity` opt-in looks unreachable: a nullable compressed column always takes the full
  decode + gather in `late_mat/materialize.cpp:338-342`. Worth a test to confirm.

---

## C. Scan path

### C1. `op/scan/sirius_gpu_scan_operator_data.cpp:271-418` — matches
- `scan_operator_input::prepare_for_processing`. It does not decode itself: it attaches a
  `decompression_pushdown_scan` to the compressed representation (drop row selection `:320-349`,
  output types `:352-372`, membership probes `:376-393`, survivor reporting for late-mat
  `:397-409`) and then calls `mut.convert_to<gpu_table_representation>` (`:411`).
- Outcome read back at `:480-520` (`pushdown_row_filtered`, `pushdown_survivors`, ...).

### C2. `compression/compression_converters.cpp:334` — matches (path is `compression/`)
- `decompress_local_device_to_gpu :334-374`: decodes `rep.selected_indices()` via
  `decompress_chunk(ct, selected, rep.pushdown_scan(), rep.visibility_mask(), ...)`.

### C3. Fused scan filter body — not in the handoff: `compression/compressed_scan.cpp:405-500`
- Builds `sirius::codegen::scan_filter_request` and calls `simpatico::decompress_scan_filter`
  (`:484`). This is where wave 1 / wave 2 is driven from Sirius.
- Wave 1: each source ballots into mask words (32 words per 1024-row chunk), masks are ANDed and
  counted (one host sync). Wave 2: compactable columns decode straight to survivor rows, the rest
  decode full + gather; columns past `delivered_prefix` are filter-only and never delivered.
- Sources that qualify (`codegen/selection/selection.hpp:143-212`):
  - `filters`: inclusive int64 range on a bitpack-rooted, non-null, <= 64-bit column;
  - `bool8_filters`: equality / IN answered off a dictionary;
  - `membership_filters`: a closure `(decoded key column, prior mask words, stream, mr) -> BOOL8`
    (join build filters); the key column is decoded **full width** first;
  - `keep_mask_words`: a **host** pointer, used for the MVCC visibility mask
    (`compressed_scan.cpp:477-480`); "never a directive on its own".
- `row_filtered` is set only when the decode carried the whole filter (`:487-494`).

### C4. `op/scan/scan_filter_analysis.cpp:420, 512` — matches
- `analyze_scan_filters :420-510`: folds DuckDB `TableFilterSet` conjuncts into per-column ranges
  and equality sets. `ranges_cover_whole_filter = !filters.HasMultiColumnFilters()` (`:428`).
- `build_pushdown_request :512-555`: maps them onto decode slots.
- `residual_filter` (`:557-690`): what the decode did not carry.

### C5. Where the residual runs today
- `op/scan/shared_materializer.cpp:137-190` (`apply_materialization_residual`): builds
  `expression_evaluator(filter_set_predicate{residual}, ...)` and calls `select` /
  `select_with_survivors` on the **decoded** table. Evaluator strategy comes from the query's
  expression policy, so NVRTC is used only when opted in.
- Legacy path: `op/sirius_physical_table_scan.cpp:197-204`.

### C6. Where an external mask could plug in
- Closest existing shapes: `membership_filter_directive` (closure, device result, but gets a
  decoded column) and `keep_mask_words` (host words). Neither fits a device mask produced from
  packed data; a new directive kind in `scan_filter_request` is needed, wired through
  `pushdown_request` (`compression/compressed_scan.hpp`) and `compressed_scan.cpp:430-480`.

---

## D. Late materialization

### D1. Port — `pipeline/gpu_pipeline_task.cpp:193-248` — matches
- `materialize_deferred_input`: before the operator runs, checks every input batch against
  `op.port_directive()`, then `late_mat::materialize_at_port(directive, view, stream, mr, ...)` per
  batch. The operator itself is unaware.

### D2. `late_mat/materialize.cpp:271-342` — matches
- `materialize_compressed`: dense -> `decompress_column_full`; else `decompress_column_rows`;
  else mask route `decompress_column_compacted` (below a density limit); else full + gather.

### D3. `scan_manager/sirius_scan_manager.cpp` — matches
- `install_late_materialization :944` (row-filter rules from `:973`), called at `:2137`.
  Riders installed afterwards, `install_rider_deferrals :1296`, called `:2155`.

### D4. `pipeline/batch_lock_utils.hpp:116-120` — matches, wording differs
- Pass-through is by **memory space id**, not tier: a batch already in the target space is
  returned as a read-only lock with no conversion, whatever its representation.

### D5. `late_mat/multi_source_gather.hpp:24-52` — matches
- `multi_source_gather_fixed`: binary search of a UINT64 global pin-order id over
  `row_start_dev`, per-batch base pointers, optional per-batch masks. Fixed-width, uncompressed
  only.

### D6. Planner — `planner/late_mat_plan_pass.cpp` — matches
- `trace_through :200` (FILTER `:429-450`, PROJECTION `:452-498`), `analyze_column_lifetimes :576`,
  `install_deferral :926`, `install_count_deferral :942`, `install_rider :955`.
- Today a FILTER whose predicate reads the column, or a PROJECTION that computes with it, returns
  `reads_and_moves` / `reads`: the ride ends and the port restores the bundle there.

### D7. "Compressed origin still decodes a deferred column" — doc
`docs/super-sirius/late-materialization.md:247-250` — still true
- Where: the deferred column stays in the assignment's column list, so it is in
  `rep.selected_indices()` and the converter decodes it (`compression_converters.cpp:346-373`).
- Then `post_filter_and_project` elides it (`op/scan/sirius_gpu_scan_operator.cpp:639-648`) and
  `substitute_deferred_columns` (`:137`, called `:672`) writes the rowid over the finished output.
- Why: nothing in `compression/` knows about deferrals (no reference to `late_mat`), and every
  per-slot structure is indexed by position in `selected` (pushdown request columns, routes,
  output types, restore types, view layout).

### D8. What the port needs, and pin lifetime
- Needs: the rowid column (UINT64, global pin-order id, `late_mat/defer_directive.hpp:57`), the
  directive (origins of every deferred column), and a resolvable pin.
- `scan_manager/late_mat_resolver.cpp:49,79`: `origin.resolve()` returns a
  `shared_ptr<pinned_entry const>`; `resolved_pinned_column::entry_owner` holds it for the gather.
  A stale generation or host-tier entry returns nullopt, which at the port is a throw
  (`late_mat/port_materialize.hpp:37-39`).
- Header comment in `late_mat_resolver.hpp:71-73` still says a compressed origin is refused; the
  `.cpp` (`:101-113`) supports it. Stale comment.

---

## Contradictions and complications (ranked, most threatening first)

1. **Slice 2's entry point is in the wrong layer.** The decode runs inside a representation
   converter in `compression/` (C1-C3), driven only by `pushdown_request`. The evaluator is a
   separate library that takes `cudf::table_view`. The plan's listed entry points
   (`scan_filter_analysis`, `scan_operator_input`) only build the request; the real seam is
   `compressed_scan.cpp:405-500` + `scan_filter_request`. A new directive kind and a
   dependency direction decision (compression -> evaluator, or a closure like the membership
   probe) are needed. No existing hook takes a device mask made from packed data.
2. **Evaluator fallbacks need decoded columns (slice 1, 2, 3).** Materialization Boundaries and
   non-compilable roots run through cuDF on `_input_table` (A6). A packed input has no
   `column_view`, so "evaluator accepts a packed input" only works for expressions NVRTC compiles
   whole; otherwise the column must be decoded anyway. Needs an explicit rule and a
   pre-check, not just a new binding kind.
3. **Filter sink cannot hand out a mask (slice 2).** It produces survivor indices and gathers
   (A7); single-tile batches never store ballots; ballot layout differs from `selection_mask`
   (32-word strips per 1024 rows, zero tail, counted `chunk_offsets`). Slice 2 needs a new sink
   mode (mask words in Simpatico layout, no gather, no host sync), not reuse of `select`.
4. **Slice 0's "one embedded header for both" does not fit as written.** Two different embed
   mechanisms (B2). The evaluator compiles with `--minimal` and no headers; the prelude needs
   `<cuda/std/type_traits>`. Realistic shape: one `.cuh` with no includes, embedded as a named
   header for Simpatico (changes the header-bundle hash, so every cached Simpatico kernel
   recompiles once) and as an optional device-runtime fragment for the evaluator. Two preludes to
   move (`kPrelude` part and `kNarrowUnpackPrelude`), and tests that grep rendered source.
5. **Slice 3a is not a small change.** The deferred column is decoded because it is in the
   selected set and all per-slot structures are positional (D7). Skipping it needs a "selected but
   not delivered" notion in the converter. Riders are installed after the provider inputs are
   built (`sirius_scan_manager.cpp:2137-2155`), so the skip set is not known when the request is
   made. A deferred column that is also a filter column still has to be read for wave 1.
6. **"One compile serves all batches" is weaker than stated (slice 1, 3c).** Source already
   varies per batch by nullability and carrier type (A1). Packed adds: divisor presence, validity
   kind (`all_valid` / `all_null` / `mask`), element type of `chunk_min`, and <= 32 vs > 32 bit
   paths. Above the scan a batch mixes many pinned chunks, each its own `compressed_table`; a pin
   may interleave compressed and uncompressed chunks (`late_mat/materialize.hpp:61-63`) and
   per-chunk carrier widths differ. "Mixed plans per batch" is the normal case for slice 3, so the
   fallback would fire often unless the kernel takes a per-chunk descriptor table.
7. **Nullable compressed columns have no working selective route today (B6).** The validity
   sidecar is directly usable by a kernel (bit i = row i), but `all_null` stores nothing, and the
   existing "random access" test (`probe_column`) says no for every nullable column. The slice 0
   view API must define random access itself and not reuse `probe_column`.
8. **Random-access view is not always available even for bitpack roots (slice 0).**
   `word_offsets` exists only after pin-time `keep_bitpack_word_offsets`, which skips nodes whose
   `chunk_count`/`chunk_bits` are routed to a child plan (B4). Those columns have no stable
   per-chunk metadata on device outside a decode. Host-tier and non-pinned inputs have none.
9. **Slice 2 gate queries may not exercise it.** Per-column constant ranges and dictionary
   equality already go through ballots; q6 is all ranges. The residual is what remains:
   multi-column conjuncts (q12 `l_commitdate < l_receiptdate`), non-range shapes, and
   nullable or non-bitpack columns. Check with the pushdown diagnostics what residual q6/q12/q19
   actually leave before using them as the gate.
10. **Slice 3b changes the directive model.** Today one port restores the whole bundle and the
    reading operator ends the ride (D1, D6). Reading one deferred column through the rowid while
    the rest keep riding needs the operator (not the pipeline task) to resolve the pin and a
    per-column "read through" state in `trace_through`.
11. **Per-row cost of chunk metadata (slice 1 perf).** Simpatico loads `chunk_bits`/`chunk_min`/
    `bp_offsets` once per block (block = one chunk). An evaluator tile is 4096 rows over 4 chunks
    with rows strided across lanes, so the metadata loads become per row (and per rowid in
    slice 3). The spike's hand-written kernels may not reflect this.
12. **Minor.** `kernel_abi.hpp` enum is at 124-138, not 65-79; `kernel_abi.cpp` rows are at
    82-107 and bindings at 185-209; `compression_converters.cpp` lives in `compression/`;
    `batch_lock_utils` passes through on same memory space, not same tier; resolver header
    comment about compressed origins is stale. NVRTC is opt-in (default `AST_INTERPRET`).
