#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "radar_ctrl.h"
#include "target_pool.h"

LOG_MODULE_REGISTER(target_mgmt);

static size_t total_counted_targets;
static struct target_pool target_registry;

static int target_mgmt_associate_target_by_proximity(int16_t target_x, int16_t target_y);
static bool target_mgmt_is_within_radius(
    int16_t x1, int16_t y1, int16_t x2, int16_t y2, int16_t checked_radius);
static bool target_mgmt_is_within_count_area(const struct target *target);

#define TARGET_TIMEOUT_CHECK_SECONDS    (1)
#define TARGET_TIMEOUT_EXPIRED_SECONDS  (10)
static void target_mgmt_target_timeout_handler(struct k_work *work);
K_WORK_DELAYABLE_DEFINE(target_timeout_work, target_mgmt_target_timeout_handler);

static void target_mgmt_radar_notification_callback(int16_t x, int16_t y, int16_t res);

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
    total_counted_targets = 0;

    int retval;
    retval = target_pool_init(&target_registry);
    if (retval)
    {
        return retval;
    }

    retval = radar_ctrl_notification_subscribe(target_mgmt_radar_notification_callback);
    if (retval)
    {
        return retval;
    }

    retval = k_work_schedule(&target_timeout_work, K_SECONDS(TARGET_TIMEOUT_CHECK_SECONDS)); 

    return retval;
}

static int target_mgmt_associate_target_by_proximity(int16_t target_x, int16_t target_y)
{
    if (target_pool_lock(&target_registry) != 0)
    {
        return -EACCES;
    }

    bool found = false;
    int target_index = -1;

    for (int current_target_index = 0; current_target_index < CONFIG_MAX_TARGET_POOL_SIZE && !found; current_target_index++)
    {
        struct target* checked_target = &target_registry.targets[current_target_index];

        if (!checked_target->valid)
        {
            continue;
        }

        const int16_t checked_radius_mm = TARGET_ASSOCIATION_RADIUS_MM;
        bool is_within_checked_radius = target_mgmt_is_within_radius(
            checked_target->x, checked_target->y, target_x, target_y, checked_radius_mm);
        if (is_within_checked_radius)
        {
            target_index = current_target_index;
            found = true;
        }
    }

    if (target_pool_unlock(&target_registry) != 0)
    {
        return -EACCES;
    }

    return target_index;
}

static bool target_mgmt_is_within_radius(int16_t x1, int16_t y1, int16_t x2, int16_t y2, int16_t checked_radius)
{
    int32_t dx = (int32_t)x2 - x1;
    int32_t dy = (int32_t)y2 - y1;
    int32_t radius = checked_radius;

    return (dx * dx + dy * dy) <= (radius * radius);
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

    if (target_pool_lock(&target_registry) != 0)
    {
        return;
    }
    
    for (int current_target_index = 0; current_target_index < CONFIG_MAX_TARGET_POOL_SIZE; current_target_index++)
    {
        struct target* checked_target = &target_registry.targets[current_target_index];
        if (!checked_target->valid)
        {
            continue;
        }

        int64_t current_time = k_uptime_get();
        if (checked_target->last_seen + TARGET_TIMEOUT_EXPIRED_SECONDS * MSEC_PER_SEC <= current_time)
        {
            target_pool_remove_target(&target_registry, current_target_index);
        }
    }

    if (last_target_count != target_registry.target_count)
    {
        LOG_INF("Current Target Count: %d", target_registry.target_count);
    }

    last_target_count = target_registry.target_count;

    if (target_pool_unlock(&target_registry) != 0)
    {
        return;
    }

    k_work_schedule(&target_timeout_work, K_SECONDS(TARGET_TIMEOUT_CHECK_SECONDS)); 
}

static void target_mgmt_radar_notification_callback(int16_t x, int16_t y, int16_t res)
{
    LOG_DBG("Target at (%d, %d) @ %d", x, y, res);

    int target_index = target_mgmt_associate_target_by_proximity(x, y);
    if (target_index < 0)
    {
        LOG_DBG("Adding new target to tracked targets.");
        target_index = target_pool_add_target(&target_registry, x, y);
        if (target_index < 0)
        {
            LOG_ERR("Could not add new target, error %d.", target_index);
        }
        else
        {
            LOG_DBG("New target added.");
        }
    }
    else
    {
        LOG_DBG("Associated target to target %d.", target_index);
        int retval = target_pool_update_target(&target_registry, target_index, x, y);
        if (retval)
        {
            LOG_ERR("Target %d failed to update, error %d.", target_index, retval);
        }
        else
        {
            LOG_DBG("Target %d updated.", target_index);
        }
    }

    if (target_index >= 0 && target_index < CONFIG_MAX_TARGET_POOL_SIZE)
    {
        if (target_pool_lock(&target_registry) != 0)
        {
            return;
        }

        struct target* checked_target = &target_registry.targets[target_index];

        if (checked_target->valid && !checked_target->counted)
        {
            if (target_mgmt_is_within_count_area(checked_target))
            {
                checked_target->counted = true;
                total_counted_targets++;
                LOG_INF("Total Counted Tragets: %d", total_counted_targets);
            }
        }

        if (target_pool_unlock(&target_registry) != 0)
        {
            return;
        }
    }
}