Board: ESP32-S3-DevKitC-1 (N16R8). Schematic: [schematic_esp32_node.svg](schematic_esp32_node.svg)
Pins below r a proposal that matches esp32_node/src/sensors.h & main.c,
change them there if u wire it differently.

Power rails
Rail	        Source / Notes
5V	            BMS AS21 VOUT -> DevKit 5V pin, MQ-2 VCC
3V3	            DevKit 3V3 pin (on-board regulator) -> SX1278, HW-484, DS18B20, pull-ups
GND	            One common ground: BMS GND, DevKit GND, every module GND

SX1278 module
Module pin	    ESP32 pin / Notes
SCK	            GPIO12	        SPI2_SCK
MISO	        GPIO13	        SPI2_MISO
MOSI	        GPIO11	        SPI2_MOSI
NSS	            GPIO10	        Chip Select gpio out
RST	            GPIO9	        Module reset gpio out
DIO0	        GPIO14	        Interrupt pin (not used by the library yet)
3V3	            3.3V	        Power supply
GND	            GND	            Ground

MQ-2 module
Module pin	    ESP32 pin / Notes
VCC	            5V	                5V from BMS
GND	            MOSFET drain	    Logic-level N-MOSFET on the low side, source -> GND
MOSFET gate	    GPIO17	            gpio out, high = MQ-2 on, 100O in series + 100kO gate -> GND
A0	            GPIO1	            ADC1_CH0 through a divider: A0 -> 10kO -> GPIO1 -> 15kO -> GND (S3 adc max ~3.1V)
D0	            not needed	        not needed

4x HW-484 modules
Module pin	    ESP32 pin / Notes
+	            3.3V	                    3.3V power supply
G	            GND	                        Ground
A0	            not needed                  not needed
D0	            GPIO4, GPIO5, GPIO6, GPIO7	Digital inputs -> fire bits 0..3, HIGH = flame

DS18B20 module
Module pin	    ESP32 pin / Notes
VCC	            3.3V	    Power supply
GND	            GND	        Ground
DATA	        GPIO16      gpio in/out 1-Wire (bit-bang) -> 4.7kO pull-up resistor to 3.3V required

Microphone module (analog, e.g. KY-037 / KY-038 / MAX4466 / MAX9814) -> gunshot & chainsaw detection
Module pin	    ESP32 pin / Notes
VCC	            3.3V	    Power supply (keeps A0 inside the ADC range)
GND	            GND	        Ground
A0 / AO	        GPIO8       ADC1_CH7, sampled at 12.8 kHz, 256-pt FFT on core 1, band 100 Hz-5 kHz (common/mic_detect.h)
D0 / DO	        not needed  not needed
GPIO8 is free & not a strapping pin, any other free ADC1 pin (GPIO3) works after changing MIC_ADC_GPIO in sensors.h.

GPS device (optional, esp32_gps_node_localization/ - ESP32 DevKit V1 + NEO-M8N, shares the DS18B20 bus)
GPS device pin	Node pin / Notes
GPIO4 (D4)	    GPIO16      same DATA line as the DS18B20, no extra pull-up (the 4.7kO is already there)
GND	            GND	        common ground is required
VCC	            -	        NOT connected, the GPS device has its own supply (USB / own cell)
Plug it in once at install: the node polls it every measurement period, caches the fix & sends LOCALIZATION on the 1st fix, then every 10 periods (also after the GPS device is unplugged).

Battery measurement
Part	        ESP32 pin / Notes
Divider	        BAT+ -> R1 100kO -> GPIO2 -> R2 100kO -> MOSFET drain, 4.2V -> 2.1V on GPIO2
ADC	            GPIO2	        ADC1_CH1
MOSFET gate	    GPIO18	        gpio out, high = divider connected, logic-level N-MOSFET source -> GND

BMS AS21 module
Module pin	    ESP32 pin / Notes
VIN             Input from panel/charger
BAT	            Connection to Li-Ion cell (1S), also BAT+ of the battery divider
VOUT	        5V regulated output -> DevKit 5V pin & MQ-2 VCC
GND             GND	Common ground
