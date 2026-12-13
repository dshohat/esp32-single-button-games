# Simon Says

A rapid-fire one-button challenge gauntlet inspired by *Simon Says*, *WarioWare*, *Bop It!*, and *The Idiot Test*.

## How to play

Obey **SIMON SAYS:** across 12 escalating one-button challenges (3 hearts, speeds up every round):

1. **Click 1 / 2 / 3 / 4 times** — tap the exact number of times before the timer ends.
2. **See Spider? Click!** — icons cycle across the screen; click only when the target picture appears.
3. **Never Click Mountain!** — click every safe picture, skip the forbidden one!
4. **Click the 2nd Spider!** — let the first one pass, nail the second one!
5. **Simon Says: Don't Click!** — resist the glowing red button until time runs out.
6. **Fake-outs ("DO THIS NOW!")** — if it does **not** say *SIMON SAYS*, do nothing!
7. **Hold Until Full!** — hold the button until the energy bar reaches 100%.
8. **Hold & Release in Green!** — charge the bar and let go inside the green zone.
9. **Mash 6+ Times!** — tap as fast as you can to launch the rocket.
10. **Wait for Green Light!** — wait past Red and Yellow, click on Green!
11. **Stop the Clock at 1!** — click right as the giant countdown hits the target number.
12. **Click in the Green Zone!** — stop the bouncing cursor inside the green zone.

## Sound

Sound is off (`BUZZER_DUTY = 0` in `src/main.cpp`). Set it to `1` for quietest sound or up to `512` for loudest.

## Big screen

```powershell
& "$env:USERPROFILE\.platformio\penv\Scripts\python.exe" games\simon-says\bigscreen\bigscreen.py
```

Press **F** for full screen, **V** to toggle the OLED view.

## Build and upload

```powershell
pio run -d games/simon-says -t upload --upload-port COMx
```
