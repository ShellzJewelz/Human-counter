#include <zephyr/device.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/ring_buffer.h>

#include "ld2450.h"

LOG_MODULE_REGISTER(ld2450, CONFIG_LD2450_LOG_LEVEL);

#define DT_DRV_COMPAT hlk_ld2450

#define LD2450_UART_RX_BUF_COUNT          (2)
#define LD2450_UART_RX_BUF_SIZE           (64)
#define LD2450_UART_RX_TIMEOUT_US         (5000)
#define LD2450_RING_BUF_SIZE              (512)
#define LD2450_RX_WORK_BUF_SIZE           (32)

#define LD2450_UART_TX_TIMEOUT_US         (100000)

#define LD2450_FRAME_SIZE                 (64)

#define LD2450_REPORT_SIZE                (30)
#define LD2450_REPORT_HEADER_SIZE         (4)
#define LD2450_REPORT_TAIL_SIZE           (2)

#define LD2450_COMMAND_HEADER_SIZE        (4)
#define LD2450_COMMAND_LENGTH_SIZE        (2)
#define LD2450_COMMAND_TAIL_SIZE          (4)

#define LD2450_COMMAND_MAX_LEN            (38)
#define LD2450_TX_QUEUE_ITEM_COUNT        (8)

#define LD2450_EVENT_QUEUE_ITEM_COUNT     (16)

#define LD2450_TARGET_SIZE                (8)

#define LD2450_CMD_PRM_CONFIG_ENABLED     (0x0001)
#define LD2450_CMD_PRM_GET_MAC_ADDRESS    (0x0001)
#define LD2450_CMD_PRM_BLUETOOTH_ENABLED  (0x0001)
#define LD2450_CMD_PRM_BLUETOOTH_DISABLED (0x0000)

BUILD_ASSERT(LD2450_REPORT_SIZE <= LD2450_FRAME_SIZE);

static const uint8_t ld2450_report_header[LD2450_REPORT_HEADER_SIZE] = { 0xAA, 0xFF, 0x03, 0x00 };
static const uint8_t ld2450_command_header[LD2450_COMMAND_HEADER_SIZE] = { 0xFD, 0xFC, 0xFB, 0xFA };
static const uint8_t ld2450_report_tail[LD2450_REPORT_TAIL_SIZE] = { 0x55, 0xCC };
static const uint8_t ld2450_command_tail[LD2450_COMMAND_TAIL_SIZE] = { 0x04, 0x03, 0x02, 0x01 };

enum ld2450_parser_state
{
    LD2450_PARSER_IDLE,
    LD2450_PARSER_REPORT,
    LD2450_PARSER_COMMAND_ACK
};

struct ld2450_parser
{
    uint8_t frame[LD2450_FRAME_SIZE];
    enum ld2450_parser_state state;
    size_t pos;
    size_t expected_len;
};

struct ld2450_tx_item 
{
    uint8_t data[LD2450_COMMAND_MAX_LEN];
    uint8_t len;
};

struct ld2450_config
{
    const struct device* uart;
};

struct ld2450_data
{
    const struct device* dev;

    uint8_t uart_rx_buf[LD2450_UART_RX_BUF_COUNT][LD2450_UART_RX_BUF_SIZE];
    uint8_t next_rx_buf;

    struct ring_buf rx_ring_buf;
    uint8_t ring_buf_buf[LD2450_RING_BUF_SIZE];
    struct k_work rx_work;
    struct ld2450_parser parser;

    struct k_msgq tx_queue;
    uint8_t tx_queue_buf[LD2450_TX_QUEUE_ITEM_COUNT * sizeof(struct ld2450_tx_item)];
    struct k_work tx_work;
    struct ld2450_tx_item current_tx;
    atomic_t tx_in_progress;

    atomic_ptr_t callback;
    struct k_msgq event_queue;
    uint8_t event_queue_buf[LD2450_EVENT_QUEUE_ITEM_COUNT * sizeof(struct ld2450_event)];
    struct k_work event_work;
};

static int ld2450_init(const struct device* dev);
static void ld2450_uart_callback(const struct device* dev, struct uart_event* evt, void* user_data);
static void ld2450_rx_work_handler(struct k_work* work);
static void ld2450_parser_feed(struct ld2450_data* data, const uint8_t* buf, size_t len);
static inline void ld2450_parser_reset(struct ld2450_parser* parser);
static void ld2450_process_report(struct ld2450_data* data, const uint8_t* frame);
static void ld2450_decode_report(const uint8_t* frame, struct ld2450_report* report);
static void ld2450_decode_target(const uint8_t* buf, struct ld2450_target* target);
static void ld2450_process_command_ack(struct ld2450_data* data, const uint8_t* frame);
static int ld2450_decode_command_ack(
    const uint8_t* frame, size_t frame_len, struct ld2450_command_ack* ack);
static int ld2450_build_command(
    struct ld2450_tx_item* item, uint16_t command, const uint8_t* params, size_t params_len);
static int ld2450_queue_command(
    struct ld2450_data* data, uint16_t command, const uint8_t* params, size_t params_len);
static int ld2450_queue_command_u16(struct ld2450_data* data, uint16_t command, uint16_t value);
static void ld2450_tx_work_handler(struct k_work* work);
static inline void ld2450_tx_drop_current(struct ld2450_data* data);
static void ld2450_event_notify(struct ld2450_data* data, struct ld2450_event* evt);
static void ld2450_event_work_handler(struct k_work* work);

static int ld2450_cmd_enable_config_impl(const struct device* dev);
static int ld2450_cmd_end_config_impl(const struct device* dev);
static int ld2450_cmd_single_target_impl(const struct device* dev);
static int ld2450_cmd_multi_target_impl(const struct device* dev);
static int ld2450_cmd_get_tracking_mode_impl(const struct device* dev);
static int ld2450_cmd_get_firmware_version_impl(const struct device* dev);
static int ld2450_cmd_set_baudrate_impl(const struct device* dev, enum ld2450_baudrate_index baudrate_index);
static int ld2450_cmd_factory_reset_impl(const struct device* dev);
static int ld2450_cmd_restart_impl(const struct device* dev);
static int ld2450_cmd_set_bluetooth_impl(const struct device* dev, bool enable);
static int ld2450_cmd_get_mac_addr_impl(const struct device* dev);
static int ld2450_cmd_get_zone_config_impl(const struct device* dev);
static int ld2450_cmd_set_zone_config_impl(const struct device* dev, const struct ld2450_zone_config* config);
static int ld2450_event_callback_set_impl(const struct device* dev, ld2450_event_callback_t callback);

static const struct ld2450_driver_api ld2450_api = 
{
	.enable_config = ld2450_cmd_enable_config_impl,
	.end_config = ld2450_cmd_end_config_impl,
	.single_target = ld2450_cmd_single_target_impl,
	.multi_target = ld2450_cmd_multi_target_impl,
	.get_tracking_mode = ld2450_cmd_get_tracking_mode_impl,
	.get_firmware_version = ld2450_cmd_get_firmware_version_impl,
	.set_baudrate = ld2450_cmd_set_baudrate_impl,
	.factory_reset = ld2450_cmd_factory_reset_impl,
	.restart = ld2450_cmd_restart_impl,
	.set_bluetooth = ld2450_cmd_set_bluetooth_impl,
	.get_mac_addr = ld2450_cmd_get_mac_addr_impl,
	.get_zone_config = ld2450_cmd_get_zone_config_impl,
	.set_zone_config = ld2450_cmd_set_zone_config_impl,
    .event_callback_set = ld2450_event_callback_set_impl
};

static int ld2450_init(const struct device* dev)
{
    const struct ld2450_config* config = dev->config;
    struct ld2450_data* data = dev->data;
    data->dev = dev;

    if (!device_is_ready(config->uart))
    {
        LOG_ERR("UART device not ready");
        return -ENODEV;
    }

    ring_buf_init(&data->rx_ring_buf, sizeof(data->ring_buf_buf), data->ring_buf_buf);
    k_work_init(&data->rx_work, ld2450_rx_work_handler);

    k_msgq_init(&data->tx_queue, data->tx_queue_buf, 
        sizeof(struct ld2450_tx_item), LD2450_TX_QUEUE_ITEM_COUNT);
    k_work_init(&data->tx_work, ld2450_tx_work_handler);
    data->tx_in_progress = ATOMIC_INIT(false);

    data->callback = ATOMIC_PTR_INIT(NULL);
    k_msgq_init(&data->event_queue, data->event_queue_buf, 
        sizeof(struct ld2450_event), LD2450_EVENT_QUEUE_ITEM_COUNT);
    k_work_init(&data->event_work, ld2450_event_work_handler);

    int ret;

    ret = uart_callback_set(config->uart, ld2450_uart_callback, data);

    if (ret)
    {
        LOG_ERR("UART callback setup failed (%d)", ret);
        return ret;
    }   
    
    ret = uart_rx_enable(config->uart, data->uart_rx_buf[0], 
        sizeof(data->uart_rx_buf[0]), LD2450_UART_RX_TIMEOUT_US);

    if (ret)
    {
        LOG_ERR("UART RX enable failed (%d)", ret);
        return ret;
    }

    return 0;
}

static void ld2450_uart_callback(const struct device* dev, struct uart_event* evt, void* user_data)
{
    struct ld2450_data* data = user_data;

    switch (evt->type)
    {
    case UART_RX_RDY:
    {
        uint32_t written = ring_buf_put(&data->rx_ring_buf, &evt->data.rx.buf[evt->data.rx.offset], evt->data.rx.len);

        if (written != evt->data.rx.len)
        {
            LOG_WRN("RX ring overflow");
        }

        k_work_submit(&data->rx_work);

        break;
    }
    
    case UART_RX_BUF_REQUEST:
        data->next_rx_buf = (data->next_rx_buf + 1) % LD2450_UART_RX_BUF_COUNT;
        uart_rx_buf_rsp(dev, data->uart_rx_buf[data->next_rx_buf], sizeof(data->uart_rx_buf[data->next_rx_buf]));
        break;

    case UART_RX_DISABLED:
        uart_rx_enable(dev, data->uart_rx_buf[0], sizeof(data->uart_rx_buf[0]), LD2450_UART_RX_TIMEOUT_US);
        break;

    case UART_RX_STOPPED:
        LOG_ERR("UART RX stopped: reason %d", evt->data.rx_stop.reason);
        break;

    case UART_TX_DONE:
        atomic_set(&data->tx_in_progress, (atomic_t)false);
        k_work_submit(&data->tx_work);
        break;

    case UART_TX_ABORTED:
        data->tx_in_progress = false;
        k_work_submit(&data->tx_work);
        break;

    default:
        break;
    }
}

static void ld2450_rx_work_handler(struct k_work* work)
{
    struct ld2450_data* data = CONTAINER_OF(work, struct ld2450_data, rx_work);

    uint8_t buf[LD2450_RX_WORK_BUF_SIZE];
    uint32_t len;

    while ((len = ring_buf_get(&data->rx_ring_buf, buf, sizeof(buf))) > 0)
    {
        ld2450_parser_feed(data, buf, len);
    }
}

static void ld2450_parser_feed(struct ld2450_data* data, const uint8_t* buf, size_t len)
{
    while (len)
    {
        uint8_t byte = *buf;

        switch(data->parser.state)
        {
            case LD2450_PARSER_IDLE:
            {
                if (byte == ld2450_report_header[0]) 
                {
                    data->parser.state = LD2450_PARSER_REPORT;
                    data->parser.pos = 1;
                    data->parser.frame[0] = byte;
                    len--;
                    buf++;
                }
                else if (byte == ld2450_command_header[0]) 
                {
                    data->parser.state = LD2450_PARSER_COMMAND_ACK;
                    data->parser.pos = 1;
                    data->parser.frame[0] = byte;
                    len--;
                    buf++;
                } 
                else 
                {
                    len--;
                    buf++;
                }
            }
            break;

            case LD2450_PARSER_REPORT:
            {
                if (data->parser.pos < LD2450_REPORT_HEADER_SIZE)
                {
                    if (byte == ld2450_report_header[data->parser.pos])
                    {
                        data->parser.frame[data->parser.pos++] = byte;
                        len--;
                        buf++;
                    }
                    else
                    {
                        ld2450_parser_reset(&data->parser);
                    }

                    continue;
                }

                data->parser.frame[data->parser.pos++] = byte;
                len--;
                buf++;

                if (data->parser.pos == LD2450_REPORT_SIZE)
                {
                    if (memcmp(&data->parser.frame[LD2450_REPORT_SIZE - LD2450_REPORT_TAIL_SIZE],
                            ld2450_report_tail, LD2450_REPORT_TAIL_SIZE) == 0)
                    {
                        ld2450_process_report(data, data->parser.frame);
                    }

                    ld2450_parser_reset(&data->parser);
                }
            }
            break;

            case LD2450_PARSER_COMMAND_ACK:
            {
                if (data->parser.pos < LD2450_COMMAND_HEADER_SIZE)
                {
                    if (byte == ld2450_command_header[data->parser.pos])
                    {
                        data->parser.frame[data->parser.pos++] = byte;
                        len--;
                        buf++;
                    }
                    else
                    {
                        ld2450_parser_reset(&data->parser);
                    }

                    continue;
                }

                if (data->parser.pos < LD2450_COMMAND_HEADER_SIZE + LD2450_COMMAND_LENGTH_SIZE)
                {
                    data->parser.frame[data->parser.pos++] = byte;
                    len--;
                    buf++;  
                    
                    continue;
                }
                else if (data->parser.pos == LD2450_COMMAND_HEADER_SIZE + LD2450_COMMAND_LENGTH_SIZE)
                {
                    size_t in_frame_data_len = sys_get_le16(&data->parser.frame[LD2450_COMMAND_HEADER_SIZE]);

                    data->parser.expected_len = LD2450_COMMAND_HEADER_SIZE + LD2450_COMMAND_LENGTH_SIZE +
                        in_frame_data_len + LD2450_COMMAND_TAIL_SIZE;

                    if (data->parser.expected_len > LD2450_FRAME_SIZE) 
                    {
                        LOG_WRN("Invalid command length: %zu", data->parser.expected_len);

                        ld2450_parser_reset(&data->parser);
                        continue;
                    }
                }

                data->parser.frame[data->parser.pos++] = byte;
                len--;
                buf++;  

                if (data->parser.pos == data->parser.expected_len)
                {
                    if (memcmp(&data->parser.frame[data->parser.expected_len - LD2450_COMMAND_TAIL_SIZE], 
                            ld2450_command_tail, LD2450_COMMAND_TAIL_SIZE) == 0)
                    {
                        ld2450_process_command_ack(data, data->parser.frame);
                    }

                    ld2450_parser_reset(&data->parser);
                }
            }
            break;
        }
    }   
}

static inline void ld2450_parser_reset(struct ld2450_parser* parser)
{
    parser->state = LD2450_PARSER_IDLE;
    parser->pos = 0;
    parser->expected_len = 0;
}

static void ld2450_process_report(struct ld2450_data* data, const uint8_t* frame)
{
    struct ld2450_event evt = { 0 };
    evt.type = LD2450_EVENT_REPORT;

    LOG_HEXDUMP_DBG(frame, LD2450_REPORT_SIZE, "Report");

    ld2450_decode_report(frame, &evt.data.report);

    for (size_t i = 0; i < LD2450_MAX_TARGETS; i++)
    {
        if (evt.data.report.targets[i].valid)
        {
            LOG_DBG("Target %u: x=%d mm y=%d mm speed=%d cm/s res=%u mm",
                    i + 1,
                    evt.data.report.targets[i].x_mm,
                    evt.data.report.targets[i].y_mm,
                    evt.data.report.targets[i].speed_cmps,
                    evt.data.report.targets[i].resolution_mm);
        }
    }

    ld2450_event_notify(data, &evt);
}

static void ld2450_decode_report(const uint8_t* frame, struct ld2450_report* report)
{
    for (size_t i = 0; i < LD2450_MAX_TARGETS; i++)
    {
        size_t offset = LD2450_REPORT_HEADER_SIZE + i * LD2450_TARGET_SIZE;
        ld2450_decode_target(&frame[offset], &report->targets[i]);
    }
}

static void ld2450_decode_target(const uint8_t* buf, struct ld2450_target* target)
{
    target->x_mm = (int16_t)sys_get_le16(&buf[0]);
    target->y_mm = (int16_t)sys_get_le16(&buf[2]);
    target->speed_cmps = (int16_t)sys_get_le16(&buf[4]);
    target->resolution_mm = sys_get_le16(&buf[6]);

    target->valid = (target->resolution_mm != 0);
}

static void ld2450_process_command_ack(struct ld2450_data* data, const uint8_t* frame)
{
    const uint16_t data_len =
        sys_get_le16(&frame[LD2450_COMMAND_HEADER_SIZE]);

    const size_t frame_len = LD2450_COMMAND_HEADER_SIZE + LD2450_COMMAND_LENGTH_SIZE +
        data_len + LD2450_COMMAND_TAIL_SIZE;

    struct ld2450_event evt = { 0 };
    evt.type = LD2450_EVENT_COMMAND_ACK;

    int ret = ld2450_decode_command_ack(frame, frame_len, &evt.data.ack);
    if (ret) 
    {
        LOG_WRN("Failed to decode command ACK: %d", ret);
        return;
    }

    const char *command_name;

    switch (evt.data.ack.command) 
    {
    case LD2450_CMD_ENABLE_CONFIG:
        command_name = "enable configuration";
        break;

    case LD2450_CMD_END_CONFIG:
        command_name = "end configuration";
        break;

    case LD2450_CMD_SINGLE_TARGET:
        command_name = "set single target mode";
        break;

    case LD2450_CMD_MULTI_TARGET:
        command_name = "set multi target mode";
        break;

    case LD2450_CMD_GET_TRACKING_MODE:
        command_name = "get tracking mode";
        break;

    case LD2450_CMD_GET_FIRMWARE_VERSION:
        command_name = "get firmware version";
        break;

    case LD2450_CMD_SET_BAUDRATE:
        command_name = "set baudrate";
        break;

    case LD2450_CMD_FACTORY_RESET:
        command_name = "factory reset";
        break;

    case LD2450_CMD_RESTART_MODULE:
        command_name = "restart module";
        break;

    case LD2450_CMD_BLUETOOTH_SETUP:
        command_name = "bluetooth setup";
        break;

    case LD2450_CMD_GET_MAC_ADDRESS:
        command_name = "get MAC address";
        break;

    case LD2450_CMD_GET_ZONE_CONFIG:
        command_name = "get zone configuration";
        break;

    case LD2450_CMD_SET_ZONE_CONFIG:
        command_name = "set zone configuration";
        break;

    default:
        command_name = "unknown command";
        break;
    }

    LOG_DBG("Command ACK: %s (0x%04x): %s", command_name, evt.data.ack.command,
        evt.data.ack.result == LD2450_ACK_SUCCESS ? "success" : "failure");

    ld2450_event_notify(data, &evt);
}

static int ld2450_decode_command_ack(
    const uint8_t* frame, size_t frame_len, struct ld2450_command_ack* ack)
{
    const size_t data_offset =
        LD2450_COMMAND_HEADER_SIZE + LD2450_COMMAND_LENGTH_SIZE;

    if (frame_len < data_offset + 2 + LD2450_COMMAND_TAIL_SIZE) 
    {
        return -EINVAL;
    }

    const uint16_t data_len =
        sys_get_le16(&frame[LD2450_COMMAND_HEADER_SIZE]);

    const size_t expected_len =
        LD2450_COMMAND_HEADER_SIZE +
        LD2450_COMMAND_LENGTH_SIZE +
        data_len +
        LD2450_COMMAND_TAIL_SIZE;

    if (expected_len != frame_len) 
    {
        return -EINVAL;
    }

    if (memcmp(frame, ld2450_command_header, LD2450_COMMAND_HEADER_SIZE) != 0) 
    {
        return -EINVAL;
    }

    if (memcmp(&frame[frame_len - LD2450_COMMAND_TAIL_SIZE], 
            ld2450_command_tail, LD2450_COMMAND_TAIL_SIZE) != 0) 
    {
        return -EINVAL;
    }

    const uint8_t* p = &frame[data_offset];

    uint16_t ack_command = sys_get_le16(p);

    // ACK command = original command | 0x0100
    ack->command = ack_command & 0x00FF;

    if ((ack_command & 0xFF00) != 0x0100) 
    {
        return -EINVAL;
    }

    p += 2;

    // Every ACK has a status field.
    uint16_t status = sys_get_le16(p);

    ack->result = (status == 0) ?
        LD2450_ACK_SUCCESS :
        LD2450_ACK_FAILURE;

    p += 2;

    switch (ack->command) 
    {

    case LD2450_CMD_ENABLE_CONFIG:
        if (data_len != 8) 
        {
            return -EINVAL;
        }

        ack->enable_config.protocol_version = sys_get_le16(p);
        ack->enable_config.buffer_size = sys_get_le16(p + 2);
        break;

    case LD2450_CMD_END_CONFIG:
    case LD2450_CMD_SINGLE_TARGET:
    case LD2450_CMD_MULTI_TARGET:
    case LD2450_CMD_SET_BAUDRATE:
    case LD2450_CMD_FACTORY_RESET:
    case LD2450_CMD_RESTART_MODULE:
    case LD2450_CMD_BLUETOOTH_SETUP:
    case LD2450_CMD_SET_ZONE_CONFIG:
        if (data_len != 4) 
        {
            return -EINVAL;
        }

        // These commands contain only the status after the command identifier.
        break;

    case LD2450_CMD_GET_TRACKING_MODE:
        if (data_len != 6) 
        {
            return -EINVAL;
        }

        ack->tracking_mode = sys_get_le16(p);
        break;

    case LD2450_CMD_GET_FIRMWARE_VERSION:
        if (data_len != 12) 
        {
            return -EINVAL;
        }

        ack->firmware.firmware_type = sys_get_le16(p);
        ack->firmware.major = sys_get_le16(p + 2);
        ack->firmware.minor = sys_get_le32(p + 4);
        break;

    case LD2450_CMD_GET_MAC_ADDRESS:
        if (data_len != 10) 
        {
            return -EINVAL;
        }

        ack->mac.type = p[0];
        memcpy(ack->mac.addr, p + 1, sizeof(ack->mac.addr));
        break;

    case LD2450_CMD_GET_ZONE_CONFIG:
        if (data_len != 30) 
        {
            return -EINVAL;
        }

        ack->zone.filter = sys_get_le16(p);
        p += 2;

        for (int i = 0; i < 3; i++) 
        {
            ack->zone.zone[i].x1 = sys_get_le16(p);
            p += 2;

            ack->zone.zone[i].y1 = sys_get_le16(p);
            p += 2;

            ack->zone.zone[i].x2 = sys_get_le16(p);
            p += 2;

            ack->zone.zone[i].y2 = sys_get_le16(p);
            p += 2;
        }

        break;

    default:
        return -ENOTSUP;
    }

    return 0;
}

static int ld2450_build_command(
    struct ld2450_tx_item* item, uint16_t command, const uint8_t* params, size_t params_len)
{
    const size_t in_frame_data_len = sizeof(command) + params_len;
    const size_t frame_len = LD2450_COMMAND_HEADER_SIZE + sizeof(uint16_t) + in_frame_data_len + 4;

    if (frame_len > sizeof(item->data)) 
    {
        return -EINVAL;
    }

    uint8_t* p = item->data;

    // Header
    memcpy(p, ld2450_command_header, LD2450_COMMAND_HEADER_SIZE);
	p += LD2450_COMMAND_HEADER_SIZE;

    // Length
	sys_put_le16(in_frame_data_len, p);
	p += sizeof(uint16_t);

    // Command
	sys_put_le16(command, p);
	p += sizeof(uint16_t);

    // Parameters
    if (params_len > 0) 
    {
        memcpy(p, params, params_len);
        p += params_len;
    }

    // Tail
	memcpy(p, ld2450_command_tail, LD2450_COMMAND_TAIL_SIZE);
	p += LD2450_COMMAND_TAIL_SIZE;

    item->len = p - item->data;

    return 0;
}

static int ld2450_queue_command(
    struct ld2450_data* data, uint16_t command, const uint8_t* params, size_t params_len)
{
    struct ld2450_tx_item item;

    int ret = ld2450_build_command(&item, command, params, params_len);
    if (ret) 
    {
        return ret;
    }

    ret = k_msgq_put(&data->tx_queue, &item, K_NO_WAIT);
    if (ret) 
    {
        return ret;
    }

    k_work_submit(&data->tx_work);

    return 0;
}

static int ld2450_queue_command_u16(struct ld2450_data* data, uint16_t command, uint16_t value)
{
	uint8_t params[2] = 
    {
		value & 0xff,
		(value >> 8) & 0xff,
	};

	return ld2450_queue_command(data, command, params, sizeof(params));
}

static void ld2450_tx_work_handler(struct k_work* work)
{
    struct ld2450_data* data = CONTAINER_OF(work, struct ld2450_data, tx_work);
    const struct ld2450_config* config = data->dev->config;

    if ((bool)atomic_get(&data->tx_in_progress)) 
    {
        return;
    }

    if (k_msgq_peek(&data->tx_queue, &data->current_tx) != 0) 
    {
        return;
    }

    atomic_set(&data->tx_in_progress, (atomic_t)true);

    int ret = uart_tx(config->uart, data->current_tx.data, data->current_tx.len, LD2450_UART_TX_TIMEOUT_US);

    if (ret == 0)
    {
        ld2450_tx_drop_current(data);
    }
    else if (ret == -ENOTSUP) 
    {
        atomic_set(&data->tx_in_progress, (atomic_t)false);
        ld2450_tx_drop_current(data);
        LOG_ERR("UART TX not supported");
    }
    else if (ret == -EBUSY)
    {
        atomic_set(&data->tx_in_progress, (atomic_t)false);
        LOG_WRN("UART TX busy");
    }
    else
    {
        atomic_set(&data->tx_in_progress, (atomic_t)false);
        LOG_ERR("UART TX failed: %d", ret);
    }
}

static inline void ld2450_tx_drop_current(struct ld2450_data* data)
{
    struct ld2450_tx_item dummy;
    (void)k_msgq_get(&data->tx_queue, &dummy, K_NO_WAIT);
}

static void ld2450_event_notify(struct ld2450_data* data, struct ld2450_event* evt)
{
    int ret = k_msgq_put(&data->event_queue, evt, K_NO_WAIT);
    if (ret == -ENOMSG)
    {
        struct ld2450_event dropped;

        k_msgq_get(&data->event_queue, &dropped, K_NO_WAIT);
        k_msgq_put(&data->event_queue, evt, K_NO_WAIT);
    }

    k_work_submit(&data->event_work);
}

static void ld2450_event_work_handler(struct k_work* work)
{
    struct ld2450_data* data = CONTAINER_OF(work, struct ld2450_data, event_work);

    struct ld2450_event evt;
    if (k_msgq_get(&data->event_queue, &evt, K_NO_WAIT) == -ENOMSG)
    {
        return;
    }

    ld2450_event_callback_t event_callback = atomic_ptr_get(&data->callback);
    if (event_callback)
    {
        event_callback(data->dev, &evt);
    }

    if (k_msgq_num_used_get(&data->event_queue) > 0)
    {
        k_work_submit(work);
    }
}


static int ld2450_cmd_enable_config_impl(const struct device* dev)
{
	struct ld2450_data *data = dev->data;

	return ld2450_queue_command_u16(data, LD2450_CMD_ENABLE_CONFIG, LD2450_CMD_PRM_CONFIG_ENABLED);
}

static int ld2450_cmd_end_config_impl(const struct device* dev)
{
	struct ld2450_data* data = dev->data;

	return ld2450_queue_command(data, LD2450_CMD_END_CONFIG, NULL, 0);
}

static int ld2450_cmd_single_target_impl(const struct device* dev)
{
	struct ld2450_data* data = dev->data;

	return ld2450_queue_command(data, LD2450_CMD_SINGLE_TARGET, NULL, 0);
}

static int ld2450_cmd_multi_target_impl(const struct device* dev)
{
	struct ld2450_data* data = dev->data;

	return ld2450_queue_command(data, LD2450_CMD_MULTI_TARGET, NULL, 0);
}

static int ld2450_cmd_get_tracking_mode_impl(const struct device* dev)
{
	struct ld2450_data* data = dev->data;

	return ld2450_queue_command(data, LD2450_CMD_GET_TRACKING_MODE, NULL, 0);
}

static int ld2450_cmd_get_firmware_version_impl(const struct device* dev)
{
	struct ld2450_data* data = dev->data;

	return ld2450_queue_command(data, LD2450_CMD_GET_FIRMWARE_VERSION, NULL, 0);
}

static int ld2450_cmd_set_baudrate_impl(const struct device* dev, enum ld2450_baudrate_index baudrate_index)
{
	struct ld2450_data* data = dev->data;
    uint16_t baudrate_code = baudrate_index;

	return ld2450_queue_command_u16(data, LD2450_CMD_SET_BAUDRATE, baudrate_code);
}

static int ld2450_cmd_factory_reset_impl(const struct device* dev)
{
	struct ld2450_data* data = dev->data;

	return ld2450_queue_command(data, LD2450_CMD_FACTORY_RESET, NULL, 0);
}

static int ld2450_cmd_restart_impl(const struct device* dev)
{
	struct ld2450_data* data = dev->data;

	return ld2450_queue_command(data, LD2450_CMD_RESTART_MODULE, NULL, 0);
}

static int ld2450_cmd_set_bluetooth_impl(const struct device* dev, bool enable)
{
	struct ld2450_data* data = dev->data;
    const uint16_t bluetooth_enabled = 
        enable ? LD2450_CMD_PRM_BLUETOOTH_ENABLED : LD2450_CMD_PRM_BLUETOOTH_DISABLED;

	return ld2450_queue_command_u16(data, LD2450_CMD_BLUETOOTH_SETUP, bluetooth_enabled);
}

static int ld2450_cmd_get_mac_addr_impl(const struct device* dev)
{
	struct ld2450_data* data = dev->data;

	return ld2450_queue_command_u16(data, LD2450_CMD_GET_MAC_ADDRESS, LD2450_CMD_PRM_GET_MAC_ADDRESS);
}

static int ld2450_cmd_get_zone_config_impl(const struct device* dev)
{
	struct ld2450_data* data = dev->data;

	return ld2450_queue_command(data, LD2450_CMD_GET_ZONE_CONFIG, NULL, 0);
}

static int ld2450_cmd_set_zone_config_impl(const struct device* dev, const struct ld2450_zone_config* config)
{
	struct ld2450_data* data = dev->data;
	uint8_t params[26];
	uint8_t* p = params;

	sys_put_le16(config->filter, p);
	p += 2;

	for (int i = 0; i < 3; i++) 
    {
		sys_put_le16(config->zone[i].x1, p);
		p += 2;

		sys_put_le16(config->zone[i].y1, p);
		p += 2;

		sys_put_le16(config->zone[i].x2, p);
		p += 2;

		sys_put_le16(config->zone[i].y2, p);
		p += 2;
	}

	return ld2450_queue_command(data, LD2450_CMD_SET_ZONE_CONFIG, params, sizeof(params));
}

static int ld2450_event_callback_set_impl(const struct device* dev, ld2450_event_callback_t callback)
{
    struct ld2450_data* data = dev->data;
    atomic_ptr_set(& data->callback, callback);

    return 0;
}


#define LD2450_DEFINE(inst)                                     \
                                                                \
    static struct ld2450_data ld2450_data_##inst;               \
                                                                \
    static const struct ld2450_config ld2450_config_##inst =    \
    {                                                           \
        .uart = DEVICE_DT_GET(DT_INST_PARENT(inst)),            \
    };                                                          \
                                                                \
    DEVICE_DT_INST_DEFINE(                                      \
        inst,                                                   \
        ld2450_init,                                            \
        NULL,                                                   \
        &ld2450_data_##inst,                                    \
        &ld2450_config_##inst,                                  \
        POST_KERNEL,                                            \
        CONFIG_KERNEL_INIT_PRIORITY_DEVICE,                     \
        &ld2450_api                                             \
    );


DT_INST_FOREACH_STATUS_OKAY(LD2450_DEFINE)