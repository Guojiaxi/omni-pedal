# Omni design

**Status: approved on 2026-12-28.** Terms in capitals are defined in [GLOSSARY.md](../GLOSSARY.md). Electronics are covered in [hardware-notes.md](hardware-notes.md).

## Goal

Omni is a personal guitar and bass pedal. The player writes a Config that lists Effects and their parameters, Uploads it over a Link, and Omni changes to it without interrupting the sound.

## MVP

The MVP is done when a breadboard version passes the [MVP tests](#mvp-tests).

| Included | Later |
|---|---|
| Drive, EQ and delay | Chorus and reverb, then other Effects |
| One stored Config, holding several Effects | Several stored Configs, with Select |
| Upload over USB-C, with a PC command-line tool | Wireless and other Links |
| One footswitch, one Strength knob, a small screen and an LED | More Layouts |
| Breadboard | Circuit board and enclosure |
| | Looper |

Neural amp models are out of scope.

## Config

A Config is a JSON file. Effects are applied in the order listed.

```json
{
  "version": 1,
  "name": "Crunchy echo",
  "layout": "standard",
  "effects": [
    { "type": "drive", "gain": 0.7, "tone": 0.4, "level_db": -6 },
    { "type": "eq", "limit_db": 12, "low_hz": 100, "low_db": -3, "mid_hz": 800, "mid_db": 4, "high_hz": 5000, "high_db": 2 },
    { "type": "delay", "time_ms": 350, "feedback": 0.3, "mix": 0.4 }
  ]
}
```

### Rules

Omni rejects a faulty Config and never corrects it. A Config is faulty if any of these is true:

- It is not valid JSON, or has anything after the closing brace.
- It is larger than 4 KB.
- `version` is not 1.
- A key is unknown, repeated or missing.
- `name` is not 1 to 32 printable ASCII characters.
- `layout` is not the name of a Layout that Omni has.
- `effects` is empty, or has more than 8 entries.
- A number is outside its range. Numbers are first rounded to about 7 significant digits, so 1.00000001 counts as 1.

Names of keys, Layouts and Effects are case-sensitive. The same Effect can appear more than once.

### Effect parameters

The ranges are starting values, to be tuned by ear.

| Effect | Parameter | Range | Meaning |
|---|---|---|---|
| drive | `gain` | 0 to 1 | 0 to 40 dB of gain into the distortion, in even dB steps |
| drive | `tone` | 0 to 1 | Darkest to brightest |
| drive | `level_db` | -24 to 12 | Volume after the distortion |
| eq | `limit_db` | 1 to 24 | The most that any band of this EQ may cut or boost |
| eq | `low_db`, `mid_db`, `high_db` | -`limit_db` to `limit_db` | Cut or boost for each band |
| eq | `low_hz` | 40 to 500 | The low band acts below about this frequency |
| eq | `mid_hz` | 200 to 4000 | Centre of the middle band |
| eq | `high_hz` | 1500 to 10000 | The high band acts above about this frequency |
| delay | `time_ms` | 20 to 2000 | Time between echoes |
| delay | `feedback` | 0 to 0.95 | How much of each echo repeats |
| delay | `mix` | 0 to 1 | 0 is only the incoming sound, 1 is only echoes |

All frequencies are in Hz. The EQ's bands may overlap, in which case their cuts and boosts add up.

## Verifying and changing a Config

1. **Receive.** Check that the message arrived complete and undamaged.
2. **Validate.** Check the Config against the [rules](#rules) and parameter ranges.
3. **Fit.** Add up the worst-case processor cost and memory of every Effect in the chain, plus a fixed overhead, and compare the totals with the limits.
4. **Prepare.** Build the new chain beside the running one, read its parameters back, and compare them with the parsed values. The JSON text is not used for this, because a value such as 0.7 has no exact binary form.
5. **Change.** Crossfade from the old chain to the new one over about 20 ms. Old echoes fade out with it.
6. **Save.** Store the Config so that it survives power-off.
7. **Report.** Send the result and the active values back over the Link.

If any of steps 1 to 4 fails, the current Config keeps playing. The reason appears on the screen and is sent back over the Link.

### Processor costs

The Platform supplies the cost of each Effect as a table. The Seed3's table is measured on the board, with the slowest allowed parameter values and with delay memory in the slower external memory. Until then it holds placeholders, marked as such, and passing the Fit check says nothing about real speed.

### Saving

- Omni keeps two save slots, each with a checksum and a sequence number. It loads the newest undamaged one at power-up, and always writes to the other. Losing power during a save therefore leaves the previous Config intact.
- If the newest saved Config no longer passes the checks, Omni says so. It does not fall back to the older one.
- If a save fails, the new Config keeps playing and the reply says that it was not saved.
- Saving runs in small steps that never block the main loop or the audio. The firmware does not run from the flash memory that it saves to. The chip's internal flash is only 128 KB ([Daisy bootloader guide](https://docs.daisy.audio/tutorials/_a7_Getting-Started-Daisy-Bootloader/)), so check the firmware's size early. The core takes about 31 KB of it with the library code that it needs, before Daisy's own library. If it outgrows that, it can be copied into internal memory at startup and run from there.

## Messages

- The exact bytes are in [messages.md](messages.md).
- Each message has a start marker, protocol version, type, message ID, length, contents and CRC-32 checksum.
- Omni handles one Upload at a time and replies when it has finished. The reply repeats the message ID, so that a late reply is not mistaken for the answer to a newer Upload.

| Reply | Meaning | Also contains |
|---|---|---|
| Saved | The Config is active and saved | Active values |
| Not saved | The Config is active, but saving failed | Active values |
| Rejected | The Config is too large or failed a check, and nothing changed | The reason |
| Damaged | The message failed its checksum or stalled for more than 1 second, and nothing changed | Which of the two |
| Busy | Another Upload is still being handled, or Omni is still fading in the saved Config after power-up. Nothing changed | |
| Status | The answer to `omni status` | See below |

- **Status** contains the active Config's name and values, whether it is saved, whether Omni is Engaged or Bypassed, and whether 9 V is present. If there is no active Config, it says so and gives the reason.
- The message ID in a Damaged reply may itself be wrong. The PC tool therefore treats any Damaged reply that arrives while it is waiting as the answer to its own message.

- After a damaged or oversized message, Omni looks for the next start marker. Bytes that arrive without a start marker are ignored as noise.
- **PC tool:** `omni upload <file>` sends a Config, and `omni status` shows the active values. If no reply arrives in time, the tool says so and suggests running `omni status`, which shows whether the Config became active and was saved.

Every Link only carries bytes in and out. The Core handles messages the same way whichever Link they came from.

## Playing

- **Strength** blends the clean sound with the output of the whole chain. At zero, only the clean sound is heard. Each chain reports its own processing delay, delays its clean sound to match, and does its own blend before any crossfade.
- **Footswitch:** in the Standard Layout, a press switches between Engaged and Bypassed.
- **Power-up:** Omni loads the last saved Config and starts Bypassed. The Config goes through Validate, Fit and Prepare again, because a firmware update can change ranges, Effects or costs. If it fails, or there is no saved Config, Omni stays Bypassed and the screen says why.
- **Engaging** starts fresh, without echoes left from before. Delay memory counts as empty until it is written again, so nothing has to be cleared and the footswitch responds at once. The relay needs a short mute, which hides its click.
- **Upload while Bypassed:** the Config changes, and Omni stays Bypassed until the footswitch is pressed.
- **USB power only:** Omni accepts Uploads but stays Bypassed, and the screen says that the 9 V supply is missing. When 9 V returns, Omni stays Bypassed until the footswitch is pressed.
- **Loudness cap:** while Engaged, Omni caps how loud its output can get. See [Loudness cap](#loudness-cap).

### Loudness cap

The cap is fixed in the firmware. No Config, parameter or knob can raise it.

- **Average cap:** the average level, measured over about 50 ms, may be at most 6 dB above a hard-played clean instrument. Distorted or boosted sound is louder than clean sound with the same peak, so a peak cap alone is not enough.
- **Peak cap:** a separate cap acts at once on sudden bursts, which the average cap is too slow to catch.
- **Growing sound:** high feedback makes a held note grow for about a second, and one average cap stays slightly behind it. The average cap therefore runs twice, and the second pass catches what the first lets through.
- **Position:** both caps come last, after the Strength blend and any crossfade. They do not look ahead, because that would add latency.
- **Setting the values:** the level of a hard-played clean instrument is measured on the breadboard. Until then, the caps use cautious placeholders. They may be lowered freely after that, but raising them needs the player's explicit agreement.

**The cap does not guarantee safe hearing.** Omni controls only its own output. The amp, the speaker or headphones, and the listening time decide how loud the sound is at the ear. The cap also does nothing while Bypassed. Always start with the amp turned down.

### Failures

- **Power loss:** the relay releases and Omni becomes Bypassed.
- **Hang or crash:** a watchdog resets the processor. The relay driver is held off in hardware during reset, so Omni becomes Bypassed, and it stays Bypassed after restarting.
- **Feeding the watchdog:** only the main loop feeds it, and only if audio blocks have also completed since the last feed.
- **Timeout:** startup must fit within it too. It must be short, because a hang can leave the audio hardware repeating its last buffer as a loud buzz. The starting value is 50 ms. The final value is set after measuring the longest normal main-loop pause.
- **Repeated resets:** after three watchdog resets in a row, Omni starts without loading the saved Config, so that a new one can still be Uploaded. The screen says that the Config was skipped. The count survives a watchdog reset, and returns to zero after 60 seconds of normal running or when power is removed.
- **Crashes only while Engaged:** these may never reach three in a row, because Omni restarts Bypassed and can then run normally. That is acceptable, because Uploads still work.

## Layouts

The Config chooses the Layout by name. The MVP has only the Standard Layout, but the parts are kept separate so that adding one does not change the others:

1. **Gestures:** turn switch movements into named gestures, such as a press, double press or long press.
2. **Layout:** a table that assigns gestures to actions. Adding a Layout means adding a table.
3. **Actions:** carry out the result, such as switching between Engaged and Bypassed.

Omni checks that every Layout has a gesture that switches between Engaged and Bypassed. A Layout lists the gestures it uses, so the Standard Layout can act on a press at once instead of waiting for a possible second press.

## Software structure

The code has two parts, so that nearly all of it can be built and tested without the Seed3.

- **Core:** Effects, chain, Config parser, checks, crossfade, Layouts and message handling. It is standard C++ with no Daisy, Windows or Linux code. It uses fixed amounts of memory and makes no assumptions about the processor. Linking it must not bring in the heap, which `make arm` checks.
- **Platform:** thin adapters for audio, storage, clock, watchdog, screen, controls, processor costs and each Link. There is one set for the PC and one for the Seed3.

## Testing before the hardware arrives

Passing on a PC does not prove that the code works on the Seed3, so there are three layers:

1. **On the PC:** run each Effect and whole chains on recorded guitar files, with memory and undefined-behaviour checks turned on.
2. **On an emulated Arm chip:** compile the same tests for the Seed3's processor family (Cortex-M7) and run them in an emulator. The sound must also match the PC exactly, apart from the rounding of fused multiply-add. This catches differences between processors, but it cannot measure speed.
3. **On the Seed3:** measure what only real hardware can show: speed, latency, noise and switching pops.

**The Config parser must not crash on any input.** It has fixed limits on size and nesting, and uses no recursion or dynamic memory. It is tested with a fuzzer, which feeds it huge numbers of malformed inputs. Fuzzing is strong evidence rather than proof, so we will also try a model checker, which can prove the absence of memory errors for inputs up to a set size.

## MVP tests

Tests 1 and 5 use the most expensive Config that the Fit check allows.

1. **Latency** from input to output is under 5 ms.
2. **Changing Configs** while playing causes no gap, pop or dropout:
   - On the PC with digital silence, the output peak stays below -60 dBFS during the change.
   - On the PC with a steady note, no sample-to-sample jump is larger than the biggest jump that either Config produces alone, plus the crossfade's own slope. That slope is the largest difference between the two chains being crossfaded, divided by the crossfade length in samples. The new chain starts empty.
   - On the Seed3 with a silent input, the peak during the change is no higher than the peak in a longer noise recording of both Configs, plus a margin set after the first measurement.
3. **Bad Configs**, whether broken or oversized, are rejected with a reason, and the sound does not change.
4. **Power loss** leaves the instrument passing through to the output.
5. **Endurance:** the Config, which must include drive, EQ and delay, runs for 30 minutes without a glitch.
6. **Hangs:** deliberately hanging the main loop, and separately the audio processing, leaves the instrument passing through to the output.
7. **Saving:** a saved Config survives power-off. Losing power during a save leaves the previous Config intact. Saving while Engaged causes no glitch or reset.
8. **Interrupted Upload:** unplugging the cable partway changes nothing, and the next Upload works.
9. **Strength at zero** differs from the clean sound by less than -80 dB on the PC, after matching its delay. The test sound stays below the loudness cap.
10. **Loudness cap:** use the loudest allowed Config with the strongest accepted input, including a sudden Upload from the quietest Config to the loudest. Test on the PC and at the output jack.
   - The peak never exceeds its cap.
   - The average exceeds its cap for no more than 100 ms at a time, including while echoes build up.
11. **Relay click:** the threshold is set after the first measurement.

The Seed3 measures its own latency by feeding its output into its spare input. An oscilloscope can confirm it.

## Build order

1. **Core on the PC:** Config parser and checks, the three Effects, the chain and the crossfade, plus a command that applies a Config to a recorded guitar file. Then the messages and the PC tool, tested against the Core running on the PC.
2. **Emulated Arm:** the same tests on Cortex-M7.
3. **Seed3, audio only:** clean sound through the board, with latency measured. Compare the noise with USB unplugged and with USB connected to a computer.
4. **Seed3, complete:** Effects with measured processor costs, USB Link, storage, screen, knob, footswitch, bypass and watchdog.
5. **MVP tests** on the breadboard.

## Defaults to confirm

These are starting values chosen in this draft, not decisions the player has made.

| Item | Default |
|---|---|
| Audio format | 48 kHz, processed 48 samples (1 ms) at a time |
| Config size | At most 4 KB and 8 Effects |
| Missing parameters | Rejected: every parameter must be written out |
| Highest `limit_db` | 24 dB |
| Processor limit | About 40% per chain, because two run during a crossfade |
| Watchdog resets before skipping the saved Config | 3 in a row, forgotten after 60 seconds of normal running |
| Average cap | 6 dB above a hard-played clean instrument. Placeholder until measured: -20 dBFS |
| Peak cap | Placeholder until measured: -6 dBFS |
