# Non-Negligible Volume — Annex to the WaefreBeorn Umbrella License v3.7

This annex implements §1.8. It is evidentiary, not a copyright substantial-similarity test.

## Published floor

Inclusion is non-negligible when any of the following is true:

- The Work or a Derivative represents **more than 0.01% of the training-mixture tokens** or **more than 0.01% of the relevant source-file size**, or
- **Any unique canary or marker recovered** from the model, weights, adapter, or output, or
- A hash or corpus manifest shows the Work (or a verbatim copy) in the training mixture.

A figure at or below 0.01% with no canary recovery is presumed negligible, subject to rebuttal.

## Evidence methods

- Token-count or file-size measurement with the counting method stated.
- Unique canary or marker hits, including canary rotation records.
- Hash matches against the Work or a known copy.
- Training-corpus manifests, datasheets, or lineage records.
- Distillation-loss logs or references to the Work in the training objective.
- Comparable evidence the Licensor can show is reliable.

## Standard

The Licensor may raise a rebuttable presumption. The party opposing the presumption must rebut it by **clear and convincing evidence**. The presumption is not conclusive and does not shift the underlying copyright burden.

## Examples

- 0.005% of mixture, no canary: presumed negligible.
- 0.02% of mixture: presumption of non-negligible inclusion.
- Any canary recovery: presumption of inclusion.
- Verbatim copy in the corpus: inclusion established; volume still assessed.

Keep the counting method, sample size, and date with the evidence.