# Omni

Omni is a guitar and bass pedal whose sound comes from a Config that you can replace while you play. This repository holds the pedal's core, in C++ that will also run on a Daisy Seed3, and PC programs that play a recording through it, send it a Config and stand in for the pedal until there is one.

## Build

You need g++ 9 or later, make and Python 3. On Windows, run these in WSL.

```sh
make            # core library, tests, omni-render, omni and omni-sim in build/
make test       # tests, and a check that the core never allocates
make sanitize   # tests and a short fuzz run under AddressSanitizer and UBSan
make fuzz       # 5 million inputs for each of the two fuzzers, both at once
make e2e        # omni against omni-sim
make tsan       # tests under ThreadSanitizer
make arm        # tests on an emulated Arm chip, and the size of the firmware
make size       # size of the core
make lint       # check the code against the coding standard
make format     # rewrite the layout to match it
make hooks      # run lint before every commit, once per clone
make check      # lint, test, sanitize, e2e and arm: run this before a commit
make clean
```

## Emulated Arm chip

`make arm` runs on QEMU's mps2-an500 board, which has a Cortex-M7 like the Seed3. It needs these packages:

```sh
sudo apt-get install -y gcc-arm-none-eabi libstdc++-arm-none-eabi-newlib qemu-system-arm
```

- **Tests:** every test except the WAV files and the one that needs threads.
- **Sound:** a riff through the examples must match the PC exactly, sample for sample, without fused multiply-add. With it, as on the pedal, the rounding differs slightly.
- **Size:** the flash that the core and its library code take, the size of each main object, and the deepest stack.
- **Heap:** the check fails if linking the core brings in `malloc`.

It says nothing about speed, because the emulator does not run at the chip's pace.

## Coding standard

`make lint` checks the code with clang-tidy and clang-format, and fails on any violation. The standard is the C++ Core Guidelines and the CERT C++ rules, plus clang-tidy's checks for bugs, performance, readability and naming.

- `.clang-tidy` holds the rules, with a reason beside each one that is off. `pc/` and `tests/` relax a few more.
- `.clang-format` holds the layout, which is Google's with lines of up to 100 characters.
- The first run downloads both tools, at fixed versions, into `.tools/`. They need 64-bit x86 Linux, such as WSL.

`make hooks` turns on a Git hook that checks the staged code and stops a commit that breaks the standard. Commits that touch no code skip the check.

To allow one exception, put `// NOLINTNEXTLINE(rule-name)` above the line, with the reason.

## Hear a Config

```sh
python3 tools/make_riff.py build/riff.wav
build/omni-render examples/crunchy-echo.json build/riff.wav build/out.wav
```

To hear one Config change to another 4 seconds in:

```sh
build/omni-render examples/crunchy-echo.json build/riff.wav build/out.wav \
    --then examples/thick-lead.json 4
```

`--strength 0.5` blends half clean sound with half of the Config's sound.

The input can be 16 or 24-bit PCM or 32-bit float, mono or stereo, at 44.1 or 48 kHz. The output is 48 kHz mono 24-bit, 2 seconds longer than the input so that echoes ring out.

The output passes through the loudness cap, as on the pedal. A recording that is much hotter than an instrument signal comes out quieter.

The processor costs that decide whether a Config fits are placeholders. They say nothing about speed on the Seed3.

## Send a Config to the pedal

The pedal's hardware does not exist yet, so `omni-sim` stands in for it. It runs the same core, answers on a pseudo-terminal and saves to `build/omni-save.bin`.

Start it in one terminal, and leave it running:

```sh
build/omni-sim
```

In another:

```sh
build/omni upload examples/crunchy-echo.json
build/omni status
```

From PowerShell on Windows, with the repository in `C:\Storage\workspace\omni-pedal`:

```powershell
wsl --cd C:\Storage\workspace\omni-pedal make
wsl --cd C:\Storage\workspace\omni-pedal build/omni-sim
```

and in a second PowerShell window:

```powershell
wsl --cd C:\Storage\workspace\omni-pedal build/omni upload examples/crunchy-echo.json
wsl --cd C:\Storage\workspace\omni-pedal build/omni status
```

### Upload

`omni upload <file>` sends the file as it is, and the pedal does the checking. It waits up to 5 seconds for the reply.

| Result | What is printed | Exit code |
|---|---|---|
| Saved | The active Config and its values | 0 |
| Not saved | The same. The Config plays until the pedal loses power | 1 |
| Rejected | The reason, with file, line and column for a fault in the text | 1 |
| Damaged, busy or no reply | What to do next. After no reply, run `omni status` | 1 |

A wrong command line exits with 2. A file over 65535 bytes is not sent.

### Status

`omni status` prints the active Config, whether it is saved, the footswitch state and whether 9 V is present. Without an active Config, it says why.

### Which Link

`--link <path>` names the serial device. Without it, `omni` uses `$OMNI_LINK`, and then `build/omni-link`, which is where the simulator puts its link. Run both from the repository, or give both a `--link`.

A Seed3 on USB will appear as a device such as `/dev/ttyACM0`. This has not been tried, because there is no firmware yet. WSL does not see USB devices by itself.

### The simulator

| Option | Effect |
|---|---|
| `--link <path>` | Where to put the link. It replaces an old symbolic link, and nothing else |
| `--save <path>` | The save file. Delete it to start with nothing saved |
| `--second-link <path>` | Add a second Link |
| `--engaged` | The footswitch is Engaged |
| `--no-9v` | USB power only, so the pedal stays Bypassed |
| `--skip-saved` | Start as after three watchdog resets |
| `--fail-saves` | Every save fails halfway |
| `--slow-saves <ms>` | Each save takes this long |

It prints a line for each message and save. Ctrl+C stops it and removes the link. It plays silence through the audio path, so it makes no sound: use `omni-render` to hear a Config.

## Config reference

See [Config in the design](docs/design.md#config). Examples are in `examples/`.

## Layout of the code

| Path | Contents |
|---|---|
| `core/include/omni/defines.h` | Every range, limit and tuning value, by category |
| `core/` | Parser, Effects, chain, loudness cap and engine. No heap, exceptions or platform headers |
| `pc/` | `omni`, `omni-sim`, `omni-render`, serial devices and WAV files |
| `tests/` | Test runner, the parser and message fuzzers, and the end-to-end script |
| `tools/` | Riff generator, and the generator of the drive's filter |
