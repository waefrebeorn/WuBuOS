# GCPU: an OS inside one resident CUDA graph - what is transferable to WuBuOS

Source (user link, 2026-12-14): https://x.com/machinestein/status/2131774061755973761
Repo: https://github.com/Generated-Computers/GCPU (Apache-2.0, 44 commits, latest
`554f7fb3a9d13e1a272f7dab6fda28df5418bcb4`). Author: Arip Asadulaev (@machinestein).

## What it claims

- **One CUDA graph, launched once, never returns.** Inside it: a scheduler, the agents'
  memory, a file system, bash/git/python3/sqlite3. After boot the CPU is frozen ("host jail"
  only for the few calls the GPU cannot run).
- TTFT **80 ms vs 193 ms** with vLLM (2.4x) because the model and each agent's memory stay
  resident; throughput "up to 1.5x".
- **Fork = copy-on-write snapshot in GPU memory, ~15 us, 30 B overlay.** 128 agent repo
  copies 0.035 s vs 13.3 s with git worktree (381x); patch+test all 128: 0.33 s vs 24.4 s
  (73x); 1,000 isolated tool turns 0.72 s vs 94 s with bwrap (130x).
- Encrypted lanes: plaintext exists only in GPU memory.

Vocabulary worth adopting exactly: **resident graph** (the kernel that is the OS), **lane**
(one client's connection into the graph), **park/resume** (agent between turns, KV stays
warm), **fork**, **agentd**, **enclave**, **host jail**, **GPU-only** (decline rather than
fall back).

## Why this lands on today's decode work

Independent measurement from this session's ledger (`DECODE-DISPATCH-BOUND.md`):

    q8_0_mv, 4.46 MB of weights:
      1 dispatch            50 us   (= 89 GB/s, 23% of roofline)
      8 dispatches, one tape 20.8 us each  (= 214 GB/s, 54% of roofline, 2.4x)

The 2.4x is what *overlap* buys, and our decode cannot get it because every dispatch carries
a full memory barrier (`vk_rt.cpp:3152`, `Dispatch::barrier = true` by default), so the
1,638 dispatches per token run in a strict chain. GCPU's answer is the extreme form of the
same insight: **stop dispatching per layer at all** - one resident graph, one launch.

## Mapping to our tree

| GCPU | WuBuOS equivalent | state |
|---|---|---|
| resident graph | persistent command buffers (`vk_rt.h:290` leg163) + a resident kernel | CBs exist; a resident *kernel* is `mk_gdn` (240 WGs co-resident, 0.5 us barrier, bit-exact) |
| lane | per-session stream against the same weights | partial (single-session today) |
| park/resume with warm KV | KV-FS - our brain keeps KV as a filesystem | designed, `wubuwizard` KVFS modules |
| fork (15 us, 30 B overlay) | CoW snapshot of a KV-FS generation | not built |
| per-agent VRAM file systems | `/n/*` 9P namespace + KV-FS | `/n` exists in the 9P subsystem |
| host jail | the Linux host seam behind the compositor | this is exactly our hosted-vs-bare-metal split |
| GPU-only mode (decline) | our rule that an absence must be probed and then stated, never faked | already our standard |

## Caveats before copying anything

- GCPU is **CUDA + nvptx64** (C 35%, CUDA 8%, Python 48%). We run **Vulkan/GLSL** on a
  laptop RTX 5050 with **8 GB**; their residency numbers presume far more VRAM than we have.
- Their "never returns" kernel needs a hardware scheduler/queue that CUDA graphs provide;
  in Vulkan the equivalent is a long-running dispatch with internal work-stealing plus our
  persistent CBs - not identical machinery.
- The transferable *idea* is not their stack, it is the accounting: **residency removes
  per-step launch and per-step TTFT cost**, which is precisely the term our ledger isolates
  at ~1.5 ms/token for launch and ~22.9 ms/token for serialised latency-bound kernels.

## One experiment this suggests, cheap and decisive

One dispatch per layer whose workgroups are partitioned across that layer's matrices (each
WG indexes its own weight buffer, activation in shared memory) and **no cross-WG barrier**.
Phase-3 numbers say that alone should move a layer from ~55 x 50 us to ~55 x 21 us. That is
the 104.7 bar's road, and it needs no CUDA and no new Vulkan plumbing.
