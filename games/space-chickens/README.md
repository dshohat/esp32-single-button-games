# Space Chickens

A one-button shooter: your ship glides along the bottom of the screen and fires by itself, while flocks of chickens drop eggs on it.

## How to play

- The ship flies from side to side on its own. Tap the button to turn it round.
- Hold the button for about half a second to launch a missile. It clears the eggs and the whole flock, or takes a big bite out of the boss. You start with one.
- Dodge the eggs. You have three lives, and being hit also weakens your gun by one step.
- Catch what falls from the chickens you shoot. Five pieces of food make a new missile (you can carry three). One chicken in every wave carries a gift, which adds a shot to your gun (up to three side by side).
- Every fifth wave is the Mother Hen. Beating her earns a life (up to five), and then the waves start again, faster.
- Your best score is saved.

## Sound

Sound is off: `BUZZER_DUTY` in `src/main.cpp` is 0. Set it to 1 for the quietest sound, or up to 512 for the loudest.

## Big screen

The game can be shown in colour, at the full resolution of this computer's screen, over the USB cable:

```powershell
& "$env:USERPROFILE\.platformio\penv\Scripts\python.exe" games\space-chickens\bigscreen\bigscreen.py
```

A browser page opens with the game drawn afresh from what the kit reports; press F for full screen. There the left and right arrow keys or the mouse move the ship directly, and Space, Enter or a click launches a missile. Pressing the kit's button hands the steering back to the kit. V switches to an enlarged copy of the kit's own screen.

Only one program can use the serial port at a time. Close the page before uploading a game; the program stops by itself about 20 seconds later. [`bigscreen/README.md`](bigscreen/README.md) explains how it works and how to add it to another game.

## Hardware

Standard kit: SSD1306 OLED (I2C 0x3C or 0x3D), button on GPIO 4, passive buzzer on GPIO 23.

## Build and upload

```powershell
pio run -d games/space-chickens -t upload --upload-port COMx
```

Building with `-DCHICKEN_DEBUG_HOOKS` adds single-letter serial commands for testing, such as `A` for an autopilot and `B` to jump to the boss.
