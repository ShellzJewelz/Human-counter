#ifndef TARGET_POOL_H
#define TARGET_POOL_H

#include <zephyr/kernel.h>

struct target 
{
    bool valid;
    int16_t x;
    int16_t y;
    int16_t v_x;
    int16_t v_y;
    bool counted;
    int64_t last_seen;
};

struct target_pool
{
    struct k_mutex lock;
    int target_count;
    struct target targets[CONFIG_MAX_TARGET_POOL_SIZE];
};

/**
 * @brief Initialize a target pool and its lock.
 *
 * @param target_registry Target pool instance.
 *
 * @return 0 on success.
 * @return -EINVAL if target_registry is NULL.
 * @return -EACCES if the pool lock cannot be initialized.
 */
int target_pool_init(struct target_pool* target_registry);

/**
 * @brief Add a target to the pool.
 *
 * @param target_registry Target pool instance.
 * @param target_x Target x coordinate in millimeters.
 * @param target_y Target y coordinate in millimeters.
 *
 * @return The allocated target index on success.
 * @return -EINVAL if target_registry is NULL.
 * @return -ENOMEM if the pool has no available slots.
 * @return -EACCES if the pool cannot be locked or unlocked.
 */
int target_pool_add_target(struct target_pool* target_registry, int16_t target_x, int16_t target_y);

/**
 * @brief Remove a target from the pool and clear its slot.
 *
 * @param target_registry Target pool instance.
 * @param target_index Index of the target to remove.
 *
 * @return 0 on success.
 * @return -EINVAL if an argument is invalid or the slot is not in use.
 * @return -EACCES if the pool cannot be locked or unlocked.
 */
int target_pool_remove_target(struct target_pool* target_registry, int target_index);

/**
 * @brief Update the position and last-seen time of a tracked target.
 *
 * @param target_registry Target pool instance.
 * @param target_index Index of the target to update.
 * @param target_x New x coordinate in millimeters.
 * @param target_y New y coordinate in millimeters.
 *
 * @return 0 on success.
 * @return -EINVAL if an argument is invalid or the slot is not in use.
 * @return -EACCES if the pool cannot be locked or unlocked.
 */
int target_pool_update_target(struct target_pool* target_registry, int target_index, int16_t target_x, int16_t target_y);

/**
 * @brief Lock a target pool for access.
 *
 * @param target_registry Target pool instance.
 *
 * @return 0 on success.
 * @return -EINVAL if target_registry is NULL.
 * @return A negative error returned by Zephyr's mutex lock.
 */
int target_pool_lock(struct target_pool* target_registry);

/**
 * @brief Unlock a target pool.
 *
 * @param target_registry Target pool instance.
 *
 * @return 0 on success.
 * @return -EINVAL if target_registry is NULL.
 * @return A negative error returned by Zephyr's mutex unlock.
 */
int target_pool_unlock(struct target_pool* target_registry);

#endif 