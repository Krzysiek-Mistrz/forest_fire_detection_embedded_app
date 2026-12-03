# Forest Fire Detection: Embedded Apps

Firmware for low-power sensor nodes that detect forest fires and report over LoRa.
Two interchangeable node types STM32 and ESP32 share the same sensor set and the
same radio library, so they can be mixed freely in one network and talk to a
computer through a USB LoRa dongle.

> **Status:** hackathon project. LoRa communication is tested on STM32 ONLY as of currently.
> Sensor drivers and the mesh layer are not implemented yet.

## Repository layout

| Path | Description |
|---|---|
| `stm32_node/` | STM32L412KB node (CubeMX + CMake, FreeRTOS) |
| `esp32_node/` | ESP32-S3 node (ESP-IDF via PlatformIO) |
| `PortaLoRa/` | Hardware-agnostic LoRa driver for SX127x, used by both nodes (git submodule) |
| `tools/receiver.py` | PC-side receiver/sender for the Waveshare USB-TO-LoRa dongle |
| `docs/` | Wiring tables for each node and the STM32 pinout |
| `common/` | Platform independend files |

## Hardware

Each node carries the same peripherals:

- **SX1278 (Ra-02)** LoRa radio, 433 MHz
- **MQ-2** smoke/gas sensor (digital output)
- **4x HW-484** flame sensors (digital outputs)
- **DS18B20** temperature sensor (1-Wire)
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

Both nodes initialise the radio, send a beacon (`stm32 #N up=Ns`) every 2 s and
print every received packet with RSSI and SNR to the serial console.
The STM32 build runs the radio in its own FreeRTOS task. The ESP32 build compiles
but has **not yet been run on a board**.

## Talking 2 the node 4m a computer

Plug in the Waveshare USB-TO-LoRa dongle and run:

```bash
python tools/receiver.py
```

It prints incoming packets with timestamps; a typed line + Enter is sent over LoRa
to the nodes. Requires `pyserial`. The dongle must use the settings listed in
[PortaLoRa/README.md](PortaLoRa/README.md) (SF7, BW125, CR4/5, channel 23).

## License

See [PortaLoRa/LICENSE](PortaLoRa/LICENSE) for the radio library (MIT).
