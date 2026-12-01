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
VCC	            5V (5Vin)	    5V
GND	            GND	            Ground
A0	            not needed	    not needed
D0	            GPIO15	        Digital input, threshold set by potentiometer -> D0 can output 5V, use a voltage divider (ESP32 is not 5V tolerant)

4x HW-484 modules 
Module pin	    ESP32 pin / Notes
+	            3.3V	                    3.3V power supply
G	            GND	                        Ground
A0	            not needed                  not needed
D0	            GPIO4, GPIO5, GPIO6, GPIO7	Digital inputs

DS18B20 module 
Module pin	    ESP32 pin / Notes
VCC	            3.3V	    Power supply
GND	            GND	        Ground
DATA	        GPIO16      gpio in	1-Wire -> 4.7kO pull-up resistor to 3.3V required

BMS AS21 module
Module pin	    ESP32 pin / Notes
VIN             Input from panel/charger 
BAT	            Connection to Li-Ion cell
VOUT	        Regulated voltage output to power the board
GND             GND	Common ground
