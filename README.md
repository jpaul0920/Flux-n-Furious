==========================================HARDWARE SETUP INSTRUCTIONS===========================================

The following steps describe the assembly, wiring, and powering-on procedure of the system using the custom-designed PCB.

• Prepare the Power Supply
1. Connect the two 18650 lithium-ion batteries to the battery holder, ensuring the correct polarity.
2. Connect the battery output to the two XL4015 buck converter modules.
3. Configure the first XL4015 buck converter to regulate the voltage down to 5V for the Arduino Pro Mini, sensors, buzzer, RTC, MicroSD module, and other 5V-powered components.
4. Configure the second XL4015 buck converter to regulate the voltage down to 3.3V for the ESP-01S Wi-Fi module.
5. Use a multimeter to verify both output voltages before connecting them to the PCB.

• Install the Microcontroller and Modules on the PCB
1. Insert the Arduino Pro Mini (ATmega328P) into its designated soldered female pin headers on the PCB.
2. Insert the ESP-01S Wi-Fi module into its corresponding female pin header.
3. Install the DS3231 RTC module into its designated PCB socket.
4. Insert the MicroSD card module into its designated PCB connection.
5. Ensure that all modules are properly aligned and securely connected.

• Connect the External Sensors
Connect the external sensors to their designated soldered male pin headers on the PCB using female-to-female jumper wires.
The sensors include:
- PMS7003 particulate matter sensor
- SGP30 air quality sensor
- DHT22 temperature and humidity sensor
Ensure that each sensor's VCC, GND, and signal wires are connected to their corresponding pins based on the PCB pin assignments.

• Connect the Power Supply to the PCB
1. Connect the regulated 5V output from the first buck converter to the PCB's 5V power input.
2. Connect the regulated 3.3V output from the second buck converter to the ESP-01S power input.
3. Ensure that the ground connections of both buck converters and the PCB are interconnected.
4. Double-check the polarity and voltage connections before powering on the system.

• Perform Initial Power-On
1. Turn on the battery supply.
2. Verify that the PCB receives the correct 5V and 3.3V supply voltages.
3. Check whether the Arduino Pro Mini initializes properly.
4. Verify that the ESP-01S powers on and establishes serial communication with the Arduino.
5. Confirm that the RTC and MicroSD modules are detected.
6. Check whether all connected sensors initialize and provide valid readings.

• Test the Complete System
After successful initialization:
1. Verify that sensor readings are transmitted to the ESP-01S.
2. Check whether the readings appear on the web dashboard.
3. Test whether the buzzer activates when the configured air quality thresholds are exceeded.
4. Verify that sensor power control works correctly.
5. Test the system's Power-Down sleep mode.
6. Confirm that the ESP-01S can wake the Arduino through the external interrupt pin (D2).

==========================================WEB INTERFACE GUIDE===========================================
The Flux 'n' Furious – Automated IoT Workstation Guard web interface allows users to monitor environmental conditions around the workstation, manage the operating modes of the device, perform sensor tests, control the buzzer, and review recorded monitoring data.

The website communicates with the ESP-01S, which acts as the bridge between the web server and the Arduino Pro Mini. Device status is refreshed approximately every two seconds.

1. Operating Modes
The system has three operating modes: AUTO, MAINTENANCE, and SLEEP. Users can change the operating mode through the mode selection buttons on the dashboard. 

1.1 AUTO Mode
AUTO mode is the system's normal operating mode. It automatically monitors the workstation's environmental conditions using the PMS7003, SGP30, and DHT22 sensors.
In this mode, the system follows an automatic monitoring cycle:
- The Arduino wakes up and activates the sensors.
- The sensors are given time to initialize and warm up.
- The system collects environmental readings, including particulate matter, gas concentration, temperature, and humidity. 
- The collected readings are transmitted to the web interface and saved in the database.
- The system checks the readings against the configured warning and danger thresholds.
- If a dangerous reading is detected, the buzzer activates as an audible warning.
- After completing the monitoring cycle, the Arduino enters low-power sleep until the next scheduled reading.

The default sampling interval is 180 seconds (3 minutes) between readings. This mode allows the system to monitor the workstation automatically while reducing power consumption.

1.2 MAINTENANCE Mode
MAINTENANCE mode allows users to manually control and test the system's hardware components. It is primarily intended for troubleshooting, inspection, and sensor testing.
When this mode is activated:
- Automatic environmental monitoring is paused.
- The sensors are initially switched off to reduce unnecessary power consumption.
- Users can manually turn individual sensors on or off.
-Users can request sensor readings to check whether each sensor is working properly.
- The buzzer can be manually activated or deactivated.
- The website continues receiving device status updates.

This mode provides access to the maintenance controls, allowing users to inspect the PMS7003, SGP30, and DHT22 without running the normal automatic monitoring cycle.

1.3 SLEEP Mode
SLEEP mode allows users to manually place the Arduino into a low-power state when environmental monitoring is not needed.
When SLEEP mode is activated:
- The Arduino enters its Power-Down sleep state.
- The environmental sensors and other unnecessary peripherals are switched off. 
- The buzzer is deactivated.
- The system stops collecting live environmental readings.
- The ESP-01S remains active to maintain communication with the web server and receive wake-up commands.

The system remains asleep until the user selects the Wake button on the website. Once awakened, the Arduino returns to AUTO mode and resumes environmental monitoring.

Important distinction: AUTO mode also uses sleep periods between scheduled readings. However, this is an automatic temporary sleep state. SLEEP mode is a manually requested state that keeps the Arduino asleep until the user wakes it.
