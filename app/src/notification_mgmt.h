#ifndef NOTIFICATION_MGMT_H
#define NOTIFICATION_MGMT_H

#include <zephyr/kernel.h>
#include <stddef.h>
#include <stdint.h>

#define NOTIFICATION_MGMT_MAX_SUBSCRIBERS 8
#define NOTIFICATION_MGMT_QUEUE_SIZE      8
#define NOTIFICATION_MGMT_MAX_DATA_SIZE   32

/**
 * @brief Notification subscriber callback.
 *
 * The callback runs in workqueue context. The payload is valid only for the
 * duration of the callback.
 *
 * @param event Notification event identifier.
 * @param data Notification payload.
 * @param data_size Payload size in bytes.
 */
typedef void (*notification_mgmt_callback_t)(uint32_t event, const void* data, size_t data_size);

struct notification_mgmt_message 
{
    uint32_t event;
    size_t data_size;
    uint8_t data[NOTIFICATION_MGMT_MAX_DATA_SIZE];
};

struct notification_mgmt 
{
    notification_mgmt_callback_t subscribers[NOTIFICATION_MGMT_MAX_SUBSCRIBERS];
    struct k_mutex mutex;
    struct k_msgq msgq;

    struct notification_mgmt_message msgq_buffer[NOTIFICATION_MGMT_QUEUE_SIZE];
    struct k_work work;
};

/**
 * @brief Initialize a notification manager.
 *
 * @param mgmt Notification manager instance.
 *
 * @return 0 on success.
 * @return -EINVAL if mgmt is NULL.
 */
int notification_mgmt_init(struct notification_mgmt* mgmt);

/**
 * @brief Subscribe to notifications.
 *
 * @param mgmt Notification manager instance.
 * @param callback Callback to register.
 *
 * @return 0 on success.
 * @return -EINVAL if an argument is invalid.
 * @return -EALREADY if callback is already subscribed.
 * @return -ENOSPC if subscriber capacity is exhausted.
 */
int notification_mgmt_subscribe(struct notification_mgmt* mgmt, notification_mgmt_callback_t callback);

/**
 * @brief Unsubscribe from notifications.
 *
 * @param mgmt Notification manager instance.
 * @param callback Callback to unregister.
 *
 * @return 0 on success.
 * @return -EINVAL if an argument is invalid.
 * @return -ENOENT if callback is not subscribed.
 */
int notification_mgmt_unsubscribe(struct notification_mgmt* mgmt, notification_mgmt_callback_t callback);

/**
 * @brief Publish a notification.
 *
 * The notification and its payload are copied into the message queue.
 *
 * Can be called from thread or ISR context.
 *
 * @param mgmt Notification manager instance.
 * @param event Notification event identifier.
 * @param data Notification payload.
 * @param data_size Payload size in bytes.
 *
 * @return 0 on success.
 * @return -EINVAL if arguments are invalid.
 * @return -EMSGSIZE if payload exceeds maximum size.
 * @return -ENOMSG if notification queue is full.
 */
int notification_mgmt_notify(struct notification_mgmt* mgmt, int32_t event, const void* data, size_t data_size);

#endif /* NOTIFICATION_MGMT_H */
