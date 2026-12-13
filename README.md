# Twitch Bits Nerf Launcher

CPE 301 Embedded Systems Design, Final Project

**Member:** Denny Hope

**Demo video:** https://youtu.be/O5FPnpmr5BM

## What it does

An Arduino Mega 2560 fires a Nerf blaster with a servo when a fire request comes in, but only when the system is on and the sensor says the blaster is primed. For the demo, typing `f` in the Serial Monitor stands in for a Twitch Bits request.

## States

| State | LED | What it does |
| --- | --- | --- |
| OFF | Yellow | Waits for the ON button (interrupt) |
| IDLE | Green | Running, not primed, ignores fire requests |
| ACTIVE | Blue | Primed, fires on request, then back to IDLE |
| ERROR | Red | Sensor fault, everything blocked until RESET |

## Hardware

Arduino Mega 2560, 10k potentiometer (sensor on A0), SG90 servo (pin 9), DS1307 RTC (pins 20/21), LCD1602 (pins 48 to 53), 4 LEDs (pins 22 to 25), 3 buttons (ON pin 2, OFF pin 37, RESET pin 36).

## Files

- `bits_nerf_launcher/bits_nerf_launcher.ino` - project code
- `report.pdf` - project report

## Libraries

RTClib (Adafruit), LiquidCrystal, Servo. GPIO, the ADC and serial are done at the register level.
