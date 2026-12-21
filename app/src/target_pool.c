#include <zephyr/logging/log.h>

#include "target_pool.h"

LOG_MODULE_REGISTER(target_pool, CONFIG_TARGET_POOL_LOG_LEVEL);

/**
 * @brief Allocate an unused target-pool slot.
 *
 * @param targets Target pool instance.
 *
 * @return Allocated slot index.
 * @return -ENOMEM if no slot is available.
 * @return -EINVAL if targets is NULL.
 * @return -EACCES if the pool cannot be locked or unlocked.
 */
static int target_pool_alloc(struct target_pool* targets);

/**
 * @brief Update the target count when a valid slot is removed.
 *
 * @param target_registry Target pool instance.
 * @param target_index Index of the slot to free.
 *
 * @return 0 on success.
 * @return -EINVAL if the pool is NULL or the slot is not in use.
 * @return -EACCES if the pool cannot be locked or unlocked.
 */
static int target_pool_free(struct target_pool* target_registry, int target_index);

/**
 * @brief Get the current system uptime for target timestamps.
 *
 * @return Uptime in milliseconds.
 */
static inline int64_t target_pool_get_current_time(void);

int target_pool_init(struct target_pool* target_registry)
{
    if (target_registry == NULL)
    {
        return -EINVAL;
    }

    memset(target_registry, 0, sizeof(*target_registry));

    if (k_mutex_init(&target_registry->lock) != 0)
    {
        LOG_ERR("Failed to initialize target pool lock.");
        return -EACCES;
    }

    return 0;
}

int target_pool_add_target(struct target_pool* target_registry, int16_t target_x, int16_t target_y)
{
    if (target_registry == NULL)
    {
        return -EINVAL;
    }

    if (target_pool_lock(target_registry) != 0)
    {
        LOG_ERR("Failed to lock target pool.");
        return -EACCES;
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
    }
    else
    {
        new_target_index = -ENOMEM;
    }

    if (target_pool_unlock(target_registry) != 0)
    {
        LOG_ERR("Failed to unlock target pool.");
        return -EACCES;
    }

    return new_target_index;
}

int target_pool_remove_target(struct target_pool* target_registry, int target_index)
{
    if (target_registry == NULL || target_index < 0 || target_index >= CONFIG_MAX_TARGET_POOL_SIZE)
    {
        return -EINVAL;
    }

    if (target_pool_lock(target_registry) != 0)
    {
        LOG_ERR("Failed to lock target pool.");
        return -EACCES;
    }
    
    int retval = target_pool_free(target_registry, target_index);
    if (retval == 0)
    {
        struct target* target = &target_registry->targets[target_index];
        memset(target, 0, sizeof(*target));
    }

    if (target_pool_unlock(target_registry) != 0)
    {
        LOG_ERR("Failed to unlock target pool.");
        return -EACCES;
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

    if (target_pool_lock(target_registry) != 0)
    {
        LOG_ERR("Failed to lock target pool.");
        return -EACCES;
    }

    int retval = 0;
    struct target* target = &target_registry->targets[target_index];

    if (target->valid)
    {
        target->x = target_x;
        target->y = target_y;
        target->last_seen = target_pool_get_current_time();
    }
    else
    {
        retval = -EINVAL;
    }

    if (target_pool_unlock(target_registry) != 0)
    {
        LOG_ERR("Failed to unlock target pool.");
        return -EACCES;
    }

    return retval;
}

int target_pool_lock(struct target_pool* target_registry)
{
    if (target_registry == NULL)
    {
        return -EINVAL;
    }

    return k_mutex_lock(&target_registry->lock, K_FOREVER);
}

int target_pool_unlock(struct target_pool* target_registry)
{
    if (target_registry == NULL)
    {
        return -EINVAL;
    }

    return k_mutex_unlock(&target_registry->lock);
}

static int target_pool_alloc(struct target_pool* target_registry)
{
    if (target_registry == NULL)
    {
        return -EINVAL;
    }

    if (target_pool_lock(target_registry) != 0)
    {
        LOG_ERR("Failed to lock target pool.");
        return -EACCES;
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

    if (target_pool_unlock(target_registry) != 0)
    {
        LOG_ERR("Failed to unlock target pool.");
        return -EACCES;
    }

    return allocated_target_index;
}

static int target_pool_free(struct target_pool* target_registry, int target_index)
{
    if (target_registry == NULL)
    {
        return -EINVAL;
    }

    if (target_pool_lock(target_registry) != 0)
    {
        LOG_ERR("Failed to lock target pool.");
        return -EACCES;
    }

    int retval = 0;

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
        retval = -EINVAL;
    }

    if (target_pool_unlock(target_registry) != 0)
    {
        LOG_ERR("Failed to unlock target pool.");
        return -EACCES;
    }

    return retval;
}

static inline int64_t target_pool_get_current_time(void)
{
    // TODO: For now use system ticks in the future maybe use real time stamp
    return k_uptime_get();
}
