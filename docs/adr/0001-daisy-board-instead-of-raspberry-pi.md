# Daisy board instead of a Raspberry Pi 4

Omni runs on a bought Daisy board (STM32H7 microcontroller with a built-in audio converter), and we design the circuitry around it. A Raspberry Pi 4 was already on hand and would have made loading player-written Effect code easier (an idea since dropped, see ADR 0002), but the Daisy has predictable low latency, starts almost instantly, and needs no separate audio converter board.

## Considered Options

- **Raspberry Pi 4 with an audio board**: Linux could contain software crashes for us, but it needs latency tuning, a boot wait, its own 5 V supply and an extra converter board.
- **Our own processor and converter board**: the most circuitry to learn from, but too risky as a first circuit board.

## Consequences

- A firmware crash stops all processing, so Omni has to fall back to Bypassed in hardware.
- Neural amp models are out of scope.
