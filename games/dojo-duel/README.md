# Dojo Duel

A one-button fighting game in the spirit of the old arcade machines: two fighters face each other and trade punches and kicks, block, and let a special attack loose once its bar is full.

## How to play

- Tap the button to punch. Tap again straight away and the punch is followed by a kick, which hurts more.
- Hold the button to block. A blocked punch does no harm. A blocked kick does very little and leaves the kicker open for a moment, so hit back.
- Landing blows, taking them and blocking them all fill the thin bar under your health. When it is full it blinks: keep the button held for a little under a second to let the special loose. Nothing can stop it once it has started, but it can be blocked, for about a third of the damage.
- A round ends with a knock-out, or after 60 seconds in favour of whoever has more health left. Two rounds win the match.
- Each match you win brings a stronger rival: ROOKIE, TORA, BRICK, VIPER and then MASTER, who stays for as long as you keep winning. Lose a match and the run is over. Your longest run of wins is saved.

## Sound

Sound is off: `BUZZER_DUTY` in `src/main.cpp` is 0. Set it to 1 for the quietest sound, or up to 512 for the loudest.

## Big screen and a second player

The game can be shown in colour, at the full resolution of this computer's screen, over the USB cable:

```powershell
& "$env:USERPROFILE\.platformio\penv\Scripts\python.exe" games\dojo-duel\bigscreen\bigscreen.py
```

A browser page opens with the fight drawn afresh from what the kit reports; press F for full screen. Space, Enter, an arrow key or a click act as the kit's button. The keyboard also has a key for each move:

| | Punch | Kick | Block (hold) | Special (bar full) |
| --- | --- | --- | --- | --- |
| Player 1 | A | S | D | W |
| Player 2 | J | K | L | I |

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
