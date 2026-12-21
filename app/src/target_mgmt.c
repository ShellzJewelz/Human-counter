#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/logging/log.h>

#include "radar_ctrl.h"
#include "target_pool.h"

LOG_MODULE_REGISTER(target_mgmt, CONFIG_TARGET_MGMT_LOG_LEVEL);

static atomic_t total_counted_targets;
static struct target_pool target_registry;

/**
 * @brief Find the tracked target nearest to the supplied coordinates.
 *
 * Only targets within the configured association radius are considered.
 *
 * @param target_x Target x coordinate in millimeters.
 * @param target_y Target y coordinate in millimeters.
 *
 * @return Matching target-pool index, or -ENOENT if none is close enough.
 * @return -EACCES if the target pool cannot be locked or unlocked.
 */
static int target_mgmt_associate_target_by_proximity(int16_t target_x, int16_t target_y);

/**
 * @brief Check whether a valid target is inside the configured counting area.
 *
 * @param target Target to check.
 *
 * @return true if the target is valid and within the counting area.
 * @return false if target is NULL, invalid, or outside the area.
 */
static bool target_mgmt_is_within_count_area(const struct target *target);

#define TARGET_TIMEOUT_CHECK_SECONDS    (1)
#define TARGET_TIMEOUT_EXPIRED_SECONDS  (5)

/**
 * @brief Remove targets that have not been seen within the expiry interval.
 *
 * Reschedules the timeout work after successfully processing the target pool.
 *
 * @param work Delayed work item that invoked the handler.
 */
static void target_mgmt_target_timeout_handler(struct k_work *work);
K_WORK_DELAYABLE_DEFINE(target_timeout_work, target_mgmt_target_timeout_handler);

/**
 * @brief Process radar notifications for target reports.
 *
 * Associates each report with an existing tracked target or adds a new one,
 * then counts previously uncounted targets inside the counting area.
 *
 * @param event Radar event identifier.
 * @param data Target report payload for RADAR_EVENT_TARGET_REPORT.
 * @param data_size Payload size in bytes.
 */
static void target_mgmt_radar_notification_callback(int32_t event, const void* data, size_t data_size);

#define START_COUNT_AREA_X              (0)
#define START_COUNT_AREA_Y              (INT16_MAX)
#define END_COUNT_AREA_X                (0)
#define END_COUNT_AREA_Y                (0)

#define COUNT_AREA_HYSTERESIS_CM        (15)   

#define CM_PER_MM                       (10)

#define COUNT_AREA_HYSTERESIS_MM        (COUNT_AREA_HYSTERESIS_CM * CM_PER_MM) 
#define TARGET_ASSOCIATION_RADIUS_MM    (CONFIG_TARGET_ASSOCIATION_RADIUS_CM * CM_PER_MM)

int target_mgmt_init(void)
{
    total_counted_targets = ATOMIC_INIT(0);

    LOG_INF("Starting target management initialization.");

    int retval;
    retval = target_pool_init(&target_registry);
    if (retval)
    {
        LOG_ERR("Failed to initialize target pool: %d.", retval);
        return retval;
    }

    retval = radar_ctrl_notification_subscribe(target_mgmt_radar_notification_callback);
    if (retval)
    {
        LOG_ERR("Failed to subscribe to radar target reports: %d.", retval);
        return retval;
    }

    retval = k_work_schedule(&target_timeout_work, K_SECONDS(TARGET_TIMEOUT_CHECK_SECONDS)); 
    if (retval < 0)
    {
        LOG_ERR("Failed to schedule target expiry checks: %d.", retval);
        return retval;
    }

    LOG_INF("Target management initialized; stale targets are checked every %d second(s).",
        TARGET_TIMEOUT_CHECK_SECONDS);
    return 0;
}

static int target_mgmt_associate_target_by_proximity(int16_t target_x, int16_t target_y)
{
    int retval = target_pool_lock(&target_registry);
    if (retval != 0)
    {
        LOG_ERR("Failed to lock target pool while associating report: %d.", retval);
        return -EACCES;
    }

    int best_index = -ENOENT;
    int64_t best_distance_sq = INT64_MAX;
    const int64_t RADIUS_SQ = (int64_t)TARGET_ASSOCIATION_RADIUS_MM * TARGET_ASSOCIATION_RADIUS_MM;

    for (int i = 0; i < CONFIG_MAX_TARGET_POOL_SIZE; i++)
    {
        const struct target *candidate = &target_registry.targets[i];
        if (!candidate->valid) 
        {
            continue;
        }

        int64_t dx = (int64_t)target_x - candidate->x;
        int64_t dy = (int64_t)target_y - candidate->y;
        int64_t distance_sq = dx * dx + dy * dy;

        if (distance_sq <= RADIUS_SQ && distance_sq < best_distance_sq) 
        {
            best_distance_sq = distance_sq;
            best_index = i;
        }
    }

    retval = target_pool_unlock(&target_registry);
    if (retval != 0)
    {
        LOG_ERR("Failed to unlock target pool after association: %d.", retval);
        return -EACCES;
    }

    return best_index;
}

static bool target_mgmt_is_within_count_area(const struct target *target)
{
    if (target == NULL) 
    {
        return false;
    }

    if (!target->valid)
    {
        return false;
    }

    int32_t min_x = MIN(START_COUNT_AREA_X, END_COUNT_AREA_X) - COUNT_AREA_HYSTERESIS_MM;
    int32_t max_x = MAX(START_COUNT_AREA_X, END_COUNT_AREA_X) + COUNT_AREA_HYSTERESIS_MM;
    int32_t min_y = MIN(START_COUNT_AREA_Y, END_COUNT_AREA_Y);
    int32_t max_y = MAX(START_COUNT_AREA_Y, END_COUNT_AREA_Y);

    return (target->x >= min_x && target->x <= max_x && target->y >= min_y && target->y <= max_y);
}

static void target_mgmt_target_timeout_handler(struct k_work *work)
{
    static size_t last_target_count = 0;

    int retval = target_pool_lock(&target_registry);
    if (retval != 0)
    {
        LOG_ERR("Failed to lock target pool during expiry check: %d.", retval);
        return;
    }
    
    for (int i = 0; i < CONFIG_MAX_TARGET_POOL_SIZE; i++)
    {
        struct target* checked_target = &target_registry.targets[i];
        if (!checked_target->valid)
        {
            continue;
        }

        int64_t current_time = k_uptime_get();
        if (checked_target->last_seen + TARGET_TIMEOUT_EXPIRED_SECONDS * MSEC_PER_SEC <= current_time)
        {
            retval = target_pool_remove_target(&target_registry, i);
            if (retval < 0)
            {
                LOG_ERR("Failed to remove expired target %d: %d.", i, retval);
            }
            else
            {
                LOG_DBG("Removed expired target %d.", i);
            }
        }
    }

    if (last_target_count != target_registry.target_count)
    {
        LOG_INF("Current Target Count: %d", target_registry.target_count);
    }

    last_target_count = target_registry.target_count;

    retval = target_pool_unlock(&target_registry);
    if (retval != 0)
    {
        LOG_ERR("Failed to unlock target pool after expiry check: %d.", retval);
        return;
    }

    retval = k_work_schedule(&target_timeout_work, K_SECONDS(TARGET_TIMEOUT_CHECK_SECONDS));
    if (retval < 0)
    {
        LOG_ERR("Failed to reschedule target expiry check: %d.", retval);
    }
}

static void target_mgmt_radar_notification_callback(int32_t event, const void* data, size_t data_size)
{
    if ((enum radar_event)event != RADAR_EVENT_TARGET_REPORT)
    {
        return;
    }

    const struct target* target = (const struct target*)data;

    LOG_DBG("Target at (%d, %d).", target->x, target->y);

    int target_index = target_mgmt_associate_target_by_proximity(target->x, target->y);
    if (target_index >= 0)
    {
        LOG_DBG("Associated target to target %d.", target_index);
        int retval = target_pool_update_target(&target_registry, target_index, target->x, target->y);
        if (retval)
        {
            LOG_ERR("Target %d failed to update, error %d.", target_index, retval);
        }
        else
        {
            LOG_DBG("Target %d updated.", target_index);
        }
    }
    else if (target_index == -ENOENT)
    {
        LOG_DBG("Adding new target to tracked targets.");
        target_index = target_pool_add_target(&target_registry, target->x, target->y);
        if (target_index < 0)
        {
            if (target_index == -ENOMEM)
            {
                LOG_WRN("Target pool is full; report was not added.");
            }
            else
            {
                LOG_ERR("Could not add new target: %d.", target_index);
            }
        }
        else
        {
            LOG_DBG("New target added.");
        }
    }
    else
    {
        LOG_ERR("Could not associate target, error %d.", target_index);
    }

    if (target_index >= 0 && target_index < CONFIG_MAX_TARGET_POOL_SIZE)
    {
        int retval = target_pool_lock(&target_registry);
        if (retval != 0)
        {
            LOG_ERR("Failed to lock target pool to update count state: %d.", retval);
            return;
        }

        struct target* checked_target = &target_registry.targets[target_index];

        if (checked_target->valid && !checked_target->counted)
        {
            if (target_mgmt_is_within_count_area(checked_target))
            {
                checked_target->counted = true;
                atomic_inc(&total_counted_targets);
                LOG_INF("Total counted targets: %u.", (size_t)atomic_get(&total_counted_targets));
            }
        }

        retval = target_pool_unlock(&target_registry);
        if (retval != 0)
        {
            LOG_ERR("Failed to unlock target pool after count update: %d.", retval);
            return;
        }
    }
}