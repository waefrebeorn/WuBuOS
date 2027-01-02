# Canary Program — Annex to the WaefreBeorn Umbrella License v3.11

Implements §1.15 and the evidence hierarchy in §1.8.

## Rotation

- Rotate unique canary strings at least quarterly.
- Use a new string per distribution/release where practical; retire old strings after a defined window.
- Keep a rotation record: string, version, date, placement, and retirement.

## Minimum length and placement

- Minimum: 16+ characters of high-entropy text (or a comparable random token).
- Place canaries in representative files, model cards, prompts, and metadata.
- Use enough placement density that recovery is reliable across common extraction paths.
- Record the placement method and sample size.

## Presumption

- A recovered canary in outputs, weights, an adapter, or a downstream product creates a rebuttable presumption of inclusion.
- The presumption is rebuttable by clear and convincing evidence; it is not conclusive.
- Unknown-mixture models are presumed inclusive if canary recovery occurs.

## Evidence hierarchy

1. Canary recovery
2. Hash match
3. Training-corpus/manifest evidence
4. Statistical evidence (including n-gram overlap as supporting, not sole, evidence)

## Exclusion claims

A provider claiming the Work was not in its mixture should publish an annual high-level mixture summary and retain canary/corpus records. Failure to publish does not by itself establish inclusion, but it weakens an exclusion claim.

## Retention

Commercial users must retain training logs and canary records for three years. Audit scope may include logs sufficient to test inclusion, not full proprietary data.