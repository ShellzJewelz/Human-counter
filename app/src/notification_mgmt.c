#include "notification_mgmt.h"

#include <errno.h>
#include <string.h>

/**
 * @brief Drain queued notifications and dispatch them to subscribers.
 *
 * Takes a snapshot of the subscriber list for each message before invoking
 * callbacks.
 *
 * @param work Notification manager work item.
 */
static void notification_mgmt_work_handler(struct k_work* work);

int notification_mgmt_init(struct notification_mgmt* mgmt)
{
    if (mgmt == NULL) 
    {
        return -EINVAL;
    }

    memset(mgmt, 0, sizeof(*mgmt));
    k_mutex_init(&mgmt->mutex);
    k_msgq_init(&mgmt->msgq, (char*)mgmt->msgq_buffer, sizeof(struct notification_mgmt_message), NOTIFICATION_MGMT_QUEUE_SIZE);
    k_work_init(&mgmt->work, notification_mgmt_work_handler);

    return 0;
}

int notification_mgmt_subscribe(struct notification_mgmt* mgmt, notification_mgmt_callback_t callback)
{
    int ret = -ENOSPC;

    if (mgmt == NULL || callback == NULL) 
    {
        return -EINVAL;
    }

    k_mutex_lock(&mgmt->mutex, K_FOREVER);

    /* Check for duplicate callback */
    for (int i = 0; i < NOTIFICATION_MGMT_MAX_SUBSCRIBERS; i++) 
    {
        if (mgmt->subscribers[i] == callback) 
        {
            ret = -EALREADY;
            goto exit;
        }
    }

    /* Find an available slot */
    for (int i = 0; i < NOTIFICATION_MGMT_MAX_SUBSCRIBERS; i++) 
    {
        if (mgmt->subscribers[i] == NULL) 
        {
            mgmt->subscribers[i] = callback;
            ret = 0;
            break;
        }
    }

exit:
    k_mutex_unlock(&mgmt->mutex);

    return ret;
}

int notification_mgmt_unsubscribe(struct notification_mgmt* mgmt, notification_mgmt_callback_t callback)
{
    int ret = -ENOENT;

    if (mgmt == NULL || callback == NULL) 
    {
        return -EINVAL;
    }

    k_mutex_lock(&mgmt->mutex, K_FOREVER);

    for (int i = 0; i < NOTIFICATION_MGMT_MAX_SUBSCRIBERS; i++) 
    {
        if (mgmt->subscribers[i] == callback) 
        {
            mgmt->subscribers[i] = NULL;
            ret = 0;
            break;
        }
    }

    k_mutex_unlock(&mgmt->mutex);

    return ret;
}

int notification_mgmt_notify(struct notification_mgmt* mgmt, int32_t event, const void* data, size_t data_size)
{
    int ret;
    struct notification_mgmt_message msg = 
    {
        .event = event,
        .data_size = data_size,
    };

    if (mgmt == NULL || (data == NULL && data_size != 0))
    {
        return -EINVAL;
    }

    if (data_size > NOTIFICATION_MGMT_MAX_DATA_SIZE) 
    {
        return -EMSGSIZE;
    }

    if (data_size > 0) 
    {
        memcpy(msg.data, data, data_size);
    }

    /* Queue notification without waiting */
    ret = k_msgq_put(&mgmt->msgq, &msg, K_NO_WAIT);

    if (ret < 0) 
    {
        return ret;
    }

    /* Schedule notification processing */
    ret = k_work_submit(&mgmt->work);

    return (ret < 0) ? ret : 0;
}

static void notification_mgmt_work_handler(struct k_work* work)
{
    struct notification_mgmt* mgmt =
        CONTAINER_OF(work, struct notification_mgmt, work);

    struct notification_mgmt_message msg;

    notification_mgmt_callback_t snapshot[NOTIFICATION_MGMT_MAX_SUBSCRIBERS];

    /*
     * Drain all pending notifications.
     */
    while (k_msgq_get(&mgmt->msgq, &msg, K_NO_WAIT) == 0) 
    {
        /*
         * Snapshot current subscribers.
         */
        k_mutex_lock(&mgmt->mutex, K_FOREVER);

        memcpy(snapshot, mgmt->subscribers, sizeof(snapshot));

        k_mutex_unlock(&mgmt->mutex);

        /*
         * Notify subscribers.
         */
        for (int i = 0; i < NOTIFICATION_MGMT_MAX_SUBSCRIBERS; i++) 
        {
            if (snapshot[i] != NULL) 
            {
                snapshot[i](msg.event, &msg.data, msg.data_size);
            }
        }
    }
}