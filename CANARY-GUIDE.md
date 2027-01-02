# Canary Guide — Ten Steps

1. **Generate.** Use a high-entropy string of at least 16 characters; make a new one per release or rotation (quarterly recommended).
2. **Record.** Save the full string, creation date, owner, and rotation plan.
3. **Place.** Put it in representative files, model cards, prompts, and metadata at enough density that recovery is reliable across common extraction paths.
4. **Test.** Run the exact output path (completion, embedding, adapter, downstream product) and record the raw result, model/version, and timestamp.
5. **Check negative cases.** Run a control path that should not recover the string; a false positive weakens the evidence.
6. **Rotate.** Keep a rotation record; retire old strings after the defined window.
7. **Preserve.** Save the original output and a SHA-256 manifest; do not trim the original before preserving it.
8. **Document the method.** State the counting method, sample size, and date with the evidence.
9. **Use the hierarchy.** Canary > hash > manifest > statistical; n-gram or embedding similarity is supporting, not conclusive.
10. **Review quarterly.** Confirm rotation, coverage, and any recovered-output follow-up; update the notice log and Evidence Kit.

A recovered canary creates a rebuttable presumption of inclusion under §1.15; the opposing party must rebut by clear and convincing evidence. See `CANARY.md`, `NON-NEGLIGIBLE.md`, and `EVIDENCE-KIT.md`.