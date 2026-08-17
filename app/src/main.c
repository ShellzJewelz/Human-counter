#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/logging/log.h>
#include <dk_buttons_and_leds.h>

#include <ld2450.h>

#define BLINK_INTERVAL (500)
LOG_MODULE_REGISTER(main);

static bool bluetooth_enabled = false;
static struct k_work_delayable led_dwork;
static void ld2450_callback(const struct device* dev, struct ld2450_event* evt);
static void bluetooth_led_work(struct k_work* work);
static void button_handler(uint32_t button_state, uint32_t has_changed);


int main(void)
{
        const struct device* ld2450_dev = DEVICE_DT_GET(DT_NODELABEL(ld2450));

        dk_leds_init();
        dk_buttons_init(button_handler);
    k_work_init_delayable(&led_dwork, bluetooth_led_work);

        if (device_is_ready(ld2450_dev))
        {
                ld2450_event_callback_set(ld2450_dev, ld2450_callback);
                ld2450_cmd_enable_config(ld2450_dev);
                ld2450_cmd_multi_target(ld2450_dev);
        ld2450_cmd_set_baudrate(ld2450_dev, LD2450_BAUDRATE_115200);
                ld2450_cmd_end_config(ld2450_dev);
        }

        return 0;
}

static void ld2450_callback(const struct device* dev, struct ld2450_event* evt)
{
        if (evt->type == LD2450_EVENT_REPORT)
        {
                if (evt->data.report.targets[0].valid)
                        dk_set_led(DK_LED1, 1);
                else
                        dk_set_led(DK_LED1, 0);
                
                if (evt->data.report.targets[1].valid)
                        dk_set_led(DK_LED2, 1);
                else
                        dk_set_led(DK_LED2, 0);

                if (evt->data.report.targets[2].valid)
                        dk_set_led(DK_LED3, 1);
                else
                        dk_set_led(DK_LED3, 0);
        }

    if (evt->type == LD2450_EVENT_COMMAND_ACK)
    {
        if (evt->data.ack.command == LD2450_CMD_BLUETOOTH_SETUP && evt->data.ack.result == LD2450_ACK_SUCCESS)
        {
            LOG_INF("LD2450 bluetooth set up. Restarting module");
            ld2450_cmd_enable_config(ld2450_dev);
            ld2450_cmd_restart(ld2450_dev);
            ld2450_cmd_end_config(ld2450_dev);
        }
    }
}

static void bluetooth_led_work(struct k_work* work)
{
    static uint32_t led_state = 0;

        struct k_work_delayable* dwork = k_work_delayable_from_work(work);

        dk_set_led(DK_LED4, led_state);
        led_state = !led_state;

    k_work_schedule(dwork, K_MSEC(BLINK_INTERVAL));
}

static void button_handler(uint32_t button_state, uint32_t has_changed)
{
        if (has_changed & DK_BTN1_MSK) 
        {
                if (button_state & DK_BTN1_MSK) 
                {
                        // Button 1 is currently pressed
                } 
                else 
                {
                        if (bluetooth_enabled)
                        {
                bluetooth_enabled = false;
                                k_work_cancel_delayable(&led_dwork);
                ld2450_cmd_enable_config(ld2450_dev);
                ld2450_cmd_set_bluetooth(ld2450_dev, false);
                ld2450_cmd_end_config(ld2450_dev);
                        }
                        else
                        {
                bluetooth_enabled = true;
                ld2450_cmd_enable_config(ld2450_dev);
                ld2450_cmd_set_bluetooth(ld2450_dev, true);
                ld2450_cmd_end_config(ld2450_dev);
                                k_work_schedule(&led_dwork, K_MSEC(BLINK_INTERVAL));
                        }
                }
        }
}