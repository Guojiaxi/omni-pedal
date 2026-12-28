# Omni

Omni is a guitar and bass pedal whose sound comes from a Config that you can replace while you play. This repository holds the pedal's core, in C++ that will also run on a Daisy Seed3, and a PC command that plays a recording through it.

## Build

You need g++ 9 or later, make and Python 3. On Windows, run these in WSL.

```sh
make            # core library, tests and build/omni-render
make test       # tests, and a check that the core never allocates
make sanitize   # tests and a short fuzz run under AddressSanitizer and UBSan
make fuzz       # 5 million fuzz inputs under the same sanitizers
make tsan       # tests under ThreadSanitizer
make size       # size of the core
make lint       # check the code against the coding standard
make format     # rewrite the layout to match it
make hooks      # run lint before every commit, once per clone
make check      # lint, test and sanitize: run this before a commit
make clean
```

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

## Config reference

See [Config in the design](docs/design.md#config). Examples are in `examples/`.

## Layout of the code

| Path | Contents |
|---|---|
| `core/include/omni/defines.h` | Every range, limit and tuning value, by category |
| `core/` | Parser, Effects, chain, loudness cap and engine. No heap, exceptions or platform headers |
| `pc/` | WAV files and `omni-render` |
| `tests/` | Test runner and parser fuzzer |
| `tools/` | Riff generator, and the generator of the drive's filter |
