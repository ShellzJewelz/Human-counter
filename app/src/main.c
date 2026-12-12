#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/logging/log.h>
#include <zephyr/drivers/gpio.h>

#if IS_ENABLED(CONFIG_DK_LIBRARY)
#include <dk_buttons_and_leds.h>
#endif

#include <ld2450.h>

#if IS_ENABLED(CONFIG_DK_LIBRARY)
#define COUNT_LED_BIT0 (DK_LED1)
#define COUNT_LED_BIT1 (DK_LED2)
#define PRESENCE_LED   (DK_LED3)
#define BLE_LED        (DK_LED4)
#define BLE_LED_BLINK  (500)
#endif

LOG_MODULE_REGISTER(main);

#if IS_ENABLED(CONFIG_DK_LIBRARY)
static bool bluetooth_enabled = false;
static struct k_work_delayable led_dwork;
#endif

static struct gpio_callback presence_callback;
static const struct device* ld2450_dev = 
    DEVICE_DT_GET(DT_NODELABEL(ld2450));
static const struct gpio_dt_spec presence_gpio = 
    GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), presence_gpios);

#if IS_ENABLED(CONFIG_DK_LIBRARY)
static void button_handler(uint32_t button_state, uint32_t has_changed);
static void bluetooth_led_work(struct k_work* work);
#endif

static void ld2450_callback(const struct device* dev, struct ld2450_event* evt);
static void presence_gpio_callback(const struct device* port, struct gpio_callback* cb, gpio_port_pins_t pins);

int main(void)
{
    int ret;

    if (!gpio_is_ready_dt(&presence_gpio)) {
        return -ENODEV;
    }

    ret = gpio_pin_configure_dt(&presence_gpio, GPIO_INPUT);
    if (ret < 0) {
        return ret;
    }

    gpio_init_callback(&presence_callback, presence_gpio_callback, BIT(presence_gpio.pin));

    ret = gpio_add_callback(presence_gpio.port, &presence_callback);
    if (ret < 0) {
        return ret;
    }

    ret = gpio_pin_interrupt_configure_dt(&presence_gpio, GPIO_INT_EDGE_BOTH);
    if (ret < 0) {
        return ret;
    }

    #if IS_ENABLED(CONFIG_DK_LIBRARY)
    dk_leds_init();
    dk_buttons_init(button_handler);
    k_work_init_delayable(&led_dwork, bluetooth_led_work);
    #endif

    if (device_is_ready(ld2450_dev))
    {
        ld2450_event_callback_set(ld2450_dev, ld2450_callback);
        ld2450_cmd_enable_config(ld2450_dev);
        k_sleep(K_MSEC(100));
        ld2450_cmd_set_baudrate(ld2450_dev, LD2450_BAUDRATE_115200);
        k_sleep(K_MSEC(100));
        ld2450_cmd_multi_target(ld2450_dev);
        ld2450_cmd_end_config(ld2450_dev);
        k_sleep(K_MSEC(100));
    }

    return 0;
}

static inline int16_t parse_hlk_coordinate(uint16_t raw_val) 
{
    // Extract sign bit (Bit 15) and calculate coordinate
    if (raw_val & 0x8000) 
    {
        // Positive coordinate: Mask out the sign bit (subtract 0x8000 or 32768)
        return (int16_t)(raw_val & 0x7FFF);
    } 
    else 
    {
        // Negative coordinate: Value represents negative distance
        return -(int16_t)raw_val;
    }
}

static void ld2450_coordinate_parse(int16_t x_mm, int16_t y_mm, int16_t* x_out, int16_t* y_out)
{
    *x_out = parse_hlk_coordinate(x_mm);
    *y_out = parse_hlk_coordinate(y_mm);
}

static void ld2450_callback(const struct device* dev, struct ld2450_event* evt)
{
    if (evt->type == LD2450_EVENT_REPORT)
    {
        uint32_t target_count = 0;

        for (uint32_t i = 0; i < LD2450_MAX_TARGETS; i++)
        {
            if (evt->data.report.targets[i].valid)
            {
                target_count += 1;
            
                int16_t x, y;
                ld2450_coordinate_parse(evt->data.report.targets[i].x_mm, 
                    evt->data.report.targets[i].y_mm, &x, &y);

                LOG_INF("Target at (x, y) (%d, %d)", x, y);
            }
        }

        #if IS_ENABLED(CONFIG_DK_LIBRARY)
        dk_set_led(COUNT_LED_BIT0, target_count & BIT(0));
        dk_set_led(COUNT_LED_BIT1, target_count & BIT(1));
        #endif
    }

    if (evt->type == LD2450_EVENT_COMMAND_ACK && evt->data.ack.result == LD2450_ACK_SUCCESS)
    {
        if (evt->data.ack.command == LD2450_CMD_BLUETOOTH_SETUP)
        {
            LOG_INF("LD2450 bluetooth set up. Restarting module");
            ld2450_cmd_enable_config(ld2450_dev);
            ld2450_cmd_restart(ld2450_dev);
            ld2450_cmd_end_config(ld2450_dev);
        }

        if (evt->data.ack.command == LD2450_CMD_GET_FIRMWARE_VERSION)
        {
            LOG_INF("Firmware version %u.%u.%u", 
                evt->data.ack.firmware.firmware_type, evt->data.ack.firmware.major, evt->data.ack.firmware.minor);
        }
    }
}

#if IS_ENABLED(CONFIG_DK_LIBRARY)
static void bluetooth_led_work(struct k_work* work)
{
    static uint32_t led_state = 0;

    struct k_work_delayable* dwork = k_work_delayable_from_work(work);

    #if IS_ENABLED(CONFIG_DK_LIBRARY)
    dk_set_led(BLE_LED, led_state);
    #endif
    led_state = !led_state;

    k_work_schedule(dwork, K_MSEC(BLE_LED_BLINK));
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
                k_work_schedule(&led_dwork, K_MSEC(BLE_LED_BLINK));
            }
        }
    }
}
#endif

static void presence_gpio_callback(const struct device* port, struct gpio_callback* cb, gpio_port_pins_t pins)
{
    if (port == presence_gpio.port && pins == BIT(presence_gpio.pin))
    {
        int val = gpio_pin_get_dt(&presence_gpio);
        if (val >= 0)
        {
            #if IS_ENABLED(CONFIG_DK_LIBRARY)
            dk_set_led(PRESENCE_LED, (uint32_t)val);
            #endif
        }
    }
}