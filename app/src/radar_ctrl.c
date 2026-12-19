#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/logging/log.h>

#include <ld2450.h>

#include "radar_ctrl.h"

atomic_t bluetooth_is_supported;
static void (*radar_ctrl_report_callback)(int16_t, int16_t, int16_t) = NULL;
static const struct device* ld2450_dev = DEVICE_DT_GET(DT_NODELABEL(ld2450));

static void radar_ctrl_ld2450_callback(const struct device* dev, struct ld2450_event* evt);
static int16_t radar_ctrl_parse_coordinate(uint16_t raw_value);
static int radar_ctrl_set_bluetooth(bool is_set);

LOG_MODULE_REGISTER(radar_ctrl, CONFIG_RADAR_CTRL_LOG_LEVEL);

int radar_ctrl_init(void)
{
    bluetooth_is_supported = ATOMIC_INIT(false);
    radar_ctrl_report_callback = NULL;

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

int radar_ctrl_notification_subscribe(void (*notification_callback)(int16_t x, int16_t y, int16_t resolution))
{
    if (notification_callback == NULL)
    {
        return -EINVAL;
    }

    radar_ctrl_report_callback = notification_callback;
    
    return 0;
}

int radar_ctrl_notification_unsubscribe(void)
{
    if (radar_ctrl_report_callback == NULL)
    {
        return -EALREADY;
    }

    radar_ctrl_report_callback = NULL;

    return 0;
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

                if (radar_ctrl_report_callback != NULL)
                {
                    radar_ctrl_report_callback(x, y, evt->data.report.targets[i].resolution_mm);
                }
            }
        }
    }

    if (evt->type == LD2450_EVENT_COMMAND_ACK && evt->data.ack.result == LD2450_ACK_SUCCESS)
    {
        if (evt->data.ack.command == LD2450_CMD_BLUETOOTH_SETUP)
        {
            LOG_DBG("LD2450 bluetooth set up. Restarting module");
            ld2450_cmd_enable_config(ld2450_dev);
            ld2450_cmd_restart(ld2450_dev);
            ld2450_cmd_end_config(ld2450_dev);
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