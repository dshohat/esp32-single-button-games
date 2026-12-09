# Snake

Classic Snake for the ESP32 single-button kit, steered with clicks.

- One click turns the snake left; two quick clicks turn it right. Turns are
  relative to the direction the snake is heading.
- A single click takes effect after about a quarter of a second, once the game
  knows no second click is coming. A low beep confirms a left turn and a high
  beep a right turn.
- Press once on the title screen to start.
- The snake wraps around the screen edges. Each food makes it longer and a
  little faster; running into yourself ends the game.
- The game-over screen shows your score and the best score since power-on.

Build with `pio run -d games/snake` and upload using the procedure in the
repository's ESP32 game skill.
