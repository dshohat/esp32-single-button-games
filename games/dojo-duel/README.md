# Dojo Duel

A one-button fighting game in the spirit of the old arcade machines: two fighters face each other and trade punches and kicks, block, and let a special attack loose once its bar is full.

## How to play

- **Left button (Button 1 / GPIO 4):** Tap to punch, tap again straight away to chain a kick, hold to block (holding Button 1 is pure guard and will never waste your Special bar).
- **Right button (Button 2 / auto-detected e.g. D16):** Activates all super powers!
  - At **50%–99%**, press **Button 2** (or **`Q`** / P2 **`U`**) for a **Lightning Dash** (18 dmg, electric streak).
  - At **100%**, press **Button 2** (or **`W`** / P2 **`I`**) to fire your **Ultimate Special**!
  - Below 50%, **Button 2** throws an **Uppercut** (once unlocked) or fast **Kick**.
- A round ends with a knock-out, or after 60 seconds in favour of whoever has more health left. Two rounds win the match. After Round 1, the computer rival powers up and fights even harder (chaining Uppercuts and Lightning Dashes!).
- Each match you win brings a stronger rival (**ROOKIE, TORA, BRICK, VIPER, MASTER, SHOGUN**) **and unlocks a new permanent ability for the rest of your run**:
  1. **Uppercut (`UPR`)** — Tap a third time during a kick, press `E`, or press Button 2 (<50% bar) for a leaping fiery uppercut.
  2. **Counter (`CTR`)** — Blocking an attack shocks the rival back for 6 damage and bonus special charge.
  3. **Drain (`DRN`)** — Every clean blow you land restores health.
  4. **Fury (`FRY`)** — +25% damage and +45% faster special charge.
  5. **Mega Blast (`MGA`)** — Your 100% special becomes a huge, high-speed plasma blast (38 damage).
  6. **Phoenix (`PHX`)** — Cheat death once per round, reviving in golden flames with 35 HP and a full Special bar.
  7. **Sky Storm (`STM`)** — Every 3rd clean hit calls down a sky lightning bolt for +10 bonus shock damage.
- Lose a match and the run resets. Your longest run of wins is saved.

## Sound

Sound is off: `BUZZER_DUTY` in `src/main.cpp` is 0. Set it to 1 for the quietest sound, or up to 512 for the loudest.

## Big screen and a second player

The game can be shown in colour, at the full resolution of this computer's screen, over the USB cable:

```powershell
& "$env:USERPROFILE\.platformio\penv\Scripts\python.exe" games\dojo-duel\bigscreen\bigscreen.py
```

A browser page opens with the fight drawn afresh from what the kit reports; press F for full screen. Space, Enter, an arrow key or a click act as the kit's button. The keyboard also has a key for each move:

| | Punch | Kick | Block (hold) | Special (bottom bar full) | Uppercut (unlocked) |
| --- | --- | --- | --- | --- | --- |
| Player 1 | A | S | D | W | E (or A/S after kick) |
| Player 2 | J | K | L | I | — |

Pressing any of player 2's keys takes the right-hand fighter over from the computer and starts a two-player match. When it is over, any of player 2's keys starts a rematch, and the button or any of player 1's keys goes back to the title.

V switches to an enlarged copy of the kit's own screen. The kit's own screen and button keep working.

Only one program can use the serial port at a time. Close the page before uploading a game; the program stops by itself about 20 seconds later. [`bigscreen/README.md`](bigscreen/README.md) explains how it works and how to add it to another game.

## Hardware

Standard kit: SSD1306 OLED (I2C 0x3C or 0x3D), button on GPIO 4, passive buzzer on GPIO 23.

## Build and upload

```powershell
pio run -d games/dojo-duel -t upload --upload-port COMx
```

Building with `-DDUEL_DEBUG_HOOKS` adds single-letter serial commands for testing, such as `A` to let the computer play both fighters and `Q` to pause.
