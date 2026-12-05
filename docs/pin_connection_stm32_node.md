SX1278 Module
Module Pin	    STM32 Pin / Notes
SCK	            PB3 (D13)	    SPI1_SCK
MISO	        PB4 (D12)	    SPI1_MISO
MOSI	        PB5 (D11)	    SPI1_MOSI
NSS	            PA4 (A3)	    Chip Select (GPIO output)
RST	            PA5 (A4)	    Module Reset (GPIO output)
DIO0	        PA6 (A5)	    Interrupt (EXTI pin)
3V3	            3.3V	        Power supply
GND	            GND	            Ground

MQ-2 Module
Module Pin	    STM32 Pin / Notes
VCC	            mosfet source, gate stm32 = pa1	 5V
GND	            GND	        Ground
A0	            PB0 (D3)	Analog
D0	            Not used    Not used

4× HW-484 Modules
Module Pin	    STM32 Pin / Notes
+	            3.3V	            3.3V Power supply
G	            GND	                Ground
A0	            Not used            Not used
D0	            PB1, PB6, PB7, PA7	Digital inputs

DS18B20 Module
Module Pin	    STM32 Pin / Notes
VCC	            3.3V	    Power supply
GND	            GND	        Ground
DATA	        PA8         GPIO input (1-Wire) -> requires a 4.7kO pull-up resistor to 3.3V

BMS AS21 Module
Module Pin	    STM32 Pin / Notes
VIN             Input from panel/charger
BAT	            Connection to Li-Ion cell
VOUT	        Stabilized voltage output for powering the board
GND             GND	Common ground

batt adc measurement -> pc15 = do puszczenia pradu &, pc14 = bramka sterrowanie adc