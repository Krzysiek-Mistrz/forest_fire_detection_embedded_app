# GPS device (ESP32 DevKit V1 + NEO-M8N)

Plugs into a node's DS18B20 1-Wire bus with two wires and tells the node where it is.
The node sends that position to the PC as a `LOCALIZATION` mesh message. Typical use:
plug it in once while mounting a node in the forest, wait for the fix, unplug it. The node caches the position (RAM only) & keeps resending it; after a node reboot plug the device in again.

## Wiring

| From | To | Notes |
|------|----|-------|
| GPS TX | GPIO 17 | NMEA at 9600 baud |
| GPS RX | GPIO 16 | not really used |
| GPS VCC / GND | 3V3 / GND | |
| **GPIO 4 (D4)** | node 1-Wire DATA (STM32 `PA9`, ESP32 node `GPIO16`) | same line as the DS18B20 |
| **GND** | node GND | common ground is required |

Do not connect VCC between the boards: each one has its own supply.
The node already has the 4.7 kΩ pull-up on DATA. GPIO 4 is open-drain and only ever pulls the line low.
Don't leave the board on the bus while it is unpowered: its pin protection diodes would hold DATA low.

## How it works

* **Core 0** reads NMEA on UART2 and parses it with TinyGPSPlus. It keeps the last fix ready as a 1-Wire frame.
  It prints `[status] nmea=.. sats=.. fix=.. | 1-Wire resets/matches/reads` every 5 s on USB at 115200.
  At boot it also prints which pin the GPS TX toggles on (wiring check).
* **Core 1** does nothing but emulate a 1-Wire slave. It runs with interrupts off and polls the pin
  and the cycle counter, so slot timing is exact.
* The device stays silent for `READ_ROM`, `SKIP_ROM`, `SEARCH_ROM` and all DS18B20 commands, so the temperature
  sensor keeps working. It answers only `MATCH_ROM` with ROM `A7 47 50 53 00 00 01 A0` followed by
  command `0xB5`. The reply is a 14 B frame: flags, lat/lon in 1e-7°, alt in m, sats, HDOP in 0.1, CRC-8.
  See `common/gps_onewire.h`. The node side is in `common/gps_onewire_read.h`.

A fix older than 5 s is reported as "no fix". Indoors the NEO-M8N usually sees no satellites:
take it outside or to a window.

## Build & flash

With PlatformIO (already used for the ESP32 node):

```bash
cd esp32_gps_node_localization
pio run -t upload --upload-port /dev/ttyUSB0
```

Plain ESP-IDF (>= 5.3) also works: `idf.py build flash monitor`.
Alternatively, `./build_and_flash.sh` installs ESP-IDF first.
