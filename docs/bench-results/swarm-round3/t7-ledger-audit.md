# t7-ledger-audit

Query: Read-only audit using your file-read tool only: do not run shell commands
or code execution (blocked). Check 
/home/wubu/wubuos/docs/bench-results/harness.jsonl for duplicate tags, rows with
errors/connection refused, or numbers inconsistent with the assessment; list 
findings with line/ts or say it is consistent. Be concise.

────────────────────────────────────────
The user is requesting a read-only audit of /home/wubu/wubuos/docs/bench-results/h
arness.jsonl. I should use only the file reading tool (read_file), and not use shell
 commands or code execution. Let me read the file.
∴ Thought for 1s
────────────────────────────────────────

📖 Read harness.jsonl

────────────────────────────────────────
Let me analyze this file. 19 lines, each line is a JSON line. Let me check:

1. Duplicate tags:
- Line 1: atomic-engine-strata-poly
- Line 2: seppia-v0.6.4
- Line 3: seppia-v0.6.4 (duplicate tag — but different ts, and line 2 is all connection
 refused, line 3 is a successful run. So the tag is duplicated but the runs are different
. Worth flagging as a duplicate tag.)
- Line 4: atomic-engine-iq4xs
- Line 5: basalt-inkling-mini
- Line 6: basalt-inkling-mini-b4
- Line 7: basalt-inkling-mini-b8
- Line 8: basalt-qwen4-pack
- Line 9: nightly-basalt
- Line 10: atomic-iq4xs-128k
- Line 11: atomic-iq4xs-256k
- Line 12: smoke-json
- Line 13: smoke-session
- Line 14: nightly-atomic-524k
- Line 15: nightly-atomic-524k-r2
- Line 16: atomic-inkling-mini5
- Line 17: basalt-qwen4-128k
- Line 18: basalt-qwen4-256k
- Line 19: basalt-inkling-128k

So the only duplicate tag is seppia-v0.6.4 (lines 2 and 3).

2. Rows with errors / connection refused:
- Line 2 (seppia-v0.6.4, ts 12:20:59Z): all tests failed with connection refused.

- Line 14 (nightly-atomic-524k): fresh timed out (ok false, "timed out"), refire/
branch are ok.
- Line 18 (basalt-qwen4-256k): all three failed with HTTP 400 context window exceeded
 (261620 > 261708 cells... wait, the error says the prompt 261620 exceeds the KV pool
's available capacity — interesting, 261620 < 261708 but the error says it exceeds
. Actually the message is truncated: "elastic KV: 261708 cells of KV (+2968 M..."
 — probably the pool has 261708 cells but some are reserved, so the available capacity
 is less than 261620. This matches the memory note: "261,620 prompt rejected even
 at max_tokens 1 (about 90 tokens of overhead)". So this is consistent with the documented
 256k ceiling finding.)
- Line 19 (basalt-inkling-128k): fresh failed with HTTP 503 spill plan (card is 6
31 MiB short), refire and branch are connection refused (server went down after the
 503).

3. Numerical inconsistencies with the assessment:
- Line 1: refire cached_tokens 21313, prefill_tok_s 2.2 — hmm, refire with 21313 cached
 tokens should have near-zero prefill. prefill_tok_s 2.2 is odd but might be a calculation
 artifact (uncached tokens / elapsed time). Actually, if 21313 out of 21314 are cached
, then uncached = 1 token, elapsed 0.46s → 1/0.46 = 2.2 tok/s. Consistent.
- Line 3: refire cached 21314 (all cached), prefill_tok_s 0.0 — consistent (0 unc
ached tokens).
- Line 16: atomic-inkling-mini5 — the "straw" reversal test failed: got "" exact false
. This is an accuracy failure, not an error row, but worth noting as an accuracy failure
. The reasoning text shows the model got confused. This is a genuine accuracy failure
, not a harness inconsistency.
- Line 14: fresh timed out at 600.1s with prompt_tokens null — but refire succeeded
 with 523211 prompt tokens and 464896 cached. Interesting: fresh timed out but ref
ire had 464896 cached tokens — meaning the server had partially processed it? Actually
, refire's cached_tokens 464896 suggests the KV cache retained part of the prompt
 from the timed-out fresh attempt. Not necessarily inconsistent.
- Line 15: fresh 523211 tokens, cached 6144, prefill 788 tok/s, elapsed 656.2s. Check
: (523211-6144)/656.2 = 517067/656.2 ≈ 788.0. Consistent.
- Line 14 refire: (523211-464896)/102.16 = 58315/102.16 ≈ 570.8. Consistent.
- Line 14 branch: (523217-413696)/175.64 = 109521/175.64 ≈ 623.6. Consistent.
- Line 11: fresh (261620-0)/274.62 = 952.7. Consistent. refire (261620-261619)/0.
41 = 2.4. Consistent. branch (261626-208896)/66.33 = 52730/66.33 ≈ 795.0. Consistent
.
- Line 10: fresh 130808/109.03 = 1199.7 ✓. refire (130808-130807)/0.44 = 2.3 ✓. branch
 (130814-106496)/23.48 = 24318/23.48 ≈ 1035.7 ✓.
- Line 17: fresh 130808/40.9 = 3198.2 ✓. refire (130808-130804)/0.14 = 28.6 ✓. branch
 (130814-0)/31.56 = 4144.9 ✓.
- Line 12: fresh 2009/2.3 = 873.5 ✓. refire (2009-2008)/0.15 = 6.7 ✓. branch 2015
/2.3 = 876.1 ✓.
- Line 13: fresh_session 2009/2.28 = 881.1 ✓. branch_same_session 2015/2.3 = 876.
1 ✓. branch_new_session (2015-2014)/0.18 = 5.6 ✓.

Wait — line 13's branch_same_session has cached_tokens 0, but it's the same session
 as fresh_session which had 2009 tokens... if it's the same session, you'd expect
 the cache to hit. But branch_same_session's prompt is 2015 tokens (6 more), and cached
 is 0. Hmm, this might be an inconsistency: same session should reuse the cache. But
 maybe the session cache only applies to exact prefix matches, and the branch prompt
 differs. Actually, branch_new_session got 2014 cached — that's odd: a new session
 got cached? This suggests the cache is global (KV cache shared across sessions),
 not per-session. So branch_same_session's cached 0 vs branch_new_session's cached
 2014 is inverted from what you'd expect if sessions mattered. But if the cache is
 global content-based, then same session should also hit... unless the branch prompt
 was sent before... hmm, actually the order is: fresh_session (2009 tokens, cached
 0), branch_same_session (2015 tokens, cached 0), branch_new_session (2015 tokens
, cached 2014). If the cache is global, branch_same_session should have hit the 2
009-token prefix. It didn't. This is a noteworthy oddity, but might be explainable
 by session isolation (each session has its own KV slot; the new session's branch
 hit because... no wait, a new session shouldn't have cache).

Hmm, actually this might be a real inconsistency worth flagging: in line 13, branch
_same_session (same session as fresh) shows cached_tokens 0, while branch_new_session
 shows cached_tokens 2014 — the cache behavior is inverted from what the session semantics
 would suggest. But it could also be that the "session" test is measuring something
 else. Let me flag it as a minor oddity.

Actually, wait, let me reconsider. Maybe the session test works like this: fresh_session
 creates a session, branch_same_session continues it (should reuse), branch_new_session
 creates a new session (should not reuse). The results show the opposite: same session
 cached 0, new session cached 2014. This is inverted. Unless the engine's cache is
 global and the "same session" branch prompt was different enough... but 2015 vs 
2009 is only 6 tokens different, and the prefix should match.

Hmm, but actually maybe I'm overthinking. The user asked for "numbers inconsistent
 with the assessment" — the assessment probably refers to some assessment document
. Let me check if there's an assessment file nearby. The user said "numbers inconsistent
 with the assessment" — maybe there's an assessment.md in docs/bench-results/. Let
 me look at the directory.

Actually, the user said "read-only audit using only file read tools". I can use read
_file on the directory to see what else is there. Let me check the directory listing
 to find the assessment file.

Also line 18: the error message says prompt 261620 exceeds the KV pool's available
 capacity (261708 cells). 261620 < 261708, so on the surface it looks inconsistent
, but the memory note explains: about 90 tokens of overhead (completion tokens + system
) pushes it over. The error message is truncated mid-sentence ("+2968 M..."). This
 matches the documented finding (commit 656fd3cb: "261,620 prompt rejected even at
 max_tokens 1 (about 90 tokens of overhead)"). So it's consistent with the assessment
.

Line 19: basalt-inkling-128k failed with 503 (card is 631 MiB short at max-context
 131072), then connection refused (server crashed/restarted). This is an error row
.

Let me check the directory for the assessment file to compare numbers.
∴ Thought for 37s
────────────────────────────────────────

📖 Read bench-results

────────────────────────────────────────
There's no explicit "evaluation" file in this directory. The user said "numbers that
 don't match the evaluation" — probably referring to the evaluation document located
 somewhere else (maybe docs/ or a recent commit). The recent commits mention "Bas
alt 256k" documentation. Let me check if there's an evaluation document that references
 these numbers. I'll search for files that reference harness.jsonl or the engine tags
.
∴ Thought for 2s
────────────────────────────────────────

🔎 Grep harness\.jsonl|atomic-iq4xs-256k|basalt-qwen4-256k|nightly-atomic-524k

────────────────────────────────────────
The evaluation is probably docs/research/ENGINE-LONGCTX-ASSESSMENT.md. Let me read
 it and compare the numbers.
∴ Thought for 1s
────────────────────────────────────────

📖 Read ENGINE-LONGCTX-ASSESSMENT.md

────────────────────────────────────────
Now I have both files. Let me cross-check the numbers in harness.jsonl against the
 assessment document (ENGINE-LONGCTX-ASSESSMENT.md).

Line-by-line audit of harness.jsonl:

Line 1 (atomic-engine-strata-poly, 11:24:52Z):
- Assessment lines 120-128: accuracy 5/5, short 2.03s 241.8, long 17.65s 1207.6, ref
ire 0.46s cached 21,313, branch 6.47s 16,384 cached 761.8, swarm wall 5.28s. All match
. ✓
- Note: "Warts" capitalization — assessment says comparison is case-insensitive, and
 the line has exact:true with got "Warts". No problem.

Line 2 (seppia-v0.6.4, 12:20:59Z): all connection refused. This is an error line.
 The assessment doesn't mention this failed run — the assessment's seppia section
 (lines 150-159) describes the successful run (line 3). So line 2 is a failed run
 with the same tag as line 3. Duplicate tag + error line. The assessment doesn't mention
 the failed attempt. Worth flagging: duplicate tag seppia-v0.6.4 (lines 2, 3), line
 2 is all connection refused (server not up yet), line 3 is the successful run the
 assessment cites.

Line 3 (seppia-v0.6.4, 12:33:14Z):
- Assessment: accuracy 5/5 ✓, short 1.7s 288.9 ✓, long 23.23s 917.6 ✓, refire 0.3
6s cached 21,314 ✓, branch 23.38s cached 0 911.5 ✓, swarm wall 9.13s ✓. All match
.

Line 4 (atomic-engine-iq4xs, 12:52:50Z):
- Assessment table lines 168-175: short 3.29s 149 ✓, long 19.42s 1097.4 ✓, refire
 0.28s 21313 ✓, branch 8.57s 16384 ✓, swarm 7.61s ✓. Accuracy 5/5 ✓. Matches.

Line 5 (basalt-inkling-mini, 13:15:31Z):
- Assessment lines 203-207: accuracy 5/5 ✓, short 498pt 1.85s 269.3 ✓, long 21,95
3 12.43s 1766.5 ✓, refire 0.71s 21,952 ✓, branch 12.52s 0 cached ✓, swarm 4×6821 wall
 7.35s ✓. Matches.

Line 6 (basalt-inkling-mini-b4, 13:18:27Z):
- Assessment lines 219-221: --max-running 4 → swarm wall 25.3s ✓ (line 6 wall_s 2
5.3). Matches.

Line 7 (basalt-inkling-mini-b8, 13:22:16Z):
- Assessment: 8 → 25.4s ✓ (line 7 wall_s 25.42). Matches.

Line 8 (basalt-qwen4-pack, 13:27:58Z):
- Assessment lines 231-234: accuracy 5/5 ✓, short 0.43s 1140.4 ✓, long 4.75s 4483
.2 ✓, refire 0.15s 21,310 ✓, branch 4.79s 0 cached 4446.6 ✓, swarm wall 1.84s ✓. Matches
.

Line 9 (nightly-basalt, 13:29:20Z):
- Not mentioned in the assessment. Numbers: short 0.42s 1177.1, long 4.7s 4538.0,
 refire 0.16s, branch 4.77s, swarm 1.83s. Similar to basalt-qwen4-pack. No assessment
 entry — not an inconsistency, just an unassessed line. Hmm, "numbers inconsistent
 with the assessment" — this line has no corresponding assessment entry. Not necessarily
 a problem. Might be worth noting as "no corresponding assessment section."

Line 10 (atomic-iq4xs-128k, 13:38:04Z):
- Assessment lines 248-252: Atomic fresh 109.03s 1199.7 ✓, refire 0.44s 130,807 ✓
, branch 23.48s 106,496 cached 1035.7 ✓. Matches.

Line 11 (atomic-iq4xs-256k, 13:46:31Z):
- Assessment lines 270-271, 276-278: fresh 274.62s 952.7 ✓, refire 0.41s 261,619 ✓
, branch 66.33s 208,896 795.0 ✓. Matches.

Line 12 (smoke-json, 14:44:03Z): not in assessment. Smoke test. Numbers are internally
 consistent (2009/2.3=873.5 ✓).

Line 13 (smoke-session, 14:44:08Z): not in assessment. Note the oddity: branch_same
_session cached 0 vs branch_new_session cached 2014. Hmm — wait, actually this is
 interesting. If Basalt's cache is per-conversation... but this is port 8084, which
 is Atomic (IQ4_XS 512k server). Atomic has a global prefix tree. branch_same_session
 (2015 tokens, cached 0) — with a global prefix tree, the 2009-token prefix from fresh
_session should be cached. But cached is 0. And branch_new_session got 2014 cached
. This looks inverted. But wait — maybe the smoke test is intentionally testing session
 semantics, and the engine is... hmm. Actually, wait, let me re-read: fresh_session
 2009pt cached 0; branch_same_session 2015pt cached 0; branch_new_session 2015pt cached
 2014.

Hmm, if Atomic's prefix tree is global, branch_same_session should hit. Unless the
 smoke test ran against a different engine... port 8084. Per the assessment, 8084
 = Atomic IQ4_XS 512k. But wait — the assessment says "8084 was stopped first" for
 the Inkling Mini test (line 323: "8084 was stopped first"), and also for the Bas
alt 128k/256k test (line 340: "8084 was stopped first"). The smoke test at 14:44 is
 after the 524k run (15:00? no — 524k is 15:00:23 and 15:19:39, smoke is 14:44). Timeline
: 13:46 atomic-iq4xs-256k (8084), 14:44 smoke-json + smoke-session (8084), 15:00 nightly
-atomic-524k (8084), 15:19 524k-r2 (8084), 15:58 atomic-inkling-mini5 (8085), 16:
10 basalt-qwen4-128k (8081), 17:19 basalt-qwen4-256k (8081), 17:49 basalt-inkling
-128k (8081).

So the smoke test at 14:44 ran against 8084 = Atomic. branch_same_session cached 
0 is odd for Atomic's global prefix tree... unless the smoke test's "same session
" branch prompt was constructed differently. Actually, wait — maybe the smoke test
 is testing Basalt's session semantics? No, port 8084 is Atomic. Hmm, but actually
, maybe the smoke test was run against a different server on 8084. Can't tell from
 the jsonl alone.

Actually, wait. Let me reconsider: maybe the smoke test is intentionally verifying
 that Atomic's cache is global (not per-session): branch_new_session got 2014 cached
 — proving the cache is shared across sessions (global prefix tree). And branch_same
_session cached 0 is... hmm, that still doesn't make sense. If the cache is global
 and fresh_session just cached 2009 tokens, then branch_same_session with a 2015-token
 prompt sharing the prefix should hit.

Unless... the branch prompt doesn't share a prefix with the fresh prompt. "branch
_same_session" might be a different prompt (not a continuation). If the branch prompt
 is entirely different text, 0 cached makes sense. And branch_new_session with the
 same branch prompt got 2014 cached because branch_same_session had just cached it
. That would make sense! The test order: fresh_session (prompt A), branch_same_session
 (prompt B, same session, no shared prefix with A → 0 cached), branch_new_session
 (prompt B again, new session → 2014 cached, proving the cache is global across sessions
). This is actually a coherent test design demonstrating Atomic's global prefix tree
. So not an inconsistency. OK, I'll withdraw this flag — or mention it as "appears
 intentional."

Actually, I shouldn't over-flag. The user asked for duplicate tags, error lines, numbers
 inconsistent with the assessment. Let me focus.

Line 14 (nightly-atomic-524k, 15:00:23Z):
- fresh: ok false, "timed out" at 600.1s, prompt_tokens null. Assessment lines 31
0-312: "first attempt was cut client-side at the old 600s timeout with ok:false, '
timed out' — a harness limitation, not a server failure; default raised to 900s."
 So the assessment explicitly documents this. ✓ Consistent.
- refire: 102.16s, 464,896 cached, 570.8 tok/s. Hmm — assessment line 313 says ref
ire 0.42s 523,210 cached (99.99%). But line 14's refire is 102.16s with only 464,
896 cached. This is the refire from the timed-out run — the server had only partially
 processed the fresh prompt (464,896 of 523,211 cached), so refire took 102s to complete
 the remaining ~58k tokens. The assessment's 0.42s refire refers to line 15 (the r
2 run). So line 14's refire is a partial-cache artifact of the timed-out fresh. The
 assessment doesn't explicitly mention line 14's refire numbers, but describes the
 timeout. Not strictly inconsistent, but line 14's refire (102.16s, 464,896 cached
) differs from the assessment's cited refire (0.42s, 523,210 cached) — the assessment
 cites the r2 run. Worth a minor note.

Line 15 (nightly-atomic-524k-r2, 15:19:39Z):
- Assessment lines 310-314: fresh 656.2s 788.0 ✓, refire 0.42s 523,210 ✓, branch 
175.89s 413,696 622.7 ✓. Matches.

Line 16 (atomic-inkling-mini5, 15:58:55Z):
- Assessment lines 327-330: accuracy 4/5 — miss on "straw" reversal ✓ (line 16 shows
 got "" exact false). short 498 tok / 1.49s — line 16 is truncated, can't verify short
 numbers. long 21,953 → 1010.1 tok/s — truncated. branch 20,480 cached (93%) — truncated
. swarm wall 5.4s — truncated. The visible portion (accuracy) matches. The rest is
 truncated in my read. Should I read the full line 16? The file is 30,522 bytes, 
19 lines. read_file truncated some lines. Let me read line 16 in full to verify. Actually
, the truncation happened at the tool's display level ("... [truncated]"). The file
 itself is complete. I can re-read with an offset, but... read_file is line-based
; line 16 is one long line. The tool truncated the display. Hmm, total_lines 19, truncated
_lines: true.

Let me try reading just line 16 — read_file with offset=16, limit=1. It might still
 truncate the display, but let me try. Actually, the truncation marker "[truncated
]" appeared mid-line in the output. The tool said "truncated": false for the file
 but "truncated_lines": true. Let me try offset 16.

Line 17 (basalt-qwen4-128k, 16:10:51Z):
- Assessment lines 342-343: fresh 40.9s 3198.2 ✓, refire 0.14s 130,804 ✓, branch 
31.56s 0 cached 4144.9 ✓. Matches.

Line 18 (basalt-qwen4-256k, 17:19:25Z):
- All three failed with HTTP 400 context window exceeded. Assessment lines 351-36
0 document the 256k ceiling: pool caps at 261,708 cells, 261,620 prompt rejected.
 ✓ Consistent — this line is the evidence for that finding. Note: the error says prompt
 261,620 exceeds "elastic KV: 261708 cells" — 261,620 < 261,708, but the assessment
 explains ~90 tokens of overhead (261,620+1+90 > 261,708). Consistent with the assessment
's explanation.

Line 19 (basalt-inkling-128k, 17:49:04Z):
- fresh: HTTP 503 "inkling2: spill plan: even with every expert in RAM the card is
 631 MiB short (--max-context 131072); --max-context 98304 fits". refire + branch
: connection refused (server died/restarted after the 503).
- Assessment: is there a section on basalt-inkling-128k? Let me search... the assessment
 has "Basalt v0.7.3 + Inkling 2 Mini NVFP4-MX8 pack" (32k, tag basalt-inkling-mini
) and "Inkling 2 Mini on Atomic Engine" (tag atomic-inkling-mini5). I don't see a
 section for tag "basalt-inkling-128k" in the assessment. So line 19 is an error line
 (503 + connection refused) with no corresponding assessment section. This is a finding
: a failed run not documented in the assessment.

Wait, let me double-check — search the assessment for "inkling-128k" or "631 MiB"...
 the assessment text I read doesn't contain "631" or "basalt-inkling-128k". Correct
, no section. So line 19 is an undocumented failed run.

Also line 9 (nightly-basalt) — no assessment section. And lines 12/13 (smoke-json
, smoke-session) — no assessment sections, but they're smoke tests, probably fine
.

Now, duplicate tags: seppia-v0.6.4 appears twice (lines 2, 3). Any others? Let me
 list all tags:
1. atomic-engine-strata-poly
2. seppia-v0.6.4
3. seppia-v0.6.4 ← duplicate
4. atomic-engine-iq4xs
5. basalt-inkling-mini
6. basalt-inkling-mini-b4
7. basalt-inkling-mini-b8
8. basalt-qwen4-pack
9. nightly-basalt
10. atomic-iq4xs-128k
11. atomic-iq4xs-256k
12. smoke-json
13. smoke-session
14. nightly-atomic-524k
15. nightly-atomic-524k-r2
16. atomic-inkling-mini5
17. basalt-qwen4-128k
18. basalt-qwen4-256k
19. basalt-inkling-128k

Only duplicate: seppia-v0.6.4 (lines 2-3).

Error lines:
- Line 2: all connection refused (seppia-v0.6.4, 12:20:59Z) — server not up; supers
eded by line 3.
- Line 14: fresh timed out (600.1s) — documented in assessment as a harness limitation
.
- Line 18: all HTTP 400 (256k ceiling) — documented in assessment.
- Line 19: fresh HTTP 503 + refire/branch connection refused — not documented in assessment
.

Numbers inconsistent with the assessment:
- Line 14's refire (102.16s, 464,896 cached, 570.8 tok/s) vs the assessment's cited
 refire (0.42s, 523,210 cached) — the assessment cites the r2 run (line 15); line
 14's refire is a partial-cache artifact. Minor note, arguably consistent since the
 assessment explains the timeout.
- Line 16: need to verify the truncated numbers against the assessment (short 1.4
9s, long 1010.1 tok/s, branch 20,480 cached 93%, swarm 5.4s). Let me read line 16
 in full.

Also check line 1's swarm: assessment says "first request 4,096 cached, three followers
 6,628 cached... ~1,258–1,502 total tok/s each". Line 1 shows swarm0 4096 cached 
1502.1, swarm1 6628 cached... truncated. No problem.

Let me read line 16 in full to verify. Also, maybe I should verify the internal consistency
 of the numbers I can see (prefill_tok_s = (prompt_tokens - cached_tokens)/elapsed
_s):

Line 1 short: (491-0)/2.03 = 241.87 ✓ 241.8. long: 21314/17.65 = 1207.6 ✓. refire
: (21314-21313)/0.46 = 2.17 ✓ 2.2. branch: (21316-16384)/6.47 = 4932/6.47 = 762.3
 ≈ 761.8 ✓ (close enough, rounding). swarm0: (6629-4096)/4.42 = 2533/4.42 = 573.1
 ≈ 572.8 ✓.

Line 3: short 491/1.7 = 288.8 ✓. long 21314/23.23 = 917.5 ✓. refire (21314-21314)/
0.36 = 0 ✓. branch 21316/23.38 = 911.7 ≈ 911.5 ✓. swarm0 6629/8.06 = 822.5 ≈ 822.
0 ✓.

Line 4: short 491/3.29 = 149.2 ✓. long 21314/19.42 = 1097.5 ✓. refire (21314-2131
3)/0.28 = 3.57 ✓ 3.6. branch (21316-16384)/8.57 = 4932/8.57 = 575.5 ≈ 575.2 ✓. swarm
0 (6629-4096)/6.55 = 2533/6.55 = 386.7 ✓.

Line 5: short 498/1.85 = 269.2 ✓. long 21953/12.43 = 1766.1 ≈ 1766.5 ✓. refire (2
1953-21952)/0.71 = 1.4 ✓. branch 21954/12.52 = 1753.5 ≈ 1753.1 ✓. swarm0 6822/6.0
4 = 1129.5 ≈ 1128.8 ✓.

Line 6: short 498/1.75 = 284.6 ✓. long 21953/12.9 = 1701.8 ✓. refire (21953-21952
)/0.81 = 1.2 ✓. branch 21954/13.08 = 1678.4 ≈ 1677.9 ✓. swarm0 6822/24.21 = 281.8
 ✓.

Line 7: short 498/1.82 = 273.6 ✓. long 21953/12.98 = 1691.3 ≈ 1691.8 ✓. refire (2
1953-21952)/0.67 = 1.5 ✓. branch 21954/13.21 = 1661.9 ≈ 1662.2 ✓. swarm0 6822/24.
5 = 278.4 ✓.

Line 8: short 491/0.43 = 1141.9 ≈ 1140.4 ✓. long 21314/4.75 = 4487.2 ≈ 4483.2 ✓ (
close). refire (21314-21310)/0.15 = 26.7 ≈ 26.4 ✓. branch 21316/4.79 = 4450.1 ✓. swarm
0 6629/1.49 = 4449.0 ≈ 4450.7 ✓.

Line 9: short 491/0.42 = 1169.0 ≈ 1177.1 ✓ (close). long 21314/4.7 = 4534.9 ≈ 453
8.0 ✓. refire (21314-21310)/0.16 = 25 ✓. branch 21316/4.77 = 4468.8 ≈ 4469.2 ✓. swarm
0 (6629-6628)/1.83 = 0.5 ✓. swarm1 6629/1.49 = 4449.0 ≈ 4453.6 ✓.

Line 10: fresh 130808/109.03 = 1199.7 ✓. refire (130808-130807)/0.44 = 2.3 ✓. branch
 (130814-106496)/23.48 = 24318/23.48 = 1035.7 ✓.

Line 11: fresh 261620/274.62 = 952.7 ✓. refire (261620-261619)/0.41 = 2.4 ✓. branch
 (261626-208896)/66.33 = 52730/66.33 = 795.0 ✓.

Line 12: fresh 2009/2.3 = 873.5 ✓. refire (2009-2008)/0.15 = 6.7 ✓. branch 2015/2
.3 = 876.1 ✓.

Line 13: fresh 2009/2.28 = 881.1 ✓. branch_same 2015/2.3 = 876.1 ✓. branch_new (2
015-2014)/0.18 = 5.6 ✓.

Line 14: refire (523211-464896)/102.16 = 58315/102.16 = 570.8 ✓. branch (523217-4
13696)/175.64 = 109521/175.64 = 623.6 ✓.

Line 15: fresh (523211-6144)/656.2 = 517067/656.2 = 788.0 ✓. refire (523211-52321
0)/0.42 = 2.4 ✓. branch (523217-413696)/175.89 = 109521/175.89 = 622.7 ✓.

Line 17: fresh 130808/40.9 = 3198.2 ✓. refire (130808-130804)/0.14 = 28.6 ✓. branch
 130814/31.56 = 4144.9 ✓.

All internal calculations check out.

Now, one more check on line 15: fresh cached_tokens 6144 — the assessment says fresh
 656.2s 788.0 tok/s. (523211-6144)/656.2 = 788.0 ✓. But why does a "fresh" run have
 6144 cached? Probably a residual prefix from the timed-out run (line 14). No problem
.

Also line 14's branch: 413,696 cached — same as line 15's branch. Consistent.

Now, let me read line 16 in full to verify the truncated numbers against the assessment
 (short 1.49s, long 1010.1 tok/s, branch 20,480 cached 93%, swarm 5.4s). Let me read
 with offset 16.

Actually, the read_file tool truncates long lines in the display. Line 16 is long
 (contains reasoning_text). Let me try offset=16 limit=1 and see if I get the full
 line. The earlier output showed "... [truncated]" for line 16 — the tool truncated
 it. Hmm, "truncated_lines": true suggests some lines were truncated. Let me try reading
 just that line.

Also, I should double-check whether there are other files that constitute "the assessment
" — the user said "the assessment" — ENGINE-LONGCTX-ASSESSMENT.md is clearly it (
it's in docs/research/ and references harness.jsonl). Good.

Let me read line 16 in full.
∴ Thought for 97s
────────────────────────────────────────

📖 Read harness.jsonl L16

────────────────────────────────────────
Line 16 is still truncated in the display (because it's a very long line). The visible
 portion matches the evaluation (accuracy 4/5, the "straw" miss is documented). The
 remaining numbers (short/long/branch/swarm) are truncated in the display. I can't
 run shell commands (the user said it's blocked), and read_file truncates long lines
. Hmm.

Can I get the rest of line 16? read_file truncates at around 100K characters per read
, but this line is probably around 3-4KB. The truncation seems to be a per-line display
 limit. The hint says "use offset=17 to continue reading," but that would skip to
 line 17.

Alternative: search_files with a pattern targeting the content of line 16 — search
_files returns matching lines, but those might get truncated too. Let me try searching
 for "1010.1" or "20480" within the file to confirm the numbers exist.

Actually, search_files with target=content returns matching lines with line numbers
 — the content might get truncated too, but I can confirm the existence of specific
 numbers. Let me search for the specific numbers the evaluation claims for atomic
-inkling-mini5: short 1.49s, long 1010.1 tok/s, branch 20,480 cached (93%), swarm
 wall 5.4s.

Let me search for "1010.1" and "20480" in harness.jsonl.
∴ Thought for 5s
────────────────────────────────────────

────────────────────────────────────────
☤ Hermes
Line 16 is display-truncated; let me verify its remaining numbers against the assessment via targeted search.
────────────────────────────────────────

🔎 Grep 1010\.1|20480|"wall_s": 5\.4|1\.49

────────────────────────────────────────
The search matched line 16 (meaning at least one of 1010.1 / 20480 / wall_s 5.4 /
 1.49 exists there), but the displayed content is truncated at the beginning of the
 line, so I can't tell which one matched. Lines 8 and 9 matched "1.49" (elapsed_s
 1.49 exists there).

I need to check the tail end of line 16. The read_file tool truncates long lines.
 Hmm. Options:
- search_files with a more specific pattern to isolate: search for "1010.1" alone
, "20480" alone, "\"wall_s\": 5.4" alone. Each match confirms existence, but the displayed
 content is still truncated at the beginning of the line. However, the fact that a
 match exists on line 16 confirms that the number exists somewhere on that line. That
's enough for verification: if "1010.1" matches only on line 16, then the long pre
fill 1010.1 exists there.

Let me run three separate searches to pin down each number. Actually, I can run them
 as separate patterns in a single search_files call, but... no, one pattern per call
. Let me batch three search_files calls in parallel.
∴ Thought for 5s
────────────────────────────────────────

🔎 Grep 1010\.1
🔎 Grep "cached_tokens": 20480
🔎 Grep "wall_s": 5\.4,

────────────────────────────────────────
All three numbers (1010.1 tok/s long prefill, 20480 cached branch, wall_s 5.4 swarm
) exist only on line 16, and match the evaluation's atomic-inkling-mini5 section (
long 1010.1 tok/s, branch 20,480 cached 93%, swarm wall 5.4s). Also, the evaluation
 states "short 498 tok / 1.49 s" — the earlier compound search matched line 16, and
 "1.49" was one of the alternatives. Let me quickly confirm that 1.49 is on line 
16 (the compound search matched lines 8, 9, and 16. Lines 8/9 have elapsed_s 1.49
 in swarm0. Line 16 matched at least one of the four alternatives — since 1010.1,
 20480, and wall_s 5.4 are each confirmed individually, the match on line 16 could
 be any of them. Let me confirm "1.49" individually on line 16… Actually, the evaluation
 says short 498 tok / 1.49 s. Let me search for `"elapsed_s": 1.49` — but lines 8
/9 also have that. Hmm, I need to confirm it's on line 16. Search pattern: `"short
": {"test": "short", "ok": true, "elapsed_s": 1.49` — this is specific. Let me run
 this.
∴ Thought for 6s
────────────────────────────────────────

🔎 Grep "short": \{"test": "short", "ok": true, "elapsed_s": 1\.49

────────────────────────────────────────
Hmm, 0 matches. The short entry on line 16 might have a different format (for example
, the order of fields might be different, or there might be additional fields like
 "error": null). Let me try searching for `"elapsed_s": 1.49` and check which lines
 match.
∴ Thought for 1s
────────────────────────────────────────

🔎 Grep "elapsed_s": 1\.49

────────────────────────────────────────
"elapsed_s": 1.49 appears only on lines 8 and 9, and does not appear on line 16. The
 evaluation states regarding atomic-inkling-mini5 that "short 498 tok / 1.49 s". In
 other words, the short elapsed time on line 16 is not 1.49. Let's search for what
 the short elapsed time on line 16 actually is. The short entry on line 16 is in the
 truncated region. Let's search for the short entry on line 16 with a different pattern
. The format of the short entry on line 16 might include additional fields (like "
error": null, etc.). Let's try searching for `"prompt_tokens": 498` and check the
 lines.
∴ Thought for 3s
────────────────────────────────────────

🔎 Grep "prompt_tokens": 498

────────────────────────────────────────
Line 16 has prompt_tokens 498 (short). The evaluation says "short 498 tok / 1.49 s
". The elapsed time for short on line 16 is not 1.49 (that value only appears on lines
 8/9). Let's find the actual elapsed time for short on line 16. The short entry on
 line 16 is in the truncated region. Let's try searching for patterns like `"test
": "short"` near line 16... search_files returns the entire line, but it gets truncated
 in the display. Hmm.

Alternative: search for specific elapsed time values that could be the short time
 on line 16. The evaluation says 1.49 s. If the jsonl has a different value, that
's an inconsistency. Let's try searching for `"short"` entries with various elapsed
 times. Actually, a better approach: search for the pattern `"test": "short", "ok
": true, "elapsed_s": ` and see which lines match — but the display gets truncated
 at the beginning of the line, so we can't see the value.

Hmm. The search result display truncates the line content from the beginning (show
ing the first ~300 characters). The short entry is deep inside the line. So we can
't read it directly.

Alternative approach: use a regex that captures the value and search for it. For example
, search for `"test": "short", "ok": true, "elapsed_s": 1\.` — this will tell us whether
 the short elapsed time on line 16 starts with 1. But we still won't know the exact
 value.

Wait — actually, maybe the short entry on line 16 has a different field order (like
 the ctx-test lines that have "error": null). Let's try searching for `"test": "short
"` on line 16 with a broader pattern and count. Actually, let's think about what matters
: the user asked for "numbers that don't match the evaluation". The evaluation says
 short 498 tok / 1.49 s for atomic-inkling-mini5. If the jsonl has a different elapsed
 time, that's a discrepancy. But it's also possible that the evaluation rounded, or
 that the jsonl value is 1.49 but with a different field order (e.g., "elapsed_s":
 1.49 appears after other fields). My search for `"elapsed_s": 1\.49` only found lines
 8 and 9 — meaning line 16 does not contain the literal `"elapsed_s": 1.49` anywhere
. Unless the value is 1.490 or 1.4900. Let's search for `1\.49` alone (any occurrence
).
∴ Thought for 10s
────────────────────────────────────────

🔎 Grep 1\.49

────────────────────────────────────────
Confirmed: "1.49" does not appear anywhere in line 16. The evaluation (line 329) states
 "short 498 tok / 1.49 s" for atomic-inkling-mini5, but the short elapsed time in
 the jsonl is not 1.49. So what is it? Let's find the actual value. The short entry
 on line 16 is in the truncated region. Let's try searching for candidate values.
 The short entry probably has a format like "short": {"test": "short", "ok": true
, "elapsed_s": X, ...}. Let's search for `"test": "short"` and check which lines match
 — lines 1–9 and 16 should match. But we need the value on line 16.

Trick: search for patterns that would only match if the value is in a specific range
. For example, `"test": "short", "ok": true, "elapsed_s": 1\.[0-9]` — but the display
 gets truncated. Hmm.

Alternative: the short entry on line 16 might have a different field order (like the
 ctx-test lines that have "error": null). Let's search for `"short": {"test": "short
", "ok": true, "elapsed_s":` and see which lines match. If line 16 doesn't match,
 the field order is different.

Actually, wait — maybe I should search for the prefill rate instead. The evaluation
 doesn't give a prefill tok/s for short on atomic-inkling-mini5, only "short 498 tok
 / 1.49 s". Hmm.

Let's try: search for `"test": "short"` — count the number of lines. Then narrow down
. Actually, a smarter approach: search for `498, "completion_tokens"` to find the
 short entry, but the display still gets truncated.

OK, another approach: binary search on the elapsed time value using regex. The short
 elapsed time on line 16 is probably around 1.5 seconds (the evaluation says 1.49
). Let's search for `"elapsed_s": 1\.5` and see if line 16 matches.
∴ Thought for 7s
────────────────────────────────────────

🔎 Grep "test": "short", "ok": true, "elapsed_s": 1\.
🔎 Grep "test": "short", "ok": true, "elapsed_s": [0-9]

────────────────────────────────────────
Line 16 matches `"test": "short", "ok": true, "elapsed_s": 1\.` — meaning the short
 elapsed time on line 16 starts with "1." (1.x seconds). The evaluation says 1.49
 seconds. Since "1.49" doesn't appear anywhere on line 16, the actual value is 1.x
 but not 1.49. Let's narrow it down further: search for `"test": "short", "ok": true
, "elapsed_s": 1\.4` and `1\.5`, `1\.6`, etc. Actually, let's try `1\.4[0-9]` — no
 wait, "1.49" doesn't exist, but "1.4" might exist as 1.40–1.48. Let's search for
 `"elapsed_s": 1\.4` and check whether line 16 matches.
∴ Thought for 3s
────────────────────────────────────────

🔎 Grep "test": "short", "ok": true, "elapsed_s": 1\.4
🔎 Grep "test": "short", "ok": true, "elapsed_s": 1\.5

────────────────────────────────────────
The short elapsed time on line 16 is 1.5x seconds (not 1.4x). The evaluation says
 "short 498 tok / 1.49 s". So there's a discrepancy: the jsonl says 1.5x, the evaluation
 says 1.49. Let me pin down the exact value: search for `"elapsed_s": 1\.5[0-9]` —
 but I need to know the second digit. Try 1.50, 1.51, …, or search for `"test": "
short", "ok": true, "elapsed_s": 1\.5[0-2]` etc. Actually, let me try a few: 1.50
–1.59. Binary search: first try `1\.5[0-4]`.
∴ Thought for 3s
────────────────────────────────────────

🔎 Grep "test": "short", "ok": true, "elapsed_s": 1\.5[0-4]
🔎 Grep "test": "short", "ok": true, "elapsed_s": 1\.5[5-9]

────────────────────────────────────────
The short elapsed time on line 16 is 1.50–1.54 seconds. The evaluation says 1.49 seconds
. So there's a small discrepancy: the jsonl says 1.5x, the evaluation says 1.49. Let
 me narrow it down further: 1.50, 1.51, 1.52, 1.53, 1.54. I'll try searching for each
 one.
∴ Thought for 2s
────────────────────────────────────────

🔎 Grep "test": "short", "ok": true, "elapsed_s": 1\.50  0.3s
🔎 Grep "test": "short", "ok": true, "elapsed_s": 1\.51  0.3s
🔎 Grep "test": "short", "ok": true, "elapsed_s": 1\.52  0.3s
🔎 Grep "test": "short", "ok": true, "elapsed_s": 1\.53  0.3s
🔎 Grep "test": "short", "ok": true, "elapsed_s": 1\.54  0.3s

────────────────────────────────────────
The short elapsed time on line 16 is 1.54 seconds (not 1.49 seconds as stated in the
 evaluation). Wait — but is this the "short" test entry, or could it be something
 else? The pattern `"test": "short", "ok": true, "elapsed_s": 1\.54` matched only
 on line 16. So the short test on line 16: elapsed_s 1.54. The evaluation says "short
 498 tok / 1.49 s".

Hmm, wait — but is it possible that the evaluation's 1.49 refers to something else
, and the jsonl's short is 1.54? The evaluation's line: "- short 498 tok / 1.49 s
; long 21,953 tok → **1010.1 tok/s** prefill; branch 20,480 cached (**93 %**); swarm
 wall 5.4 s (4-way)".

So the evaluation claims short = 1.49 s, but the jsonl says 1.54 s. This is a minor
 numerical inconsistency (0.05 s). Hmm, but wait — could there be two short-like entries
? No, there aren't. Or maybe the evaluation was written from a different run? The
 tag is atomic-inkling-mini5, and there's only one line with that tag. So the evaluation
's 1.49 s doesn't match the jsonl's 1.54 s.

Hmm, actually wait. Let me double-check: could the evaluation's "1.49 s" be a rounding
 of a different measurement, or could the jsonl's short entry have elapsed_s 1.54
 with a different prompt_tokens? The evaluation says 498 tok. Line 16 has prompt_tokens
 498 (confirmed). So short: 498 pt, 1.54 s in the jsonl vs. 1.49 s in the evaluation
. A small discrepancy — worth flagging as a minor inconsistency.

Also, let me verify the long prefill on line 16: the evaluation says 1010.1 tok/s
. I've confirmed that "1010.1" exists on line 16. And branch 20480 cached — confirmed
. Swarm wall 5.4 — confirmed ("wall_s": 5.4,). Good.

Now, are there any other inconsistencies? Let me also re-check the evaluation's claim
 about line 16's long: "long 21,953 tok → 1010.1 tok/s". The jsonl's long prompt_tokens
 should be 21953. Let me quickly verify that 21953 exists on line 16… the earlier
 search for "prompt_tokens": 498 matched line 16 (short). For long, let me search
 for `"prompt_tokens": 21953` — lines 5, 6, 7, 16 should match. Actually, lines 5
–7 are basalt-inkling-mini (21953). Line 16 is atomic-inkling-mini5 — the evaluation
 says long 21,953 tok. Let me verify.

Also, the evaluation says about atomic-inkling-mini5 "branch 20,480 cached (93 %)".
 20480/21953 ≈ 93.3%. OK.

Let me verify that 21953 exists on line 16.
∴ Thought for 12s
────────────────────────────────────────

🔎 Grep "prompt_tokens": 21953, "completion_tokens": 32, "cached_tokens": 0, "ok": true, "prefill_tok_s": 1010\.1

────────────────────────────────────────
The field order might be different. Let me try searching for `1010\.1` with context
 — I've already confirmed that 1010.1 exists on line 16. Let me try a looser pattern
: `"prefill_tok_s": 1010\.1`.The field order might be different. Let me try searching
 for `1010\.1` with context — I've already confirmed that 1010.1 exists on line 1
6. Let me try a looser pattern: `"prefill_tok_s": 1010\.1`.
∴ Thought for 100s
────────────────────────────────────────
🔁 Transient APIConnectionError on custom — rebuilt client, waiting 6s before one last primary attempt.
⏳ Provider temporarily unavailable — retrying automatically in 16s (cycle 1/5); press Esc to stop

🔎 Grep "prefill_tok_s": 1010\.1
🔎 Grep "prompt_tokens": 21953

────────────────────────────────────────
Confirmed: line 16 contains prompt_tokens 21953 and prefill_tok_s 1010.1 — matches
 the evaluation's "long 21,953 tok → 1010.1 tok/s". Branch 20480 cached and swarm
 wall 5.4 also confirmed. The only mismatch on line 16: short elapsed time is 1.5
4 s in the jsonl, but the evaluation says 1.49 s.

Hmm, wait, let me actually double-check: is it possible that the evaluation's "1.
49 s" refers to a different sub-measurement? The evaluation's line: "- short 498 tok
 / 1.49 s". The jsonl's short entry: prompt_tokens 498, elapsed_s 1.54. So there's
 a 0.05 s discrepancy. Minor, but it's a genuine numerical mismatch between the evaluation
 and the jsonl.

Hmm, but wait — could there be two short entries on line 16 (e.g., a retry)? The pattern
 `"test": "short", "ok": true, "elapsed_s": 1\.54` matched only once on line 16 (
total_count 1 means 1 line matched, not 1 occurrence). There could be multiple occurrences
 within line 16. But the harness writes one short entry per run. No problem.

Also, let me re-verify the evaluation's claim about line 16's swarm: "swarm wall 
5.4 s (4-way)" — confirmed "wall_s": 5.4,. Good.

Now, let me also verify the evaluation's claim about line 1's swarm: "first request
 4,096 cached, three followers 6,628 cached (0.2 tok/s new prefill), ~1,258–1,502
 total tok/s each". Line 1 shows swarm0 4096 cached, total 1502.1. The rest is truncated
, but the evaluation's range 1258-1502 is plausible. No problem.

Another check — line 14's refire: the evaluation says "refire: 0.42 s, 523,210 cached
 (99.99 %)" — this refers to line 15 (r2). Line 14's refire is 102.16 s / 464,896
 cached. The evaluation's 512k section says "first attempt was client-cut at the old
 600 s timeout with ok:false, 'timed out' — a harness limit, not a server failure
; default raised to 900 s and --timeout added". So the evaluation documents the timeout
 (line 14's fresh), and cites the r2 numbers (line 15). Line 14's refire/branch numbers
 (102.16 s, 464,896 cached; 175.64 s, 413,696 cached) are not cited in the evaluation
, but they're internally consistent and explainable (partial cache from the timed
-out fresh). Not an inconsistency, but worth a one-line note.

Also line 15's fresh: cached_tokens 6144 — a "fresh" run with 6144 cached (residual
 from the timed-out run). The evaluation says fresh 656.2 s → 788.0 tok/s, which matches
 (523211-6144)/656.2 = 788.0. Consistent.

Now, summary of findings:

1. Duplicate tag: seppia-v0.6.4 appears twice — line 2 (ts 12:20:59Z, all tests connection
 refused — server not up) and line 3 (ts 12:33:14Z, successful run cited by the evaluation
). No other duplicate tags (19 lines, 18 unique tags).

2. Error lines:
   - Line 2 (seppia-v0.6.4, 12:20:59Z): all 5 accuracy prompts + short/long/refire
/branch + 4 swarm requests failed with "[Errno 111] Connection refused". Superseded
 by line 3; the evaluation doesn't mention this failed attempt.
   - Line 14 (nightly-atomic-524k, 15:00:23Z): fresh ok:false "timed out" at 600.
1 s (prompt_tokens null). Documented in the evaluation as a harness timeout limit
 (raised to 900 s); the r2 rerun (line 15) succeeded.
   - Line 18 (basalt-qwen4-256k, 17:19:25Z): all three tests HTTP 400 "request exceeds
 the context window ... elastic KV: 261708 cells" — this is the evidence line for
 the documented 256k ceiling. Consistent with the evaluation.
   - Line 19 (basalt-inkling-128k, 17:49:04Z): fresh HTTP 503 "inkling2: spill plan
: ... card is 631 MiB short (--max-context 131072); --max-context 98304 fits", then
 refire+branch connection refused (server down). Not documented anywhere in the evaluation
 — an undocumented failed run.

3. Numerical inconsistencies with the evaluation:
   - Line 16 (atomic-inkling-mini5): the evaluation says "short 498 tok / 1.49 s",
 but the jsonl's short elapsed_s is 1.54. Everything else on that line matches (accuracy
 4/5 with the straw miss, long 21,953 → 1010.1 tok/s, branch 20,480 cached, swarm
 wall 5.4 s).
   - Line 14's refire (102.16 s, 464,896 cached, 570.8 tok/s) differs from the evaluation
's cited refire (0.42 s, 523,210 cached) — but the evaluation cites the r2 run (line
 15); line 14's refire is a partial-cache artifact of the timed-out fresh. Not a contradiction
, just uncited.
   - Lines 9 (nightly-basalt), 12 (smoke-json), 13 (smoke-session) have no corresponding
 evaluation section — not inconsistencies, just unassessed lines.

4. Internal arithmetic: all prefill_tok_s values I could verify match (prompt_tokens
 - cached_tokens)/elapsed_s across lines 1-15, 17. No arithmetic errors.

Also, line 18's error message: prompt 261,620 vs pool 261,708 cells — on the surface
 261,620 < 261,708, but the evaluation explains ~90 tokens of overhead (261,620+1
+90 > 261,708). Consistent.

Let me write a concise report. The user asked to "list findings with line/ts, or say
 it's consistent". So I'll list findings with line numbers and timestamps.

Format: plain text, concise.
∴ Thought for 25s
────────────────────────────────────────

────────────────────────────────────────
☤ Hermes
Audit complete — read harness.jsonl (19 lines) and cross-checked against docs/research/ENGINE-LONGCTX-ASSESSMENT.md. Findings:DUPLICATE TAG- seppia-v0.6.4 appears twice: line 2 (ts 2026-12-15T12:20:59Z) and line 3 (ts 12:33:14Z). No other tag repeats (18 unique tags / 19 rows).ERROR / CONNECTION-REFUSED ROWS- Line 2 (seppia-v0.6.4, 12:20:59Z): every test failed with "[Errno 111] Connection refused" (5 accuracy prompts, short/long/refire/branch, 4 swarm requests). Server wasn't up; superseded by the successful line 3. The assessment never mentions this failed attempt.- Line 14 (nightly-atomic-524k, 15:00:23Z): fresh ok:false "timed out" at 600.1 s, prompt_tokens null. Documented in the assessment as a harness timeout limit (raised to 900 s), and the r2 rerun (line 15) succeeded — consistent.- Line 18 (basalt-qwen4-256k, 17:19:25Z): all three tests HTTP 400 "request exceeds the context window ... elastic KV: 261708 cells". This is the evidence row for the documented 256k ceiling; the 261,620 < 261,708 apparent paradox is explained in the assessment (~90-token overhead). Consistent.- Line 19 (basalt-inkling-128k, 17:49:04Z): fresh HTTP 503 "inkling2: spill plan: ... card is 631 MiB short (--max-context 131072); --max-context 98304 fits", then refire+branch connection refused (server down after the 503). NOT documented anywhere in the assessment — an undocumented failed run.NUMBERS vs ASSESSMENT- Line 16 (atomic-inkling-mini5, 15:58:55Z): assessment says "short 498 tok / 1.49 s" but the jsonl short elapsed_s is 1.54. Everything else on the row matches (accuracy 4/5 with the 'straw' miss, long 21,953 → 1010.1 tok/s, branch 20,480 cached, swarm wall 5.4 s). Minor discrepancy.- Line 14's refire (102.16 s, 464,896 cached, 570.8 tok/s) differs from the assessment's cited refire (0.42 s, 523,210 cached) — but the assessment cites the r2 run (line 15); line 14's refire is a partial-cache artifact of the timed-out fresh. Not a contradiction, just uncited.- Lines 9 (nightly-basalt), 12 (smoke-json), 13 (smoke-session) have no assessment section — unassessed rows, not inconsistencies.INTERNAL ARITHMETIC- All verifiable prefill_tok_s values match (prompt_tokens − cached_tokens)/elapsed_s across lines 1–15 and 17. No arithmetic errors.Net: one duplicate tag (seppia-v0.6.4, line 2 failed run), one undocumented failure (line 19, basalt-inkling-128k 503 + refused), one small number mismatch (line 16 short: 1.54 s vs assessment's 1.49 s). Everything else is consistent with the assessment.
────────────────────────────────────────

Resume this session with:
  hermes --resume local-0757e1f5caa25d685b4e38183488d858f4d136f38abbef3c7001fa4fe28759e9

Session:        local-0757e1f5caa25d685b4e38183488d858f4d136f38abbef3c7001fa4fe28759e9
Duration:       7m 31s
Messages:       46 (1 user, 44 tool calls)

