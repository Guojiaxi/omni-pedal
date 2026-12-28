# Hardware notes

Findings and decisions about the electronics so far. Prices and stock were checked on 2026-12-28.

## Power

- Standard 9 V DC, center-negative pedal supply, rated for at least 500 mA. No battery.
- The Seed3 accepts 4 to 17 V. Its datasheet gives no current figure, so the draw must be measured on the breadboard. The estimate for all of Omni is under 300 mA without a wireless module.
- **Protection:** pedal supplies of 18 V exist and exceed the Seed3's limit. Protect against too high a voltage and reversed polarity at the power jack, ahead of everything else. The Seed3's own input is reverse protected, but the rest of the 9 V circuit is not.
- Keep the voltage limit below 16 V if we use the dev kit's 5 V regulator, because its parts list describes that part as 16 V.
- **USB power only:** the USB port can run the Seed3 while the 9 V circuit is off. Power the relay coil only from the 9 V side, so that it cannot engage. The firmware also needs to sense 9 V, so that it can show a message and set its own state to Bypassed.

## Audio

- **Input:** about 1 MΩ input impedance, using an op-amp buffer. The datasheet shows a suitable instrument input circuit (Figure 3.4).
- **Output:** about 100 Ω output impedance (Figure 3.5).
- **Signal limit:** the Seed3's audio input has an absolute maximum of ±1.8 V (3.6 V peak to peak), and a buffer on 9 V can exceed that.
- **Protection:** scale the signal down after the buffer, so that the buffer's full swing stays within the limit, and restore the level at the output. Add clamps as a backup. Allow for the Seed3's 5 kΩ audio input, which loads the scaling network.
- **Largest signal accepted at the jack:** to be set from the chosen op-amp's datasheet, for both its input range and its output swing. Check power-on transients too.

## Bypass

- Use a **non-latching** relay wired so that its resting position connects input to output. A latching relay would stay in its last position when power is lost.
- Mute briefly while the relay switches, to hide the click. One published design mutes for 35 ms.
- Check the contact arrangement in the relay's datasheet before wiring it.
- Hold the relay driver off with a pull-down, so that the relay releases while the processor is in reset.
- This is our own design. The dev kit's schematics have no bypass relay, and its changelog says that relays were removed.

## Links

- The first Link is the Seed3's own USB-C port. Daisy warns that a connected computer can add USB noise, so compare the noise with USB unplugged and connected during the first audio tests.
- The `omni` tool runs in WSL, which does not see USB devices plugged into Windows by default. Before the Seed3 arrives, choose between passing the device through (usbipd-win) and building `omni` for Windows.
- Reserve a small connector with power, ground and two serial lines for plug-in modules, such as a wireless receiver.

## Parts estimate

US dollars before tax. Items marked * are estimates; the rest are listed prices.

| Item | Cost |
|---|---|
| Seed3, 65 MB (out of stock, preorders open) | 35 |
| 125B enclosure, momentary footswitch, two jacks | 12 |
| 2.42 inch OLED screen (check that it fits the enclosure) | 10 |
| Relay, knob, chips and small parts* | 20 |
| Breadboard, wires and 9 V supply* | 27 |
| Five circuit boards, shipped | 12 to 29 |
| Shipping for the other parts* | 30 |
| **Total** | **about 145 to 170** |

## References

- [Seed3 datasheet](https://daisy.nyc3.cdn.digitaloceanspaces.com/products/seed3/Daisy_Seed3_datasheet.pdf)
- [Seed3 Pedal Dev Kit](https://github.com/daisyaudio/Seed3-DevKit-Pedal): open KiCad design under a permissive licence. We are using it as a reference for the audio, power and USB circuits, not buying it.
