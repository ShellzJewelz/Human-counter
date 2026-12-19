#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/logging/log.h>
#include <zephyr/drivers/gpio.h>

#include <ld2450.h>

#include "radar_ctrl.h"
#include "target_pool.h"
#include "notification_mgmt.h"

#define RADER_CTRL_POWER_DELAY_MS   (500)

struct notification_mgmt notif_mgmt;
atomic_t bluetooth_is_supported = ATOMIC_INIT(false);
static const struct device* ld2450_dev = DEVICE_DT_GET(DT_NODELABEL(ld2450));
static const struct gpio_dt_spec ld2450_power_gpio = GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), radar_power_gpios);

static void radar_ctrl_ld2450_callback(const struct device* dev, struct ld2450_event* evt);
static int16_t radar_ctrl_parse_coordinate(uint16_t raw_value);
static int radar_ctrl_set_bluetooth(bool is_set);

LOG_MODULE_REGISTER(radar_ctrl, CONFIG_RADAR_CTRL_LOG_LEVEL);

int radar_ctrl_init(void)
{
    int retval;

    retval = notification_mgmt_init(&notif_mgmt);
    if (retval)
    {
        return retval;
    }
    
    retval = gpio_pin_configure_dt(&ld2450_power_gpio, GPIO_OUTPUT);
    if (retval)
    {
        return retval;
    }

    retval = radar_ctrl_power_on();
    if (retval)
    {
        return retval;
    }

    if (device_is_ready(ld2450_dev))
    {
        ld2450_event_callback_set(ld2450_dev, radar_ctrl_ld2450_callback);
        ld2450_cmd_enable_config(ld2450_dev);
        ld2450_cmd_set_baudrate(ld2450_dev, LD2450_BAUDRATE_115200);
        ld2450_cmd_multi_target(ld2450_dev);
        ld2450_cmd_get_firmware_version(ld2450_dev);
        ld2450_cmd_set_bluetooth(ld2450_dev, false);
        ld2450_cmd_end_config(ld2450_dev);
    }
    else
    {
        return -EAGAIN;
    }

    return 0;
}

int radar_ctrl_power_on(void)
{
    int retval = gpio_pin_set_dt(&ld2450_power_gpio, 1);
    k_sleep(K_MSEC(RADER_CTRL_POWER_DELAY_MS));
    return retval;
}

int radar_ctrl_power_off(void)
{
    int retval = gpio_pin_set_dt(&ld2450_power_gpio, 0);
    k_sleep(K_MSEC(RADER_CTRL_POWER_DELAY_MS));
    return retval;
}

int radar_ctrl_notification_subscribe(radar_callback_t callback)
{
    return notification_mgmt_subscribe(&notif_mgmt, (notification_mgmt_callback_t)callback);
}

int radar_ctrl_notification_unsubscribe(radar_callback_t callback)
{
    return notification_mgmt_unsubscribe(&notif_mgmt, (notification_mgmt_callback_t)callback); 
}

static void radar_ctrl_ld2450_callback(const struct device* dev, struct ld2450_event* evt)
{
    if (evt->type == LD2450_EVENT_REPORT)
    {
        for (uint32_t i = 0; i < LD2450_MAX_TARGETS; i++)
        {
            if (evt->data.report.targets[i].valid)
            {    
                int16_t x = radar_ctrl_parse_coordinate(evt->data.report.targets[i].x_mm);
                int16_t y = radar_ctrl_parse_coordinate(evt->data.report.targets[i].y_mm);

                struct target target;
                target.x = x;
                target.y = y;

                int retval = 
                    notification_mgmt_notify(&notif_mgmt, RADAR_EVENT_TARGET_REPORT, &target, sizeof(target));
                if (retval < 0)
                {
                    LOG_ERR("Could not notify target report. Error %d", retval);
                }
            }
        }
    }

    if (evt->type == LD2450_EVENT_COMMAND_ACK && evt->data.ack.result == LD2450_ACK_SUCCESS)
    {
        if (evt->data.ack.command == LD2450_CMD_BLUETOOTH_SETUP)
        {
            ld2450_cmd_enable_config(ld2450_dev);
            ld2450_cmd_restart(ld2450_dev);
            ld2450_cmd_end_config(ld2450_dev);
            int retval = notification_mgmt_notify(&notif_mgmt, RADER_EVENT_BLUETOOTH_SETUP, NULL, 0);
            if (retval < 0)
            {
                LOG_ERR("Could not notify bluetooth setup. Error %d", retval);
            }
        }

        if (evt->data.ack.command == LD2450_CMD_GET_FIRMWARE_VERSION)
        {
            // This is not a garanteed method to detect the ld2450
            // But the current one I have has that firmware version
            if (evt->data.ack.firmware.major == 0x0204 &&
                evt->data.ack.firmware.minor == 0x23101915 && 
                evt->data.ack.firmware.patch == 0x00)
            {
                atomic_set(&bluetooth_is_supported, true);
            }
            else
            {
                atomic_set(&bluetooth_is_supported, false);
            }
        }
    }
}

int radar_ctrl_turn_on_bluetooth(void)
{
    return radar_ctrl_set_bluetooth(true);
}

int radar_ctrl_turn_off_bluetooth(void)
{
    return radar_ctrl_set_bluetooth(false);
}

static int16_t radar_ctrl_parse_coordinate(uint16_t raw_value) 
{
    // Extract sign bit (Bit 15) and calculate coordinate
    if (raw_value & 0x8000) 
    {
        // Positive coordinate: Mask out the sign bit (subtract 0x8000 or 32768)
        return (int16_t)(raw_value & 0x7FFF);
    } 
    else 
    {
        // Negative coordinate: Value represents negative distance
        return -(int16_t)raw_value;
    }
}

static int radar_ctrl_set_bluetooth(bool is_set)
{
    if (atomic_get(&bluetooth_is_supported) == false)
    {
        return -ENOTSUP;
    }

    int retval;
    
    retval = ld2450_cmd_enable_config(ld2450_dev);
    if (retval)
    {
        return retval;
    }

    ld2450_cmd_set_bluetooth(ld2450_dev, is_set);

    retval = ld2450_cmd_end_config(ld2450_dev);
    if (retval)
    {
        return retval;
    }

    return 0;
}