#ifndef TARGETS_MGMT_H
#define TARGETS_MGMT_H

void targets_mgmt_init(void);
int targets_mgmt_add_target(int16_t target_x, int16_t target_y);
int targets_mgmt_remove_target(int target_index);
int targets_mgmt_associate_target_by_proximity(int16_t target_x, int16_t target_y);
int targets_mgmt_update_target(int target_index, int16_t target_new_x, int16_t target_new_y);

#endif 