#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/logging/log.h>
#include <zephyr/drivers/gpio.h>

#include <ld2450.h>

#include "radar_ctrl.h"
#include "target_pool.h"
#include "notification_mgmt.h"

#define RADER_CTRL_POWER_ON_DELAY_MS    500
#define RADER_CTRL_POWER_OFF_DELAY_MS   100

LOG_MODULE_REGISTER(radar_ctrl, CONFIG_RADAR_CTRL_LOG_LEVEL);

static const struct device* ld2450_dev = DEVICE_DT_GET(DT_NODELABEL(ld2450));
static const struct gpio_dt_spec ld2450_power_gpio =
    GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), radar_power_gpios);

struct radar_ctrl_command_sync
{
    struct k_sem sem;
    atomic_t expected_command;
    atomic_t command_result;
};

static struct radar_ctrl_command_sync radar_ctrl_cmd_sync = 
{
    .sem = Z_SEM_INITIALIZER(radar_ctrl_cmd_sync.sem, 0, 1),
    .expected_command = ATOMIC_INIT(-1),
    .command_result = ATOMIC_INIT(-1),
};

static K_SEM_DEFINE(radar_ctrl_initialised, 0, 1);

struct radar_profile
{
    atomic_t supports_zones;
    atomic_t supports_bluetooth;
    atomic_t restart_sends_ack; 
};

static struct radar_profile radar_ctrl_profile = 
{
    .supports_zones = ATOMIC_INIT(false),
    .supports_bluetooth = ATOMIC_INIT(false),
    .restart_sends_ack = ATOMIC_INIT(false)
};

struct notification_mgmt notif_mgmt;

/**
 * @brief Handle events received from the LD2450 driver.
 *
 * Publishes valid target reports and signals completion of the expected
 * command. Successful firmware-version acknowledgements also update the
 * radar capability profile.
 *
 * @param dev LD2450 device that produced the event.
 * @param evt Event received from the device.
 */
static void radar_ctrl_ld2450_callback(const struct device* dev, struct ld2450_event* evt);

/**
 * @brief Prepare synchronization state for a command.
 *
 * Resets the acknowledgement semaphore and records the command whose
 * acknowledgement should release it.
 *
 * @param command LD2450 command identifier to await.
 */
static void radar_ctrl_prepare_command(int command);

/**
 * @brief Wait for the prepared command's acknowledgement.
 *
 * @return 0 if the command succeeded.
 * @return -ETIMEDOUT if no matching acknowledgement arrives within two seconds.
 * @return -EIO if the acknowledgement reports command failure.
 */
static int radar_ctrl_wait_for_ack(void);

/**
 * @brief Send an LD2450 command and, when applicable, wait for its
 * acknowledgement.
 *
 * Restart commands wait for an acknowledgement only when the detected radar
 * profile indicates that one is sent.
 *
 * @param cmd LD2450 command identifier.
 * @param arg Command-specific argument; interpretation depends on @p cmd.
 *
 * @return 0 if the command succeeds.
 * @return -EINVAL if @p cmd is not handled.
 * @return -ETIMEDOUT or -EIO if acknowledgement wait fails.
 * @return A negative error propagated from the LD2450 driver.
 */
static int radar_ctrl_exec_cmd(uint16_t cmd, const void *arg);

/**
 * @brief Configure and restart the radar to change Bluetooth state.
 *
 * Requires successful radar initialization.
 *
 * @param is_set true to enable Bluetooth, false to disable it.
 *
 * @return 0 if the configuration and restart commands succeed.
 * @return -EAGAIN if the radar has not been initialized.
 * @return -ENOTSUP if the Bluetooth capability flag is set.
 * @return A negative error propagated from command execution.
 */
static int radar_ctrl_set_bluetooth(bool is_set);

/**
 * @brief Convert an LD2450 encoded coordinate to a signed millimeter value.
 *
 * @param raw_value Raw 16-bit coordinate from the target report.
 *
 * @return Signed coordinate in millimeters.
 */
static int16_t radar_ctrl_parse_coordinate(uint16_t raw_value);

int radar_ctrl_init(void)
{
    int retval;

    LOG_INF("Starting radar controller initialization.");

    retval = notification_mgmt_init(&notif_mgmt);
    if (retval)
    {
        LOG_ERR("Failed to initialize notification manager: %d.", retval);
        return retval;
    }
    
    retval = gpio_pin_configure_dt(&ld2450_power_gpio, GPIO_OUTPUT);
    if (retval)
    {
        LOG_ERR("Failed to configure radar power GPIO: %d.", retval);
        return retval;
    }

    retval = radar_ctrl_power_on();
    if (retval)
    {
        LOG_ERR("Failed to power on radar: %d.", retval);
        return retval;
    }

    if (!device_is_ready(ld2450_dev))
    {
        LOG_ERR("LD2450 device is not ready.");
        return -ENODEV;
    }

    retval = ld2450_event_callback_set(ld2450_dev, radar_ctrl_ld2450_callback);
    if (retval < 0) 
    {
        LOG_ERR("Failed to register LD2450 event callback: %d.", retval);
        return retval;
    }        

    retval = radar_ctrl_exec_cmd(LD2450_CMD_ENABLE_CONFIG, NULL);
    if (retval < 0) 
    {
        return retval;
    }

    retval = radar_ctrl_exec_cmd(LD2450_CMD_SET_BAUDRATE, (void*)LD2450_BAUDRATE_115200);
    if (retval < 0) 
    {
        return retval;
    }

    retval = radar_ctrl_exec_cmd(LD2450_CMD_MULTI_TARGET, NULL);
    if (retval < 0) 
    {
        return retval;
    }

    retval = radar_ctrl_exec_cmd(LD2450_CMD_GET_FIRMWARE_VERSION, NULL);
    if (retval < 0) 
    {
        return retval;
    }

    if (atomic_get(&radar_ctrl_profile.supports_bluetooth) == true)
    {
        retval = radar_ctrl_exec_cmd(LD2450_CMD_BLUETOOTH_SETUP, NULL);
        if (retval < 0) 
        {
            return retval;
        }
        
        retval = radar_ctrl_exec_cmd(LD2450_CMD_RESTART_MODULE, NULL);
        if (retval < 0)
        {
            return retval;
        }
    }
    else
    {
        retval = radar_ctrl_exec_cmd(LD2450_CMD_END_CONFIG, NULL);
        if (retval < 0)
        {
            return retval;
        }
    }

    k_sem_give(&radar_ctrl_initialised);

    LOG_INF("Radar controller initialization finished.");
    return 0;
}

int radar_ctrl_power_on(void)
{
    int retval = gpio_pin_set_dt(&ld2450_power_gpio, 1);
    if (retval < 0)
    {
        LOG_ERR("Failed to set radar power GPIO high: %d.", retval);
        return retval;
    }

    k_sleep(K_MSEC(RADER_CTRL_POWER_ON_DELAY_MS));
    return 0;
}

int radar_ctrl_power_off(void)
{
    int retval = gpio_pin_set_dt(&ld2450_power_gpio, 0);
    if (retval < 0)
    {
        LOG_ERR("Failed to set radar power GPIO low: %d.", retval);
        return retval;
    }

    k_sleep(K_MSEC(RADER_CTRL_POWER_OFF_DELAY_MS));
    return 0;
}

int radar_ctrl_notification_subscribe(radar_callback_t callback)
{
    if (k_sem_count_get(&radar_ctrl_initialised) == 0)
    {
        LOG_ERR("Cannot subscribe to radar notifications before initialization.");
        return -EAGAIN;
    }

    int retval = notification_mgmt_subscribe(&notif_mgmt, (notification_mgmt_callback_t)callback);
    if (retval < 0)
    {
        LOG_ERR("Failed to subscribe to radar notifications: %d.", retval);
    }

    return retval;
}

int radar_ctrl_notification_unsubscribe(radar_callback_t callback)
{
    if (k_sem_count_get(&radar_ctrl_initialised) == 0)
    {
        LOG_ERR("Cannot unsubscribe from radar notifications before initialization.");
        return -EAGAIN;
    }

    int retval = notification_mgmt_unsubscribe(&notif_mgmt, (notification_mgmt_callback_t)callback);
    if (retval < 0)
    {
        LOG_ERR("Failed to unsubscribe from radar notifications: %d.", retval);
    }

    return retval;
}

int radar_ctrl_turn_on_bluetooth(void)
{
    return radar_ctrl_set_bluetooth(true);
}

int radar_ctrl_turn_off_bluetooth(void)
{
    return radar_ctrl_set_bluetooth(false);
}

static void radar_ctrl_ld2450_callback(const struct device* dev, struct ld2450_event* evt)
{
    switch (evt->type)
    {
        case LD2450_EVENT_REPORT:
        {
            for (uint32_t i = 0; i < LD2450_MAX_TARGETS; i++)
            {
                if (evt->data.report.targets[i].valid)
                {
                    struct target target = {
                        .x = radar_ctrl_parse_coordinate(
                            evt->data.report.targets[i].x_mm),
                        .y = radar_ctrl_parse_coordinate(
                            evt->data.report.targets[i].y_mm),
                    };

                    int ret = notification_mgmt_notify(
                        &notif_mgmt,
                        RADAR_EVENT_TARGET_REPORT,
                        &target,
                        sizeof(target));

                    if (ret < 0)
                    {
                        LOG_ERR("Could not notify target report: %d", ret);
                    }
                }
            }
            break;
        }

        case LD2450_EVENT_COMMAND_ACK:
        {
            // Handle command synchronization
            if (atomic_get(&radar_ctrl_cmd_sync.expected_command) == evt->data.ack.command)
            {
                atomic_set(&radar_ctrl_cmd_sync.command_result, evt->data.ack.result);
                k_sem_give(&radar_ctrl_cmd_sync.sem);
            }

            if (evt->data.ack.result == LD2450_ACK_SUCCESS &&
                evt->data.ack.command == LD2450_CMD_GET_FIRMWARE_VERSION)
            {
                // Check for latest LD2450 firmware
                bool full_command_support =
                evt->data.ack.firmware.major == 0x0204 &&
                evt->data.ack.firmware.minor == 0x23101915 &&
                evt->data.ack.firmware.patch == 0x00;
                
                // LD2453 does not support zones or bluetooth command
                // It alos has been observed to not send restart command acks, but it does accept them
                atomic_set(&radar_ctrl_profile.supports_zones, full_command_support);
                atomic_set(&radar_ctrl_profile.supports_bluetooth, full_command_support);
                atomic_set(&radar_ctrl_profile.restart_sends_ack, full_command_support);

                LOG_INF("Radar profile detected: bluetooth and zone commands %s; restart command is %s.",
                    full_command_support ? "supported" : "unsupported",
                    full_command_support ? "acknowledged" : "not acknowledged");
            }

            break;
        }

        default:
            break;
    }
}

static void radar_ctrl_prepare_command(int command)
{
    k_sem_reset(&radar_ctrl_cmd_sync.sem);

    atomic_set(&radar_ctrl_cmd_sync.command_result, -1);
    atomic_set(&radar_ctrl_cmd_sync.expected_command, command);
}

static int radar_ctrl_wait_for_ack(void)
{
    int ret;

    ret = k_sem_take(&radar_ctrl_cmd_sync.sem, K_SECONDS(2));

    atomic_set(&radar_ctrl_cmd_sync.expected_command, -1);

    if (ret < 0)
    {
        return -ETIMEDOUT;
    }

    if (atomic_get(&radar_ctrl_cmd_sync.command_result) != LD2450_ACK_SUCCESS)
    {
        return -EIO;
    }

    return 0;
}

static int radar_ctrl_exec_cmd(uint16_t cmd, const void *arg)
{
    int retval;
    bool expects_ack = true;

    radar_ctrl_prepare_command(cmd);

    switch (cmd) {
    case LD2450_CMD_ENABLE_CONFIG:
        retval = ld2450_cmd_enable_config(ld2450_dev);
        break;
    case LD2450_CMD_END_CONFIG:
        retval = ld2450_cmd_end_config(ld2450_dev);
        break;
    case LD2450_CMD_SINGLE_TARGET:
        retval = ld2450_cmd_single_target(ld2450_dev);
        break;
    case LD2450_CMD_MULTI_TARGET:
        retval = ld2450_cmd_multi_target(ld2450_dev);
        break;
    case LD2450_CMD_GET_TRACKING_MODE:
        retval = ld2450_cmd_get_tracking_mode(ld2450_dev);
        break;
    case LD2450_CMD_GET_FIRMWARE_VERSION:
        retval = ld2450_cmd_get_firmware_version(ld2450_dev);
        break;
    case LD2450_CMD_SET_BAUDRATE: 
        retval = ld2450_cmd_set_baudrate(ld2450_dev, (const enum ld2450_baudrate_index)arg);
        break;
    case LD2450_CMD_FACTORY_RESET:
        retval = ld2450_cmd_factory_reset(ld2450_dev);
        break;
    case LD2450_CMD_RESTART_MODULE:
        retval = ld2450_cmd_restart(ld2450_dev);
        expects_ack = atomic_get(&radar_ctrl_profile.restart_sends_ack);
        break;
    case LD2450_CMD_BLUETOOTH_SETUP: 
        retval = ld2450_cmd_set_bluetooth(ld2450_dev, (const bool)arg);
        break;
    case LD2450_CMD_GET_MAC_ADDRESS:
        retval = ld2450_cmd_get_mac_addr(ld2450_dev);
        break;
    case LD2450_CMD_GET_ZONE_CONFIG:
        retval = ld2450_cmd_get_zone_config(ld2450_dev);
        break;
    case LD2450_CMD_SET_ZONE_CONFIG:
        retval = ld2450_cmd_set_zone_config(ld2450_dev, (const struct ld2450_zone_config*)arg);
        break;
    default:
        return -EINVAL;
    }

    if (retval < 0) 
    {
        LOG_ERR("Failed to submit LD2450 command 0x%04x: %d.", cmd, retval);
        return retval;
    }

    if (!expects_ack) 
    {
        return 0;
    }

    retval = radar_ctrl_wait_for_ack();
    if (retval < 0)
    {
        LOG_ERR("LD2450 command 0x%04x failed while waiting for acknowledgement: %d.", cmd, retval);
    }

    return retval;
}

static int radar_ctrl_set_bluetooth(bool is_set)
{
    if (k_sem_count_get(&radar_ctrl_initialised) == 0)
    {
        return -EAGAIN;
    }

    if (atomic_get(&radar_ctrl_profile.supports_bluetooth) == true)
    {
        return -ENOTSUP;
    }

    int retval;
    
    retval = radar_ctrl_exec_cmd(LD2450_CMD_ENABLE_CONFIG, NULL);
    if (retval < 0) 
    {
        return retval;
    }

    retval = radar_ctrl_exec_cmd(LD2450_CMD_BLUETOOTH_SETUP, (void*)is_set);
    if (retval < 0) 
    {
        return retval;
    }

    retval = radar_ctrl_exec_cmd(LD2450_CMD_RESTART_MODULE, NULL);
    if (retval < 0)
    {
        return retval;
    }

    return 0;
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
