# Evidence Kit — One Page

For a solo licensor: collect once, store in one place, and reuse for a demand.

## 1. Canary recovery

- Run the canary string through the exact output path you are testing (completion, embedding, adapter, or downstream product).
- Record the query/prompt, model/version, date/time, raw output, and the recovered string.
- If the string appears in weights or an adapter, capture a hash of the file and the surrounding metadata.
- Save the raw evidence; do not trim it before preserving the original.

## 2. Hash manifest

Format (one line per file):

`<sha256>  <relative/path>  <size bytes>  <rider version>  <date>`

Example:

```
9f2c...e1  LICENSE  48211  v3.10  2027-01-05
3ab7...90  RIDER.md  2104  v3.10  2027-01-05
```

Include the rider text, any model card, and the release archive. Keep the manifest with the archive hash.

## 3. NOTICE-LOG entry

`Date | URL or commit | Rider version | Method of display | Screenshot/archive link | Notes`

Log the first display and any re-display after a change. Oral or chat-only notice is insufficient under §3.5.

## 4. Screenshot and archive rules

- Capture the full page/screen, including the URL, timestamp, and the rider text.
- Save the original file, not a screenshot alone, when the artifact is digital.
- Archive the release to Software Heritage and/or Archive.org where possible; record the archive URL and digest.
- Keep a read-only copy; do not rely on a single host.

## 5. Demand timeline

1. Identify the Work, the provisions, the facts, and the requested response.
2. Send formal demand by email and certified mail (Obligation I; §17.8).
3. Allow 30 days for a monetary/non-public-use cure, except ongoing public distribution, willful evasion, or breach of an injunction.
4. If ignored, recover enforcement costs and pre-suit investigation costs (canary tests, archive pulls).
5. File in the venue in §17.12; seek injunctive relief or weight deletion only for weights shown to contain the Work.

## 6. Damages worksheet

`Unpaid fees + 5% royalty on Attributable Revenue above US$1M per Product + interest at SOFR + margin from the due date + audit costs (if shortfall >5%) + pre-suit investigation costs (after ignored demand) = demand total.`

State the period, the product, the attributable revenue, the calculation, and the payment instructions. Use `PAYMENT-INSTRUCTIONS.md`.

## 7. Preservation

Keep evidence for at least six years after termination or model deletion, or the applicable statute of limitations, whichever is longer (§17.14).