EESchema Schematic File Version 4
EELAYER 30 0
EELAYER END
$Descr A4 11693 8268
encoding utf-8
Sheet 1 1
Title ""
Date ""
Rev ""
Comp ""
Comment1 ""
Comment2 ""
Comment3 ""
Comment4 ""
$EndDescr
$Comp
L Connector_Generic:Conn_02x03_Odd_Even J1
U 1 1 61D10472
P 1450 1100
F 0 "J1" H 1500 1417 50  0000 C CNN
F 1 "Conn_02x03_Odd_Even" H 1500 1326 50  0000 C CNN
F 2 "Connector_IDC:IDC-Header_2x03_P2.54mm_Vertical" H 1450 1100 50  0001 C CNN
F 3 "~" H 1450 1100 50  0001 C CNN
	1    1450 1100
	1    0    0    -1  
$EndComp
$Comp
L Connector_Generic:Conn_02x05_Odd_Even J2
U 1 1 61D110B2
P 1450 1800
F 0 "J2" H 1500 2217 50  0000 C CNN
F 1 "Conn_02x05_Odd_Even" H 1500 2126 50  0000 C CNN
F 2 "Connector_IDC:IDC-Header_2x05_P2.54mm_Vertical" H 1450 1800 50  0001 C CNN
F 3 "~" H 1450 1800 50  0001 C CNN
	1    1450 1800
	1    0    0    -1  
$EndComp
$Comp
L Connector:Barrel_Jack J3
U 1 1 61D12259
P 1500 2550
F 0 "J3" H 1557 2875 50  0000 C CNN
F 1 "Barrel_Jack" H 1557 2784 50  0000 C CNN
F 2 "Connector_BarrelJack:BarrelJack_Horizontal" H 1550 2510 50  0001 C CNN
F 3 "~" H 1550 2510 50  0001 C CNN
	1    1500 2550
	1    0    0    -1  
$EndComp
$Comp
L Connector_Generic:Conn_02x07_Odd_Even J4
U 1 1 61D134E8
P 3950 1500
F 0 "J4" H 4000 2017 50  0000 C CNN
F 1 "Conn_02x07_Odd_Even" H 4000 1926 50  0000 C CNN
F 2 "Connector_IDC:IDC-Header_2x07_P2.54mm_Vertical" H 3950 1500 50  0001 C CNN
F 3 "~" H 3950 1500 50  0001 C CNN
	1    3950 1500
	1    0    0    -1  
$EndComp
$Comp
L power:GND #PWR03
U 1 1 61D14B15
P 1850 2700
F 0 "#PWR03" H 1850 2450 50  0001 C CNN
F 1 "GND" H 1855 2527 50  0000 C CNN
F 2 "" H 1850 2700 50  0001 C CNN
F 3 "" H 1850 2700 50  0001 C CNN
	1    1850 2700
	1    0    0    -1  
$EndComp
$Comp
L power:+12V #PWR02
U 1 1 61D152AD
P 1850 2400
F 0 "#PWR02" H 1850 2250 50  0001 C CNN
F 1 "+12V" H 1865 2573 50  0000 C CNN
F 2 "" H 1850 2400 50  0001 C CNN
F 3 "" H 1850 2400 50  0001 C CNN
	1    1850 2400
	1    0    0    -1  
$EndComp
Wire Wire Line
	1800 2450 1850 2450
Wire Wire Line
	1850 2450 1850 2400
Wire Wire Line
	1800 2650 1850 2650
Wire Wire Line
	1850 2650 1850 2700
Text GLabel 1250 1000 0    50   Input ~ 0
ESP_EN
Text GLabel 1250 1100 0    50   Input ~ 0
UART_TX
Text GLabel 1250 1200 0    50   Input ~ 0
UART_RX
Text GLabel 1750 1000 2    50   Input ~ 0
VDD
Text GLabel 1750 1200 2    50   Input ~ 0
ESP_BOOT
$Comp
L power:GND #PWR04
U 1 1 61D161DF
P 2300 1150
F 0 "#PWR04" H 2300 900 50  0001 C CNN
F 1 "GND" H 2305 977 50  0000 C CNN
F 2 "" H 2300 1150 50  0001 C CNN
F 3 "" H 2300 1150 50  0001 C CNN
	1    2300 1150
	1    0    0    -1  
$EndComp
Wire Wire Line
	1750 1100 2300 1100
Wire Wire Line
	2300 1100 2300 1150
Text GLabel 1750 1600 2    50   Input ~ 0
JTAG_TMS
Text GLabel 1750 1700 2    50   Input ~ 0
JTAG_TCK
Text GLabel 1750 1800 2    50   Input ~ 0
JTAG_TDO
Text GLabel 1750 1900 2    50   Input ~ 0
JTAG_TDI
Text GLabel 1250 1600 0    50   Input ~ 0
VDD
$Comp
L power:GND #PWR01
U 1 1 61D16E88
P 1200 2050
F 0 "#PWR01" H 1200 1800 50  0001 C CNN
F 1 "GND" H 1205 1877 50  0000 C CNN
F 2 "" H 1200 2050 50  0001 C CNN
F 3 "" H 1200 2050 50  0001 C CNN
	1    1200 2050
	1    0    0    -1  
$EndComp
Wire Wire Line
	1250 1700 1200 1700
Wire Wire Line
	1200 1700 1200 1800
Wire Wire Line
	1250 1800 1200 1800
Connection ~ 1200 1800
Wire Wire Line
	1200 1800 1200 1900
Wire Wire Line
	1250 1900 1200 1900
Connection ~ 1200 1900
Wire Wire Line
	1200 1900 1200 2000
Wire Wire Line
	1250 2000 1200 2000
Connection ~ 1200 2000
Wire Wire Line
	1200 2000 1200 2050
NoConn ~ 1750 2000
$Comp
L power:+12V #PWR06
U 1 1 61D17F52
P 3500 1150
F 0 "#PWR06" H 3500 1000 50  0001 C CNN
F 1 "+12V" H 3515 1323 50  0000 C CNN
F 2 "" H 3500 1150 50  0001 C CNN
F 3 "" H 3500 1150 50  0001 C CNN
	1    3500 1150
	1    0    0    -1  
$EndComp
$Comp
L power:+3.3V #PWR09
U 1 1 61D1A22A
P 4500 1150
F 0 "#PWR09" H 4500 1000 50  0001 C CNN
F 1 "+3.3V" H 4515 1323 50  0000 C CNN
F 2 "" H 4500 1150 50  0001 C CNN
F 3 "" H 4500 1150 50  0001 C CNN
	1    4500 1150
	1    0    0    -1  
$EndComp
$Comp
L power:GND #PWR010
U 1 1 61D1B1CE
P 4800 1650
F 0 "#PWR010" H 4800 1400 50  0001 C CNN
F 1 "GND" H 4805 1477 50  0000 C CNN
F 2 "" H 4800 1650 50  0001 C CNN
F 3 "" H 4800 1650 50  0001 C CNN
	1    4800 1650
	1    0    0    -1  
$EndComp
NoConn ~ 3750 1800
NoConn ~ 4250 1800
Wire Wire Line
	3750 1200 3500 1200
Wire Wire Line
	3500 1200 3500 1150
Wire Wire Line
	4250 1200 4500 1200
Wire Wire Line
	4500 1200 4500 1150
Text GLabel 3750 1300 0    50   Input ~ 0
ESP_EN
Text GLabel 3750 1400 0    50   Input ~ 0
UART_RX
Text GLabel 3750 1600 0    50   Input ~ 0
JTAG_TCK
Text GLabel 3750 1700 0    50   Input ~ 0
JTAG_TDI
Text GLabel 4250 1600 2    50   Input ~ 0
JTAG_TMS
Text GLabel 4250 1700 2    50   Input ~ 0
JTAG_TDO
Wire Wire Line
	4250 1500 4800 1500
Wire Wire Line
	4800 1500 4800 1650
Text GLabel 4250 1300 2    50   Input ~ 0
ESP_BOOT
Text GLabel 4250 1400 2    50   Input ~ 0
UART_TX
Text GLabel 4000 2550 0    50   Input ~ 0
VDD
$Comp
L power:+3.3V #PWR07
U 1 1 61D1F02F
P 3700 2400
F 0 "#PWR07" H 3700 2250 50  0001 C CNN
F 1 "+3.3V" H 3715 2573 50  0000 C CNN
F 2 "" H 3700 2400 50  0001 C CNN
F 3 "" H 3700 2400 50  0001 C CNN
	1    3700 2400
	1    0    0    -1  
$EndComp
Wire Wire Line
	4000 2650 3700 2650
Wire Wire Line
	3700 2650 3700 2400
NoConn ~ 3750 1500
$Comp
L Connector_Generic:Conn_01x02 J5
U 1 1 633F8DE8
P 4200 2550
F 0 "J5" H 4280 2542 50  0000 L CNN
F 1 "Conn_01x02" H 4280 2451 50  0000 L CNN
F 2 "Connector_PinHeader_2.54mm:PinHeader_1x02_P2.54mm_Vertical" H 4200 2550 50  0001 C CNN
F 3 "~" H 4200 2550 50  0001 C CNN
	1    4200 2550
	1    0    0    -1  
$EndComp
$Comp
L Mechanical:MountingHole H1
U 1 1 633FC625
P 5950 1750
F 0 "H1" H 6050 1796 50  0000 L CNN
F 1 "MountingHole" H 6050 1705 50  0000 L CNN
F 2 "es-parts:Logo" H 5950 1750 50  0001 C CNN
F 3 "~" H 5950 1750 50  0001 C CNN
	1    5950 1750
	1    0    0    -1  
$EndComp
$Comp
L Mechanical:MountingHole H2
U 1 1 63D181DD
P 5950 2000
F 0 "H2" H 6050 2046 50  0000 L CNN
F 1 "MountingHole" H 6050 1955 50  0000 L CNN
F 2 "Symbol:Symbol_Barrel_Polarity" H 5950 2000 50  0001 C CNN
F 3 "~" H 5950 2000 50  0001 C CNN
	1    5950 2000
	1    0    0    -1  
$EndComp
$EndSCHEMATC
