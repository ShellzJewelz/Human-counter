#ifndef RADAR_CTRL_H
#define RADAR_CTRL_H

/**
 * @brief Radar events delivered to subscribed callbacks.
 */
enum radar_event
{
    RADAR_EVENT_TARGET_REPORT,
    RADAR_EVENT_POWERED_ON,
    RADAR_EVENT_POWERED_OFF,
    RADER_EVENT_BLUETOOTH_SETUP
};

/**
 * @brief Notification callback.
 *
 * Callbacks run asynchronously in workqueue context. The payload pointer is
 * valid only for the duration of the callback.
 *
 * @param event Radar event identifier.
 * @param data Event payload; its interpretation depends on the event.
 * @param data_size Payload size in bytes.
 */
typedef void (*radar_callback_t)(int32_t event, const void* data, size_t data_size);

/**
 * @brief Initialize and configure the radar.
 *
 * Initializes notification handling, powers on the radar, registers its
 * driver callback, and configures the module. Complete this before subscribing
 * to notifications or changing Bluetooth state.
 *
 * @return 0 on success.
 * @return -EAGAIN if the radar device is not ready.
 * @return -ENOMSG if the radar commands transmission fails.
 * @return -ETIMEDOUT if the radar does not acknowledge an initialization command.
 * @return -EIO if the radar rejects a command.
 * @return A negative GPIO or work-submission error propagated from Zephyr.
 *         GPIO errors depend on the configured GPIO driver.
 */
int radar_ctrl_init(void);

/**
 * @brief Power on the radar.
 *
 * Waits for the radar's power-on settling delay.
 *
 * @return 0 on success.
 * @return A negative error if the power GPIO operation fails.
 */
int radar_ctrl_power_on(void);

/**
 * @brief Power off the radar.
 *
 * Waits for the radar's power-off settling delay.
 *
 * @return 0 on success.
 * @return A negative error if the power GPIO operation fails.
 */
int radar_ctrl_power_off(void);

/**
 * @brief Subscribe to radar notifications.
 *
 * The radar must have been successfully initialized before subscribing.
 *
 * @param callback Callback to register.
 *
 * @return 0 on success.
 * @return -EAGAIN if the radar has not been initialized.
 * @return -EINVAL if callback is NULL.
 * @return -EALREADY if callback is already subscribed.
 * @return -ENOSPC if subscriber capacity is exhausted.
 */
int radar_ctrl_notification_subscribe(radar_callback_t callback);

/**
 * @brief Unsubscribe from radar notifications.
 *
 * The radar must have been successfully initialized before unsubscribing.
 *
 * @param callback Callback to unregister.
 *
 * @return 0 on success.
 * @return -EAGAIN if the radar has not been initialized.
 * @return -EINVAL if callback is NULL.
 * @return -ENOENT if callback is not subscribed.
 */
int radar_ctrl_notification_unsubscribe(radar_callback_t callback);

/**
 * @brief Turn on radar Bluetooth.
 *
 * The radar must have been successfully initialized.
 *
 * @return 0 on success.
 * @return -EAGAIN if the radar has not been initialized.
 * @return A negative error if Bluetooth setup or the radar command fails.
 */
int radar_ctrl_turn_on_bluetooth(void);

/**
 * @brief Turn off radar Bluetooth.
 *
 * The radar must have been successfully initialized.
 *
 * @return 0 on success.
 * @return -EAGAIN if the radar has not been initialized.
 * @return A negative error if Bluetooth setup or the radar command fails.
 */
int radar_ctrl_turn_off_bluetooth(void);

#endif