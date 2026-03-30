# 🔌 ESP8266 Multidimmer (12V + 24V)

<p align="center">
  <img src="images/ui-main.png" width="750">
</p>

<p align="center">
  <b>Real-time dual-channel LED dimming via WiFi</b><br>
  ESP8266 • PWM • Web UI • OTA
</p>

---

## 🚀 Overview

This project implements a **WiFi-enabled multidimmer** based on ESP8266, designed to control both **12V and 24V LED loads** using PWM.

The system is controlled through a **real-time web interface**, with focus on:

* Low latency
* Stability under load
* Clean embedded system design

---

## 📸 Hardware

<p align="center">
  <img src="images/hardware.png" width="700">
</p>

<p align="center">
  <i>Prototype: ESP8266 + dual MOSFET driver on perfboard</i>
</p>

---

## 📸 Web Interface

<p align="center">
  <img src="images/ui-main.png" width="650">
</p>

---

## 🧠 System Architecture

<p align="center">
  <img src="images/system-overview.png" width="650">
</p>

```text
Browser → WiFi → ESP8266 → PWM → MOSFET → LED Load
```

---

## ✨ Features

* Dual-channel PWM dimming (12V + 24V)
* Real-time Web UI (no app required)
* Adjustable brightness (0–100%)
* Configurable PWM frequency
* OTA firmware updates (ArduinoOTA)
* MOSFET-based high-current switching
* Stable and efficient operation

---

## 🧱 Hardware Details

### Components

* ESP8266 (NodeMCU)
* IRLB8721 / IRLZ44N (logic-level MOSFETs)
* Gate resistor (~220Ω)
* Pulldown resistor (~10kΩ)
* External power supply (12V / 24V)

---

### 📌 Pin Configuration

| Function | GPIO   | Board |
| -------- | ------ | ----- |
| PWM 12V  | GPIO14 | D5    |
| PWM 24V  | GPIO12 | D6    |

---

## ⚙️ Software Architecture

* **ESPAsyncWebServer** → non-blocking web server
* **WebSocket / HTTP API** → real-time updates
* **ArduinoOTA** → wireless firmware updates
* **PWM engine** → hardware-timed signal output

---

## ⚡ Electrical Design

* Low-side switching using logic-level MOSFETs
* Designed for constant voltage LED loads
* Efficient switching with minimal heat generation

---

## 📊 Performance

| Parameter | Value                |
| --------- | -------------------- |
| PWM Range | 0–1023               |
| Frequency | 500–2000 Hz          |
| Stability | High                 |
| Latency   | Low (WiFi dependent) |

---

## 🎯 Use Cases

* LED strip dimming (12V / 24V)
* Smart lighting systems
* Embedded control prototyping
* Workshop / industrial lighting

---

## 📂 Project Structure

```
/data        → Web UI (HTML / JS / CSS)
/images      → Screenshots & hardware
/docs        → Schematics (optional)
```

---

## 🔮 Future Improvements

* Scene presets
* Multi-device synchronization
* Improved UI responsiveness
* Additional protocol support

---

## 👨‍💻 Author

**Mats Schyllander**
Embedded / Software Engineering

---

## 📜 License

MIT License
