#ifndef RADAR_CTRL_H
#define RADAR_CTRL_H

enum radar_event
{
    RADAR_EVENT_TARGET_REPORT,
    RADAR_EVENT_POWERED_ON,
    RADAR_EVENT_POWERED_OFF,
    RADER_EVENT_BLUETOOTH_SETUP
};

typedef void (*radar_callback_t)(int32_t event, const void* data, size_t data_size);

int radar_ctrl_init(void);
int radar_ctrl_power_on(void);
int radar_ctrl_power_off(void);
int radar_ctrl_notification_subscribe(radar_callback_t callback);
int radar_ctrl_notification_unsubscribe(radar_callback_t callback);
int radar_ctrl_turn_on_bluetooth(void);
int radar_ctrl_turn_off_bluetooth(void);

#endif