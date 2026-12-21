#include <zephyr/kernel.h>
#include <zephyr/input/input.h>
#include <zephyr/logging/log.h>

#include "radar_ctrl.h"

LOG_MODULE_REGISTER(bluetooth_ctrl, CONFIG_BLUETOOTH_CTRL_LOG_LEVEL);

static bool bluetooth_is_turned_on = false;

/**
 * @brief Handle input events for the Bluetooth toggle button.
 *
 * Toggles radar Bluetooth when the configured key is released and logs the
 * result.
 *
 * @param evt Input event to process.
 * @param user_data Callback context (unused).
 */
static void button_callback(struct input_event* evt, void* user_data);

int bluetooth_ctrl_init(void)
{
    LOG_INF("Bluetooth button control initialized.");
    return 0;
}

static void button_callback(struct input_event* evt, void* user_data)
{
    int retval;

    if (evt->code == INPUT_KEY_0) 
    {
        if (evt->value == 0) 
        {
            const char* operation_type = bluetooth_is_turned_on ? "off" : "on";

            if (bluetooth_is_turned_on)
            {
                retval = radar_ctrl_turn_off_bluetooth();
            }
            else
            {
                retval = radar_ctrl_turn_on_bluetooth();
            }

            if (retval == 0)
            {
                LOG_INF("Bluetooth turned %s.", operation_type);
                bluetooth_is_turned_on = !bluetooth_is_turned_on;
            }
            else if (retval == -ENOTSUP)
            {
                LOG_INF("Bluetooth operations are not supported");
            }
            else
            {
                LOG_ERR("Failed to turn %s bluetooth. Error %d.", operation_type, retval);
            }
        }
    }
}

INPUT_CALLBACK_DEFINE(NULL, button_callback, NULL);
