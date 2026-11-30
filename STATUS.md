# STATUS 2026-11-28 01:17 UTC

Final synthesis: `notes/DECISION.md` (read it first; this file is its short form).

Baseline (11-18 reference): base 15225 ms, tip (#2570) 15372 ms (15290-15320 in later sessions), DF off 16627 ms.

| Piece | Bucket | State | Suite gain vs tip (verified) |
|---|---|---|---|
| Shadow rule (`prod/shadow-2569` 8e049ef7, `prod/shadow-2570` cd89bbc8) | #2569 + #2570 | reviewed production code, fixes done; awaits user decision to apply to the PRs | -343 ms (-2.2%); q21 -306, q8 -35 |
| Transfer PR, production: islands (P2P merge) + pinned-host stage with CPU OR + P2P fan-out; standalone on main f1595eb3 (`prod/xfer-main` 8c99539f; stack over it `prod/stack-2569-on-xfer` 91dbc27f, `prod/stack-2570-on-xfer` 67aeb069; control `prod/ctl-stack-25{69,70}-on-main` 7abf43af / 61d61249) | transfer PR (lands first) | production code built, unit gates green (649+25 / 743+25 / 767+24), pre-commit clean, MEASURED 2026-11-28 (`notes/IMPL_TRANSFER_PR.md` sections 5-7); reviewer pass NOT done | standalone on main: -258 ms on 10 queries (q21 -187, q7 -35, q10 -20, q4 -14; others 0: one-shot on main); end state vs #2570+shadow on main: **-194 ms (-1.65%) on the 17 DF queries**; 22 q identical; finish 55-63 ms/GiB (old loop 193) | **REVIEW RESOLVED 11-28 (F1/F5/F6/F4-wording + nits; F2/F3/F4-structure await user, proposals in `notes/IMPL_TRANSFER_PR.md` "Review resolution"): authoritative heads `prod/xfer-main` 3acf9c06, `prod/stack2-2569-on-xfer` 319fa51d, `prod/stack2-2570-on-xfer` 3de4ff90 (every commit builds; adaptation commits folded). Re-measured: q21 -192.7, q7 -40.1, q10 -23.1, q6 +0.1; 22/22 identical; 654+27 unit cases.** |
| Transfer prototypes (`proto/xfer-d2d` b7d0eb81, `proto/xfer-host` 699b3dd8, `proto/xfer-compose` bfbf2a67) | superseded by the production row above | prototype verified; step 0 decided CPU OR between islands | -370..-410 ms vs old tip (before the shadow rule; overlap ~210 ms) |
| Eager scans, every join + gate 2 (`proto/eager-opt2` fdd2caec, "f1"); filter joins only (`proto/eager-probe` f05cfd12) | S6 PR | prototype verified (`notes/VERIFY_PROTO_EAGER.md`); design text only (PROTO_EAGER 6.8); admission / re-evaluation / notification outside locks unbuilt | -497..-512 ms (-3.3%); filter joins only -288..-324 |
| Combined shadow + xfer-d2d + eager (filter joins only) (`proto/combined` c5aa5bdf, measurement branch) | all | measured + verified (`notes/COMBINED.md` section 10) | **-786 ms (-5.1%)** (author -830); = base - 639 ms (-4.2%); DF on/off ~1.14x |

Overlap: shadow rule and transfer share ~210 ms (q21 j18, q8 j41). Eager is additive to both.
Not measured: combined with the every-join eager shape (estimate ~-970 ms).

Killed: OP1A/B, single-GPU build, hybrid one-shot (verification still running 11-28 01:15, `runs/vhybrid`, no verifier
note yet), OP4, OP5, option 2, gate 1, throttle K>=2, batched staging, replica relay, all kernel variants.
One line each in DECISION.md section 3.

## Open for the user (DECISION.md 4)
1. Apply shadow-rule branches to #2569 / #2570 (the #2570 one is a rebase = force-push).
2. TPC-H results never validated against DuckDB CPU (only identical to tip).
3. ncu permission denied for agents.
4. Hooks disabled in `/home/ubuntu/sirius/.claude/settings.local.json` (`disableAllHooks: true`).
5. Transfer design Q3/Q5/Q7/Q9: decided (architect's recommendations). S6 scope: joins without a filter, gate 2 vs issue text, throttle.
6. Landing order: #2570 alone is 1.0% slower than base.

## Next steps (DECISION.md 5)
1. Collect the hybrid one-shot verification.
2. Transfer step 0: DONE (CPU OR between islands).
3. Transfer PR: review resolved (`prod/xfer-main` 3acf9c06, stack `prod/stack2-*`); NEXT user decides F2 (thread ownership), F3 (PR split), F4 structure; then whole unit suite + sanitizers; old `prod/stack-*-on-xfer` kept for S6 (based on 67aeb069; S6 must rebase onto 3de4ff90).
4. S6: architect document, then developer -> reviewer; add the "PARTITION finalize => session Terminal" contract to #2570.
5. Measure combined with the every-join eager shape; repeat with production branches.
6. Shadow rule: sanitizer + per-commit builds; apply when the user says so.
7. Validate TPC-H against DuckDB CPU once.

## 2026-11-29 late: CLEAN PAUSE POINT
Heads: xfer bfce460b -> 0e9150b9 -> 4eef9fc6; stack4-2569 e46b1b69; stack4-2570 3aec80e0; s6-contract-2570 c5ce3262; s6 16d7c50c.
All gates pass at every head. Headline main 15,317 -> 14,363 ms (-954, -6.2%). Nothing running.
Next needs owner: push 2569/2570 upstream, open transfer + S6 PRs. PR texts: notes/xfer_pr_descriptions/, notes/pr_descriptions/.

## 2026-11-30: PUSHED UPSTREAM (owner said so)
Stack 2788 on sirius-db/sirius, all draft: 2784, 2785, 2786 (transfer 1-3), 2569, 2570, 2787 (S6). Push over SSH url (https has no creds); stack tool = gh stack (installed).
Open: 2570 conflicts with newer main cf6613f5 (src/sirius_extension.cpp, test/cpp/config/test_context.cpp) -> rebase 2570+S6, re-run checks, ask owner before re-pushing.
