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

int target_pool_init(struct target_pool* target_registry);
int target_pool_add_target(struct target_pool* target_registry, int16_t target_x, int16_t target_y);
int target_pool_remove_target(struct target_pool* target_registry, int target_index);
int target_pool_update_target(struct target_pool* target_registry, int target_index, int16_t target_x, int16_t target_y);

int target_pool_lock(struct target_pool* target_registry);
int target_pool_unlock(struct target_pool* target_registry);

#endif 