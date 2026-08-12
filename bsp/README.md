# ESP32-S31-VISION BSP

Board support for the ESP32-S31-VISION V0.1 board. Pin assignments are derived
from `Docs/SCH_SCH-ESP32-S31-PCBA-Board-V0_1_2026-08-12.pdf`.

The component currently provides:

- CO5300 480 x 480 QSPI display initialization
- Fixed SC101IOT 8-bit DVP camera initialization and frame capture
- Board pin definitions for touch, SD card, IMU, audio and controllable rails

Camera and LCD power polarity follow the discrete circuits in schematic page 2:
the camera LDO enable is active-high and the LCD P-channel load switch is
active-low.
