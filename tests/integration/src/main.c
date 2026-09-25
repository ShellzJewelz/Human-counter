/*
 * Copyright (c) 2016 Intel Corporation
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <zephyr/ztest.h>
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <ld2450.h>

#define LD2450_NODE DT_NODELABEL(ld2450)

struct ld2450_test_state 
{
    struct k_sem ack_sem;

    enum ld2450_event_type event_type;
    struct ld2450_command_ack ack;

    int callback_count;
};

static struct ld2450_test_state test_state;

static const struct device* const ld2450 = DEVICE_DT_GET(LD2450_NODE);

static void ld2450_test_callback(const struct device* dev, struct ld2450_event* evt)
{
    ARG_UNUSED(dev);

    if (evt->type != LD2450_EVENT_COMMAND_ACK) 
	{
        return;
    }

    test_state.event_type = evt->type;
    test_state.ack = evt->data.ack;
    test_state.callback_count++;

    k_sem_give(&test_state.ack_sem);
}

static void* ld2450_setup(void)
{
    k_sem_init(&test_state.ack_sem, 0, 1);

    test_state.callback_count = 0;

    zassert_true(device_is_ready(ld2450), "LD2450 device is not ready");

    int ret = ld2450_event_callback_set(ld2450, ld2450_test_callback);

    zassert_equal(ret, 0, "Failed to register LD2450 callback: %d", ret);

    return NULL;
}

static void expect_command_ack(uint16_t expected_command)
{
    int ret = k_sem_take(&test_state.ack_sem, K_SECONDS(2));

    zassert_equal(ret, 0,
                  "Timed out waiting for command ACK 0x%04x",
                  expected_command);

    zassert_equal(test_state.event_type,
                  LD2450_EVENT_COMMAND_ACK,
                  "Expected command ACK event");

    zassert_equal(test_state.ack.command,
                  expected_command,
                  "Unexpected command ACK: expected 0x%04x, got 0x%04x",
                  expected_command,
                  test_state.ack.command);

    zassert_equal(test_state.ack.result,
                  LD2450_ACK_SUCCESS,
                  "Command 0x%04x returned failure",
                  expected_command);
}

static void enable_config(void)
{
    int ret = ld2450_cmd_enable_config(ld2450);

    zassert_true(ret >= 0,
                 "enable_config() failed: %d", ret);

    expect_command_ack(LD2450_CMD_ENABLE_CONFIG);
}

static void end_config(void)
{
    int ret = ld2450_cmd_end_config(ld2450);

    zassert_true(ret >= 0,
                 "end_config() failed: %d", ret);

    expect_command_ack(LD2450_CMD_END_CONFIG);
}

ZTEST(ld2450_tests, test_enable_config)
{
    enable_config();
}

ZTEST(ld2450_tests, test_end_config)
{
    enable_config();
    end_config();
}

ZTEST(ld2450_tests, test_single_target)
{
    enable_config();

    int ret = ld2450_cmd_single_target(ld2450);

    zassert_true(ret >= 0,
                 "single_target() failed: %d", ret);

    expect_command_ack(LD2450_CMD_SINGLE_TARGET);

    end_config();
}

ZTEST(ld2450_tests, test_multi_target)
{
    enable_config();

    int ret = ld2450_cmd_multi_target(ld2450);

    zassert_true(ret >= 0,
                 "multi_target() failed: %d", ret);

    expect_command_ack(LD2450_CMD_MULTI_TARGET);

    end_config();
}

ZTEST(ld2450_tests, test_get_tracking_mode)
{
    enable_config();

    int ret = ld2450_cmd_get_tracking_mode(ld2450);

    zassert_true(ret >= 0,
                 "get_tracking_mode() failed: %d", ret);

    expect_command_ack(LD2450_CMD_GET_TRACKING_MODE);

    end_config();
}

ZTEST(ld2450_tests, test_get_firmware_version)
{
    enable_config();

    int ret = ld2450_cmd_get_firmware_version(ld2450);

    zassert_true(ret >= 0,
                 "ld2450_cmd_get_firmware_version() failed: %d",
                 ret);

    expect_command_ack(LD2450_CMD_GET_FIRMWARE_VERSION);

    end_config();
}

ZTEST(ld2450_tests, test_set_baudrate)
{
    enable_config();

    int ret = ld2450_cmd_set_baudrate(
        ld2450,
        LD2450_BAUDRATE_115200
    );

    zassert_true(ret >= 0,
                 "ld2450_cmd_set_baudrate() failed: %d",
                 ret);

    expect_command_ack(LD2450_CMD_SET_BAUDRATE);

    end_config();
}

#ifdef TEST_RISKY_COMMANDS
ZTEST(ld2450_tests, test_factory_reset)
{
    enable_config();

    int ret = ld2450_cmd_factory_reset(ld2450);

    zassert_true(ret >= 0,
                 "ld2450_cmd_factory_reset() failed: %d",
                 ret);

    expect_command_ack(LD2450_CMD_FACTORY_RESET);

    end_config();
}

ZTEST(ld2450_tests, test_restart)
{
    enable_config();

    int ret = ld2450_cmd_restart(ld2450);

    zassert_true(ret >= 0,
                 "ld2450_cmd_restart() failed: %d",
                 ret);

    expect_command_ack(LD2450_CMD_RESTART_MODULE);

    end_config();
}
#endif

ZTEST(ld2450_tests, test_set_bluetooth)
{
    enable_config();

    int ret = ld2450_cmd_set_bluetooth(ld2450, false);

    zassert_true(ret >= 0,
                 "ld2450_cmd_set_bluetooth() failed: %d",
                 ret);

    expect_command_ack(LD2450_CMD_BLUETOOTH_SETUP);

    end_config();
}

ZTEST(ld2450_tests, test_get_mac_addr)
{
    enable_config();

    int ret = ld2450_cmd_get_mac_addr(ld2450);

    zassert_true(ret >= 0,
                 "ld2450_cmd_get_mac_addr() failed: %d",
                 ret);

    expect_command_ack(LD2450_CMD_GET_MAC_ADDRESS);

    end_config();
}

ZTEST(ld2450_tests, test_get_zone_config)
{
    enable_config();

    int ret = ld2450_cmd_get_zone_config(ld2450);

    zassert_true(ret >= 0,
                 "ld2450_cmd_get_zone_config() failed: %d",
                 ret);

    expect_command_ack(LD2450_CMD_GET_ZONE_CONFIG);

    end_config();
}

ZTEST(ld2450_tests, test_set_zone_config)
{
    struct ld2450_zone_config config = {
        .filter = 0,
        .zone = {
            {
                .x1 = -1000,
                .y1 = -1000,
                .x2 = 1000,
                .y2 = 1000,
            },
            {
                .x1 = -2000,
                .y1 = -2000,
                .x2 = 2000,
                .y2 = 2000,
            },
            {
                .x1 = -3000,
                .y1 = -3000,
                .x2 = 3000,
                .y2 = 3000,
            },
        },
    };

    enable_config();

    int ret = ld2450_cmd_set_zone_config(ld2450, &config);

    zassert_true(ret >= 0,
                 "ld2450_cmd_set_zone_config() failed: %d",
                 ret);

    expect_command_ack(LD2450_CMD_SET_ZONE_CONFIG);

    end_config();
}

ZTEST_SUITE(ld2450_tests,
            NULL,
            ld2450_setup,
            NULL,
            NULL,
            NULL);