# IoT-Based Fingerprint Attendance System

A visitor attendance system built with an ESP32 and an AS608 fingerprint sensor, integrated with Google Workspace for real-time monitoring. Developed during an internship (July – September 2025) at the Cyber Defense Center (Pushansiber), Ministry of Defense of the Republic of Indonesia.

My role: Circuit Design, Embedded Dev, and IoT Dev.

![Device](public/images/attendance-design.webp)

## Background

Visitors signed a paper guestbook at the guard post. Entries could be skipped, falsified, or lost. This project replaces that process with fingerprint verification and a digital, searchable record.

## Features

- Visitor registration through a Google Form, opened by scanning the QR code on the device
- Fingerprint enrollment with two-scan confirmation
- Check-in and check-out logged to Google Sheets
- Visitor name and ID shown on an OLED screen
- LED and buzzer feedback
- 10-minute cooldown to prevent duplicate records
- Visit period tracking with automatic expiry
- Reuse of sensor IDs from finished visits
- Fingerprint deletion from the device button or from the spreadsheet
- Scheduled daily restart at 03:00

## How It Works

1. The visitor scans the QR code and submits the registration form.
2. Apps Script assigns a sensor ID and sets the status to `Pendaftaran` (pending).
3. The ESP32 picks up the pending registration and asks for two fingerprint scans.
4. After the fingerprint is stored, the status becomes `Aktif` (active).
5. Each later scan records a check-in or check-out.

## Hardware

| Component                    | Function                                        |
| ---------------------------- | ----------------------------------------------- |
| ESP32 DevKit                 | Main controller and Wi-Fi                       |
| AS608 fingerprint sensor     | Enrollment and matching                         |
| DS3231 RTC                   | Timekeeping for the scheduled restart           |
| OLED 0.96" (SSD1306, I2C)    | User interface                                  |
| Red and green LEDs, buzzer   | Status feedback                                 |
| Push button                  | Delete mode                                     |
| 5 V adapter and power module | Power supply                                    |
| microSD module               | Used in testing only, not by the final firmware |

## Wiring

![Schematic](public/images/attendance-schematic.webp)

| Module pin                     | ESP32 pin             |
| ------------------------------ | --------------------- |
| AS608 TX                       | GPIO 16 (RX2)         |
| AS608 RX                       | GPIO 17 (TX2)         |
| OLED and RTC SDA               | GPIO 21               |
| OLED and RTC SCL               | GPIO 22               |
| Green LED                      | GPIO 25               |
| Red LED                        | GPIO 26               |
| Buzzer                         | GPIO 27               |
| Push button (to GND)           | GPIO 32               |
| microSD CS / SCK / MISO / MOSI | GPIO 5 / 18 / 19 / 23 |

## Google Workspace

**Registration data**

![Registration sheet](public/images/enroll_Google%20Workspace.webp)

**Attendance data**

![Attendance sheet](public/images/attendance_Google%20Workspace.webp)

| Status         | Meaning                               |
| -------------- | ------------------------------------- |
| `Pendaftaran`  | Waiting for fingerprint enrollment    |
| `Aktif`        | Allowed to record attendance          |
| `Batas Waktu`  | Visit period has ended                |
| `Tidak Aktif`  | Waiting to be deleted from the sensor |
| `Selesai`      | Deleted; the ID can be reused         |
| `Sensor Penuh` | No sensor ID available (limit: 127)   |

## Repository Structure

```
├── final/
│   ├── Final_Code.ino          # ESP32 firmware
│   ├── bitmaps.h               # OLED graphics
│   └── Apps_Script_Code.js     # Google Apps Script backend
├── testing/                    # Component and integration tests
├── public/images/              # Images used in this README
└── README.md
```

## Getting Started

### 1. Google Sheets and Apps Script

1. Create a Google Form with these questions: `Nama Lengkap`, `Lembaga Terkait`, `Kepentingan`, `Durasi Kunjungan`, plus any document uploads.
2. Link it to a spreadsheet and name the response sheet `Data Pendaftaran`. Add the columns `Tanggal Selesai`, `Status`, and `ID`.
3. Create a sheet named `Data Absensi` with the columns `ID`, `Nama Lengkap`, `Lembaga Terkait`, `Kepentingan`, `Tanggal`, `Datang`, `Pergi`.
4. Paste `Apps_Script_Code.js` into Apps Script and add the script property `SPREADSHEET_ID`.
5. Add triggers: `onRegistrationSubmit` (on form submit), `markExpiredVisitors` (daily), and `deactivateExpiredVisitors` (daily).
6. Deploy as a Web App that the device can access, and copy its URL.

### 2. Firmware

1. Install the ESP32 board package in Arduino IDE.
2. Install these libraries: Adafruit Fingerprint Sensor, Adafruit GFX, Adafruit SSD1306, RTClib, and ArduinoJson.
3. Keep the sketch and header files in a folder named `Final_Code`, as Arduino IDE requires.
4. Upload to the ESP32.

## Testing Sketches

| File                                | Scope                                       |
| ----------------------------------- | ------------------------------------------- |
| `LED_Testing.ino`                   | LEDs                                        |
| `Buzzer_Testing.ino`                | Buzzer                                      |
| `RTC_Testing.ino`                   | DS3231 RTC                                  |
| `MicroSD_Testing.ino`               | microSD card                                |
| `Fingerprint_Enroll_Testing.ino`    | Fingerprint enrollment                      |
| `Fingerprint_Detection_Testing.ino` | Fingerprint matching                        |
| `Integration_Testing.ino`           | Integration between components and services |

## Results

In functional testing, all 5 sample fingerprints were enrolled and recognized. This confirms the features work but is not an accuracy measurement.
