#include <zephyr/kernel.h>

struct target 
{
    int16_t x;
    int16_t y;
    int16_t v_x;
    int16_t v_y;
    bool counted;
    int64_t last_seen;
};

static int tracked_targets_count;
static struct target tracked_targets[CONFIG_MAX_TRACKED_TARGETS];

static int targets_mgmt_alloc(void);
static void targets_mgmt_free(void);
static inline int64_t targets_mgmt_get_current_time(void);
static bool targets_mgmt_is_within_radius(
    int16_t x1, int16_t y1, int16_t x2, int16_t y2, int16_t checked_radius);

void targets_mgmt_init(void)
{
    tracked_targets_count = 0;
    memset(&tracked_targets, 0, sizeof(tracked_targets));
}

int targets_mgmt_add_target(int16_t target_x, int16_t target_y)
{
    struct target new_target;

    memset(&new_target, 0, sizeof(new_target));

    new_target.x = target_x;
    new_target.y = target_y;
    new_target.counted = false;
    new_target.last_seen = targets_mgmt_get_current_time();

    int new_target_index = targets_mgmt_alloc();
    if (new_target_index >= 0)
    {
        memcpy(&tracked_targets[new_target_index], &new_target, sizeof(new_target));
        return 0;
    }
    else
    {
        return -ENOMEM;
    }
}

int targets_mgmt_remove_target(int target_index)
{
    if (target_index < 0 || target_index > CONFIG_MAX_TRACKED_TARGETS)
    {
        return -EINVAL;
    }

    if (target_index >= tracked_targets_count)
    {
        return -EINVAL;
    } 

    bool more_than_one_tracked_target = tracked_targets_count > 1;
    bool not_removing_last_target_in_list = tracked_targets_count - 1 == target_index;

    if (more_than_one_tracked_target && not_removing_last_target_in_list)
    {
        // Swap last target with the one currently being removed
        struct target* target_being_removed = &tracked_targets[target_index];
        struct target* last_target_in_list = &tracked_targets[tracked_targets_count - 1];
        memcpy(target_being_removed, last_target_in_list, sizeof(*target_being_removed));
    }
    
    targets_mgmt_free();

    return 0;
}

int targets_mgmt_associate_target_by_proximity(int16_t target_x, int16_t target_y)
{
    for (int current_target_index = 0; current_target_index < tracked_targets_count; current_target_index++)
    {
        struct target* checked_target = &tracked_targets[current_target_index];
        int16_t checked_radius_mm = CONFIG_TARGET_ASSOCIATION_RADIUS_CM * 10;
        bool is_within_checked_radius = targets_mgmt_is_within_radius(
            checked_target->x, checked_target->y, target_x, target_y, checked_radius_mm);
        if (is_within_checked_radius)
        {
            return current_target_index;
        }
    }

    return -1;
}

int targets_mgmt_update_target(int target_index, int16_t target_new_x, int16_t target_new_y)
{
    if (target_index < 0 || target_index >= tracked_targets_count)
    {
        return -EINVAL;
    }

    struct target* target = &tracked_targets[target_index];
    target->x = target_new_x;
    target->y = target_new_y;
    target->last_seen = targets_mgmt_get_current_time();

    return 0;
}

static int targets_mgmt_alloc(void)
{
    int allocated_target_index = tracked_targets_count;

    if (allocated_target_index == CONFIG_MAX_TRACKED_TARGETS)
    {
        allocated_target_index = -ENOMEM;
    }
    else
    {
        tracked_targets_count += 1;
    }

    return allocated_target_index;
}

static void targets_mgmt_free(void)
{
    if (tracked_targets_count > 0)
    {
        tracked_targets_count -= 1;
    }
    else
    {
        tracked_targets_count = 0;
    }
}

static inline int64_t targets_mgmt_get_current_time(void)
{
    // TODO: For now use system ticks in the future maybe use real time stamp
    return k_uptime_get();
}

bool targets_mgmt_is_within_radius(int16_t x1, int16_t y1, int16_t x2, int16_t y2, int16_t checked_radius)
{
    int32_t dx = (int32_t)x2 - x1;
    int32_t dy = (int32_t)y2 - y1;
    int32_t radius = checked_radius;

    return (dx * dx + dy * dy) <= (radius * radius);
}
