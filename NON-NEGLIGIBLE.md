# Non-Negligible Volume — Annex to the WaefreBeorn Umbrella License v3.11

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
- Statistical n-gram or embedding similarity as **supporting** evidence, not conclusive proof.
- Comparable evidence the Licensor can show is reliable.

## Sample canary strings

Use a generator or a high-entropy source; these are examples, not the actual strings:

- `WB-7f3c9a2e51d4b806-` (32 hex characters after the prefix)
- `wb-canary-2027q1-91ab7cd3e5f20486`
- A random UUID with a project prefix, e.g. `wubu-3f9a1c7e-5b2d-4a8f-9c6e-1d2b3a4f5c6e`

Record the full string, the rotation date, and the placement method. Retire old strings after the defined window.

## Manifest format

```
<sha256>  <relative/path>  <size bytes>  <rider version>  <date>
```

Example:

```
9f2c...e1  LICENSE  48211  v3.11  2027-01-06
3ab7...90  RIDER.md  2104  v3.11  2027-01-06
```

Include the rider text, model cards, and release archive. Keep the manifest with the archive hash.

## Standard

The Licensor may raise a rebuttable presumption. The party opposing the presumption must rebut it by **clear and convincing evidence**. The presumption is not conclusive and does not shift the underlying copyright burden.

## Examples

- 0.005% of mixture, no canary: presumed negligible.
- 0.02% of mixture: presumption of non-negligible inclusion.
- Any canary recovery: presumption of inclusion.
- Verbatim copy in the corpus: inclusion established; volume still assessed.
- High n-gram/embedding similarity alone: supporting evidence; pair it with a hash, manifest, or canary.

Keep the counting method, sample size, and date with the evidence.