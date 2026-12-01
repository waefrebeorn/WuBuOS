# SM120 / Blackwell SASS references (via SubhoGhosh02, 2026-11-27)

Kept because this box's GPU is an **RTX 5050 Laptop, sm_120**, driven by a CUDA 12 toolkit that has no sm_120
codegen — so our kernels are `compute_80` PTX plus driver JIT, and every instruction-level question about what
actually runs on this part has to be answered from documentation rather than from the toolchain (see
`docs/SM_120_REFERENCE.md` and the CUDA/arch notes in `cuda-toolkit-and-arch-porting`).

## 1. SM120 ISA reference (reverse-engineered)

`https://kacper-daftcode.github.io/blackwell-isa/SM120_ISA_REFERENCE.html`

- Instruction-level reference for SM120, including the barrier/scoreboard section
  (`#barrier-scoreboard-system`) — i.e. how arrivals, the scoreboard and dependency stalls actually work on this part.
- Use it when a kernel's performance does not match the modelled instruction count: on sm_120 the difference between
  "8 warps in flight" and "the scoreboard serialises these" is not visible in PTX, and PTX is all the shipped toolkit
  emits.

## 2. cubit — SASS tuning guide, async memory ordering, proxy idioms

`https://github.com/kacper-daftcode/cubit`

- SASS-level tuning notes rather than CUDA-C folklore.
- **Async memory ordering / proxy idioms** — the `__pipeline_memcpy_async` → `cp.async` ladder and the proxy fences
  (`fence.proxy.async`) that CUDA C hides. Relevant the moment we try to keep weight slab copies off the critical path
  in the resident lane.
- Read this before writing any further hand-tuned GPU code, and before trusting a CUDA-C-level explanation of why a
  copy measured slow.

## How these fit what we already know

Our GPU measurements so far are all CUDA-C-level: the resident-lane ladder recorded that a single device serialises
work anyway, that per-call expert lanes lose to an 8-way CPU loop, and that the tensor-core path is ~6 TFLOP/s in the
shape we can feed it. None of that says whether the limiter is the instruction stream or the memory proxy — these two
references are the tools for asking that question at SASS level, which is where a JIT'd `compute_80` kernel actually
lands on this part.

Prompt: keep these as reading for the next GPU session, not as an action item. The CPU engine is currently at the
bandwidth wall (see `src/brain/docs/INKLING2-BANDWIDTH-LEDGER.md`) and the GPU question is separate work.
