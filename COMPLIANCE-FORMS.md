# Compliance Forms — WaefreBeorn Umbrella License v3.11

Templates, not legal advice. Each form carries a date and hash so a later dispute can show what was offered. Use `COMPLIANCE-SCHEMA.json` for machine-readable self-certifications.

## 1. Band I simplified acceptance (non-MaaS Corporation)

Click-wrap/email text:

> I accept the WaefreBeorn Umbrella License v3.11 for the Work identified below. I am a Corporation with Aggregate Gross Revenue of US$[amount] and am not operating a MaaS business using the Work. I will pay the Band [I/II/III] license-before-use fee of US$[amount] per year, the 5% royalty on Attributable Revenue above US$1M per Product, attribution, and quarterly reports. I elect [copay/copyleft] for distributed Derivatives. I understand that Populace and Small Business use remains free and that this acceptance does not apply to them.

Email template:

> Subject: Band I acceptance — [Licensee] — [Work/Release]
>
> [Name], [Title], [Licensee], [AGR], [Band], [Fee], [Election], [Work/Release], [Date]. Please confirm receipt and the effective date.

## 2. AGR / Populace self-certification

- Legal name, type, jurisdiction, and Affiliates.
- AGR for the last 12 months, currency, fiscal year end, and basis (GAAP/IFRS).
- Headcount (employees + independent contractors) and whether the entity is Populace, Small Business, Corporation, or Mega.
- Use types: internal, commercial product, hosted service, MaaS, training, distribution, derivative.
- Canary/mixture status: used/unknown, recovery, evidence.
- Certification date, signer, and electronic signature.
- Attachments: COMPLIANCE-SCHEMA.json record; supporting financials if requested.

## 3. Royalty report

`Product | Licensee | Affiliate | Period | Attributable Revenue | Lifetime US$1M credit | Royalty base | 5% royalty | Prior balance | True-up | Interest | Total | Notes`

Include the calculation: Attributable Revenue minus the US$1M lifetime credit (only once per Product), times 5%, plus true-up/interest. Quarters under US$10,000 are royalty-free.

## 4. Cure-notice response

> We received [demand/notice] on [date] concerning [Work/provision]. We [cured / are curing / dispute] by [date]. Cure details: [payments, elections, deletions, flow-downs]. We reserve all rights. Please confirm receipt and the next step.

A partial cure does not reset the 30-day clock; a complete good-faith cure within 90 days may pause royalty accrual for the corrected period only if not willful (§5.7).

## 5. Commercial inquiry auto-reply

> Thanks for your interest in WaefreBeorn Work. To determine your path, please send: (1) entity type and AGR, (2) whether the use is Commercial Use or Ingestion, (3) whether a Derivative will be distributed or hosted, and (4) whether it is MaaS. You will receive a response within 15 business days. If you are Populace or a Small Business, use is free under the Five Freedoms. If you are a Corporation above US$20M AGR, see RATE-CARD.md and COMPLIANCE-FORMS.md. Payment: PAYMENT-INSTRUCTIONS.md.

## 6. Compliance maintenance

Each Corporation also pays a US$250 annual compliance-maintenance amount, included in the applicable minimum. It funds notice monitoring and administration; it is not added to a computed fee that exceeds the minimum.

## 7. Invoice line items

- License-before-use fee: Band / AGR / percentage / floor applied / period
- Compliance maintenance: US$250/year, included in the applicable minimum
- Royalty: Product, Attributable Revenue, US$1M lifetime credit, 5%, quarter
- True-up: prior period, crossing date, correction
- Audit costs: shortfall above 5%, auditor, amount
- Interest: principal, SOFR + margin, compounding, days
- Total, currency, invoice date, payment terms

## 8. Reporting spreadsheet columns

`Product | Licensee | Affiliate | Period | AGR | Band | Fee | Work/Derivative | Attributable Revenue | Lifetime credit | Royalty | Prior balance | True-up | Interest | Total | Notes`

## 9. Training-data summary (copyleft distributions)

- High-level data sources and categories
- How the Work was included (verbatim, tokenized, transformed, synthetic)
- Approximate volume and the NON-NEGLIGIBLE.md basis
- Canary/hash evidence and rotation dates
- Distillation relationship, teacher, and whether the teacher was distributed
- Known omissions or limitations

Attach the summary with any copyleft distribution.

## 10. MaaS agreement request

- Legal name, Affiliates, AGR, and MaaS scope (endpoints, models, data, subprocessors).
- Whether the Work is embedded, hosted, fine-tuned, or distilled; first public endpoint date.
- Required commercial agreement, fee/royalty treatment, audit rights, flow-down, and termination.
- Attach the proposed agreement, data map, and security/privacy addendum.

## 11. Flow-down sample clause

"Licensee shall bind its customers and subprocessors that receive or process the Work or a Derivative to the same non-Commercial-Use default absent a license, and shall flow down the audit, record-keeping, notice, and flow-down obligations in the WaefreBeorn Umbrella License v3.11. Licensee remains responsible for its subcontractors' compliance."

## 12. De-minimis, currency, and tax

- **De-minimis reporting:** if annual Attributable Revenue for a Product is under US$10,000, a certification of no reportable use is sufficient; no detailed quarterly report is required unless the Licensor requests one or the threshold is crossed.
- **Currency:** use the average exchange rate for the reporting period; the Licensee bears conversion costs unless the invoice says otherwise.
- **Tax withholding:** the Licensee is responsible for any required withholding and gross-up unless the parties agree otherwise in writing.

## 13. Machine-readable schema

Use `COMPLIANCE-SCHEMA.json` for self-certifications; validate before filing or publishing.
