#!/usr/bin/env python3
"""Gate: the swarm runner's per-model usage note picks the right text."""

import pathlib
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from swarm_prompt import model_usage_note  # noqa: E402


def check(name, cmd, needle):
    note = model_usage_note(cmd)
    assert needle in note, f"{name}: missing {needle!r} in:\n{note}"
    print(f"ok {name}")


check("qwen4", "hermes2 chat --model qwen4-35b-a3b", "Qwen4-35B-A3B")
check("qwen4 thinking-off", "--model qwen4-35b-a3b enable_thinking=False", "enable_thinking=False")
check("inkling", "hermes2 chat --model inkling-2-mini", "Inkling-2-Mini")
check("inkling reasoning_effort", "--model inkling-2-mini reasoning_effort", "reasoning_effort")
check("generic", "hermes2 chat --model other", "MODEL USAGE: follow the model card")

print("SWARM_PROMPT_OK")
