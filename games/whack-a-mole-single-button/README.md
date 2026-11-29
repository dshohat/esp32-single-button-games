# Whack-a-Mole (Single Button)

A one-button whack-a-mole game for the ESP32 kit. Each round lasts 30 seconds.

Press the kit button to start. When a mole appears in one of the three holes, press the button before it disappears to score a hit. Pressing while no mole is visible, or letting a mole escape, counts as a miss. The screen shows the remaining time, hits, and misses. Press the button after the round to play again.

Uses the standard kit wiring: button GPIO4, SSD1306 OLED on I2C GPIO21/GPIO22, and passive buzzer GPIO23.

Build from the repository root with `pio run -d games/whack-a-mole-single-button`; upload with `pio run -d games/whack-a-mole-single-button -t upload --upload-port COMx`.