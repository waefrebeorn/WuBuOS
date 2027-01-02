# Rider Enforcement — Controls for v3.7/v3.8 Distributions

Implements §3.6.

## Per-release records

- Exact rider text hash.
- Rider version (date-based).
- SPDX expression including the rider hash where the tool supports it.
- `license-rider.json` sidecar in every release archive.

## CI

- Fail builds when the rider, hash, sidecar, or required support files are missing.
- Recommended badge: "rider present" / "rider hash verified."
- Do not allow a release to ship with a stale rider version.

## Display rules

- Click-wrap on a download page may satisfy display.
- No dark patterns: the rider must not be hidden behind extra clicks or buried in an unrelated flow.
- Rider must be text, not image-only; accessible to screen readers and search.
- Translations must carry the same commercial conditions.
- Oral or employee representations do not amend the license.

## Repository and fork rules

- Multi-license repos: the umbrella applies only to files that declare it.
- Public forks must preserve the rider and identifier.
- Automated mirrors must pass the rider or limit retention to 30 days.
- A private fork inside a Corporation still triggers obligations if commercially used.

## Submissions

- Third-Party Submission: rider as a leading comment or metadata field.
- Record the exact submission text, timestamp, and account setting in `NOTICE-LOG.md`.