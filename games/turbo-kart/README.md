# Turbo Kart

A kart race seen from behind your kart: three laps against nine rivals on a winding two-lane track.

## How to play

- Press **Button 1** (GPIO 4, or Space / click / ← → on the computer) to change lane.
- Dodge cones, which spin you out, and oil, which slides you into the other lane.
- Drive through blinking question boxes to **save** a **Turbo** or **Shield** power-up in your item slot (if you already hold one, boxes give a quick boost). Arrows give an instant speed boost.
- Press **Button 2** (any free GPIO pin wired to GND — auto-detected on press — or **W** / **E** on the computer) whenever you want to activate your saved power.
- A turbo smashes cones, breaks out of a spin, and knocks rivals aside. A shield absorbs one hit.
- You start in 10th place against 9 tougher rivals that dodge hazards, speed up each lap, and defend their line. Your place and time when you finish the third lap are your result, and your best time is saved.

## Sound

Sound is off: `BUZZER_DUTY` in `src/main.cpp` is 0. Set it to 1 for the quietest sound, or up to 512 for the loudest.

## Big screen

The game can be shown in colour, at the full resolution of this computer's screen, over the USB cable:

```powershell
& "$env:USERPROFILE\.platformio\penv\Scripts\python.exe" games\turbo-kart\bigscreen\bigscreen.py
```

A browser page opens with the race drawn afresh from what the kit reports; press F for full screen. The left and right arrow keys pick a lane. Space, Enter, the up and down arrow keys or a mouse click act as the kit's button. V switches to an enlarged copy of the kit's own screen. The kit's own screen and button keep working.

Only one program can use the serial port at a time. Close the page before uploading a game; the program stops by itself about 20 seconds later. [`bigscreen/README.md`](bigscreen/README.md) explains how it works and how to add it to another game.

## Hardware

Standard kit: SSD1306 OLED (I2C 0x3C or 0x3D), button on GPIO 4, passive buzzer on GPIO 23.

## Build and upload

```powershell
pio run -d games/turbo-kart -t upload --upload-port COMx
```

Building with `-DKART_DEBUG_HOOKS` adds single-letter serial commands for testing, such as `A` for an autopilot and `T` for a turbo.
