#include <zephyr/kernel.h>
#include <zephyr/input/input.h>
#include <zephyr/logging/log.h>

#include "radar_ctrl.h"

LOG_MODULE_REGISTER(bluetooth_ctrl, CONFIG_BLUETOOTH_CTRL_LOG_LEVEL);

static bool bluetooth_is_turned_on = false;
static void bluetooth_ctrl_setup_callback(int32_t event, const void* data, size_t data_size);
static void button_callback(struct input_event* evt, void* user_data);

int bluetooth_ctrl_init(void)
{
    return radar_ctrl_notification_subscribe(bluetooth_ctrl_setup_callback);
}

static void bluetooth_ctrl_setup_callback(int32_t event, const void* data, size_t data_size)
{
    if ((enum radar_event)event == RADER_EVENT_BLUETOOTH_SETUP)
    {
        LOG_INF("LD2450 bluetooth set up.");
    }
}

static void button_callback(struct input_event* evt, void* user_data)
{
    int retval;

    if (evt->code == INPUT_KEY_0) 
    {
        if (evt->value == 0) 
        {
            if (bluetooth_is_turned_on)
            {
                retval = radar_ctrl_turn_off_bluetooth();
                if (retval == 0)
                {
                    LOG_INF("Turning off bluetooth...");
                }
                else if (retval == -ENOTSUP)
                {
                    LOG_INF("Bluetooth operations are not supported");
                }
                else
                {
                    LOG_ERR("Failed to turn off bluetooth. Error %d.", retval);
                }
            }
            else
            {
                retval = radar_ctrl_turn_on_bluetooth();
                if (retval == 0)
                {
                    LOG_INF("Turning on bluetooth...");
                }
                else if (retval == -ENOTSUP)
                {
                    LOG_INF("Bluetooth operations are not supported.");
                }
                else
                {
                    LOG_ERR("Failed to turn on bluetooth. Error %d.", retval);
                }
            }

            bluetooth_is_turned_on = !bluetooth_is_turned_on;
        }
    }
}

INPUT_CALLBACK_DEFINE(NULL, button_callback, NULL);
