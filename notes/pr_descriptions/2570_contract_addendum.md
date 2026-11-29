# Addendum for the #2570 PR description: two contract commits that S6 needs

<!-- Draft. These two commits sit at the top of the #2570 branch (`prod/s6-contract-2570` c5ce3262 on `prod/stack4-2570-on-xfer` 3aec80e0). They are the only part of the dynamic-filter module that Early Probe Activation (S6, issue #1825) depends on and does not own, so they travel with #2570 instead of with S6. Paste the section below into the #2570 description. -->

## Terminal state for scheduling (2 commits, for S6 / #1825)

**Why here.** Early Probe Activation (the next PR in the stack) lets a hash join start its probe side before its build is deposited, once every dynamic filter that could still narrow a probe-side scan is final. To decide that, the join has to ask "is this Channel Terminal, is this Publication Session Terminal" from inside its task-creation hint, where it already holds its own operator lock. Until now both questions took the Channel's or the session's mutex, and the rule "a join whose Construction Site has finalized has a Terminal session" was only a debug assertion. S6 relies on both, so they are stated and tested where the code they describe lives.

**What changed.**

1. `feat(dynamic-filter): read channel and session terminal state without a lock`
   - `sirius_dynamic_filter_set::terminal()` is new; `dynamic_filter_publication_session::terminal()` no longer takes the session mutex.
   - Each mirrors its state in one atomic flag that is written once, under the mutex that already guards the transition: the Channel when registration is frozen and every Producer has finished, the session when it enters TERMINAL. The flags only ever go from false to true. `snapshot().terminal()` keeps its meaning.
   - No behaviour change for existing callers.
2. `test(dynamic-filter): guarantee a finalized construction site leaves its session terminal`
   - `docs/super-sirius/dynamic-filters.md` now states the guarantee: once a join's Construction Site has finalized, its session and its Channels are Terminal, whatever happened to the filter.
   - A test that also runs in release builds pins it for every way a construction can end: single- and multi-batch build, empty build, declined inventory, a begin that admits no construction, a declined task input, an incomplete collection, an owed publication that never ran, a failed publication, a cancellation, a plan disabled by replica restriction, a cross-rank merge joined without a filter, and a join without a Publication Plan.

**Size.** +505 / -5 in 8 files: source +32 / -4 (four files under `src/op/dynamic_filter/`), the rest tests and 4 doc lines.

**How it was verified.**

- New tests: `[dynamic_filter][channel_lifecycle]` and `[dynamic_filter][publication_lifecycle]`, including three concurrent cases (`[concurrent]`: a reader that sees a session Terminal sees its Channel Terminal; the flags never go back) built on the new `test/cpp/utils/thread_race_test_utils.hpp`.
- Each of the two commits builds `sirius_library`, `sirius_unittest` and `sirius_cuda_fault_test` and passes its own tests (commit 1: 400 assertions in 11 cases; commit 2: 570 assertions in 19 cases).
- ThreadSanitizer and AddressSanitizer / LeakSanitizer runs of these tests together with the S6 tests: no report in this code (details in the S6 PR).
- The full unit suite (`pixi run make test`) passes on the S6 head, which contains both commits.

**Not in these commits.** Nothing reads the new accessors yet; the first reader is `early_probe_activation` in the S6 PR.
