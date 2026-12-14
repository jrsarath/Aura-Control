# Aura Control — Agent Guide

## Project Overview

Aura Control is an **ESP-IDF + ESP-Matter (C++17)** firmware for a Matter-enabled 8-channel relay controller with external physical input switch support, relay identification pulsing, an RMT-driven ARGB commissioning LED, factory-reset button handling, and an HTTPS OTA manager.

- **CMake project / binary**: `control` (`PROJECT_VER "1.0"`, `PROJECT_VER_NUMBER 1`)
- **Primary / active target**: `esp32c6` (8 MB flash), with target overlays for `esp32c2`, `esp32c3`, `esp32c6`, `esp32h2`, `esp32s2`, `esp32s3` (Kconfig also accounts for `esp32` and `esp32p4`)
- **Pinned toolchain & managed components** (`main/idf_component.yml`, `dependencies.lock`):
  - **ESP-IDF**: `6.1.1`
  - **`espressif/esp_matter`**: `1.6.1` (fetched automatically via IDF Component Manager — no separate `ESP_MATTER_PATH` checkout needed)
  - **`espressif/esp_bsp_devkit`**: `3.0.3` (`^3`, pulls `espressif/button` `4.2.3`, `espressif/led_indicator` `2.0.2`, `espressif/led_strip` `3.1.1`)
  - **`espressif/cmake_utilities`**: `1.4.1` (enabled for `esp32c2`)

---

## Repository Map

| Path | Responsibility |
| :--- | :--- |
| `CMakeLists.txt` | Top-level ESP-IDF project (`control`), sets C++17 (`-std=gnu++17 -Os -DCHIP_HAVE_CONFIG_H`) and `esp32c2` relinker |
| `main/CMakeLists.txt` | Registers `main` component (`SRC_DIRS "."`) |
| `main/idf_component.yml` | IDF Component Manager manifest (`esp_matter`, `esp_bsp_devkit`, `cmake_utilities`) |
| `main/Kconfig.projbuild` | `Switch Configuration` menu: target-aware `SWITCH_GPIO_PIN_MAX`, `SWITCH_{1..8}_{INPUT,OUTPUT}_PIN`, `SWITCH_INPUT_MODE_{TOGGLE,PUSHBUTTON}`, `GPIO_INDICATOR_LED` |
| `main/main.cpp` | `app_main()`, Matter node & endpoint setup, `app_event_cb`, `app_identification_cb`, `app_attribute_update_cb`, optional CHIP shell console |
| `main/driver.cpp`, `main/includes/driver.hpp` | Relay GPIO driver (active-low), `on_off_plug_in_unit` endpoint creation, external physical input switches (`espressif/button` v4, toggle/pushbutton modes), relay identification pulse task, BSP reset button init |
| `main/ota_manager.cpp`, `main/includes/ota_manager.hpp` | Singleton `OTAManager` wrapping `esp_https_ota`, boot rollback verification, periodic check task |
| `main/utils.cpp`, `main/includes/utils.hpp` | `abort_on_failure()`, factory-reset button callbacks, WS2812 RMT ARGB LED helpers & non-blocking commissioning fade task |
| `main/variables.cpp`, `main/includes/variables.hpp` | `plugs[MAX_CONFIGURABLE_PLUGS]` array populated from Kconfig GPIO macros |
| `main/includes/config.hpp` | Compile-time constants (task stacks/priorities, `OTA_UPDATE_URL`, `MAX_CONFIGURABLE_PLUGS=8`, `DEFAULT_POWER=false`, `DEBOUNCE_DELAY_MS`) |
| `partitions.csv` | Active 8 MB flash layout: `esp_secure_cert`, `nvs`, `nvs_keys`, `otadata`, `phy_init`, `ota_0` (`0x240000`), `ota_1` (`0x240000`), `fctry` (`0x6000` at `0x4A0000`) |
| `partitions_c6.csv` | Legacy/smaller C6 layout (`0x1C0000` OTA slots + `ot_storage`) — **too small** for the current ~2.13 MB firmware binary |
| `sdkconfig.defaults` & `sdkconfig.defaults.*` | Base and per-target Kconfig defaults |
| `out/` | Matter manufacturing artifacts (`esp-matter-mfg-tool` output: DAC certs/keys, factory partition `.bin`, QR code, onboarding CSV) |

---

## Build, Flash, and Verification

Source ESP-IDF before running `idf.py`:

```bash
# Use $IDF_PATH if set, or the local ESP-IDF 6.1.1 install
source "${IDF_PATH:-$HOME/.espressif/v6.1.1/esp-idf}/export.sh"

# Build for the active target (esp32c6)
idf.py build

# Switch target (re-evaluates sdkconfig.defaults.<target> and Kconfig ranges)
idf.py set-target esp32c6

# Configure GPIO pins / switch behavior
idf.py menuconfig

# Check binary size against OTA partition size (0x240000 = 2,359,296 bytes)
idf.py size
idf.py size-components

# Flash and monitor over UART (only when requested by the user)
idf.py -p /dev/tty.usbserial-210 flash monitor
```

- **No unit test suite exists yet**: verify all C/C++ or Kconfig changes with `idf.py build` and check that `build/control.bin` fits within `ota_0`/`ota_1` (`0x240000` bytes).
- **Clangd**: `.clangd` strips `-f*` / `-m*` flags and `.vscode/settings.json` points `clangd` to `build/compile_commands.json`. Regenerate `compile_commands.json` via `idf.py build` or `idf.py reconfigure` if headers/paths change.
- **Never edit `managed_components/`** directly; changes there are overwritten by IDF Component Manager.

---

## Architecture & Hardware Conventions

### Matter Data Model & Callbacks
- `app_main()` initializes NVS -> `OTAManager` -> `driver_init()` -> BSP reset button + factory reset callbacks -> Matter `node::create()` -> up to 8 `on_off_plug_in_unit` endpoints -> optional OpenThread platform config -> `esp_matter::start(app_event_cb)` -> optional CHIP shell (`CONFIG_ENABLE_CHIP_SHELL`).
- Each plug endpoint gets a `FixedLabel` server cluster (`cluster::fixed_label::create`) and sets deferred persistence on `OnOff::Attributes::OnOff`.
- `app_attribute_update_cb` acts on `PRE_UPDATE` and forwards to `driver_attribute_update()`.
- `app_identification_cb` triggers `driver_identify_pulse(endpoint_id)` on `START` and `driver_identify_stop()` on `STOP`.

### Relay Polarity (Active-Low)
- **Relay outputs are active-low**:
  - Matter `OnOff == true` -> GPIO `0` (LOW, relay energized)
  - Matter `OnOff == false` -> GPIO `1` (HIGH, relay de-energized)
- `driver_attribute_update()`, `driver_plug_unit_set_defaults()`, and `plug_init()` all invert the boolean (`!val->val.b` / `DEFAULT_POWER ? 0 : 1`). **Do not change this polarity** without explicit hardware confirmation.

### Factory Reset & Commissioning LED
- **Factory reset**: `driver_button_init()` creates the BSP button (`CONFIG_BSP_BUTTON_1_GPIO`, GPIO 9 on ESP32-C6). `app_reset_button_register()` binds `BUTTON_LONG_PRESS_HOLD` (5000 ms via `CONFIG_BUTTON_LONG_PRESS_TIME_MS`) + `BUTTON_PRESS_UP` to `esp_matter::factory_reset()`.
- **Commissioning indicator**: `app_event_cb()` starts/stops a non-blocking RMT WS2812 blue breathing task (`argb_start_commissioning` / `argb_stop_commissioning`) on commissioning window/session events.

### Component API Versions (Important!)
When writing or updating firmware code, match the installed component versions in `dependencies.lock`:
- **`esp_matter` 1.6.x**: Endpoint namespace is `esp_matter::endpoint::on_off_plug_in_unit` (with underscore in `plug_in`), **not** the older `on_off_plugin_unit`.
- **`espressif/button` 4.x** (`iot_button.h`, `button_gpio.h`):
  - Create GPIO buttons with `iot_button_new_gpio_device(const button_config_t *, const button_gpio_config_t *, button_handle_t *)` (the old v3 `iot_button_create()` API is removed).
  - Register callbacks with the **5-argument** signature: `iot_button_register_cb(handle, event, event_args, cb, usr_data)`.
- **`espressif/led_strip` 3.x**: Use `led_strip_new_rmt_device`, `led_strip_set_pixel`, `led_strip_refresh`, `led_strip_clear`, `led_strip_del`.

---

## Known Issues, Gaps, and Gotchas

Be aware of these existing codebase defects and incomplete features when debugging or extending the firmware:

1. **OTA Manager Has Multiple Gaps (`main/ota_manager.cpp`, `main/includes/ota_manager.hpp`)**:
   - `network_ready` defaults to `false` and `setNetworkReady(true)` is **never called** (e.g., in `app_event_cb` on `kInterfaceIpAddressChanged`), so auto-checks always skip.
   - `task_handle` is shared between `startAutoCheckTask()` (`ota_check`) and `beginUpdate()` (`ota_update`), overwriting the periodic task handle if an update starts.
   - `updateTask()` ignores the `url` argument passed to `beginUpdate(const char* url)` and always uses `OTA_UPDATE_URL`.
   - `esp_https_ota()` flashes unconditionally without checking whether the remote version is newer than `current_version` — **do not blindly enable `setNetworkReady(true)` without adding a version check**, or the device will re-flash and reboot every hour (`OTA_CHECK_INTERVAL_MS`).
   - `performUpdate()`, `validateUpdate()`, `markUpdateSuccessful()`, `progress_callback`, and `ota_handle` are declared in `ota_manager.hpp` but unimplemented/unused.
   - Note that Matter's built-in OTA Requestor (`CONFIG_ENABLE_OTA_REQUESTOR=y`) is also enabled in target configs alongside custom `OTAManager`.
2. **Relay Identification Reads Wrong Pin State (`main/driver.cpp`)**:
   - `identification_task_drv()` sets `GPIO_MODE_OUTPUT` and calls `gpio_get_level()`. On ESP32 chips, `gpio_get_level()` always returns `0` on output-only pins (requires `GPIO_MODE_INPUT_OUTPUT` or reading the Matter `OnOff` attribute instead).
3. **GPIO 0 Output Pin Skipped (`main/main.cpp`)**:
   - `app_main()` checks `if (plugs[i].output_gpio_pin > 0)` instead of `>= 0` (or `!= GPIO_NUM_NC`). On `esp32c2`/`esp32c3`, Kconfig defaults `SWITCH_7_OUTPUT_PIN` to `0`, which gets silently skipped.
4. **Hardcoded LED Pin & Default GPIO Conflicts (`main/main.cpp`, `main/Kconfig.projbuild`)**:
   - `main.cpp` calls `argb_start_commissioning(8, 1)` with hardcoded GPIO `8` (ESP32-C6 DevKit onboard RGB LED) instead of `CONFIG_GPIO_INDICATOR_LED`.
   - Kconfig defaults assign GPIO `2` to both `SWITCH_6_INPUT_PIN` and `GPIO_INDICATOR_LED`.
   - Default `SWITCH_{3,4,7,8}_INPUT_PIN` (`6, 7, 10, 11`) overlap SPI flash pins on classic `esp32`; default `SWITCH_{1,2}_OUTPUT_PIN` (`12, 13`) overlap USB-JTAG pins on `esp32c6`.
5. **ARGB Teardown Race (`main/utils.cpp`)**:
   - `argb_stop_commissioning()` calls `led_strip_del(s_commissioning_strip)` **before** force-deleting `s_commissioning_task` on timeout — delete/stop the task first to avoid use-after-free.
6. **NVS Init Recovery Missing (`main/main.cpp`)**:
   - `nvs_flash_init()` returns immediately on error instead of handling `ESP_ERR_NVS_NO_FREE_PAGES` / `ESP_ERR_NVS_NEW_VERSION_FOUND` with `nvs_flash_erase()` + retry.
7. **Config & Hygiene Gotchas**:
   - `sdkconfig.defaults` line 52 has `CHIP_FACTORY_NAMESPACE_PARTITION_LABEL=nvs` (missing `CONFIG_` prefix, so Kconfig ignores it; `partitions.csv` also defines a `fctry` partition).
   - `plug_mutex` in `main/driver.cpp` is created in `driver_init()` but not yet used to guard `plug_unit_list`.

---

## Coding, Security, and Git Guidelines

- **Style**: Follow existing C++17 / ESP-IDF style — file-static `TAG` with `ESP_LOGE/W/I/D`, `esp_err_t` return codes, `#pragma once` headers in `main/includes/`, Doxygen `/** @brief ... */` comments on functions. Avoid adding new `using namespace` directives in header files (`driver.hpp` already has legacy ones; prefer explicit namespaces in new headers).
- **Sensitive Manufacturing Files (`out/`)**: `out/48_1000/` contains Matter DAC private keys (`DAC_key.pem`, `DAC_private_key.bin`), certificates, and factory partition binaries. **Never print private key contents, overwrite `out/`, or commit new production DAC keys/credentials.**
- **Config Files in Git**: Prefer editing `sdkconfig.defaults`, `sdkconfig.defaults.<target>`, or `main/Kconfig.projbuild` over hand-editing generated `sdkconfig` / `sdkconfig.old`. Do not commit machine-local absolute paths in `.vscode/settings.json` or `.vscode/c_cpp_properties.json` (which are listed in `.gitignore` though previously tracked).
