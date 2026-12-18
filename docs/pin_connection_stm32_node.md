Board: NUCLEO-L412KB (Nucleo-32). Schematic: [schematic_stm32_node.svg](schematic_stm32_node.svg)

Power rails
Rail	        Source / Notes
5V	            BMS AS21 VOUT -> Nucleo +5V pin, MQ-2 VCC
3V3	            Nucleo 3V3 pin (on-board regulator) -> SX1278, HW-484, DS18B20, pull-ups
GND	            One common ground: BMS GND, Nucleo GND, every module GND

SX1278 Module
Module Pin	    STM32 Pin / Notes
SCK	            PB3 (D13)	    SPI1_SCK
MISO	        PB4 (D12)	    SPI1_MISO
MOSI	        PB5 (D11)	    SPI1_MOSI
NSS	            PA4 (A3)	    Chip Select (GPIO output)
RST	            PA5 (A4)	    Module Reset (GPIO output)
DIO0	        PA6 (A5)	    Interrupt (EXTI pin), not used by the library yet
3V3	            3.3V	        Power supply
GND	            GND	            Ground

MQ-2 Module
Module Pin	    STM32 Pin / Notes
VCC	            5V	                5V from BMS
GND	            MOSFET drain	    Logic-level N-MOSFET (e.g. AO3400, IRLZ44N) on the low side, source -> GND
MOSFET gate	    PA1 (A1)	        GPIO output, high = MQ-2 on, 100O in series + 100kO gate -> GND
A0	            PB0 (D3)	        ADC1_IN15 through a divider: A0 -> 10kO -> PB0 -> 20kO -> GND (A0 goes up 2 5V!)
D0	            Not used            Not used

4× HW-484 Modules
Module Pin	    STM32 Pin / Notes
+	            3.3V	            3.3V Power supply
G	            GND	                Ground
A0	            Not used            Not used
D0	            PB1 (D6), PB6 (D5), PB7 (D4), PA7 (A6)	Digital inputs -> fire bits 0..3, HIGH = flame

DS18B20 Module
Module Pin	    STM32 Pin / Notes
VCC	            3.3V	    Power supply
GND	            GND	        Ground
DATA	        PA9 (D1)    USART1_TX half-duplex (1-Wire) -> requires a 4.7kO pull-up resistor to 3.3V

Microphone module (analog, e.g. KY-037 / KY-038 / MAX4466 / MAX9814) -> gunshot & chainsaw detection
Module pin	    STM32 Pin / Notes
VCC	            3.3V	    Power supply (keeps A0 inside the 0..3.3V ADC range)
GND	            GND	        Ground
A0 / AO	        PA2 (A7)    ADC1_IN7, sampled at 12.8 kHz, 256-pt FFT, band 100 Hz-5 kHz (common/mic_detect.h)
D0 / DO	        Not used    Not used
!! A7 = PA2 = ST-LINK virtual COM TX (SB2 ON by default): w/ MIC_ON_A7 1 (default, as wired) the node switches PA2
   2 analog when the sensor task starts -> NO logs over USB after "mic on A7 ..." line. 4 logs: move the wire 2
   A0 (PA0, free, ADC1_IN5) & set MIC_ON_A7 0 in sensors_app.h. Removing SB2 also frees A7 but kills the logs 4 good.

GPS device (optional, esp32_gps_node_localization/ - ESP32 DevKit V1 + NEO-M8N, shares the DS18B20 bus)
GPS device pin	Node pin / Notes
GPIO4 (D4)	    PA9         same DATA line as the DS18B20, no extra pull-up (the 4.7kO is already there)
GND	            GND	        common ground is required
VCC	            -	        NOT connected, the GPS device has its own supply (USB / own cell)
Plug it in once at install: the node polls it every measurement period, caches the fix & sends LOCALIZATION on the 1st fix, then every 10 periods (also after the GPS device is unplugged).

Battery measurement
Part	        STM32 Pin / Notes
Divider	        BAT+ -> R1 100kO -> PA3 (A2) -> R2 100kO -> MOSFET drain, 4.2V -> 2.1V on PA3
ADC	            PA3 (A2)	        ADC1_IN8
MOSFET gate	    PA10 (D0)	        GPIO output, high = divider connected, logic-level N-MOSFET source -> GND

BMS AS21 Module
Module Pin	    STM32 Pin / Notes
VIN             Input from panel/charger
BAT	            Connection to Li-Ion cell (1S), also BAT+ of the battery divider
VOUT	        5V stabilized output -> Nucleo +5V pin & MQ-2 VCC
GND             GND	Common ground

Notes
- Remove solder bridges SB16 & SB18 on the Nucleo-32: by default they tie PA6 to PB6 and PA5 to PB7,
  so the HW-484 on PB6/PB7 would drive the radio DIO0 & RST. Check the board manual (UM1956).
- Remove solder bridge SB9 to run from BMS VOUT (+5V pin) w/o USB: w/ SB9 on, the unpowered ST-LINK holds
  NRST low & the STM32 stays in reset (red LD2 is on, but nothing runs). UM1956 sec. 7.4.2.
  W/o SB9 the ST-LINK cant drive NRST, flashing still works (openocd/CubeProgrammer use a software reset).
- USB + BMS VOUT at the same time: only in this order -> BMS 5V on +5V first, check LD2 is on, then plug USB
  (UM1956 sec. 7.4.2). Otherwise USB powers the board first & the PC port may be overloaded.
- PC14/PC15 r the LSE crystal pins (used 4 clock calibration), dont use them as GPIO.
- PA2/PA15 r the ST-LINK virtual COM port (logs, 115200).
