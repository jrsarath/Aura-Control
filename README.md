<p align="center">
  <img src="assets/aura.svg" alt="Aura IoT" width="380" />
</p>

<h1 align="center">Aura Control</h1>

<p align="center">
  <a href="https://github.com/jrsarath/Aura-Control/releases"><img src="https://img.shields.io/github/v/release/jrsarath/Aura-Control?style=for-the-badge&color=2ea44f&label=Release" alt="Release" /></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-MIT-blue.svg?style=for-the-badge" alt="License: MIT" /></a>
  <a href="https://github.com/espressif/esp-idf"><img src="https://img.shields.io/badge/ESP--IDF-v5.2%2B-red.svg?style=for-the-badge&logo=espressif&logoColor=white" alt="ESP-IDF" /></a>
  <a href="https://github.com/espressif/esp-matter"><img src="https://img.shields.io/badge/ESP--Matter-v1.6%2B-orange.svg?style=for-the-badge&logo=espressif&logoColor=white" alt="ESP-Matter" /></a>
  <a href="https://csa-iot.org/all-solutions/matter/"><img src="https://img.shields.io/badge/Matter-1.2%2B-000000.svg?style=for-the-badge&logo=matter&logoColor=white" alt="Matter" /></a>
  <a href="https://365.altium.com/files/C64237F8-63B1-4CE4-85EA-31C3FFC568F1"><img src="https://img.shields.io/badge/Hardware-Altium%20365-007acc.svg?style=for-the-badge&logo=altium&logoColor=white" alt="Altium 365" /></a>
  <a href="#"><img src="https://img.shields.io/badge/Target-ESP32--C6%20%7C%20ESP32-9cf.svg?style=for-the-badge" alt="Target MCU" /></a>
</p>

---

## Table of Contents

- [Aura Control](#aura-control)
  - [Table of Contents](#table-of-contents)
  - [Overview](#overview)
  - [Key Features](#key-features)
  - [Hardware Architecture \& Components](#hardware-architecture--components)
    - [Hardware Used](#hardware-used)
    - [Supported Targets](#supported-targets)
    - [GPIO Pinout Mapping](#gpio-pinout-mapping)
    - [Hardware \& PCB Design](#hardware--pcb-design)
  - [Relay Control \& Commissioning Interface](#relay-control--commissioning-interface)
  - [Matter Data Model](#matter-data-model)
  - [Getting Started](#getting-started)
    - [Prerequisites](#prerequisites)
    - [1. Clone Repository](#1-clone-repository)
    - [2. Set Target MCU](#2-set-target-mcu)
    - [3. Configure Project](#3-configure-project)
    - [4. Build Firmware](#4-build-firmware)
  - [Custom Setup Codes \& Manufacturing Data](#custom-setup-codes--manufacturing-data)
    - [Why Custom Setup Codes?](#why-custom-setup-codes)
    - [Pre-Configured Setup Credentials](#pre-configured-setup-credentials)
    - [Generating New Custom Setup Codes (`mfg_tool.py`)](#generating-new-custom-setup-codes-mfg_toolpy)
  - [Flashing Guide](#flashing-guide)
    - [1. Find Your Serial Port](#1-find-your-serial-port)
    - [2. Flash Firmware \& Custom Partition](#2-flash-firmware--custom-partition)
    - [3. Erasing Flash (Factory Reset)](#3-erasing-flash-factory-reset)
  - [Matter Commissioning \& Pairing](#matter-commissioning--pairing)
  - [Interactive Console (CHIP Shell)](#interactive-console-chip-shell)
  - [Over-The-Air (OTA) Updates](#over-the-air-ota-updates)
  - [Project Structure](#project-structure)
  - [Related Projects](#related-projects)
  - [Credits \& Acknowledgments](#credits--acknowledgments)
  - [License](#license)

---

## Overview

**Aura Control** is an open-source, production-grade 8-channel Matter smart relay and wall-switch controller built on top of the **Espressif ESP-Matter SDK** and **ESP-IDF**. It integrates seamlessly with major smart home ecosystems—including **Apple Home**, **Google Home**, **Home Assistant**, and **Amazon Alexa**—using the standard Matter protocol over Wi-Fi / Thread.

The firmware provides a flexible, Kconfig-driven architecture that lets you configure up to 8 independent relay channels with active-low output control, deferred state persistence, physical relay identification pulsing, an addressable RGB commissioning indicator, and optional external wall-switch inputs.

```
┌─────────────────┐       ┌─────────────────┐       ┌─────────────────┐
│ 8-Channel Relay │       │ External Switch │       │  WS2812 RGB LED │
│  (Active-Low)   │       │ Inputs (1 - 8)  │       │  & Reset Button │
└────────▲────────┘       └────────┬────────┘       └────────▲────────┘
         │ GPIO Out                │ GPIO In                 │ RMT / GPIO
         └─────────────────────────┼─────────────────────────┘
                 ┌─────────────────▼──────────────────────────────────┐
                 │             ESP32-C6 / ESP32 MCU                   │
                 │   - ESP-Matter Core (8x On/Off Plug-in Units)      │
                 │   - Active-Low Relay Driver & Identification Pulse │
                 │   - Factory Partition DAC & Custom Setup Codes     │
                 │   - Background OTA Manager & Rollback Protection   │
                 └─────────────────────────┬──────────────────────────┘
                                           │
                         Wi-Fi / Thread (Matter Protocol)
                                           │
                 ┌─────────────────────────▼──────────────────────────┐
                 │  Apple Home | Google Home | Home Assistant | Alexa │
                 └────────────────────────────────────────────────────┘
```

---

## Key Features

- **Standard Multi-Channel Matter Support**: Exposes up to 8 independent `on_off_plug_in_unit` endpoints (`OnOff` with deferred NVS persistence, `Identify`, and `FixedLabel` server clusters).
- **Flexible Kconfig Pin Mapping**: Target-aware GPIO ranges (`SWITCH_GPIO_PIN_MAX`) let you assign output relays, external switch inputs, switch behavior (`Toggle` / `Pushbutton`), and the indicator LED without touching C++ code.
- **Physical Channel Identification**: Supports the Matter `Identify` cluster by pulsing the target relay for 2 seconds in a non-blocking FreeRTOS task so you can physically locate each channel during setup.
- **Custom Setup Codes & Factory Data**: Factory partition provisioning (`nvs`/`fctry`) containing custom Vendor ID (VID), Product ID (PID), custom discriminator, passcode, and Device Attestation Certificates (DACs).
- **Smart LED Feedback**: Built-in addressable RGB LED (WS2812 over RMT) dynamically pulses with a smooth blue breathing fade during Matter commissioning windows.
- **Resilient OTA Updates**: Built-in `OTAManager` supporting HTTPS updates with certificate bundle validation, dual-bank A/B partition swapping (`ota_0`/`ota_1`), and automatic boot rollback protection, alongside Matter OTA Requestor support.
- **Mains-Capable Custom PCB**: Integrates an 8-channel relay stage, external input headers, and an onboard Hi-Link AC-DC converter for direct AC wall-box installation.
- **Interactive CHIP Shell**: Real-time UART console for Wi-Fi management, diagnostics, OpenThread CLI (on Thread targets), and factory resets.

---

## Hardware Architecture & Components

### Hardware Used

| Component | Part / Model | Interface | Description |
|:----------|:-------------|:----------|:------------|
| **Microcontroller** | ESP32-C6 / ESP32 DevKit | SoC | 32-bit RISC-V / Xtensa MCU, 8MB SPI Flash, Wi-Fi 6 (2.4GHz), 802.15.4 (Thread), and BLE 5. |
| **Relay Stage** | 8-Channel Active-Low Relays | GPIO Output | 8 independently controlled relay channels (`LOW` = energized / ON, `HIGH` = de-energized / OFF). |
| **External Inputs** | Toggle / Momentary Wall Switches | GPIO Input | Optional physical input terminals for local manual switching (channels 1–8). |
| **Commissioning Indicator** | Addressable RGB LED (WS2812) | Single-wire RMT | Smooth blue breathing indicator active while the Matter commissioning window is open. |
| **Push Button** | Momentary Tactile Switch | GPIO (BSP) | Hardware factory reset button (5-second long press and release). |
| **AC-DC Converter** | Hi-Link AC-DC Module | Mains / DC | Powers the ESP32 DevKit and relay control logic directly from AC mains. |
| **Custom PCB** | Custom 8-Channel Relay Board | Hardware | Integrates the 8-channel relay system, external switch terminals, AC-DC supply, and ESP32 DevKit. |

### Supported Targets

| Target | ESP32 | ESP32-C2 | ESP32-C3 | ESP32-C6 *(Default)* | ESP32-H2 | ESP32-P4 | ESP32-S2 | ESP32-S3 |
|:-------|:-----:|:--------:|:--------:|:--------------------:|:--------:|:--------:|:--------:|:--------:|
| **Status** | Supported | Supported | Supported | Active / Tested | Supported (Thread) | Supported | Supported | Supported |

### GPIO Pinout Mapping

All switch pins are configurable via `idf.py menuconfig` under **Switch Configuration** (bounded automatically per target by `CONFIG_SWITCH_GPIO_PIN_MAX`). The default pinout is:

| Peripheral | Channel / Signal | Default GPIO (ESP32-C6 / Generic) | ESP32-C2 / C3 Default | Config Option |
|:-----------|:-----------------|:----------------------------------|:----------------------|:--------------|
| **Relay Output** | Switch 1 Output | `GPIO 12` | `GPIO 12` | `CONFIG_SWITCH_1_OUTPUT_PIN` |
| **Relay Output** | Switch 2 Output | `GPIO 13` | `GPIO 13` | `CONFIG_SWITCH_2_OUTPUT_PIN` |
| **Relay Output** | Switch 3 Output | `GPIO 18` | `GPIO 18` | `CONFIG_SWITCH_3_OUTPUT_PIN` |
| **Relay Output** | Switch 4 Output | `GPIO 19` | `GPIO 19` | `CONFIG_SWITCH_4_OUTPUT_PIN` |
| **Relay Output** | Switch 5 Output | `GPIO 20` | `GPIO 20` | `CONFIG_SWITCH_5_OUTPUT_PIN` |
| **Relay Output** | Switch 6 Output | `GPIO 21` | `GPIO 21` | `CONFIG_SWITCH_6_OUTPUT_PIN` |
| **Relay Output** | Switch 7 Output | `GPIO 22` | `GPIO 0` | `CONFIG_SWITCH_7_OUTPUT_PIN` |
| **Relay Output** | Switch 8 Output | `GPIO 23` | `GPIO 1` | `CONFIG_SWITCH_8_OUTPUT_PIN` |
| **Switch Input** | Switch 1–4 Input | `GPIO 4, 5, 6, 7` | `GPIO 4, 5, 6, 7` | `CONFIG_SWITCH_{1..4}_INPUT_PIN` |
| **Switch Input** | Switch 5–8 Input | `GPIO 3, 2, 10, 11` | `GPIO 3, 2, 10, 11` | `CONFIG_SWITCH_{5..8}_INPUT_PIN` |
| **RGB Indicator** | WS2812 Data | `GPIO 8` *(DevKit RGB)* / `GPIO 2` *(Kconfig)* | `GPIO 2` | `CONFIG_GPIO_INDICATOR_LED` |
| **Push Button** | Factory Reset | `GPIO 9` (BOOT) | `GPIO 9` | `CONFIG_BSP_BUTTON_1_GPIO` |

> [!NOTE]
> Always verify GPIO assignments against your specific board before flashing—for example, avoid SPI flash pins (`GPIO 6–11`) on classic ESP32 and USB-JTAG pins (`GPIO 12–13`) on ESP32-C6 if USB JTAG debugging is required.

### Hardware & PCB Design

- **Altium 365 Schematic & Layout**: [Aura Control PCB on Altium 365](https://365.altium.com/files/C64237F8-63B1-4CE4-85EA-31C3FFC568F1)

---

## Relay Control & Commissioning Interface

Aura Control manages relay actuation, physical identification, and commissioning feedback asynchronously via FreeRTOS tasks (`driver.cpp`, `utils.cpp`) to avoid blocking Matter networking:

- **Active-Low Relay Polarity**:
  - Matter `OnOff == true` drives the output GPIO `LOW` (`0`), energizing the relay.
  - Matter `OnOff == false` drives the output GPIO `HIGH` (`1`), de-energizing the relay.
  - Default boot state is OFF (`DEFAULT_POWER = false` in `config.hpp`), with Matter deferred persistence enabled on each channel's `OnOff` attribute.
- **Physical Channel Identification**:
  - When a Matter controller triggers `Identify` on a specific endpoint, `driver_identify_pulse()` spawns a non-blocking task (`drv_ident`) that toggles the corresponding relay for 2 seconds and restores it afterward.
- **Commissioning Status LED**:
  - Opening a commissioning window starts `argb_start_commissioning()`, driving a WS2812 LED over RMT in a smooth blue breathing fade (`argb_comm` task) until commissioning finishes, fails, or closes.
- **External Physical Switches**:
  - Input GPIOs and switch input modes (`Toggle` / `Pushbutton`) are configured in `Kconfig.projbuild` (`Switch Behavior`) and handled via `espressif/button` v4 (`iot_button_new_gpio_device`) with internal pull-ups, boot-state glitch filtering, and thread-safe Matter updates scheduled on the CHIP task.

---

## Matter Data Model

Aura Control exposes a unified Matter node with up to **8 `on_off_plug_in_unit` endpoints** (one per configured relay channel):

| Endpoint ID | Device Type | Cluster Name | Cluster ID | Attribute / Function | Description |
|:------------|:------------|:-------------|:-----------|:---------------------|:------------|
| **Endpoints 1–8** | `On/Off Plug-in Unit` (`0x010A`) | `OnOff` | `0x0006` | `OnOff` (`0x0000`) | Relay power state (`true` = ON / GPIO LOW, `false` = OFF / GPIO HIGH) with deferred persistence. |
| **Endpoints 1–8** | `On/Off Plug-in Unit` (`0x010A`) | `Identify` | `0x0003` | `IdentifyTime` (`0x0000`) | Triggers a 2-second physical relay pulse on `START` to locate the channel. |
| **Endpoints 1–8** | `On/Off Plug-in Unit` (`0x010A`) | `FixedLabel` | `0x0040` | `LabelList` (`0x0000`) | Server cluster providing static channel label metadata. |

---

## Getting Started

### Prerequisites

Ensure you have the following software installed:

1. **ESP-IDF (`v6.1.1` tested; `v5.2+` supported)**:
   ```bash
   # Follow Espressif's standard setup guide
   git clone -b v6.1.1 --recursive https://github.com/espressif/esp-idf.git ~/esp/esp-idf
   cd ~/esp/esp-idf && ./install.sh && . ./export.sh
   ```
2. **Managed Components (`esp_matter` & `esp_bsp_devkit`)**:
   - `espressif/esp_matter` (`v1.6.1`) and `espressif/esp_bsp_devkit` (`^3`) are pulled automatically by the **ESP-IDF Component Manager** via `main/idf_component.yml`—no separate `esp-matter` repository checkout is required for building.
   - *(Optional)* Install [esp-matter](https://github.com/espressif/esp-matter) only if you want to generate new manufacturing partitions with `mfg_tool.py`.
3. **Serial Drivers**: Ensure your machine recognizes USB UART devices (Silicon Labs CP210x, CH34x, or Espressif USB Serial/JTAG).

---

### 1. Clone Repository

Clone the project repository:

```bash
git clone https://github.com/jrsarath/Aura-Control.git
cd Aura-Control
```

### 2. Set Target MCU

Set the build target according to your hardware (default is `esp32c6`):

```bash
# For ESP32-C6 (default):
idf.py set-target esp32c6

# For ESP32-C3:
idf.py set-target esp32c3

# For ESP32-S3:
idf.py set-target esp32s3

# For ESP32-H2 (Thread):
idf.py set-target esp32h2
```

### 3. Configure Project

Open the interactive configuration menu to adjust relay output GPIOs, input switch GPIOs, switch mode, or networking:

```bash
idf.py menuconfig
```

Key configuration locations:
- `Switch Configuration` ➔ `Switch Input GPIOs` ➔ Set external switch GPIOs (`SWITCH_1..8_INPUT_PIN`).
- `Switch Configuration` ➔ `Switch Output GPIOs` ➔ Set active-low relay output GPIOs (`SWITCH_1..8_OUTPUT_PIN`).
- `Switch Configuration` ➔ `Switch Behavior` ➔ Select `Toggle` or `Pushbutton` input mode.
- `Switch Configuration` ➔ `Indicator LED` ➔ Set the ARGB Indicator LED GPIO (`GPIO_INDICATOR_LED`).

### 4. Build Firmware

Compile the application and all managed dependencies:

```bash
idf.py build
```

Verify the resulting binary fits inside the `ota_0`/`ota_1` partition size (`0x240000` / 2.25 MB):

```bash
idf.py size
```

---

## Custom Setup Codes & Manufacturing Data

### Why Custom Setup Codes?

Standard Matter test devices use generic development credentials:
- **Default Test Passcode:** `20202021`
- **Default Test Discriminator:** `3840`

When running multiple Matter devices or producing customized hardware, using default codes causes commissioning collisions in smart home ecosystems.

**Aura Control is configured to use custom manufacturing data and custom setup codes** via:
- `CONFIG_ENABLE_ESP32_FACTORY_DATA_PROVIDER=y`
- `CONFIG_ENABLE_ESP32_DEVICE_INSTANCE_INFO_PROVIDER=y`
- `CONFIG_ENABLE_ESP32_DEVICE_INFO_PROVIDER=y`
- Custom 8MB partition table `partitions.csv` with `nvs` (`0x10000`) and a dedicated `fctry` partition (`0x4A0000`).

### Pre-Configured Setup Credentials

The repository includes pre-generated factory credentials located under `out/48_1000/`:

| Parameter | Value | Details |
|:----------|:------|:--------|
| **Vendor Name** | `48 Studios` | Custom vendor |
| **Vendor ID (VID)** | `0x0048` (Decimal `72`) | Registered / Test VID |
| **Product Name** | `Aura Control` | Device name |
| **Product ID (PID)** | `0x1000` (Decimal `4096`) | Model identifier |
| **Hardware Version** | `v2.0` (`2`) | Hardware revision |
| **Serial Number** | `48SCLSSR01` | Pre-generated unit serial |
| **Discriminator** | `1723` | 12-bit custom pairing discriminator |
| **Passcode (PIN)** | `57370626` | 8-digit custom commissioning code |
| **Manual Pairing Code** | `1430-103-5019` | 11-digit manual pairing code |
| **QR Code Payload** | `MT:6F0006F-03.ZGK62810` | Matter commissioning payload |

<p align="center">
  <img src="out/48_1000/bafaa449-d7a1-47f6-a6be-fd6ac5823f94/bafaa449-d7a1-47f6-a6be-fd6ac5823f94-qrcode.png" alt="Matter Pairing QR Code" width="220" /><br />
  <em>Onboarding QR Code (Discriminator: 1723, Passcode: 57370626, Manual Code: 1430-103-5019)</em>
</p>

---

### Generating New Custom Setup Codes (`mfg_tool.py`)

If you want to generate your own unique setup codes, discriminators, and serial numbers, use the **ESP-Matter Manufacturing Tool** (`esp-matter-mfg-tool` / `mfg_tool.py`):

```bash
# Ensure ESP-Matter environment is sourced
. $ESP_MATTER_PATH/export.sh

# Run mfg_tool to create a new partition
python $ESP_MATTER_PATH/tools/mfg_tool/mfg_tool.py \
  --vendor-id 0x0048 \
  --vendor-name "48 Studios" \
  --product-id 0x1000 \
  --product-name "Aura Control" \
  --hw-ver 2 \
  --hw-ver-str "v2.0" \
  --serial-num "48SCLSSR02" \
  --discriminator 1723 \
  --passcode 57370626 \
  --target esp32c6 \
  -out custom_out
```

This command generates:
1. `custom_out/<uuid>-partition.bin`: The binary partition image containing DAC keys, certificates, discriminator, and verifier.
2. `custom_out/<uuid>-qrcode.png`: The printable onboarding QR code.
3. `custom_out/<uuid>-onb_codes.csv`: Manual pairing code and text payload.

---

## Flashing Guide

### 1. Find Your Serial Port

Connect your ESP32 board to your computer via USB:
- **macOS**: `/dev/cu.usbserial-*`, `/dev/tty.usbserial-*`, or `/dev/cu.usbmodem*`
- **Linux**: `/dev/ttyUSB0` or `/dev/ttyACM0`
- **Windows**: `COM3`, `COM4`, etc.

### 2. Flash Firmware & Custom Partition

Flash the main application binary:

```bash
idf.py -p <PORT> -b 921600 flash monitor
```

> [!IMPORTANT]
> Because this project uses custom factory credentials, you must flash the manufacturing partition binary (`partition.bin`) to your board.
>
> In `partitions.csv`, the factory data partition is located at offset `0x10000` (`nvs`, active default) or `0x4A0000` (`fctry`, if `CONFIG_CHIP_FACTORY_NAMESPACE_PARTITION_LABEL="fctry"`).

Flash the pre-built factory partition binary:

```bash
esptool.py -p <PORT> -b 921600 write_flash 0x10000 out/48_1000/bafaa449-d7a1-47f6-a6be-fd6ac5823f94/bafaa449-d7a1-47f6-a6be-fd6ac5823f94-partition.bin
```

Alternatively, you can flash both firmware and the factory partition in a single step:

```bash
idf.py -p <PORT> flash && esptool.py -p <PORT> write_flash 0x10000 out/48_1000/bafaa449-d7a1-47f6-a6be-fd6ac5823f94/bafaa449-d7a1-47f6-a6be-fd6ac5823f94-partition.bin
```

### 3. Erasing Flash (Factory Reset)

To clear all stored Wi-Fi credentials and previous fabric pairings:

```bash
idf.py -p <PORT> erase-flash
```

> [!WARNING]
> Erasing flash deletes the factory partition. Always re-flash the custom partition binary (`write_flash 0x10000 ...`) after performing `erase-flash`.

---

## Matter Commissioning & Pairing

Once flashed and booted:

1. **Commissioning Window**:
   - The onboard RGB LED pulses in a smooth blue breathing animation indicating that the Matter Bluetooth LE commissioning window is active.
2. **Open Your Matter App**:
   - **Apple Home**: Open Home app ➔ Tap `+` ➔ *Add Accessory* ➔ Scan the QR Code above or enter code `1430-103-5019`.
   - **Google Home**: Open Google Home ➔ Tap `+` ➔ *Set up device* ➔ *New device* ➔ *Matter device*.
   - **Home Assistant**: Navigate to *Settings* ➔ *Devices & Services* ➔ *Add Integration* ➔ *Matter* ➔ Scan QR Code.
3. **Commissioning Complete**:
   - The RGB LED turns off.
   - All configured relay channels appear as individual smart plugs/switches in your dashboard, and each channel can be physically identified using the Matter `Identify` action.
4. **Hardware Reset**:
   - Press and hold the physical reset button (`GPIO 9` / BOOT on ESP32-C6) for **5 seconds**, then release to trigger a factory reset and re-open the commissioning window.

---

## Interactive Console (CHIP Shell)

The firmware includes the interactive `chip-shell` console over UART at `115200` baud (enabled via `CONFIG_ENABLE_CHIP_SHELL=y`). Connect with `idf.py monitor` to issue diagnostics and management commands:

```bash
# Print Matter diagnostics
matter device diagnostics

# Trigger a factory reset
matter device factoryreset

# Check Wi-Fi connection status
matter wifi status

# Open commissioning window manually
matter session open
```

---

## Over-The-Air (OTA) Updates

Aura Control includes HTTPS OTA management via `OTAManager` (`main/ota_manager.cpp`) as well as Matter OTA Requestor support (`CONFIG_ENABLE_OTA_REQUESTOR=y`):

- **Update Polling**: Periodic background check interval configured at 1 hour (`OTA_CHECK_INTERVAL_MS = 3600000`).
- **Endpoint**: Configured in `main/includes/config.hpp` (`https://ota.48studios.dev/aura/control/2`) using the ESP-IDF certificate bundle (`esp_crt_bundle_attach`).
- **Dual OTA Partitions**: Uses `ota_0` (`0x20000`) and `ota_1` (`0x260000`), allocating `2.25MB` (`0x240000`) per slot in `partitions.csv` (8MB flash).
- **Rollback Protection**: Inspects `ESP_OTA_IMG_PENDING_VERIFY` on first boot after an OTA update and cancels rollback once verified, or reverts to the previous working slot on failure.

---

## Project Structure

```
Aura-Control/
├── assets/                       # Project banner and pairing label graphics
│   ├── aura.svg                  # Project banner
│   └── pairing-code.png          # Matter onboarding label graphic
├── main/                         # Core firmware source code
│   ├── includes/                 # Header files (config, driver, OTA, utils, variables)
│   │   ├── config.hpp            # Task stack sizes, OTA URL/intervals, plug defaults
│   │   ├── driver.hpp            # Relay, identification pulse, and button driver headers
│   │   ├── ota_manager.hpp       # Singleton HTTPS OTA manager header
│   │   ├── utils.hpp             # Factory reset and WS2812 ARGB LED utility headers
│   │   └── variables.hpp         # Kconfig-backed plug GPIO array declaration
│   ├── CMakeLists.txt            # Main component build script
│   ├── Kconfig.projbuild         # Switch GPIO, behavior, and LED Kconfig definitions
│   ├── driver.cpp                # Active-low relay driver, endpoints, identify pulse, BSP button
│   ├── idf_component.yml         # IDF component manager dependencies (esp_matter, esp_bsp_devkit)
│   ├── main.cpp                  # Application entry point, Matter node init & callbacks
│   ├── ota_manager.cpp           # Secure HTTPS OTA update task & rollback verification
│   ├── utils.cpp                 # Factory reset button logic & RMT WS2812 commissioning fade
│   └── variables.cpp             # Kconfig-to-GPIO channel mapping table
├── out/                          # Generated manufacturing data and credentials
│   └── 48_1000/                  # VID 0x0048, PID 0x1000 manufacturing files
│       ├── bafaa449-.../         # Factory partition binary, QR code & onboarding codes
│       └── summary-*.csv         # Provisioning credentials log
├── CMakeLists.txt                # Top-level CMake project file (C++17, project "control")
├── dependencies.lock             # Locked IDF Component Manager dependency versions
├── partitions.csv                # Custom 8MB partition table layout (dual 2.25MB OTA + fctry)
├── partitions_c6.csv             # Legacy smaller ESP32-C6 partition layout
├── sdkconfig.defaults            # Base project default configuration options
├── sdkconfig.defaults.*          # Per-target configuration overlays (c2, c3, c6, h2, s2, s3)
├── AGENTS.md                     # Repository architecture & coding guide for AI agents
└── README.md                     # Documentation
```

---

## Related Projects

- [Aura Climate](https://github.com/jrsarath/Aura-Climate) — Matter-enabled indoor climate and air quality monitor with a 3.7" E-Paper display.
- [Aura Console](https://github.com/jrsarath/Aura-Console) — Centralized device lifecycle, factory provisioning, Matter identity, and OTA fleet management platform for Aura IoT devices.

---

## Credits & Acknowledgments

- [ESP-IDF](https://github.com/espressif/esp-idf) — Official ESP32 development framework by Espressif.
- [ESP-Matter](https://github.com/espressif/esp-matter) — Espressif's implementation of the CSA Matter specification.
- [ESP-BSP (`esp_bsp_devkit`)](https://components.espressif.com/components/espressif/esp_bsp_devkit) — Espressif Board Support Package for DevKits.
- [ESP-IoT-Solution (`button`, `led_strip`)](https://github.com/espressif/esp-iot-solution) — GPIO button and RMT addressable LED strip drivers.

---

## License

This project is licensed under the [MIT License](LICENSE) © 2025 [Sarath "Delta" Singh](https://github.com/jrsarath).

---

Made in Kolkata with ❤️
