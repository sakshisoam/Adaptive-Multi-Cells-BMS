# Adaptive Multi-Cell Battery Intelligence Engine

## Project Overview
An ESP32-based simulated Battery Management System (BMS) designed to monitor four battery cells and analyze their voltage, imbalance, battery health, and safety conditions.

## Hardware Components
- ESP32 Development Board
- 4 Potentiometers (simulated cell voltage inputs)
- 20x4 I2C LCD
- Relay Module
- Buzzer
- Green LED
- Red LED

## Software & Tools
- Arduino C++
- ESP32
- Wokwi Simulator
- Blynk IoT Dashboard

## Key Features
- Four-cell voltage monitoring
- Average voltage calculation
- Cell imbalance analysis
- Battery health classification
- Runtime mode monitoring
- Fault detection
- Relay protection simulation
- Buzzer and LED alerts
- LCD status display
- Live Blynk dashboard monitoring

## Battery Status
- Healthy
- Minor Imbalance
- Critical
- Pack Failure

## Project Simulation
The complete project is simulated using Wokwi and connected to the Blynk IoT dashboard for remote monitoring.

## Author
Sakshi Soam

## Disclaimer
This is an educational simulation project. It is not validated for real battery-pack protection or physical battery operation.
