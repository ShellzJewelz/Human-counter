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
    if (evt->code == INPUT_KEY_0) 
    {
        if (evt->value == 0) 
        {
            if (bluetooth_is_turned_on)
            {
                LOG_INF("Turning off bluetooth...");
                radar_ctrl_turn_off_bluetooth();
            }
            else
            {
                LOG_INF("Turning on bluetooth...");
                radar_ctrl_turn_on_bluetooth();
            }

            bluetooth_is_turned_on = !bluetooth_is_turned_on;
        }
    }
}

INPUT_CALLBACK_DEFINE(NULL, button_callback, NULL);
