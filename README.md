# Medis - Firmware

ESP32-based IoT pill dispenser. It dispenses scheduled doses from a 6-compartment rotary drum, sounds a local alarm, and reports taken, missed and fault events to family members through Web. Dispensing and alarms run from the RTC, so they keep working during Wi-Fi outages.

## Firmware structure

```
dispenser_final/
├─ dispenser_final.ino
├─ config.h
├─ timekeeping.h/.cpp
├─ scheduler.h/.cpp
├─ carousel.h/.cpp
├─ gate.h/.cpp
├─ dropsensor.h/.cpp
├─ alarm_ui.h/.cpp
├─ storage.h/.cpp
├─ cloud.h/.cpp
└─ state_machine.h/.cpp

dashboard/
├─ blynk_datastreams.md
├─ blynk_events.md
└─ screenshots/
```

## dispenser_final/

Files tagged (tNN) are built from the matching basic test sketch.

| File | Description |
|---|---|
| `dispenser_final.ino` | Arduino entry point that only calls each module's init in `setup()` and its update in `loop()`, keeping all logic out of the main file. |
| `config.h` | Holds every pin number, tuned constant (steps per revolution, gate angles, settle time, grace window, IR edge) and credential in one place, filled in from `test_log.md`. |
| `timekeeping.h/.cpp` (t03) | Reads the DS3231 once per second, syncs it from NTP when Wi-Fi is available, and exposes a time-valid flag so nothing dispenses on an unset clock. |
| `scheduler.h/.cpp` | Stores the three meal slots, decides when one is due within its grace window, and records the last-fired day so a reboot can never cause a double dose. |
| `carousel.h/.cpp` (t04) | Drives the 28BYJ-48 through AccelStepper using absolute positions per compartment, with jog and set-home functions for alignment and refill. |
| `gate.h/.cpp` (t05) | Opens and closes the SG90 exit gate at the calibrated angles. |
| `dropsensor.h/.cpp` (t06) | Counts pill breaks on the IR beam using an interrupt with debounce, and reports when drops have stopped so the gate can close. |
| `alarm_ui.h/.cpp` (t02, t07) | Handles buzzer patterns, the debounced acknowledgment button and the OLED screens showing time, state, next dose, doses left and connectivity. |
| `storage.h/.cpp` (t08) | Saves and loads schedules, the compartment counter, last-fired days and the acknowledgment timeout in NVS so they survive power loss. |
| `cloud.h/.cpp` (t09) | Manages Wi-Fi and Web reconnection, the V0–V9 datastream handlers, and the offline event queue that sends taken, missed and fault events once the connection returns. |
| `state_machine.h/.cpp` | Runs the dispense flow (rotate, open gate, verify drop, retry, alarm, then taken, missed or fault) as a non-blocking state machine. |

## dashboard/

| File | Description |
|---|---|
| `blynk_datastreams.md` | Documents each virtual pin V0–V9 with its data type, range, default value and the widget that uses it. |
| `blynk_events.md` | Lists the event codes (`dispenser_taken`, `dispenser_missed`, `dispenser_fault`) with their severity and notification recipients. |
| `screenshots/` | Stores screenshots of the Blynk web console and mobile app layouts for the project report and demo. |



