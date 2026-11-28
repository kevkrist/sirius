### Proposals awaiting a human decision (nothing below is implemented)

**F2 -- who owns the host OR helper threads.** Today: `host_or_workers::shared()` (function-local mutex + `weak_ptr`), kept alive by a default member of
`sirius_memory_reservation_manager`; `accumulated_bloom_builder::finish` calls `shared()` on every publication.
- Change: the manager owns the workers outright (`std::unique_ptr<host_or_workers>` behind a forward declaration, created in its constructor only when
  `peer_islands` of its GPU spaces has >= 2 islands; accessor `host_or_workers* host_or()`); `accumulated_bloom_builder::try_create` already receives the spaces
  and stores the pointer next to its islands; `finish` passes it to `unite`, and with no workers (one island, or a test without a manager) runs the OR on the
  calling thread (`host_or_workers{1}` semantics). Delete `shared()`, its mutex and `weak_ptr`, and the `<thread>/<mutex>/<condition_variable>` includes from the
  manager header. Thread count and CPU list then come from `sirius_config` (the same `get_worker_startup_cpus()` the pools use) instead of `hardware_concurrency()`.
- Cost: about 60 changed lines in 5 files (manager hpp/cpp, host_or hpp/cpp, Bloom .cu) + test fixtures that divide islands on a full-P2P box must create
  workers themselves (`builder_access` option). Half a day with gates.
- Risk: low. Lifetime becomes simpler (manager outlives every builder already). One behaviour change: a 1-GPU or full-P2P engine starts no helper thread.
- Recommendation: DO IT, inside this PR before it is opened (it removes the only process-wide state the PR adds). Switch to `std::jthread` + stop token at the same time.

**F3 -- commit split / PR size (3.4k lines + the new tests).** After this resolution every commit has its tests (the "add unite" commit now carries the direct and fault
tests) and every commit builds (table below), so the remaining question is only one PR or a stack.
- Option A (recommended): a 3-PR stack: (1) `peer_islands` + `host_or` (memory leaf units, ~860 lines, no behaviour change), (2) `union_plan` + `unite` with the
  direct / fault tests (~2.6k lines, no caller, no behaviour change), (3) `feat(dynamic-filter)!` switch + deletion + docs (~1.7k lines, the only behaviour change and
  the only one to measure). Cost: none in code (the commits are already cut this way; three branch names + three descriptions). Risk: three reviews instead of
  one, bottom-up merge; (1) and (2) land dead code for a short time.
- Option B: one PR, squash-merged, description justifies the size (leaf units with their own tests, commit-by-commit review). Cheapest; hardest to review.
- Recommendation: A. Title of (3) carries `feat(dynamic-filter)!`; its description states the Q2 behaviour change, the numbers of section 6.1 / this section, and
  what is covered only by unit tests (full-P2P, no-P2P, islands of 3+).

**F4 (structure) -- interface wider than its one caller.**
- Change 1, test-only parameters: `finish_impl(root, stream, mr, islands, or_runner, report)` -> `finish(root, stream, mr)` only. Tests that need another grouping
  build the builder with it (`try_create` takes the island ids it would otherwise compute: one optional parameter at creation, validated there once), and read the
  workspace from the DEBUG-free `publication` (see change 3). The builder header then no longer includes `union_transfer.hpp` / `host_or.hpp`.
- Change 2, erasure layers: keep ONE executor type. `unite(request, host_or_workers&)`; delete the `host_or_executor` concept, `inline_host_or_executor` and
  `union_or_runner` (tests use `host_or_workers{1}`, which already runs inline). About -90 lines.
- Change 3, `publication_route` (4 values, folded to a bool by its only consumer): replace by what production reads: `publication{filters, bool crossed_host,
  bool degraded}`; the log prints the island / input counts `unite` already reports. `union_report` keeps only the fields the DEBUG line and the tests assert.
- Cost: about 250 changed lines, mostly tests (every `builder_access::finish(..., {.islands, .inline_or, .report})` call site: ~40); one day with gates. The #2570
  stack reads `route` in `build_filter_construction` (2 lines to adapt).
- Risk: medium-low; no algorithm change, but wide test churn right before the PR opens. Change 2 depends on F2 (who hands the workers to `unite`).
- Recommendation: do change 2 together with F2 (same files, net deletion). Do change 3 (small). Defer change 1 unless the reviewer of the real PR asks: it buys
  header hygiene only, and the test seam is honest about being one (`accumulated_bloom_test_access`).
