# Big screen

Shows the game on the computer's screen, in colour and at the screen's full resolution, and lets the keyboard and mouse play it.

The kit can only draw its own 128 x 64 one-colour picture, so the picture is not what travels. The game reports what is happening (positions, score, which screen it is on) about 30 times a second over the USB cable. The page in your browser draws the game afresh from those reports, and carries the motion on between reports so that it looks smooth.

The game's README says how to start it. On the page:

- F is full screen.
- V switches between the colour view and an enlarged copy of the kit's own screen.
- Space, Enter, the up and down arrow keys or a mouse click act as the kit's button.
- The left and right arrow keys and the mouse steer in games that use them.
- A game can ask for more keys. Its README lists them.

## Files

| File | What it is |
| --- | --- |
| `bigscreen.py` | The program on the computer. It talks to the kit over the serial port and serves the page to your browser, on this computer only. It needs Python with pyserial, which PlatformIO's own Python has. |
| `index.html`, `draw.js` | The page and its drawing helpers. |
| `view.js` | Draws this game. |
| `../src/big_screen.h` | The kit's side of the link. |

All but `view.js` are the same in every game that has a big screen. The program shows whichever game is on the kit, as long as that game's folder is next to this game's folder.

## Add it to another game

1. Copy this folder and `src/big_screen.h` into the game.
2. In `setup()`, replace `Serial.begin(115200)` with `bigScreen.begin("<game folder name>", 1, describeGame)`. Your `describeGame` adds the facts that never change.
3. In `loop()`, call `bigScreen.poll()` on every pass. Once a frame, build the report with `bigScreen.state()`, send it with `bigScreen.sendState()`, then call `bigScreen.sendPixels(display.getBuffer(), 1024)` just before `display.display()`.
4. Treat `bigScreen.takePress()` as one more button press. Put `"steer":1` in the facts to get the left and right keys through `bigScreen.steer()` and `bigScreen.takeSteer()`, and `"pointer":1` to get the mouse through `bigScreen.pointer()`. Name more keys, as in `"keys":"asdw"`, to get them through `bigScreen.keyHeld()` and `bigScreen.takeKey()`; F and V belong to the page.
5. Rewrite `view.js` for the game: a module whose default export has `version` (the number given to `begin`), `setup(info)` and `draw(ctx, state, ahead, screen)`. It draws in the kit's 128 x 64 units. `ahead` is the time in seconds since the report was made, for carrying motion on.

Without a `view.js` the page shows the enlarged copy of the kit's screen.
