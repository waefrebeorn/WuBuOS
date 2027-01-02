# Canary Guide — Five Steps

1. **Generate.** Use a high-entropy string of at least 16 characters; make a new one per release or rotation (quarterly recommended).
2. **Place.** Put it in representative files, model cards, prompts, and metadata at enough density that recovery is reliable across common extraction paths.
3. **Test.** Run the exact output path (completion, embedding, adapter, downstream product) and record the raw result, model/version, and timestamp.
4. **Rotate and retire.** Keep a rotation record; retire old strings after the defined window.
5. **Preserve.** Save the original output and a SHA-256 manifest. A recovered canary creates a rebuttable presumption of inclusion under §1.15; the evidence hierarchy is canary > hash > manifest > statistical.

See `CANARY.md` for the full annex and `EVIDENCE-KIT.md` for the demand record.