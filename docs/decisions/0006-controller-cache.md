# 0006: Remember "no controller" for one second

- **Status:** Accepted
- **Date:** 2026-12-11
- **Version:** 1.18.1 (default On from 1.18.2)

## Context

The game calls `XInputGetState` once per frame. With no controller, each call makes XInput scan the
registry and devices: ~0.21 ms per call (1.18 profile, 1.18.1 timing).

## Options considered

- Leave it.
- Remember "not connected" per slot for a short time; never cache a connected controller.

## Decision

The import slot 0x532304 points at a wrapper. After XInput reports "not connected", that slot answers
the same for `XInputRetryMs` (1,000 ms), then asks again. Shadow mode measured it first: never wrong,
and failed calls never wrote the caller's buffer.

## Consequences

- ~0.2 ms per frame saved; 65 h at one XInput call per second with no errors.
- A newly plugged-in controller is seen within one second.
