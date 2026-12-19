#ifndef RADAR_CTRL_H
#define RADAR_CTRL_H

int radar_ctrl_init(void);
int radar_ctrl_notification_subscribe(void (*notification_callback)(int16_t x, int16_t y, int16_t resolution));
int radar_ctrl_notification_unsubscribe(void);
int radar_ctrl_turn_on_bluetooth(void);
int radar_ctrl_turn_off_bluetooth(void);

#endif