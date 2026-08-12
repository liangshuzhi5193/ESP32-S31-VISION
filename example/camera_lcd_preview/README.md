# Camera LCD Preview

This ESP-IDF example powers the fixed SC101IOT camera connector on
ESP32-S31-VISION, captures 1280 x 720 UYVY frames through the 8-bit DVP
interface, uses the ESP32-S31 PPA to crop and scale the center 640 x 640 region,
then displays it as RGB565 on the 480 x 480 CO5300 QSPI LCD.

The SC101IOT runs at its maximum supported 20 MHz XCLK using the driver's
1280 x 720, 25 fps register table.

## Build

Use an ESP-IDF tree with ESP32-S31 preview support:

```sh
idf.py --preview set-target esp32s31
idf.py build
idf.py flash monitor
```

The example uses the onboard USB Serial/JTAG port as its primary console. The
BSP pin assignments and power polarities
are documented in `../../../bsp/include/bsp/esp32_s31_vision.h` and were derived
from the board V0.1 schematic.

If the camera does not acknowledge SCCB address `0x68`, the application keeps
running and retries initialization every two seconds. The log prints the camera
power/control state and the idle SCL/SDA levels; both SCCB lines should normally
read high. Check the FPC orientation and CAM_2V8 rail before changing the sensor
address.
