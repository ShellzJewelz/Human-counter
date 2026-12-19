#ifndef _LD2450_H_
#define _LD2450_H_

#include <stdint.h>

#define LD2450_MAX_TARGETS                (3)

#define LD2450_CMD_ENABLE_CONFIG          (0x00FF)
#define LD2450_CMD_END_CONFIG             (0x00FE)
#define LD2450_CMD_SINGLE_TARGET          (0x0080)
#define LD2450_CMD_MULTI_TARGET           (0x0090)
#define LD2450_CMD_GET_TRACKING_MODE      (0x0091)
#define LD2450_CMD_GET_FIRMWARE_VERSION   (0x00A0)
#define LD2450_CMD_SET_BAUDRATE           (0x00A1)
#define LD2450_CMD_FACTORY_RESET          (0x00A2)
#define LD2450_CMD_RESTART_MODULE         (0x00A3)
#define LD2450_CMD_BLUETOOTH_SETUP        (0x00A4)
#define LD2450_CMD_GET_MAC_ADDRESS        (0x00A5)
#define LD2450_CMD_GET_ZONE_CONFIG        (0x00C1)
#define LD2450_CMD_SET_ZONE_CONFIG        (0x00C2)

enum ld2450_baudrate_index
{
    LD2450_BAUDRATE_9600 = 0x0001,
    LD2450_BAUDRATE_19200,
    LD2450_BAUDRATE_38400,
    LD2450_BAUDRATE_57600,
    LD2450_BAUDRATE_115200,
    LD2450_BAUDRATE_230400,
    LD2450_BAUDRATE_256000,
    LD2450_BAUDRATE_460800
};

struct ld2450_zone_config 
{
	uint16_t filter;
	struct 
    {
		int16_t x1;
		int16_t y1;
		int16_t x2;
		int16_t y2;
	} zone[3];
};

struct ld2450_target
{
    bool valid;

    int16_t x_mm;
    int16_t y_mm;
    int16_t speed_cmps;

    uint16_t resolution_mm;
};

struct ld2450_report
{
    struct ld2450_target targets[LD2450_MAX_TARGETS];
};

enum ld2450_ack_result 
{
    LD2450_ACK_SUCCESS = 0,
    LD2450_ACK_FAILURE,
};

struct ld2450_command_ack 
{
    uint16_t command;
    enum ld2450_ack_result result;

    union 
    {
        struct 
        {
            uint16_t protocol_version;
            uint16_t buffer_size;
        } enable_config;

        uint16_t tracking_mode;

        struct 
        {
            uint16_t firmware_type;
            uint16_t major;
            uint32_t minor;
            uint16_t patch;
        } firmware;

        struct 
        {
            uint8_t type;
            uint8_t addr[6];
        } mac;

        struct ld2450_zone_config zone;
    };
};

enum ld2450_event_type
{
    LD2450_EVENT_REPORT,
    LD2450_EVENT_COMMAND_ACK
};

struct ld2450_event
{
    enum ld2450_event_type type;
	union ld2450_event_data 
    {
        struct ld2450_report report;
		struct ld2450_command_ack ack;
	} data;
};

typedef void (*ld2450_event_callback_t)(const struct device* dev, struct ld2450_event* evt);

struct ld2450_driver_api 
{
    int (*enable_config)(const struct device* dev);
    int (*end_config)(const struct device* dev);
    int (*single_target)(const struct device* dev);
    int (*multi_target)(const struct device* dev);
    int (*get_tracking_mode)(const struct device* dev);
    int (*get_firmware_version)(const struct device* dev);
    int (*set_baudrate)(const struct device* dev, enum ld2450_baudrate_index baudrate_index);
    int (*factory_reset)(const struct device* dev);
    int (*restart)(const struct device* dev);
    int (*set_bluetooth)(const struct device* dev, bool enable);
    int (*get_mac_addr)(const struct device* dev);
    int (*get_zone_config)(const struct device* dev);
    int (*set_zone_config)(const struct device* dev, const struct ld2450_zone_config* config);
    int (*event_callback_set)(const struct device* dev, ld2450_event_callback_t callback);
};

static inline int ld2450_cmd_enable_config(const struct device* dev)
{
    const struct ld2450_driver_api* api = dev->api;

    return api->enable_config(dev);    
}

static inline int ld2450_cmd_end_config(const struct device* dev)
{
    const struct ld2450_driver_api* api = dev->api;

    return api->end_config(dev);    
}

static inline int ld2450_cmd_single_target(const struct device* dev)
{
    const struct ld2450_driver_api* api = dev->api;

    return api->single_target(dev);    
}

static inline int ld2450_cmd_multi_target(const struct device* dev)
{
    const struct ld2450_driver_api* api = dev->api;

    return api->multi_target(dev);    
}

static inline int ld2450_cmd_get_tracking_mode(const struct device* dev)
{
    const struct ld2450_driver_api* api = dev->api;

    return api->get_tracking_mode(dev);    
}

static inline int ld2450_cmd_get_firmware_version(const struct device* dev)
{
    const struct ld2450_driver_api* api = dev->api;

    return api->get_firmware_version(dev);    
}

static inline int ld2450_cmd_set_baudrate(const struct device* dev, enum ld2450_baudrate_index baudrate_index)
{
    const struct ld2450_driver_api* api = dev->api;

    return api->set_baudrate(dev, baudrate_index);    
}

static inline int ld2450_cmd_factory_reset(const struct device* dev)
{
    const struct ld2450_driver_api* api = dev->api;

    return api->factory_reset(dev);    
}

static inline int ld2450_cmd_restart(const struct device* dev)
{
    const struct ld2450_driver_api* api = dev->api;

    return api->restart(dev);    
}

static inline int ld2450_cmd_set_bluetooth(const struct device* dev, bool enable)
{
    const struct ld2450_driver_api* api = dev->api;

    return api->set_bluetooth(dev, enable);    
}

static inline int ld2450_cmd_get_mac_addr(const struct device* dev)
{
    const struct ld2450_driver_api* api = dev->api;

    return api->get_mac_addr(dev);    
}

static inline int ld2450_cmd_get_zone_config(const struct device* dev)
{
    const struct ld2450_driver_api* api = dev->api;

    return api->get_zone_config(dev);    
}

static inline int ld2450_cmd_set_zone_config(const struct device* dev, const struct ld2450_zone_config* config)
{
    const struct ld2450_driver_api* api = dev->api;

    return api->set_zone_config(dev, config);    
}

static inline int ld2450_event_callback_set(const struct device* dev, ld2450_event_callback_t callback)
{
    const struct ld2450_driver_api* api = dev->api;

    return api->event_callback_set(dev, callback);  
}
#endif // _LD2450_H_