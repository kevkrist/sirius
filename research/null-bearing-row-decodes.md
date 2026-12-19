# Why row decodes refuse null-bearing columns, and what unlocking costs

Ticket: [Why row decodes refuse null-bearing columns, and what unlocking costs](https://github.com/kevkrist/sirius/issues/54).
Checked against `main` at `759e2a0f3` (2026-12-19). Read-only: nothing built, nothing run.
Paths are relative to the repo root. `S/` = `src/compression/simpatico_codegen/src/`.
PR numbers are upstream (`sirius-db/sirius`). "Null-bearing" = the chunk's column has
`null_count > 0` (stored as validity kind `mask` or `all_null`); a schema-nullable column with no
nulls is stored `all_valid` and is never refused (`S/plan/validity.cpp:27-30`).

## Short answer

1. **Why refused.** A deliberate stop from the first version of decode pushdown, never lifted.
   The original plan says "Iteration 1 refuses null-masked columns throughout" because TPC-H has
   no nulls. No known bug. The missing piece is small: nothing shrinks the stored validity mask
   to the selected rows inside the scan's decode. The late-mat code that does shrink it was added
   later but sits behind a probe that still answers "full decode" for every null-bearing column,
   so it never runs.
2. **Cost to unlock.** Small-to-medium, one PR, for what slice 2 needs (null-bearing *value*
   columns through the compacted decode). Letting null-bearing columns also act as Simpatico's own
   filter sources is a separate, also small, step that slice 2 does not need.
3. **Docs.** Neither is right. `late-materialization.md` is right that compressed origins are
   admitted, wrong that the compacting routes gather the mask. `compressed-pinning.md` is stale:
   the installer has admitted compressed origins since #1670.

## 1. Where the refusal is, and where it came from

### The four stops as they stand

| # | Where | What it does |
|---|---|---|
| a | `S/plan/decompress.cpp:1554-1566` `probe_column` | `nullable = !tree.validity.empty()` forces `compact_route = full`. Equality answering is left on. |
| b | `S/simpatico_codegen.cpp:424-434` (scan pre-check) | `refuse("selected column is nullable")` for any selected column, before device work. The whole batch then decodes plain and the scan filters it itself. |
| c | `S/plan/decompress.cpp:1297-1302` `validate_request` | throws `unsupported_nullable_selection` when a selection meets a non-empty sidecar and the caller did not set `caller_reattaches_validity`. |
| d | `S/plan/decompress.cpp:1377-1379`, `:1389-1390` | post-decode checks: a selected output with nulls is an error; a predicate ballot (BOOL8) with nulls throws `unsupported_nullable_selection`. Caught at `S/simpatico_codegen.cpp:929-937`, which drains the streams and refuses the batch. |

Sirius-side consumers of (a): the scan's route planner (`src/compression/compressed_scan.cpp:182-198`)
and the reservation forecast (`:700-706`, any `full` column means "reserve the full envelope").

### History

| When | Commit / PR | What happened |
|---|---|---|
| 2026-08-19 | `77f1a71e0`, [#1474 Decompression pushdown](https://github.com/sirius-db/sirius/pull/1474) | Refusal born. Design doc in that commit (`DECODE_PUSHDOWN_PLAN.md:761-763`, since deleted by #1727): *"Nullability. Iteration 1 refuses null-masked columns throughout. A null model is one more `Consumer` concern (ballot with validity, compacted validity output) rather than a new variant per shape."* Line 673: IS NULL masks "not worth it for TPC-H (no nulls in the dataset)". Code comments at that commit: "Selection targets NOT NULL columns only; refuse rather than risk a mask/null interaction the selection wave has not modeled" (`decompress.cpp:1357-1360`), "iteration-1 selection has no null model — refuse (never corrupt)" (`:1501`). |
| 2026-10-19 | `e55178a7c`, [#1834 decode sessions](https://github.com/sirius-db/sirius/pull/1834) | Turned the refusal into the typed exception `unsupported_nullable_selection` and added the drain-then-refuse catch (stop d). No change of policy. |
| 2026-10-20 | `54899a9dd`, [#2182 nullable columns in simpatico](https://github.com/sirius-db/sirius/pull/2182) | Nulls became a sidecar beside the plan tree (`strip_validity` / `attach_validity`); codecs never see them. Added stops (a), (b), (c) in today's form. Stop (a) came from review: the probe still called null-bearing columns compactable, so the scan under-reserved; the fix was "return when the sidecar is not empty" ([review thread](https://github.com/sirius-db/sirius/pull/2182#discussion_r4285513805), [reply](https://github.com/sirius-db/sirius/pull/2182#discussion_r4294322877)). So (a) is a memory-safety fix that makes the probe tell the truth about (c). |
| 2026-11-17 | `b436889ad`, [#2582 compression on by default](https://github.com/sirius-db/sirius/pull/2582) | Wrote the `compressed-pinning.md` sentence "the late-materialization installer declines compressed origins because their null counts cannot be checked without decoding". True that day. |
| 2026-11-18 | `e9897d620`, [#1670 late-mat from compressed batches](https://github.com/sirius-db/sirius/pull/1670) | Added `column_null_count`, the `stripped_validity` opt-in on `decompress_column_rows` / `decompress_column_compacted`, `caller_reattaches_validity`, `gather_validity_bits` (`src/late_mat/multi_source_gather.cu:105-143`) and `attach_selected_validity` (`src/late_mat/materialize.cpp:215-263`). Did **not** touch `probe_column`. |

### Why the gather code is unreachable

Both entry points ask the probe first and return null before the opt-in is even looked at:

- `decompress_column_rows`: `probe_column(*tree).compact_route != bitpack_mask` → return null
  (`S/simpatico_codegen.cpp:1154-1159`).
- `decompress_column_compacted`: `route == full` → return null (`:1190-1194`).

For a null-bearing column the probe always says `full` (stop a). So `materialize_compressed`
(`src/late_mat/materialize.cpp:293-341`) falls through routes (a) and (b) to route (c): full decode
(which reattaches the mask) then one gather. `attach_selected_validity` is only ever called with an
`all_valid` sidecar and returns on its first line (`:230`). Its `all_null` and `mask` branches,
`gather_validity_bits`, and the `caller_reattaches_validity` branch of stop (c) are dead.

This was known when #1670 merged. Its own test file says so and pins it:
`test/cpp/late_mat/test_materialize_compressed.cpp:31-33` ("A nullable column reports the full
route whatever its plan (`simpatico::probe_column`), so every nullable case falls to the full
decode") and the cases at `:426-456` and `:458-492`, which assert the sparse walk and the mask
route decline a null-bearing column *whether or not the caller passes the sidecar pointer*. The PR
discussion does not mention it (review comments and reviews of #1670 searched for
nullable / sidecar / probe_column: no hits on this point).

So: results are correct today (nulls come back through the full decode), the price is a
full-width decode for every null-bearing deferred column, and the "gather by rows" code is an
unfinished second half.

## 2. What unlocking takes

### What slice 2 needs (stage A): null-bearing value columns through the compacted decode

The filter mask in slice 2 comes from the NVRTC kernel, which already drops rows whose predicate
is NULL ([Nullable columns in packed reads](https://github.com/kevkrist/sirius/issues/52)). The
columns decoded after it only need: values for the surviving rows, plus those rows' validity bits.

Checks to lift:

1. Stop (a): `probe_column` reports the plan's real route for a null-bearing column.
2. Stop (b): drop "selected column is nullable" for columns that are only decoded, keep it for
   columns that are filter sources (see stage B).
3. Stop (c) and the size/null check at `decompress.cpp:1377`: allow a selection on a non-empty
   sidecar when the decode itself shrinks the mask.

What is missing:

- **Validity under a selection, inside Simpatico.** One place should own it: `decode_request`
  (`S/plan/decompress.cpp:1331-1398`), right where `attach_validity` is called today (`:1375-1376`).
  Per route:
  - `full` route with a selection (`:1358-1367`): attach the mask to the full-width column
    *before* the `cudf::gather`, which then carries it. Today the gather runs first.
  - compacted routes under a mask (`bitpack_mask`, `delta_mask`, `dict_codes`, `str_split`): output
    is the surviving rows in ascending order, so result bit i = stored bit `survivor_indices[i]`.
    The index list already exists as a shared per-batch buffer (`mask_to_row_indices`,
    `S/simpatico_codegen.cpp:828-845`) but is only built when some column needs it; add "any
    delivered column is null-bearing" to `needs_survivor_indices`. Then it is the same kernel as
    `gather_validity_bits`.
  - row-set route (late-mat sparse walk): the row set is a per-chunk CSR
    (`S/codegen/selection/chunk_row_set.hpp:71-83`); either walk it, or keep the late-mat caller
    passing its `local_indices` (ascending, batch-local, `src/late_mat/prepared_selection.hpp:101-103`).
  - `all_null`: write an all-null mask of the survivor count; no gather.
- **Where the kernel lives.** `gather_validity_bits` is in `src/late_mat/`, which depends on
  Simpatico, not the other way round. Move it into Simpatico and delete
  `attach_selected_validity` plus the `stripped_validity` / `caller_reattaches_validity` opt-in, so
  there is one owner and no "caller must compact against the very selection it passed" contract.
  (Alternative: keep the opt-in and do the gather in the scan too. Two owners of one invariant;
  not recommended.)
- **Reservation.** The forecast at `src/compression/compressed_scan.cpp:700-726` will start
  saying "compacts" for null-bearing projections. That is the under-reserve the #2182 review
  caught, now in reverse: it is only safe once the decode really compacts them. The compacted
  envelope (`src/op/scan/sirius_gpu_scan_operator_data.cpp:769-772`) must also cover the output
  mask (1 bit per survivor) and the index list (4 bytes per survivor) when it is built only for
  validity.
- **Stream overlap.** `attach_validity` copies the mask and then does `stream.sync()`
  (`S/plan/validity.cpp:78-90`), added in #2182 review for lifetime safety. Inside a decode session
  that is one blocking wait per null-bearing column, which is what #1834 removed for values. A
  gather that reads the tree's mask directly needs no copy; the session already waits once at
  `finish()`. Worth doing in the same change so nullable columns do not lose the overlap.

Things checked that need no work:

- **Bit layout / offsets.** The sidecar is always rebased so bit i = row i of the chunk
  (`S/codegen/plan/validity.hpp:44-45`, `S/plan/validity.cpp:40-45`). Same layout as a cuDF mask.
- **Host-tier pins.** The sidecar mask is a device buffer filled when the blob is loaded
  (`S/api/compressed_table_io.cpp:728-742`), so by decode time it is on device whatever tier the
  blob came from. Late-mat only resolves GPU-tier pins anyway
  (`src/scan_manager/late_mat_resolver.cpp:82`). Not traced end to end for a host-tier scan.
- **Kernel race.** `gather_validity_kernel` writes bits with cuDF's `set_bit` / `clear_bit`, which
  are atomic on device (`cudf/utilities/bit.hpp:168-191`), so neighbours in one word are safe.
- **Strings / dictionary output.** The mask goes on the top-level column, as the full decode does
  today; no new shape.

### Not needed by slice 2 (stage B): null-bearing columns as Simpatico's own filter sources

If the pre-check (b) is lifted for filter sources too, three more things need a null rule, because
the value stored under a null is arbitrary and could pass a predicate:

- range ballot on a bitpack column: AND the ballot words with the validity words (both are
  "bit i = row i"; the two buffers are padded differently, so bound the loop);
- equality (BOOL8) ballot: stop (d) at `decompress.cpp:1389-1390` throws today; same AND;
- membership probes: contract today is "non-nullable BOOL8, null rows written false"
  (`test/cpp/scan/test_fused_membership_mask.cpp:440-442`).

Each is small. It can stay refused without hurting slice 2.

### Tests

Exist, and pin the refusal (must be turned around, not just added to):

- `S/../tests/test_scan_filter_session.cpp:629-693` (nullable BOOL8 declines), `:695-727`
  (null-masked `full` route declines the batch).
- `test/cpp/scan/test_fused_scan_filter_delivery.cpp:543`, `:788`, `:1139` (nullable selection
  refused, every row and column returned).
- `test/cpp/compression/test_compression.cpp:852-854` (SQL: projected null-masked column makes the
  scan filter by itself).
- `test/cpp/late_mat/test_materialize_compressed.cpp:426-456`, `:458-492` (sparse walk and mask
  route decline a null-bearing column).
- `test/cpp/scan/test_dynamic_filter_merge.cpp:2454` and neighbours (realign after a nullable mask
  decline).

Exist and stay valid as the oracle: `test_materialize_compressed.cpp` builds a column whose value
is its row id and whose nulls follow a fixed irregular rule (`:77-80`), checks value and validity
together, including a repeated unsorted selection (`:528-541`) and an all-null column
(`:555-608`). Today these pass through the full decode; after the unlock the same checks exercise
the gather.

Absent:

- any test that runs `gather_validity_bits` or the non-trivial branches of
  `attach_selected_validity` (unreachable, so untested);
- compacted decode of a null-bearing column per route: mask walk, index walk, `delta_mask`,
  `dict_codes`, `str_split`, `full` + gather, with and without `output_type` widening;
- mask edge cases: survivors straddling 32-bit words and 1024-row chunks, zero survivors, all
  survivors, nulls only among dropped rows (result must report `null_count == 0`), `all_null`
  under a selection;
- reservation: a null-bearing projection under the compacted envelope;
- an end-to-end TPC-DS-shaped query (null-bearing fact column, selective filter) comparing with
  CPU.

### Risks

- **Silent wrong nulls.** A misaligned mask gives right values with wrong validity. The row-id
  fixture above is built to catch exactly that; reuse it for the scan path.
- **Under-reserve** if the probe is lifted before the decode really compacts (the #2182 bug).
  Lift both in one change.
- **Half-lift.** Lifting (a) alone makes late-mat's dead gather live at once, with zero prior test
  coverage, and makes the scan request compacted routes that (c) then throws on mid-flight.
- **Per-chunk variation.** Null-bearing is per column per chunk, so one batch can mix shapes; the
  index list and reservation must be decided per batch, not per query.
- **Perf.** Building the index list for validity alone costs one kernel and 4 bytes per survivor
  on batches that today need none. A bit-compaction driven by the mask and its per-chunk counts
  avoids it; only worth it if measured.

### Size

**Small-to-medium.** The new device code is one bit-gather (already written), a few lines to
order attach-before-gather on the `full` route, and removing three checks: on the order of 150
lines. What makes it more than small: it crosses two layers (Simpatico decode, Sirius scan
planning and reservation), about eight existing tests assert the refusal and must be rewritten,
and the per-route test matrix above is new. One PR, a few days including tests. Stage B adds a
small PR if wanted.

## 3. The two docs

Code facts:

- The installer **admits** compressed origins, null-bearing included, when every chunk has its
  blob and records the sidecar: `pinned_column_nulls_are_safe`
  (`src/scan_manager/sirius_scan_manager.cpp:764-783`), used at `:1131` and `:1349`; resolver
  agrees (`src/scan_manager/late_mat_resolver.cpp:91-103`). Null counts are read from the header
  without decoding (`simpatico::column_null_count`, `S/simpatico_codegen.cpp:1120-1135`).
- For a null-bearing column the compacting routes **never run**; validity comes back through the
  full decode and its gather (section 1).

| Doc | Verdict | Should say |
|---|---|---|
| `docs/super-sirius/compressed-pinning.md:101-104` ("installer declines compressed origins because their null counts cannot be checked without decoding") | Stale since #1670 (written by #2582 the day before; #1670 edited the file but left it). | Compressed origins are admitted; the null count is read from the blob header. A null-bearing column from a compressed chunk is restored by a full decode plus gather, not a row decode. Drop the advice to use `compression => false` to get deferral. |
| `docs/super-sirius/late-materialization.md:237-246` | Right on admission. Wrong on mechanism: says the two compacting routes gather the stored bitmask. | Until the unlock: a null-bearing compressed column always takes the full decode, which reattaches the mask, then one gather; the compacting routes serve only columns with no nulls in the chunk. After the unlock the current text becomes true. |
| `docs/super-sirius/late-materialization.md:284-285` ("Compressed origins are refused on nullability grounds today anyway, above") | Stale, contradicts `:237-246` in the same file. | Delete the parenthesis. |
| Code comments repeating the wrong mechanism: `src/scan_manager/sirius_scan_manager.cpp:754-762`, `src/scan_manager/late_mat_resolver.cpp:91-95`, `S/api/simpatico_codegen.hpp:298-302` | Describe the opt-in as live. | Fix with the unlock (or delete with the opt-in). |

## For the map

- Slice 2's spec can assume stage A as a prerequisite PR inside Simpatico and the scan; it is not
  NVRTC work and does not depend on slices 0-1. It also speeds up today's late-mat for
  null-bearing compressed columns, so it can land and be measured on its own.
- Without stage A, slice 2 does not lose correctness: pre-check (b) refuses the batch before any
  device work and the scan decodes plain.
- The all-null rule differs by layer: packed reads fall back on all-null columns (decision in
  [Nullable columns in packed reads](https://github.com/kevkrist/sirius/issues/52)); the compacted
  decode can take them at no cost (constant mask).
- Open, not answered here: how often TPC-DS fact chunks are null-bearing per column (the ticket's
  premise "some selected column nearly always holds nulls" was taken as given, not measured).
