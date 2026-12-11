# auto deco 2.1 (prank)

Despite the name, this is a **harmless horror prank** for Geometry Dash (Geode 6.1.0, GD 2.2091).
It is for pranking friends on their own device. **Do not upload it to the Geode mod index**:
the name and description are a disguise, and the index would reject it anyway.

## What happens (first main-menu load per game launch, ~30 s)

1. Screen goes pitch black, menu music pauses, every button and key stops working.
2. A green "terminal" types a fake loading log that turns red ("memory corrupted", "he is already inside").
3. Hard cut: **"you fool"** types out in glitchy red letters with RGB split and static.
4. Your MP3 plays and the jumpscares start: RGB-split images, tearing slices, white flashes,
   screen shake, glitch bars and "you fool" spam everywhere.
5. The real menu shows through, "corrupted": buttons jump around, tilt, stretch and vanish.
6. **Fake crash**: the frame freezes, goes milky, and an error box says the save data is broken.
   Pressing **OK** (or waiting) triggers the final, biggest jumpscare.
7. Black silence, a whispered "you fool.", then: *"relax :) it was a prank. nothing on your device was changed."*
8. Everything goes back to normal and the menu works again.

Tapping the screen while it runs only makes it glitch harder.

## Safety

- Nothing is written anywhere: no save data, no settings, no files, no saved values.
  The mod has no settings, so it has nothing to store.
- The "corrupted" buttons are restored to their exact positions; music is only paused and then resumed.
- **Failsafe:** the overlay removes itself after 40 s whatever happens.
- **Secret skip:** tap the top-left corner 5 times within 3 s.
- Runs once per launch (in-memory flag). Disable or delete the mod and it never runs again.
- To remove it completely, uninstall it from Geode's mod list. Geode itself may keep an empty
  `geode/save/mortis.auto-deco` folder; this mod never puts anything in it, and you can delete it.

## Build

Push this folder to GitHub, open **Actions**, and download the `auto-deco-2.1` artifact from a
successful run. It contains the `.geode` file. Requires **Geode 6.1.0** on the device.
