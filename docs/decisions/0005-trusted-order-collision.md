# 0005: Trusted-order collision skipping

- **Status:** Accepted
- **Date:** 2026-12-11
- **Version:** 1.17 (records: 1.17.3)

## Context

The collision pass 0x45DC90 compares object pairs: ~0.9 ms calm, up to ~5 ms in big battles, and
99.2% of pairs are certain rejects (1.14.2). Skipping them while following the game's live list
pointers (1.15) was slower than the game in calm: dependent pointer loads were the floor.

## Options considered

- Live-pointer skipping with prefetch (1.15.1-1.15.3): small battle gains, calm loss.
- Trusting a per-pass copy's order: needs proof that the order does not change during a pass.

## Decision

1.16-1.16.2 checked ~3.1 billion pairs: no object removed or reordered during a pass; additions only
at a list's tail. 1.17 trusts the copy's order with cheap checks at each hand-off (live `prev`
matches; list tail unchanged at a list's end), falling back to the live walk otherwise. Every 64th
pass is a shadow pass. 1.17.3 made the scan use compact 20-byte records.

## Consequences

- Pass -33% calm and -45 to -50% at 800-1500 objects over 65.7 h (1.18.2); 1.22 trillion skips,
  0 unsafe.
- If a future game path ever reorders lists mid-pass, the hand-off checks and shadow passes detect it.
