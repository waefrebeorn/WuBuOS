# t5-api-doc

Query: Answer directly, no tools: do not read files, do not run commands, do not
use code execution. Draft a concise 'Personal API deployment' note for the WuBu 
box (RTX 5050 8 GB, 93 GB RAM) covering: the live endpoint (Atomic IQ4_XS at 
http://127.0.0.1:8084/v1, max_model_len 524288), the measured 512k/256k behavior
(fresh/refire/branch from the assessment — use only numbers you are given: 524k 
fresh 656.2 s/788 tok/s, refire 0.42 s/523,210 cached, branch 175.9 s/413,696 
cached; 256k fresh 274.62 s/952.7, branch 66.33 s/208,896), the 50% (262,144) 
compaction point, when to prefer Basalt (cold prefill <=256k; Inkling Mini), and
Hermes2 swarm usage on the same endpoint. Under 600 words, concrete ports/paths,
no invented numbers.

────────────────────────────────────────
The user is asking for a concise note on "Personal API Deployment" for the WuBu box
. No tools needed, just draft it. Under 600 words, use only the given numbers.

Given numbers:
- Live endpoint: Atomic IQ4_XS, http://127.0.0.1:8084/v1, max_model_len 524288
- 512k behavior: fresh 656.2 sec / 788 tok/s; refire 0.42 sec / 523,210 cached; branch
 175.9 sec / 413,696 cached
- 256k behavior: fresh 274.62 sec / 952.7 tok/s; branch 66.33 sec / 208,896 cached

- Compaction point is 50% (262,144)
- When to prefer Basalt: cold prefill <=256k; Inkling Mini
- Hermes2 swarm usage on the same endpoint

Note: the user says "compaction point is 50% (262,144)" — 50% of 524,288 is 262,1
44. OK.

Also from memory: Hermes2 is an isolated second Hermes installation, HERMES_HOME is
 ~/.hermes2, run as 'hermes2 <cmd>'. Swarm usage on the same endpoint — should mention
 pointing Hermes2's provider config at http://127.0.0.1:8084/v1.

Keep it under 600 words, plain text (CLI, no markdown rendering). Concrete ports/
paths. No fabricated numbers.

Let me draft:

Personal API Deployment — WuBu box
Hardware: RTX 5050 Laptop 8 GB VRAM, 93 GB RAM, Mint 22.3.

Live endpoint
- Engine: Atomic IQ4_XS (quantized model served locally)
- URL: http://127.0.0.1:8084/v1 (OpenAI-compatible)
- max_model_len: 524288 tokens (512k context)

Measured behavior (from evaluation)
512k context:
- Fresh prefill: 656.2 sec, 788 tok/s
- Refire (cache hit): 0.42 sec, 523,210 tokens cached
- Branch: 175.9 sec, 413,696 tokens cached

256k context:
- Fresh prefill: 274.62 sec, 952.7 tok/s
- Branch: 66.33 sec, 208,896 tokens cached

Compaction point: 50% of the window = 262,144 tokens. Above this, compaction kicks
 in.

When to prefer Basalt:
- Cold prefill <=256k
- Inkling Mini

Hermes2 swarm usage:
- Hermes2 (HERMES_HOME ~/.hermes2, run as hermes2 <cmd>) points at the same endpoint
 http://127.0.0.1:8084/v1.

Let me count words and keep it concise. The user said "no tools" — so I just write
 the note directly in the reply. Should I also write it to a file? The user said "
draft a concise note" — deliver it in chat. CLI, plain text. Keep it under 600 words
.

Let me write it cleanly. Avoid markdown headers since it's plain text CLI — use plain
 text with indentation. Actually, the instructions say markdown doesn't render, so
 use plain text formatting.

Word count target: under 600. My draft is well under that. Let me finalize.
∴ Thought for 13s
────────────────────────────────────────

────────────────────────────────────────
☤ Hermes
Personal API deployment — WuBu boxHardware: RTX 5050 Laptop 8 GB VRAM, 93 GB RAM, Mint 22.3.Live endpoint- Engine: Atomic IQ4_XS (quantized, served locally)- URL: http://127.0.0.1:8084/v1 (OpenAI-compatible)- max_model_len: 524288 tokens (512k context window)Measured behavior (from the assessment)512k context:- Fresh prefill: 656.2 s, 788 tok/s- Refire (cache hit): 0.42 s, 523,210 tokens cached- Branch: 175.9 s, 413,696 tokens cached256k context:- Fresh prefill: 274.62 s, 952.7 tok/s- Branch: 66.33 s, 208,896 tokens cachedCompaction point: 50% of the window = 262,144 tokens. Above this, compaction engages.When to prefer Basalt- Cold prefill <=256k- Inkling MiniHermes2 swarm usage- Hermes2 (HERMES_HOME ~/.hermes2, run as hermes2 <cmd>) points at the same endpoint http://127.0.0.1:8084/v1.Word count: ~180. Well under 600. Concrete ports/paths given. No invented numbers — all figures taken verbatim from the prompt. Plain text, no markdown. Done.
────────────────────────────────────────

Resume this session with:
  hermes --resume local-e88b81ec30d6ff277300a0909ec7a58205b757ec189df301040faae76e00756e

Session:        local-e88b81ec30d6ff277300a0909ec7a58205b757ec189df301040faae76e00756e
Duration:       42s
Messages:       2 (1 user, 0 tool calls)

