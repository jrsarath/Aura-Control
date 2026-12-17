#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <esp_log.h>
#include "bsp/esp-bsp.h"
#include <esp_matter.h>
#include <inttypes.h>
#include <driver/gpio.h>
#include <esp_rom_sys.h>
#include <iot_button.h>
#include <button_gpio.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <platform/PlatformManager.h>

#include "includes/variables.hpp"
#include "includes/driver.hpp"

using namespace esp_matter;
using namespace esp_matter::attribute;
using namespace esp_matter::endpoint;
using namespace chip::app::Clusters;

static const char *TAG = "driver";
static uint16_t configured_plugs = 0;
static plug_unit_endpoint plug_unit_list[MAX_CONFIGURABLE_PLUGS];
static SemaphoreHandle_t plug_mutex = NULL;
// Identification pulse state (driver-side)
static TaskHandle_t s_ident_task_drv = NULL;
static volatile bool s_ident_running_drv = false;
static uint16_t s_ident_count_drv = 0;
static gpio_num_t s_ident_gpio_drv = GPIO_NUM_NC;

/**
 * @brief Get the gpio by endpoint object
 * 
 * @param endpoint_id 
 * @return gpio_num_t 
 */
static gpio_num_t get_gpio_by_endpoint(uint16_t endpoint_id) {
    gpio_num_t gpio_pin = GPIO_NUM_NC;
    for (int i = 0; i < configured_plugs; i++) {
        if (plug_unit_list[i].endpoint_id == endpoint_id) {
            gpio_pin = plug_unit_list[i].output_gpio_pin;
        }
    }
    return gpio_pin;
}

/**
 * @brief Update the GPIO value
 * 
 * @param pin gpio pin number
 * @param value new value to set
 * @return esp_err_t 
 */
static esp_err_t driver_update_gpio_value(gpio_num_t pin, bool value) {
    esp_err_t err = ESP_OK;

    ESP_LOGI(TAG, "Setting GPIO pin : %d to %d", pin, value);
    err = gpio_set_level(pin, value);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to set GPIO level");
        return ESP_FAIL;
    } else {
        ESP_LOGI(TAG, "GPIO pin : %d set to %d", pin, value);
    }
    return err;
}

/**
 * @brief Identification task for driver
 * 
 * @param arg 
 */
static void identification_task_drv(void *arg) {
    (void)arg;
    ESP_LOGI(TAG, "Driver identification task started (blinks=%u)", s_ident_count_drv);

    const uint32_t on_ms = 2000;

    int orig_level = -1;
    if (s_ident_gpio_drv != GPIO_NUM_NC) {
        // ensure gpio is output so we can set level
        gpio_set_direction(s_ident_gpio_drv, GPIO_MODE_OUTPUT);
        orig_level = gpio_get_level(s_ident_gpio_drv);
    }

    // Single simple toggle: set opposite, wait 2s, restore original
    if (s_ident_gpio_drv != GPIO_NUM_NC && orig_level >= 0) {
        ESP_LOGI(TAG, "Driver identification task, Setting GPIO %d to %d", s_ident_gpio_drv, !orig_level);
        gpio_set_level(s_ident_gpio_drv, !orig_level);
        vTaskDelay(pdMS_TO_TICKS(on_ms));
        ESP_LOGI(TAG, "Driver identification task, Returning GPIO %d to %d", s_ident_gpio_drv, orig_level);
        gpio_set_level(s_ident_gpio_drv, orig_level);
    }

    ESP_LOGI(TAG, "Driver identification task stopping");
    s_ident_running_drv = false;
    TaskHandle_t t = s_ident_task_drv;
    s_ident_task_drv = NULL;
    if (t) vTaskDelete(NULL);
}

/**
 * @brief Input button callback
 * 
 * @param arg 
 * @param data 
 */
static void driver_button_toggle_cb(void *arg, void *data) {
    ESP_LOGI(TAG, "Toggle button pressed");
}

/**
 * @brief CHIP-thread work callback to toggle an endpoint's OnOff attribute safely
 * 
 * @param arg Endpoint ID cast to intptr_t
 */
static void toggle_endpoint_onoff_work_cb(intptr_t arg) {
    uint16_t endpoint_id = static_cast<uint16_t>(arg);

    node_t *node = node::get();
    if (!node) {
        ESP_LOGE(TAG, "Matter node is NULL");
        return;
    }

    endpoint_t *endpoint = endpoint::get(node, endpoint_id);
    if (!endpoint) {
        ESP_LOGE(TAG, "Endpoint %u not found", endpoint_id);
        return;
    }

    cluster_t *cluster = cluster::get(endpoint, OnOff::Id);
    if (!cluster) {
        ESP_LOGE(TAG, "OnOff cluster not found on endpoint %u", endpoint_id);
        return;
    }

    attribute_t *attribute = attribute::get(cluster, OnOff::Attributes::OnOff::Id);
    if (!attribute) {
        ESP_LOGE(TAG, "OnOff attribute not found on endpoint %u", endpoint_id);
        return;
    }

    esp_matter_attr_val_t val = esp_matter_invalid(NULL);
    if (attribute::get_val(attribute, &val) != ESP_OK || val.type != ESP_MATTER_VAL_TYPE_BOOLEAN) {
        ESP_LOGE(TAG, "Failed to read OnOff attribute on endpoint %u", endpoint_id);
        return;
    }

    val.val.b = !val.val.b;
    esp_err_t err = attribute::update(endpoint_id, OnOff::Id, OnOff::Attributes::OnOff::Id, &val);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to update OnOff attribute on endpoint %u (err=%d)", endpoint_id, err);
    }
}

/**
 * @brief Input switch callback (runs in esp_timer context; defers Matter update to CHIP task)
 * 
 * @param arg  button_handle_t that fired the event
 * @param data Pointer to plug_unit_endpoint in plug_unit_list
 */
static void driver_input_button_toggle_cb(void *arg, void *data) {
    if (!arg || !data) {
        return;
    }

    plug_unit_endpoint *unit = static_cast<plug_unit_endpoint *>(data);
    button_event_t event = iot_button_get_event(static_cast<button_handle_t>(arg));
    int8_t new_level = (event == BUTTON_PRESS_DOWN) ? 0 : 1;

    // Ignore initial boot-time state sync when a switch starts closed (LOW)
    if (unit->last_input_level == new_level) {
        return;
    }
    unit->last_input_level = new_level;

#if defined(CONFIG_SWITCH_INPUT_MODE_PUSHBUTTON)
    if (event != BUTTON_PRESS_DOWN) {
        return;
    }
#endif

    ESP_LOGI(TAG, "Input switch GPIO %d event %s -> toggling endpoint %u",
             unit->input_gpio_pin, iot_button_get_event_str(event), unit->endpoint_id);

    if (!esp_matter::is_started()) {
        ESP_LOGW(TAG, "Matter stack not started yet, ignoring input on endpoint %u", unit->endpoint_id);
        return;
    }

    CHIP_ERROR err = chip::DeviceLayer::PlatformMgr().ScheduleWork(
        toggle_endpoint_onoff_work_cb, static_cast<intptr_t>(unit->endpoint_id));
    if (err != CHIP_NO_ERROR) {
        ESP_LOGE(TAG, "Failed to schedule OnOff toggle for endpoint %u", unit->endpoint_id);
    }
}

/**
 * @brief Start the driver identification pulse
 * 
 * @param endpoint_id 
 */
void driver_identify_pulse(uint16_t endpoint_id) {
    // cancel previous
    if (s_ident_running_drv) {
        driver_identify_stop();
    }

    // For switches, a single on/off (or off/on) pulse is sufficient
    uint32_t blinks = 1;

    gpio_num_t gpio = get_gpio_by_endpoint(endpoint_id);
    if (gpio == GPIO_NUM_NC) {
        ESP_LOGE(TAG, "No GPIO mapping for endpoint %d", endpoint_id);
        return;
    }

    s_ident_gpio_drv = gpio;
    s_ident_count_drv = blinks;
    s_ident_running_drv = true;

    BaseType_t created = xTaskCreate(identification_task_drv, "drv_ident", 3072, NULL, tskIDLE_PRIORITY + 1, &s_ident_task_drv);
    if (created != pdPASS) {
        ESP_LOGE(TAG, "Failed to create driver identification task");
        s_ident_running_drv = false;
        s_ident_task_drv = NULL;
    }
}

/**
 * @brief Stop the driver identification pulse
 * 
 */
void driver_identify_stop(void) {
    if (!s_ident_running_drv && s_ident_task_drv == NULL) return;
    s_ident_running_drv = false;
    // Wait long enough for the single toggle to finish (on_ms ~= 2000ms)
    const TickType_t wait_ticks = pdMS_TO_TICKS(3000);
    const TickType_t poll_ticks = pdMS_TO_TICKS(50);
    TickType_t waited = 0;
    while (s_ident_task_drv != NULL && waited < wait_ticks) {
        vTaskDelay(poll_ticks);
        waited += poll_ticks;
    }
    if (s_ident_task_drv != NULL) {
        vTaskDelete(s_ident_task_drv);
        s_ident_task_drv = NULL;
    }
    s_ident_running_drv = false;
    s_ident_gpio_drv = GPIO_NUM_NC;
}

/**
 * @brief Update the attribute value
 * 
 * @param driver_handle driver_handle
 * @param endpoint_id endpoint_id
 * @param cluster_id cluster_id
 * @param attribute_id attribute_id
 * @param val val
 * @return esp_err_t
 */
esp_err_t driver_attribute_update(driver_handle driver_handle, uint16_t endpoint_id, uint32_t cluster_id, uint32_t attribute_id, esp_matter_attr_val_t *val) {
    esp_err_t err = ESP_OK;
    ESP_LOGI(TAG, "Driver attribute update called for endpoint_id: %d, cluster_id: %" PRIu32 ", attribute_id: %" PRIu32 ", value: %d", endpoint_id, cluster_id, attribute_id, val->val.b);

    if (cluster_id == OnOff::Id) {
        if (attribute_id == OnOff::Attributes::OnOff::Id) {
            gpio_num_t gpio_pin = get_gpio_by_endpoint(endpoint_id);
            if (gpio_pin != GPIO_NUM_NC) {
                err = driver_update_gpio_value(gpio_pin, !val->val.b);
            } else {
                ESP_LOGE(TAG, "GPIO pin mapping for endpoint_id: %d not found", endpoint_id);
                return ESP_FAIL;
            }
        }
    }
    return err;
}

/**
 * @brief Set the default state of the plug unit
 * 
 * @param endpoint_id 
 * @param gpio_pin 
 * @return esp_err_t 
 */
esp_err_t driver_plug_unit_set_defaults(uint16_t endpoint_id, gpio_num_t gpio_pin) {
    esp_err_t err = ESP_OK;
    
    if (gpio_pin != GPIO_NUM_NC){
        node_t *node = node::get();
        endpoint_t *endpoint = endpoint::get(node, endpoint_id);
        cluster_t *cluster = cluster::get(endpoint, OnOff::Id);
        attribute_t *attribute = attribute::get(cluster, OnOff::Attributes::OnOff::Id);

        attribute::set_deferred_persistence(attribute);

        esp_matter_attr_val_t val = esp_matter_invalid(NULL);
        attribute::get_val(attribute, &val);

        ESP_LOGI(TAG, "Setting default state for endpoint_id: %d, gpio_pin: %d, state: %d", endpoint_id, gpio_pin, !val.val.b);
        err |= driver_update_gpio_value(gpio_pin, !val.val.b);
    } 

    return err;
}

/**
 * @brief Initialize the driver
 * 
 * @return esp_err_t 
 */
esp_err_t driver_init(void) {
    if (plug_mutex == NULL) {
        plug_mutex = xSemaphoreCreateMutex();
        if (plug_mutex == NULL) {
            ESP_LOGE(TAG, "Failed to create mutex");
            return ESP_ERR_NO_MEM;
        }
    }
    configured_plugs = 0;
    for (int i = 0; i < MAX_CONFIGURABLE_PLUGS; i++) {
        plug_unit_list[i].endpoint_id = 0;
        plug_unit_list[i].output_gpio_pin = GPIO_NUM_NC;
        plug_unit_list[i].input_gpio_pin = GPIO_NUM_NC;
        plug_unit_list[i].input_button_handle = nullptr;
        plug_unit_list[i].last_input_level = -1;
    }
    return ESP_OK;
}

/**
 * @brief Create a plug unit and associate it with a Matter node.
 * 
 * @param plug Pointer to the plug structure containing GPIO pin information.
 * @param node Pointer to the Matter node.
 */
esp_err_t create_plug(plug* plug, node_t* node) {
    esp_err_t err = ESP_OK;

    if (!node) {
        ESP_LOGE(TAG, "Matter node cannot be NULL");
        return ESP_ERR_INVALID_ARG;
    }
    if (!plug) {
        ESP_LOGE(TAG, "Plug cannot be NULL");
        return ESP_ERR_INVALID_ARG;
    }

    // Check for maximum plugs that can be configured before creating endpoint.
    if (configured_plugs >= MAX_CONFIGURABLE_PLUGS) {
        ESP_LOGE(TAG, "Maximum plugs configuration limit exceeded!!!");
        return ESP_FAIL;
    }

    // Check for plug if already configured.
    for (int i = 0; i < configured_plugs; i++) {
        if (plug_unit_list[i].output_gpio_pin == plug->output_gpio_pin) {
            ESP_LOGE(TAG, "Plug already configured for gpio pin : %d", plug->output_gpio_pin);
            return ESP_ERR_INVALID_STATE;
        }
    }

    plug_unit_endpoint *unit = &plug_unit_list[configured_plugs];

    mounted_on_off_control::config_t config;
    config.on_off.on_off = DEFAULT_POWER;
    endpoint_t *endpoint = mounted_on_off_control::create(node, &config, ENDPOINT_FLAG_NONE, unit);
    if (!endpoint) {
        ESP_LOGE(TAG, "Matter endpoint creation failed");
        return ESP_FAIL;
    }

    // Add On/Off Plug-in Unit (0x010A) as a Matter 1.4 spec-recommended subset
    // device type so pre-1.4 controllers fall back cleanly instead of showing unsupported.
    esp_err_t subset_err = endpoint::add_device_type(
        endpoint,
        on_off_plug_in_unit::get_device_type_id(),
        on_off_plug_in_unit::get_device_type_version());
    if (subset_err != ESP_OK) {
        ESP_LOGW(TAG, "Failed to add on_off_plug_in_unit subset device type (err=%d)", subset_err);
    }

    // GPIO pin Initialization
    err = plug_init(plug);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to initialize plug");
    }

    uint16_t plug_endpoint_id = endpoint::get_id(endpoint);
    unit->output_gpio_pin = plug->output_gpio_pin;
    unit->input_gpio_pin = GPIO_NUM_NC;
    unit->input_button_handle = nullptr;
    unit->last_input_level = -1;
    unit->endpoint_id = plug_endpoint_id;
    driver_plug_unit_set_defaults(plug_endpoint_id, plug->output_gpio_pin);
    configured_plugs++;

    ESP_LOGI(TAG, "Plug created with endpoint_id %d", plug_endpoint_id);

    cluster::fixed_label::config_t fl_config;
    cluster::fixed_label::create(endpoint, &fl_config, CLUSTER_FLAG_SERVER);

    if (plug->input_gpio_pin != GPIO_NUM_NC) {
        if (input_switch_init(plug->input_gpio_pin, plug_endpoint_id) == nullptr) {
            ESP_LOGW(TAG, "Failed to initialize input switch on GPIO %d for endpoint %u",
                     plug->input_gpio_pin, plug_endpoint_id);
        }
    }

    return err;
}

/**
 * @brief Initialize a plug on the specified GPIO pin.
 * 
 * @param plug Pointer to the plug structure containing GPIO pin information.
 * @return A driver handle for the initialized plug, or nullptr on failure.
 */
esp_err_t plug_init(plug* plug) {
    esp_err_t err = ESP_OK;

    gpio_reset_pin(plug->output_gpio_pin);

    err = gpio_set_direction(plug->output_gpio_pin, GPIO_MODE_OUTPUT);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Unable to set GPIO OUTPUT mode");
        return ESP_FAIL;
    }

    err = driver_update_gpio_value(plug->output_gpio_pin, DEFAULT_POWER ? 0 : 1);
    if (err != ESP_OK) {
        ESP_LOGI(TAG, "Unable to set GPIO level");
    }
    return err;
}

/**
 * @brief Initialize an external physical input switch for a plug endpoint.
 *
 * Uses espressif/button v4 (`iot_button_new_gpio_device`) with internal pull-up
 * (active-low). Supports both `CONFIG_SWITCH_INPUT_MODE_PUSHBUTTON` (toggle on
 * press down) and `CONFIG_SWITCH_INPUT_MODE_TOGGLE` (toggle on both edges).
 *
 * @param gpio_pin    GPIO pin connected to the external switch
 * @param endpoint_id Matter endpoint ID associated with this switch
 * @return driver_handle Button handle on success, or nullptr on failure
 */
driver_handle input_switch_init(int gpio_pin, uint16_t endpoint_id) {
    if (gpio_pin == GPIO_NUM_NC || !GPIO_IS_VALID_GPIO(gpio_pin)) {
        ESP_LOGE(TAG, "Invalid input switch GPIO pin number: %d", gpio_pin);
        return nullptr;
    }

#ifdef CONFIG_BSP_BUTTON_1_GPIO
    if (gpio_pin == CONFIG_BSP_BUTTON_1_GPIO) {
        ESP_LOGE(TAG, "Input switch GPIO %d conflicts with BSP reset button", gpio_pin);
        return nullptr;
    }
#endif

    plug_unit_endpoint *unit = nullptr;
    for (int i = 0; i < configured_plugs; i++) {
        if (plug_unit_list[i].output_gpio_pin == (gpio_num_t)gpio_pin) {
            ESP_LOGE(TAG, "Input switch GPIO %d conflicts with output relay GPIO on endpoint %u",
                     gpio_pin, plug_unit_list[i].endpoint_id);
            return nullptr;
        }
        if (plug_unit_list[i].input_gpio_pin == (gpio_num_t)gpio_pin) {
            ESP_LOGE(TAG, "Input switch GPIO %d already assigned to endpoint %u",
                     gpio_pin, plug_unit_list[i].endpoint_id);
            return nullptr;
        }
        if (plug_unit_list[i].endpoint_id == endpoint_id) {
            unit = &plug_unit_list[i];
        }
    }

    if (!unit) {
        ESP_LOGE(TAG, "No configured plug found for endpoint %u", endpoint_id);
        return nullptr;
    }

    const button_config_t btn_cfg = {
        .long_press_time = 0,
        .short_press_time = 0,
    };

    button_gpio_config_t gpio_cfg = {};
    gpio_cfg.gpio_num = gpio_pin;
    gpio_cfg.active_level = 0;       // Active-low switch to GND
    gpio_cfg.enable_power_save = false;
    gpio_cfg.disable_pull = false;   // Enable internal pull-up

    button_handle_t handle = nullptr;
    esp_err_t err = iot_button_new_gpio_device(&btn_cfg, &gpio_cfg, &handle);
    if (err != ESP_OK || handle == nullptr) {
        ESP_LOGE(TAG, "Failed to create GPIO button for pin %d (err=%d)", gpio_pin, err);
        return nullptr;
    }

    // Allow internal pull-up to settle and record boot-time state to prevent spurious toggle
    esp_rom_delay_us(10);
    unit->input_gpio_pin = static_cast<gpio_num_t>(gpio_pin);
    unit->last_input_level = static_cast<int8_t>(gpio_get_level(static_cast<gpio_num_t>(gpio_pin)));

    err = iot_button_register_cb(handle, BUTTON_PRESS_DOWN, nullptr, driver_input_button_toggle_cb, unit);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to register BUTTON_PRESS_DOWN callback on GPIO %d (err=%d)", gpio_pin, err);
        unit->input_gpio_pin = GPIO_NUM_NC;
        unit->last_input_level = -1;
        iot_button_delete(handle);
        return nullptr;
    }

    err = iot_button_register_cb(handle, BUTTON_PRESS_UP, nullptr, driver_input_button_toggle_cb, unit);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to register BUTTON_PRESS_UP callback on GPIO %d (err=%d)", gpio_pin, err);
        unit->input_gpio_pin = GPIO_NUM_NC;
        unit->last_input_level = -1;
        iot_button_delete(handle);
        return nullptr;
    }

    unit->input_button_handle = static_cast<driver_handle>(handle);
    ESP_LOGI(TAG, "Input switch initialized on GPIO %d for endpoint %u (initial level=%d)",
             gpio_pin, endpoint_id, unit->last_input_level);

    return unit->input_button_handle;
}

/**
 * @brief Initialize the driver button.
 * 
 * @return A driver handle for the initialized button.
 */
driver_handle driver_button_init() {
    button_handle_t btns[BSP_BUTTON_NUM];
    ESP_ERROR_CHECK(bsp_iot_button_create(btns, NULL, BSP_BUTTON_NUM));
    ESP_ERROR_CHECK(iot_button_register_cb(btns[0], BUTTON_PRESS_DOWN, NULL, driver_button_toggle_cb, NULL));
    
    return (driver_handle)btns[0];
}