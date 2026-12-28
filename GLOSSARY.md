# Omni

A personal guitar and bass pedal whose sound is defined by a Config that can be replaced while you play.

## Language

**Effect**:
A signal transformation built into Omni, such as drive or delay, adjusted through its own parameters.
_Avoid_: Plugin, program, algorithm

**Config**:
A description, written by the player, of which Effects to apply, the parameter values for each, and the Layout to use.
_Avoid_: Patch, preset, settings, effect

**Verified**:
Describes a Config that is valid and that Omni is applying with exactly the parameters it specifies.
_Avoid_: Tested, checked

**Upload**:
Sending a Config to Omni over a Link.
_Avoid_: Download, install, flash, swap

**Link**:
A way of communicating with Omni, such as a USB cable or a wireless receiver. Links are interchangeable: a Config means the same thing whichever one carries it.
_Avoid_: Connection, transport, protocol, port

**Select**:
Choosing which of the Configs stored on Omni is the active one.
_Avoid_: Swap, switch, load

**Strength**:
How much of the Config's sound is present in the output compared with the clean sound, from none to all.
_Avoid_: Mix, level, gain, intensity

### Playing

**Engaged**:
The state in which the active Config is applied to the instrument's sound.
_Avoid_: On, active, enabled

**Bypassed**:
The state in which the instrument goes straight to the output, untouched by Omni.
_Avoid_: Off, muted, clean

**Layout**:
A named assignment of footswitch gestures to actions, chosen by the Config. Every Layout includes a gesture that switches between Engaged and Bypassed.
_Avoid_: Mode, mapping, scheme

**Standard Layout**:
The Layout in which a press switches between Engaged and Bypassed.
