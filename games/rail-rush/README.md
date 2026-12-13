# Rail Rush

A 3-lane 3D endless subway runner inspired by *Subway Surfers* for the ESP32 kit, with oncoming trains, boarding ramps, barriers, coin trails, Paint Jetpack, Coin Magnet, and Hoverboard!

## How to play

- **One-button kit (GPIO 4, Space, or click):**
  - **Tap** to switch lanes across the 3 railway tracks (bouncing left ↔ center ↔ right).
  - **Hold** briefly to **Jump** over low barriers and onto train roofs!
  - If you wire a second physical button (any free GPIO pin to GND), it acts as an instant **Jump** button automatically.
- **Big screen keyboard:**
  - **← / →** to switch lanes immediately.
  - **W** to jump, **S** to roll under high barriers or fast-drop onto trains.
- **Power-ups:**
  - **Jetpack (`J`)** — blasts you above all trains for a sky-high coin highway.
  - **Magnet (`M`)** — pulls coins from all 3 lanes straight to you.
  - **Hoverboard (`B`)** — absorbs one crash and blasts the obstacle away.

## Sound

Sound is off (`BUZZER_DUTY = 0` in `src/main.cpp`). Set it to `1` for quietest sound or up to `512` for loudest.

## Big screen

```powershell
& "$env:USERPROFILE\.platformio\penv\Scripts\python.exe" games\rail-rush\bigscreen\bigscreen.py
```

Press **F** for full screen, **V** to toggle the OLED view.

## Build and upload

```powershell
pio run -d games/rail-rush -t upload --upload-port COMx
```
