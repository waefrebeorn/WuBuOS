# Archival and Preservation — Recommendation

Implements the long-term governance items in v3.11.

## What to preserve

- Exact release archive and hash manifest.
- The license version, RIDER.md version/hash, RATE-CARD.md version, and any compliance schema used.
- Notice log entries and, where available, canary rotation records.
- Formal demand letters and responses (confidential redaction as needed).

## Where

- Primary: the canonical repository tag/commit.
- Every tagged release includes a SHA-256 manifest of rider-bearing files (`LICENSE`, `RIDER.md`, model cards, and support files), and the release archive is snapshotted to Software Heritage and/or Archive.org where possible.
- Mirrors: Archive.org and Software Heritage are recommended for public works.
- For critical releases, a LOCKSS-equivalent or equivalent frozen archive is preferable to a single host.
- Keep hashes verifiable; publish the manifest alongside the archive.

## Across the 18 repos

- Each repo should carry the same license/support set and a release manifest.
- Record the pinned commit, tag, and support-file hashes.
- Re-verify after any version change; do not rely on a moving branch.

## Cadence

- Annual archival check.
- Immediately before any license version change.
- On any suspected tampering or missing rider.