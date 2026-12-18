#include <zephyr/kernel.h>
#include "target_pool.h"

static int target_pool_alloc(struct target_pool* targets);
static int target_pool_free(struct target_pool* targets);
static inline int64_t target_pool_get_current_time(void);
static bool target_pool_is_within_radius(
    int16_t x1, int16_t y1, int16_t x2, int16_t y2, int16_t checked_radius);

int target_pool_init(struct target_pool* target_registry)
{
    if (target_registry == NULL)
    {
        return -EINVAL;
    }

    memset(target_registry, 0, sizeof(*target_registry));

    return 0;
}

int target_pool_add_target(struct target_pool* target_registry, int16_t target_x, int16_t target_y)
{
    if (target_registry == NULL)
    {
        return -EINVAL;
    }

    struct target new_target;

    memset(&new_target, 0, sizeof(new_target));

    new_target.x = target_x;
    new_target.y = target_y;
    new_target.counted = false;
    new_target.last_seen = target_pool_get_current_time();

    int new_target_index = target_pool_alloc(target_registry);
    if (new_target_index >= 0)
    {
        memcpy(&target_registry->targets[new_target_index], &new_target, sizeof(new_target));
        return 0;
    }
    else
    {
        return new_target_index;
    }
}

int target_pool_remove_target(struct target_pool* target_registry, int target_index)
{
    if (target_registry == NULL || target_index < 0 || target_index > CONFIG_MAX_TRACKED_TARGETS)
    {
        return -EINVAL;
    }

    if (target_index >= target_registry->target_count)
    {
        return -EINVAL;
    } 

    bool more_than_one_tracked_target = target_registry->target_count > 1;
    bool not_removing_last_target_in_list = target_registry->target_count - 1 == target_index;

    if (more_than_one_tracked_target && not_removing_last_target_in_list)
    {
        // Swap last target with the one currently being removed
        struct target* target_being_removed = &target_registry->targets[target_index];
        struct target* last_target_in_list = &target_registry->targets[target_registry->target_count - 1];
        memcpy(target_being_removed, last_target_in_list, sizeof(*target_being_removed));
    }
    
    return target_pool_free(target_registry);
}

int target_pool_associate_target_by_proximity(struct target_pool* target_registry, int16_t target_x, int16_t target_y)
{
    if (target_registry == NULL)
    {
        return -EINVAL;
    }

    for (int current_target_index = 0; current_target_index < target_registry->target_count; current_target_index++)
    {
        struct target* checked_target = &target_registry->targets[current_target_index];
        int16_t checked_radius_mm = CONFIG_TARGET_ASSOCIATION_RADIUS_CM * 10;
        bool is_within_checked_radius = target_pool_is_within_radius(
            checked_target->x, checked_target->y, target_x, target_y, checked_radius_mm);
        if (is_within_checked_radius)
        {
            return current_target_index;
        }
    }

    return -1;
}

int target_pool_update_target(struct target_pool* target_registry, int target_index, int16_t target_x, int16_t target_y)
{
    if (target_registry == NULL)
    {
        return -EINVAL;
    }

    if (target_index < 0 || target_index >= target_registry->target_count)
    {
        return -EINVAL;
    }

    struct target* target = &target_registry->targets[target_index];
    target->x = target_x;
    target->y = target_y;
    target->last_seen = target_pool_get_current_time();

    return 0;
}

static int target_pool_alloc(struct target_pool* target_registry)
{
    if (target_registry == NULL)
    {
        return -EINVAL;
    }

    int allocated_target_index = target_registry->target_count;

    if (allocated_target_index == CONFIG_MAX_TRACKED_TARGETS)
    {
        allocated_target_index = -ENOMEM;
    }
    else
    {
        target_registry->target_count += 1;
    }

    return allocated_target_index;
}

static int target_pool_free(struct target_pool* target_registry)
{
    if (target_registry == NULL)
    {
        return -EINVAL;
    }

    if (target_registry->target_count > 0)
    {
        target_registry->target_count -= 1;
    }
    else
    {
        target_registry->target_count = 0;
    }

    return 0;
}

static inline int64_t target_pool_get_current_time(void)
{
    // TODO: For now use system ticks in the future maybe use real time stamp
    return k_uptime_get();
}

bool target_pool_is_within_radius(int16_t x1, int16_t y1, int16_t x2, int16_t y2, int16_t checked_radius)
{
    int32_t dx = (int32_t)x2 - x1;
    int32_t dy = (int32_t)y2 - y1;
    int32_t radius = checked_radius;

    return (dx * dx + dy * dy) <= (radius * radius);
}
