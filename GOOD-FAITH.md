# Good-Faith Record — Aids Published for Compliance

This file is a public record that the Licensor made compliance simple, self-service, and visible. It is not legal advice. Use of a form is evidence of a person's effort to comply, not a waiver of any obligation.

| Date | Aid | Where | Why it helps |
|------|-----|-------|--------------|
| 2026-12-19 | MITNC-1.0 response and §15 deceleration clause | LICENSE §15 | Clarifies the anti-deceleration position |
| 2027-01-01 | v3.4 platform/grant conditioning | LICENSE §3.4, §17.2 | Limits platform grants to umbrella-consistent scope |
| 2027-01-01 | v3.5 anti-evasion targeting | LICENSE §5.7 | Names shell, platform, splitting, and transfer-pricing evasion |
| 2027-01-02 | v3.7 definitions, rider, and remedies | LICENSE §1.5d, §1.8, §3.5, Obligation I | Makes training, hosted inference, and rider notice explicit |
| 2027-01-03 | v3.8 canary program and rider verification | LICENSE §1.15, §3.6, CANARY.md, RIDER-ENFORCEMENT.md | Gives a repeatable evidence and notice process |
| 2027-01-04 | v3.9 definitions, boilerplate, and edge cases | LICENSE §1.2, §1.5, §17.8–17.14 | Fixes scope and adds standard contract terms |
| 2027-01-05 | v3.10 payment/collection, deterrence, and cure | LICENSE §5.3, §5.7, §11.6, §17.14–17.16 | Makes enforcement low-cost and closes avoidance paths |
| 2027-01-06 | v3.11 network invitation, notice/discovery, and forms | LICENSE Preamble, §0, §3.5–3.6, §17.7, §17.12 | Clarifies that branding is not conversion; adds CI, red-flags, trademark, self-review, and 30-day UB notice |

## Starting aids

- `FLOWCHART.md` — the "Am I free?" decision tree.
- `EXECUTIVE-SUMMARY.md` — the 500-word path.
- `RATE-CARD.md` — bands, royalty, MaaS, copay/copyleft, audit, and a worked example.
- `COMPLIANCE-FORMS.md` — Band I acceptance, self-certification, royalty report, cure response, and inquiry auto-reply.
- `PAYMENT-INSTRUCTIONS.md` — wire/ACH/stablecoin, 15-day window, receipts, collection agents.
- `EVIDENCE-KIT.md` — canary, hashes, notice log, archive rules, demand timeline, damages worksheet.
- `CANARY-GUIDE.md` — ten-step canary generation, testing, rotation, and preservation.
- `RED-FLAGS.md` — structures that invite §5.7 scrutiny.
- `TRADEMARK-GUIDELINES.md` — attribution and no-endorsement rules.
- `SELF-REVIEW.md` — annual licensor checklist.
- `.github/workflows/rider-check.yml` — sample CI that fails on missing rider files.
- `KNOWN-USERS.md` — optional redacted public log.

## Release practice

- Every tagged release includes a SHA-256 manifest of rider-bearing files and the short rider.
- The repository is snapshotted to Software Heritage and/or Archive.org where possible.
- The "Start here" box, `EXECUTIVE-SUMMARY.md`, and every tagged release note are updated the same day as a license version bump; tagged notes link the executive summary and repeat the commercial trigger.
- A public `CHANGELOG.md` separates clarifications from substantive changes.

## Release-note boilerplate

"This release includes the short rider, a SHA-256 manifest of rider-bearing files, and links to `COMPLIANCE-FORMS.md` and `PAYMENT-INSTRUCTIONS.md`. The repository snapshot is available at Software Heritage and/or Archive.org. See `GOOD-FAITH.md` for the aids published to date." 
