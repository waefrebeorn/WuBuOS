"""Per-model swarm worker usage notes.

The runner prepends this to every worker prompt so the model knows how it is
supposed to be used (thinking/effort, tool format, known caveats), from the
public cards and the Strata serve parameters. Keep it factual; no invented flags.
"""

QWEN4 = (
    "MODEL USAGE (Qwen4-35B-A3B): 35B-A3B, 1M context; thinking mode is ON by default. "
    "Disable with chat_template_kwargs enable_thinking=False for tool/low-latency work. "
    "Sampling: temp 0.7/top_p 0.8 for deterministic tool work, 1.0/0.95 for creative; "
    "presence_penalty 1.5, top_k 20. Known caveats: CJK bleed (use the No-CJK-Bleed variant "
    "or a better quant) and long thinking/loops (better quants/effort caps)."
)

INKLING = (
    "MODEL USAGE (Inkling-2-Mini): 26B/5B-active VLM, 1M context. Reasoning is set by "
    "reasoning_effort (low/high) via chat_template_kwargs; enable_thinking has NO effect on this "
    "model. Use reasoning_effort=low for scoped edits/speed, high for defect analysis. "
    "Tool calls use the template's invoke_tool_json format."
)


PARTICLE = (
    "MODEL USAGE (Particle-1 via Agentastic): free coding model, 1M context, vision, "
    "128k output, thinking None/Low/High/Max, no daily request cap including guests. "
    "Select agentastic:particle or agentastic:code-free; do not let Auto pick another model. "
    "Review and resume with agentastic resume --last; code review with agentastic review."
)


def model_usage_note(agent_cmd):
    """Return the usage note for the model named in the agent command (or generic)."""
    m = (agent_cmd or "").lower()
    if "particle" in m or "agentastic:code-free" in m:
        return PARTICLE
    if "inkling" in m:
        return INKLING
    if "qwen4" in m:
        return QWEN4
    return "MODEL USAGE: follow the model card for thinking/effort and tool-calling format."
