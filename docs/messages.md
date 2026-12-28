# Omni messages

The bytes that travel over a Link, in enough detail to write another sender. The behaviour behind them is in [design.md](design.md#messages).

All numbers are little-endian. Text is ASCII and has no terminating zero.

## Message

| Field | Bytes | Value |
|---|---|---|
| Start marker | 4 | `F5 4F 4D F6` |
| Protocol version | 1 | 1 |
| Type | 1 | See below |
| Message ID | 2 | Chosen by the sender. A reply repeats it |
| Length | 2 | Bytes of contents |
| Contents | Length | Depends on the type |
| Checksum | 4 | CRC-32 of everything from the protocol version to the end of the contents |

The start marker cannot appear in a Config, because `F5` and `F6` are not valid in ASCII or UTF-8. The CRC-32 is the one used by zlib and Ethernet.

| Type | Name | Direction | Contents |
|---|---|---|---|
| `01` | Upload | To Omni | The Config, as JSON |
| `02` | Status request | To Omni | None. Omni ignores any it gets |
| `81` | Saved | From Omni | Config record |
| `82` | Not saved | From Omni | Config record |
| `83` | Rejected | From Omni | Rejection |
| `84` | Damaged | From Omni | 1 byte: 1 for a wrong checksum, 2 for a stall |
| `85` | Busy | From Omni | None |
| `86` | Status | From Omni | Status |

## Config record

A Config in binary, also used for saving.

| Field | Bytes | Value |
|---|---|---|
| Record version | 1 | 1 |
| Layout | 1 | 0 is Standard |
| Name length | 1 | 1 to 32 |
| Name | Name length | |
| Effect count | 1 | 1 to 8 |
| Effects | | One after another, in chain order |

Each Effect is 1 byte of type (0 drive, 1 EQ, 2 delay), 1 byte of parameter count, and one 32-bit float for each parameter. The parameters are in the order of the table in [design.md](design.md#effect-parameters), with the EQ's as `limit_db`, `low_hz`, `low_db`, `mid_hz`, `mid_db`, `high_hz`, `high_db`.

A record is invalid if any field is out of range, a parameter count is wrong, or bytes are left over.

## Rejection

| Field | Bytes | Value |
|---|---|---|
| Reason | 1 | See below |
| Effect | 1 | Position in the chain from 0, or `FF` for none |
| Offset | 2 | Byte in the JSON where the fault was found |
| Key length | 1 | 0 for none |
| Key | Key length | The setting at fault |

For reasons 1, 65 to 67 and 80, the effect is `FF`, the offset is 0 and there is no key.

| Reason | Meaning |
|---|---|
| 1 | Larger than 4 KB |
| 2 | Not valid JSON |
| 3 | Text after the closing brace |
| 4 | A value has the wrong type |
| 5 | Unknown key |
| 6 | Repeated key |
| 7 | Missing key |
| 8 | Unsupported version |
| 9 | Bad name |
| 10 | Unknown Layout |
| 11 | Unknown Effect |
| 12 | No Effects |
| 13 | Too many Effects |
| 14 | A number is outside its range |
| 65 | Needs more processor than is allowed |
| 66 | Needs more delay memory than there is |
| 67 | The built chain does not match the Config |
| 80 | Unknown message type or protocol version |

## Status

| Field | Bytes | Value |
|---|---|---|
| Flags | 1 | Bit 0: a Config is active. Bit 1: it is saved. Bit 2: Engaged. Bit 3: 9 V is present |
| Why no Config | 1 | 0 if one is active. 1: none was ever saved. 2: the saved one is unreadable. 3: the saved one was rejected. 4: it was skipped after repeated resets. If nothing was ever saved, this is always 1 |
| Config record | | Only if a Config is active |

## Save slot

How Omni stores a Config. This never travels over a Link.

| Field | Bytes | Value |
|---|---|---|
| Marker | 4 | `4F 4D 53 56` |
| Sequence number | 4 | One more than the previous save. It may wrap around |
| Length | 2 | Bytes in the Config record |
| Config record | Length | |
| Checksum | 4 | CRC-32 of everything from the sequence number to the end of the record |
