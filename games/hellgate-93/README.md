# Hellgate 93

A 1st-gen 1993-style 3D raycasting FPS for the ESP32 single-button kit, with real 3D corridors, Z-buffered demons, explosive barrels, a centered pump shotgun, and a classic metallic bottom HUD with an animated Marine portrait.

## How to play

- **One-button mode (kit button, Space, or mouse click):**
  - Your Marine automatically explores the 3D dungeon corridors and stops to fight rooms of demons.
  - **Tap** to fire the classic pump shotgun (shoot red barrels for massive chain explosions!).
  - **Hold** to strafe-dodge incoming fireballs and charge up your **Plasma Blast** — release at full charge to wipe a room!
- **Optional keyboard 3D free-roam on the big screen:**
  - **W A S D** or **← / →** to turn and walk freely through all 3 levels (`E1M1: HANGAR`, `E1M2: NUKE LAB`, `E1M3: HELLGATE` + Cyber-Beast boss).
  - **Space / Click** to shoot, **E / Q** to fire Plasma when charged.

## Sound

Sound is off (`BUZZER_DUTY = 0` in `src/main.cpp`). Set it to `1` for quietest sound or up to `512` for loudest.

## Big screen

```powershell
& "$env:USERPROFILE\.platformio\penv\Scripts\python.exe" games\hellgate-93\bigscreen\bigscreen.py
```

Press **F** for full screen, **V** to toggle the kit's own OLED view.

## Build and upload

```powershell
pio run -d games/hellgate-93 -t upload --upload-port COMx
```
