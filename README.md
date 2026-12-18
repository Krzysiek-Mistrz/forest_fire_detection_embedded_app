# Forest Fire Detection: Embedded Apps

Firmware for low-power sensor nodes that detect forest fires and report over LoRa.
Two interchangeable node types STM32 and ESP32 share the same sensor set and the
same radio library, so they can be mixed freely in one network and talk to a
computer through a USB LoRa dongle.

> **Status:** hackathon project. Both nodes, the mesh layer, sensor drivers, microphone & GPS provisioning r implemented.

## Cloning

`PortaLoRa`, `MeshLib`, `DS18B20Lib` and `BatteryLib` are git submodules, clone with

```
git clone --recurse-submodules git@github.com:Krzysiek-Mistrz/forest_fire_detection_embedded_app.git
```

or run `git submodule update --init` in an existing clone.

## Repository layout

| Path | Description |
|---|---|
| `stm32_node/` | STM32L412KB node (CubeMX + CMake, FreeRTOS) |
| `esp32_node/` | ESP32-S3 node (ESP-IDF via PlatformIO) |
| `PortaLoRa/` | Hardware-agnostic LoRa driver for SX127x, used by both nodes (git submodule) |
| `esp32_gps_node_localization/` | Portable GPS device (ESP32 DevKit V1 + NEO-M8N), plugged into a node once at install |
| `housing/` | 3D-printable node housings |
| `tools/receiver.py` | PC-side receiver/sender for the Waveshare USB-TO-LoRa dongle |
| `docs/` | Wiring tables & schematics for each node, STM32 pinout, technical documentation (`leszy_technical_documentation.pdf`) |
| `common/` | Platform independend files (message structs, measurement units, radio loop helpers) |
| `MeshLib/` | Hardware agnostic flooding mesh, used by both nodes, the radio comes in through the PortaLoRa glue from its `examples/` (git submodule) |
| `DS18B20Lib/` | DS18B20 driver, platform independent core + STM32 / ESP32 ports, used by both nodes, git submodule |
| `BatteryLib/` | Li-Ion battery voltage / SoC driver, platform independent core + STM32 / ESP32 ports, used by both nodes, git submodule |

## Hardware

Each node carries the same peripherals:

- **SX1278 (Ra-02)** LoRa radio, 433 MHz
- **MQ-2** smoke/gas sensor (analog output, heater switched by a MOSFET)
- **4x HW-484** flame sensors (digital outputs)
- **DS18B20** temperature sensor (1-Wire)
- **Analog microphone** (A0 out; STM32 A7, ESP32 any free ADC pin) for gunshot & chainsaw detection: 12.8 kHz sampling, 256-pt FFT, 100 Hz-5 kHz band (`common/mic_detect.h`)
- **GPS device** (`esp32_gps_node_localization/`): ESP32 + NEO-M8N, carried 2 the node & plugged into the DS18B20 1-Wire line (GND + DATA) once at install, the node keeps the position
- **BMS AS21** battery management, Li-Ion cell + solar panel/charger input

Wiring: [STM32 node](docs/pin_connection_stm32_node.md) |
[ESP32 node](docs/pin_connection_esp32_node.md)

## Building and flashing

### STM32 node

Requires `arm-none-eabi-gcc`, CMake and Ninja.

```bash
cmake -S stm32_node -B build-stm -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=$PWD/stm32_node/cmake/gcc-arm-none-eabi.cmake \
  -DCMAKE_BUILD_TYPE=Debug
cmake --build build-stm
STM32_Programmer_CLI -c port=SWD mode=UR -w build-stm/stm32_node.elf -v -rst
```

### ESP32 node

```bash
cd esp32_node
pio run -t upload
pio device monitor
```

Check the LoRa pins in `esp32_node/src/main.c` against your wiring.

## Current firmware behaviour

Every 30 s each node sends a MEASUREMENTS frame (battery, temperature, humidity, fire mask, smoke,
sound level, gunshots, chainsaw seconds; 11 B). Flame sensors r checked every 500 ms & acoustic
alarms r sent at most once per 5 s. Nodes forward other nodes' frames (mesh, TTL) w/ listen-before-talk.
Installation: plug the GPS device into the node once, the node then sends LOCALIZATION every 10 cycles.

## Talking 2 the node 4m a computer

Plug in the Waveshare USB-TO-LoRa dongle and run:

```bash
python tools/receiver.py
```

It prints incoming packets with timestamps; a typed line + Enter is sent over LoRa
to the nodes. Requires `pyserial`. The dongle must use the settings listed in
[PortaLoRa/README.md](PortaLoRa/README.md) (SF7, BW125, CR4/5, channel 23).

## License

Built w/ ❤️ using C & Py. Krzychu_Mistrz @ 2026 & See [LICENSE](LICENSE) 4 this prj.
See also [PortaLoRa/LICENSE](PortaLoRa/LICENSE) [MeshLib/LICENSE](MeshLib/LICENSE) [DS18B20Lib/LICENSE](DS18B20Lib/LICENSE) [BatteryLib/LICENSE](BatteryLib/LICENSE) 4 their respective licenses.
#Special shoutout 2 [@FILIP-ISKRA](https://github.com/FILIP-ISKRA) & [@konpferd](https://github.com/konpferd) & [@Gajewskii](https://github.com/Gajewskii) 4 their contributions 2 the hackathon project!