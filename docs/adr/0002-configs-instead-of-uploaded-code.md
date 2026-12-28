# Configs instead of uploaded effect code

The original idea was for the player to write each Effect as code and upload it to Omni. Instead, Effects are built into the firmware and the player uploads a Config that names the Effects to apply and their parameters. A Config can be fully checked before it is used, which arbitrary code cannot, and Omni no longer needs to load and run new machine code during play.

## Consequences

- Adding a new kind of Effect means updating the firmware, not uploading a Config.
- Looping is left for a later iteration, because combining it with other Effects in one Config raises questions we have not answered.
