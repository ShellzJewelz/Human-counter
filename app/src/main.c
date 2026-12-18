#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/logging/log.h>
#include <zephyr/drivers/gpio.h>
#include "radar_ctrl.h"
#include "target_pool.h"

#if IS_ENABLED(CONFIG_DK_LIBRARY)
#include <dk_buttons_and_leds.h>
#endif

#if IS_ENABLED(CONFIG_DK_LIBRARY)
#define PRESENCE_LED   (DK_LED3)
#endif

LOG_MODULE_REGISTER(main);

static struct gpio_callback presence_callback;
static const struct gpio_dt_spec presence_gpio = 
    GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), presence_gpios);

static void presence_gpio_callback(
    const struct device* port, struct gpio_callback* cb, gpio_port_pins_t pins);

static void notification_callback(int16_t x, int16_t y, int16_t res);

static void debug_targets_work_handler(struct k_work* work)
{
    //target_pool_debug_tagets();
    k_work_schedule(k_work_delayable_from_work(work), K_MSEC(1000));
}

K_WORK_DELAYABLE_DEFINE(debug_targets_work, debug_targets_work_handler);

static struct target_pool tracking_array;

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

    target_pool_init(&tracking_array);

    ret = radar_ctrl_init();
    if (ret < 0) {
        return ret;
    }
    
    ret = radar_ctrl_notification_subscribe(notification_callback);
    if (ret < 0) {
        return ret;
    }

    k_work_schedule(&debug_targets_work, K_MSEC(1000));

    return 0;
}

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

static void notification_callback(int16_t x, int16_t y, int16_t res)
{
    LOG_DBG("Target at (%d, %d) @ %d", x, y, res);

    int taget_index = target_pool_associate_target_by_proximity(&tracking_array, x, y);
    if (taget_index < 0)
    {
        LOG_DBG("Adding new target to tracked targets.");
        int retval = target_pool_add_target(&tracking_array, x, y);
        if (retval)
        {
            LOG_ERR("Could not add new target, error %d.", retval);
        }
        else
        {
            LOG_DBG("New target added.");
        }
    }
    else
    {
        LOG_DBG("Associated target to target %d.", taget_index);
        int retval = target_pool_update_target(&tracking_array, taget_index, x, y);
        if (retval)
        {
            LOG_ERR("Target %d failed to update, error %d.", taget_index, retval);
        }
        else
        {
            LOG_DBG("Target %d updated.", taget_index);
        }
    }

}