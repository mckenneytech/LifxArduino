# LifxArduino

Firmware that makes an ESP8266 and a NeoPixel strip show up in the LIFX app as a LIFX Z light strip.
The app finds it on your network like any other LIFX light. There's no cloud connection.

## What works

- Power, color, brightness and white temperature
- Separate colors for each of the strip's zones, including the app's themes
- The "move" effect, which scrolls the zones along the strip

The light's name, location and group are set in the code. Changes made in the app are lost on restart.

## Hardware

- An ESP8266 board (I used an Adafruit Feather HUZZAH)
- A NeoPixel strip, with data on pin 14

## Setup

1. In the Arduino IDE, install the ESP8266 boards, version 2.7.0, and the Adafruit NeoPixel library.
   The sketch doesn't compile on version 3.
2. In `LifxArduino.ino`, set your WiFi name and password.
3. Set `led_count`, `zone_count` and `leds_per_zone` to match your strip.
4. Upload, then look for a new light in the LIFX app.

## How it works

LIFX lights talk to the app over UDP on port 56700. The sketch answers the app's discovery and status
requests and turns its color commands into LED colors. `lifx.h` has the packet layouts, and `lifx.lua` is
a Wireshark plugin for reading the traffic, which helped when working out what the app expects.

## Credits

- [LifxZoneStrip](https://github.com/VinzzB/LifxZoneStrip) by VinzzB, which this project is adapted from.
  The packet definitions, color conversion and much of the packet handling come from there. My part was
  moving it from wired Ethernet and APA102 LEDs to WiFi and NeoPixels, and rewriting how zones are drawn
  and moved.
- [WiresharkLIFXDissector](https://github.com/mab5vot9us9a/WiresharkLIFXDissector) by Maurice Fahn (`lifx.lua`).

## License

[GPL v3](LICENSE), the same as both projects above.
