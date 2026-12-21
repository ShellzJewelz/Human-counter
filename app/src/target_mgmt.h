#ifndef TARGET_MGMT_H
#define TARGET_MGMT_H

/**
 * @brief Initialize target tracking and counting.
 *
 * Initializes the target pool, subscribes to radar reports, and schedules
 * periodic removal of expired targets.
 *
 * @return 0 on success.
 * @return A negative error propagated from target-pool, radar-subscription, or
 *         work-scheduling initialization.
 */
int target_mgmt_init(void);

#endif
