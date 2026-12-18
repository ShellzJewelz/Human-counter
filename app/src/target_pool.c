#include <zephyr/kernel.h>
#include "target_pool.h"

static int target_pool_alloc(struct target_pool* targets);
static int target_pool_free(struct target_pool* target_registry, int target_index);
static inline int64_t target_pool_get_current_time(void);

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

    struct target* new_target;
    int new_target_index = target_pool_alloc(target_registry);
    if (new_target_index >= 0 && new_target_index < CONFIG_MAX_TARGET_POOL_SIZE)
    {
        new_target = &target_registry->targets[new_target_index];
        new_target->x = target_x;
        new_target->y = target_y;
        new_target->counted = false;
        new_target->last_seen = target_pool_get_current_time();
        new_target->valid = true;

        return new_target_index;
    }
    else
    {
        return -ENOMEM;
    }
}

int target_pool_remove_target(struct target_pool* target_registry, int target_index)
{
    if (target_registry == NULL || target_index < 0 || target_index >= CONFIG_MAX_TARGET_POOL_SIZE)
    {
        return -EINVAL;
    }
    
    int retval = target_pool_free(target_registry, target_index);
    if (retval == 0)
    {
        struct target* target = &target_registry->targets[target_index];
        memset(target, 0, sizeof(*target));
    }

    return retval;
}

int target_pool_update_target(struct target_pool* target_registry, int target_index, int16_t target_x, int16_t target_y)
{
    if (target_registry == NULL)
    {
        return -EINVAL;
    }

    if (target_index < 0 || target_index >= CONFIG_MAX_TARGET_POOL_SIZE)
    {
        return -EINVAL;
    }

    struct target* target = &target_registry->targets[target_index];

    if (!target->valid)
    {
        return -EINVAL;
    }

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

    int allocated_target_index;

    if (target_registry->target_count == CONFIG_MAX_TARGET_POOL_SIZE)
    {
        allocated_target_index = -ENOMEM;
    }
    else
    {
        bool allocated = false;
        
        for (int i = 0; i < CONFIG_MAX_TARGET_POOL_SIZE && !allocated; i++)
        {
            if (!target_registry->targets[i].valid)
            {
                allocated_target_index = i;
                allocated = true;
            }
        }

        if (allocated)
        {
            target_registry->target_count += 1;
        }
        else
        {
            allocated_target_index = -ENOMEM;
        }
    }

    return allocated_target_index;
}

static int target_pool_free(struct target_pool* target_registry, int target_index)
{
    if (target_registry == NULL)
    {
        return -EINVAL;
    }

    if (target_registry->targets[target_index].valid)
    {
        if (target_registry->target_count > 0)
        {
            target_registry->target_count -= 1;
        }
        else
        {
            target_registry->target_count = 0;
        }
    }
    else
    {
        return -EINVAL;
    }

    return 0;
}

static inline int64_t target_pool_get_current_time(void)
{
    // TODO: For now use system ticks in the future maybe use real time stamp
    return k_uptime_get();
}
