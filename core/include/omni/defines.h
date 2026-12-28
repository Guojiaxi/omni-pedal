// Every tunable or otherwise unexplained number in Omni, by category.
//
//    1. Audio format            7. EQ
//    2. Config limits           8. Delay
//    3. Config number parsing   9. Loudness cap
//    4. Text                   10. Memory ceilings
//    5. Playing                11. PC tool: rendering
//    6. Drive                  12. PC tool: WAV files
//                              13. Messages and saving
//                             14. PC tool: Links and the simulator
//
// Ranges and limits are part of the design: change docs/design.md with them.
// Tests spell out their expected values instead of using these, so that a wrong
// edit here makes a test fail.
#pragma once

#define OMNI_STRINGIZE_TOKEN(x) #x
#define OMNI_STRINGIZE(x) OMNI_STRINGIZE_TOKEN(x)

// ---------------------------------------------------------------------------
// 1. Audio format
// ---------------------------------------------------------------------------
// Changing the rate also needs new values for OMNI_CAP_ATTACK and
// OMNI_CAP_RELEASE, and a rerun of tools/gen_fir.py.
#define OMNI_SAMPLE_RATE_HZ 48000
#define OMNI_MS_PER_SECOND 1000
#define OMNI_FRAMES_PER_MS 48  // Checked against the sample rate in audio.hpp.
#define OMNI_MAX_BLOCK_FRAMES 48
#define OMNI_TWO_PI 6.283185307179586
#define OMNI_DB_PER_DECADE 20.0F  // Ten times the amplitude is 20 dB.

// ---------------------------------------------------------------------------
// 2. Config limits
// ---------------------------------------------------------------------------
// Plain numbers only: error messages quote these.
#define OMNI_CONFIG_VERSION 1
#define OMNI_CONFIG_MAX_KB 4
#define OMNI_CONFIG_MAX_NAME_LENGTH 32
#define OMNI_CONFIG_MAX_EFFECTS 8

#define OMNI_CONFIG_MAX_BYTES (OMNI_CONFIG_MAX_KB * 1024)
#define OMNI_EFFECT_MAX_PARAMS 7  // The EQ has the most.

// ---------------------------------------------------------------------------
// 3. Config number parsing
// ---------------------------------------------------------------------------
#define OMNI_NUMBER_KEPT_DIGITS 19        // As many as always fit in 64 bits.
#define OMNI_NUMBER_EXACT_POWER 22        // 1e22 is the last power of ten a double holds exactly.
#define OMNI_NUMBER_MIN_MAGNITUDE (-50)   // Fewer digits before the point than this is zero.
#define OMNI_NUMBER_MAX_MAGNITUDE 38      // More than this is OMNI_NUMBER_HUGE.
#define OMNI_NUMBER_HUGE 1.0e38F          // Beyond every parameter's range.
#define OMNI_NUMBER_EXPONENT_STOP 100000  // Stop reading exponent digits, before an int overflows.

// ---------------------------------------------------------------------------
// 4. Text
// ---------------------------------------------------------------------------
#define OMNI_ASCII_FIRST_PRINTABLE 0x20
#define OMNI_ASCII_LAST_PRINTABLE 0x7E
#define OMNI_ASCII_LAST 0x7F
#define OMNI_JSON_UNICODE_DIGITS 4  // In \uXXXX.

// ---------------------------------------------------------------------------
// 5. Playing
// ---------------------------------------------------------------------------
#define OMNI_CROSSFADE_MS 20
#define OMNI_CROSSFADE_FRAMES (OMNI_CROSSFADE_MS * OMNI_FRAMES_PER_MS)
#define OMNI_STRENGTH_RAMP_MS 10  // From one end of the knob to the other.
#define OMNI_STRENGTH_RAMP_FRAMES (OMNI_STRENGTH_RAMP_MS * OMNI_FRAMES_PER_MS)

// ---------------------------------------------------------------------------
// 6. Drive
// ---------------------------------------------------------------------------
// Parameter ranges
#define OMNI_DRIVE_GAIN_MIN 0.0F
#define OMNI_DRIVE_GAIN_MAX 1.0F
#define OMNI_DRIVE_TONE_MIN 0.0F
#define OMNI_DRIVE_TONE_MAX 1.0F
#define OMNI_DRIVE_LEVEL_DB_MIN (-24.0F)
#define OMNI_DRIVE_LEVEL_DB_MAX 12.0F

// What the ends of the ranges mean
#define OMNI_DRIVE_FULL_GAIN_DB 40.0F  // At gain 1. Gain 0 is 0 dB.
#define OMNI_DRIVE_TONE_DARKEST_HZ 800.0F
#define OMNI_DRIVE_TONE_BRIGHTEST_HZ 12000.0F

// Distortion curve: x (A + x^2) / (A + B x^2), which reaches 1 at the limit
#define OMNI_DRIVE_SHAPE_A 27.0F
#define OMNI_DRIVE_SHAPE_B 9.0F
#define OMNI_DRIVE_SHAPE_LIMIT 3.0F

// Oversampling filter. tools/gen_fir.py reads these: rerun it after a change.
#define OMNI_DRIVE_OVERSAMPLE 4
#define OMNI_DRIVE_FIR_TAPS 49  // One more than a multiple of twice the oversampling.
#define OMNI_DRIVE_FIR_PASS_HZ 16000
#define OMNI_DRIVE_FIR_CUTOFF_HZ 24000
#define OMNI_DRIVE_FIR_STOP_HZ 32000
#define OMNI_DRIVE_FIR_STOP_DB 60

// ---------------------------------------------------------------------------
// 7. EQ
// ---------------------------------------------------------------------------
// Parameter ranges. limit_db then narrows low_db, mid_db and high_db.
#define OMNI_EQ_LIMIT_DB_MIN 1.0F
#define OMNI_EQ_LIMIT_DB_MAX 24.0F
#define OMNI_EQ_LOW_HZ_MIN 40.0F
#define OMNI_EQ_LOW_HZ_MAX 500.0F
#define OMNI_EQ_MID_HZ_MIN 200.0F
#define OMNI_EQ_MID_HZ_MAX 4000.0F
#define OMNI_EQ_HIGH_HZ_MIN 1500.0F
#define OMNI_EQ_HIGH_HZ_MAX 10000.0F

#define OMNI_EQ_BANDS 3
#define OMNI_EQ_MID_Q 0.9  // Width of the middle band. Higher is narrower.

// ---------------------------------------------------------------------------
// 8. Delay
// ---------------------------------------------------------------------------
#define OMNI_DELAY_TIME_MS_MIN 20.0F
#define OMNI_DELAY_TIME_MS_MAX 2000.0F
#define OMNI_DELAY_FEEDBACK_MIN 0.0F
#define OMNI_DELAY_FEEDBACK_MAX 0.95F
#define OMNI_DELAY_MIX_MIN 0.0F
#define OMNI_DELAY_MIX_MAX 1.0F

// ---------------------------------------------------------------------------
// 9. Loudness cap
// ---------------------------------------------------------------------------
// HEARING SAFETY. Both caps are placeholders until the instrument's level is
// measured. Raising either needs the player's explicit agreement (docs/design.md,
// "Loudness cap").
#define OMNI_CAP_AVERAGE 0.1F     // -20 dBFS RMS over 50 ms.
#define OMNI_CAP_PEAK 0.5011872F  // -6 dBFS.

// The window is kept as short sums, which costs 50 floats instead of 2400.
#define OMNI_CAP_BUCKET_FRAMES OMNI_FRAMES_PER_MS
#define OMNI_CAP_BUCKETS 50        // 50 ms.
#define OMNI_CAP_SHORT_BUCKETS 10  // 10 ms, which follows a sudden rise sooner.

// Gain movement per frame: 1 - exp(-1 / (seconds * sample rate))
#define OMNI_CAP_ATTACK 0.0206F      // 1 ms.
#define OMNI_CAP_RELEASE 0.0000694F  // 300 ms.
#define OMNI_CAP_RELEASED 0.999F     // Close enough to 1 to finish the release.

// Aim 0.1 dB under the average cap, so that ripple in the estimate stays under it.
#define OMNI_CAP_AIM (0.99F * OMNI_CAP_AVERAGE)
// Stacked boosts can push the chain hundreds of dB over full scale. Clipping
// there first, at +60 dBFS, keeps the gain within reach and the sums finite.
#define OMNI_CAP_INPUT_LIMIT 1000.0F

// ---------------------------------------------------------------------------
// 10. Memory ceilings, checked when compiling
// ---------------------------------------------------------------------------
#define OMNI_CONFIG_SIZE_CEILING 320
#define OMNI_ENGINE_SIZE_CEILING (6 * 1024)
#define OMNI_CONTROL_SIZE_CEILING (11 * 1024)

// ---------------------------------------------------------------------------
// 11. PC tool: rendering
// ---------------------------------------------------------------------------
// Processor costs, as a share of the whole. Nothing has been measured on the
// Seed3, so these say nothing about real speed.
#define OMNI_PC_PLACEHOLDER_COST_DRIVE 0.04F
#define OMNI_PC_PLACEHOLDER_COST_EQ 0.01F
#define OMNI_PC_PLACEHOLDER_COST_DELAY 0.01F
#define OMNI_PC_PLACEHOLDER_COST_OVERHEAD 0.02F
#define OMNI_PC_PLACEHOLDER_COST_LIMIT 0.4F

// Room in both chains for as many of the longest delays as a Config can hold.
#define OMNI_PC_DELAY_FRAMES                          \
  (2 * OMNI_CONFIG_MAX_EFFECTS * OMNI_FRAMES_PER_MS * \
   static_cast<std::size_t>(OMNI_DELAY_TIME_MS_MAX))

#define OMNI_PC_TAIL_SECONDS 2  // Added so that echoes ring out.
#define OMNI_PC_MAX_CHANGE_SECONDS 1.0e6
#define OMNI_PC_MAX_INPUT_MB 256
#define OMNI_PC_MAX_INPUT_BYTES (static_cast<std::size_t>(OMNI_PC_MAX_INPUT_MB) * 1024 * 1024)
#define OMNI_PC_READ_CHUNK_BYTES 65536

// Resampling
#define OMNI_PC_RESAMPLE_HALF_WIDTH 32  // Input samples on each side.
#define OMNI_PC_RESAMPLE_CUTOFF 0.95    // Of the lower of the two Nyquist frequencies.
#define OMNI_PC_BLACKMAN_A0 0.42
#define OMNI_PC_BLACKMAN_A1 0.5
#define OMNI_PC_BLACKMAN_A2 0.08

// ---------------------------------------------------------------------------
// 12. PC tool: WAV files
// ---------------------------------------------------------------------------
#define OMNI_WAV_RATE_CD_HZ 44100  // Accepted besides OMNI_SAMPLE_RATE_HZ.

// Format codes
#define OMNI_WAV_FORMAT_PCM 1
#define OMNI_WAV_FORMAT_FLOAT 3
#define OMNI_WAV_FORMAT_EXTENSIBLE 0xFFFE

// Sizes in bytes
#define OMNI_WAV_RIFF_HEADER_BYTES 12
#define OMNI_WAV_CHUNK_HEADER_BYTES 8
#define OMNI_WAV_FMT_BYTES 16
#define OMNI_WAV_FMT_EXTENSIBLE_BYTES 40

// Offsets into the format chunk
#define OMNI_WAV_FMT_CHANNELS_AT 2
#define OMNI_WAV_FMT_RATE_AT 4
#define OMNI_WAV_FMT_BLOCK_AT 12
#define OMNI_WAV_FMT_BITS_AT 14
#define OMNI_WAV_FMT_SUBFORMAT_AT 24

// Bits per sample that can be read
#define OMNI_WAV_BITS_PCM_LOW 16
#define OMNI_WAV_BITS_PCM_HIGH 24
#define OMNI_WAV_BITS_FLOAT 32

// Full scale
#define OMNI_WAV_FULL_SCALE_16 32768
#define OMNI_WAV_FULL_SCALE_24 8388608

// What omni-render writes
#define OMNI_WAV_OUT_BITS 24
#define OMNI_WAV_OUT_BYTES (OMNI_WAV_OUT_BITS / 8)

// ---------------------------------------------------------------------------
// 13. Messages and saving
// ---------------------------------------------------------------------------
// The format is in docs/messages.md. Changing it needs a new protocol or record
// version.
#define OMNI_PROTOCOL_VERSION 1
#define OMNI_RECORD_VERSION 1
#define OMNI_MESSAGE_MARKER {0xF5, 0x4F, 0x4D, 0xF6}
#define OMNI_MESSAGE_MARKER_BYTES 4
#define OMNI_MESSAGE_HEADER_BYTES 6  // After the marker: version, type, ID, length.
#define OMNI_MESSAGE_CRC_BYTES 4
// Offsets into that header.
#define OMNI_MESSAGE_VERSION_AT 0
#define OMNI_MESSAGE_TYPE_AT 1
#define OMNI_MESSAGE_ID_AT 2
#define OMNI_MESSAGE_LENGTH_AT 4
#define OMNI_MESSAGE_MAX_LENGTH 65535  // The most the length field holds.
#define OMNI_MESSAGE_OVERHEAD_BYTES \
  (OMNI_MESSAGE_MARKER_BYTES + OMNI_MESSAGE_HEADER_BYTES + OMNI_MESSAGE_CRC_BYTES)
#define OMNI_MESSAGE_STALL_MS 1000  // A message that pauses for longer is damaged.
#define OMNI_CRC32_POLYNOMIAL 0xEDB88320U

// Sizes in bytes of the fixed fields.
#define OMNI_WORD_BYTES 4  // A float, a sequence number, a checksum.
#define OMNI_HALF_BYTES 2
#define OMNI_STATUS_HEADER_BYTES 2
#define OMNI_REJECTION_HEADER_BYTES 5
#define OMNI_REJECTION_NO_EFFECT 0xFF

// Status flags
#define OMNI_STATUS_ACTIVE 0x01U
#define OMNI_STATUS_SAVED 0x02U
#define OMNI_STATUS_ENGAGED 0x04U
#define OMNI_STATUS_NINE_VOLTS 0x08U

// Version, Layout, name length and Effect count, then the longest name and the
// most Effects with the most parameters.
#define OMNI_RECORD_MAX_BYTES \
  (4 + OMNI_CONFIG_MAX_NAME_LENGTH + OMNI_CONFIG_MAX_EFFECTS * (2 + 4 * OMNI_EFFECT_MAX_PARAMS))
#define OMNI_REPLY_MAX_BYTES (OMNI_MESSAGE_OVERHEAD_BYTES + 2 + OMNI_RECORD_MAX_BYTES)

#define OMNI_REPLY_BUFFER_BYTES (2 * OMNI_REPLY_MAX_BYTES)

#define OMNI_MAX_LINKS 2  // Each needs a 4 KB buffer.
// The most that one call of Control::poll takes from each Link.
#define OMNI_LINK_BYTES_PER_POLL 256

#define OMNI_SAVE_SLOTS 2
#define OMNI_SAVE_MARKER {0x4F, 0x4D, 0x53, 0x56}
#define OMNI_SAVE_MARKER_BYTES 4
// Marker, sequence number and record length come before the record.
#define OMNI_SAVE_HEADER_BYTES (OMNI_SAVE_MARKER_BYTES + OMNI_WORD_BYTES + OMNI_HALF_BYTES)
#define OMNI_SAVE_SLOT_BYTES \
  (OMNI_SAVE_HEADER_BYTES + OMNI_RECORD_MAX_BYTES + OMNI_MESSAGE_CRC_BYTES)
#define OMNI_SAVE_SEQUENCE_HALF 0x80000000U  // Half of all sequence numbers.
#define OMNI_ERASED_BYTE 0xFF                // What erased flash reads as.

// ---------------------------------------------------------------------------
// 14. PC tool: Links and the simulator
// ---------------------------------------------------------------------------
#define OMNI_PC_DEFAULT_LINK "build/omni-link"
#define OMNI_PC_LINK_ENV "OMNI_LINK"
#define OMNI_PC_DEFAULT_SAVE "build/omni-save.bin"
#define OMNI_PC_MAX_UPLOAD_BYTES OMNI_MESSAGE_MAX_LENGTH
#define OMNI_PC_REPLY_TIMEOUT_MS 5000
#define OMNI_PC_WAIT_STEP_MS 10        // How often a wait looks at the clock.
#define OMNI_PC_SAVE_STEP_BYTES 16     // What one step of a save writes.
#define OMNI_PC_AUDIO_CATCH_UP_MS 100  // The most audio the simulator makes up after a stop.
#define OMNI_PC_DEVICE_NAME_BYTES 64   // Room for a name such as /dev/pts/12.
