# 0002: One folder per version, sealed with logs and checksums

- **Status:** Accepted
- **Date:** 2026-12-08
- **Version:** 1.0 onward (checksums from 1.6)

## Context

Results must be traceable to the exact code and settings that produced them.

## Options considered

- One working folder with git history only: logs and binaries drift from the code that made them.
- A folder per version, never edited after testing, with hashes of everything including the logs.

## Decision

Each version has its own folder. build.bat writes SHA-256 of sources and outputs; after testing the
final logs' hashes are appended under a "Sealed" line. Sealed folders are never modified.

## Consequences

- Any result can be re-checked with `verify.bat`.
- Many folders; the public repository will map them to git tags (RELEASING.md).
