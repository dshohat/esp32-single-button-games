# Pong Levels

Pong against a CPU paddle for the ESP32 single-button kit, played over 10 levels
of rising difficulty. Your paddle is at the bottom and the CPU's is at the top.

- Hold the button to move your paddle right; release it to move left. The
  paddle never stands still, so tap to hover.
- Press once on the title screen to start.
- Each level is first to 3 points. Win to advance; lose and you retry the same
  level. Each level makes the CPU paddle and the ball faster.
- Beat level 10 to win, then press to start again from level 1.

Build with `pio run -d games/pong-levels` and upload using the procedure in the
repository's ESP32 game skill.
