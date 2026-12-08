# Flood Warning System: Water Level Monitoring and Web-Based Analysis
![Cover Image](resources/images/overview.jpg)

*Project Developer: Vu Thanh*

## Introduction
Climate change has made many regions vulnerable to adverse weather conditions such as extreme rainfall and floods. While populations continue to increase, existing infrastructures are often not enough to support communities during severe environmental events. These impacts may intensify exponentially over time, making it critical and urgent to respond and mitigate the environmental implications.

This project aims to serve as a catalyst for addressing the underlying vulnerabilities in disaster risk reduction management through an early flood warning system, acting as a proactive and preventive approach.

## Objective
The main objective of this study is to develop a flood monitoring and early warning system through continuous water level monitoring and web-based analysis. The system monitors environmental conditions in real-time and provides output through a web dashboard and an alert warning mechanism. Specifically, this project focuses on:
* Designing a suitable hardware prototype using an ESP32 microcontroller and IoT sensors for the warning system.
* Gathering essential sensor data to analyze and understand the local water-level situation.
* Developing an operational warning system utilizing local hardware alerts and a web dashboard for disaster preparedness.

## System Architecture
![System Architecture](resources/images/block_diagram_single_danger.png)
*Figure 1: System Architecture of the Flood Warning System*

The architecture of the Flood Warning System involves three functional layers:
1. **Input Data Block:** This monitoring layer includes an HC-SR04 ultrasonic sensor for water level detection, an AHT2x sensor for environmental data, and a DS3231 RTC module for real-time clock synchronization.
2. **Data Processing Block:** This core layer utilizes an ESP-WROOM-32 microcontroller to process the incoming sensor data and handle network communications.
3. **Output Data Block:** The processed information is transmitted to a Web Dashboard for data visualization, while a local Alert Warning subsystem (utilizing a buzzer and LED) is activated when critical thresholds are reached.

## Schematic Circuit Diagram
![Schematic Diagram](resources/images/schematic.jpg)
*Figure 2: Schematic Circuit Diagram of the Device*

The hardware implementation is built around the ESP32-DEVKITC-32D board, which interfaces directly with the peripheral modules. The microcontroller processes the sensor data to determine if a flood warning should be issued. The electrical schematic ensures stable power routing and accurate signal processing across the I2C bus (for the AHT21 and DS3231 modules) and GPIO pins (for the HC-SR04 and Buzzer).

## Single danger threshold

The current firmware and dashboard use one configurable danger threshold (default: 12 cm): below it is Safe, at or above it is Danger. The intermediate warning threshold is no longer used. On both rising and falling crossings, firmware queues a new reading immediately; periodic updates remain 10 seconds when safe and 5 seconds when dangerous.

The Firebase path `nguong_canh_bao/<node>/nguy_hiem` is retained for compatibility. Saving settings removes the obsolete `canh_bao` value for the selected node. Stored danger settings take precedence over the default. Before flashing a tank model, measure the actual sensor-to-zero height and set `SENSOR_HEIGHT_CM`; its existing 200 cm installation value must not be used unchanged for a 17–20 cm tank.

The UI shows a water-level meter, a red danger line on the chart, two status colours, input validation and mobile navigation. Missing or stale readings are shown separately from Safe. History and CSV status labels are calculated using the current single threshold; historical raw records are retained.

The separate [Sites preview](https://flood-monitor-single-danger-preview.nettedteal32.chatgpt.site) uses labelled synthetic data held in browser memory. Its slider, threshold setting and buzzer toggle never write to the real Firebase database. Production files in `software/` use Firebase unless `window.FLOOD_PREVIEW` is explicitly enabled before startup.

The updated [15-page STEM report](docs/stem/Bao_cao_STEM_mot_nguong_nguy_hiem.pdf) and [editable Word version](docs/stem/Bao_cao_STEM_mot_nguong_nguy_hiem.docx) include the solar-panel → XL6009 → CC/CV charger → battery/BMS → LM2596 power diagram. Table 6 contains explicitly labelled simulated values to demonstrate error calculations, not experimental results.

Validation: `node test/water-level.test.cjs`; firmware built successfully with ESP-IDF 5.5.4 for ESP32. Browser checks cover the exact threshold, recovery below it, decimal settings, invalid settings, map/chart updates and a 390 px mobile viewport. Hardware operation has not been re-tested or flashed. The current app partition has approximately 4 KB remaining, so future firmware growth may need a partition-layout review.
