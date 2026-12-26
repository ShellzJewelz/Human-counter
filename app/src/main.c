#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/logging/log.h>
#include <zephyr/drivers/gpio.h>

#include "radar_ctrl.h"
#include "target_mgmt.h"
#include "bluetooth_ctrl.h"
#include "modem_mngr.h"
#include "lwm2m_client.h"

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

int main(void)
{
    int ret;

    LOG_INF("Starting application initialization.");

    if (!gpio_is_ready_dt(&presence_gpio)) {
        return -ENODEV;
    }

    ret = gpio_pin_configure_dt(&presence_gpio, GPIO_INPUT);
    if (ret < 0) {
        LOG_ERR("Failed to configure presence GPIO: %d.", ret);
        return ret;
    }

    gpio_init_callback(&presence_callback, presence_gpio_callback, BIT(presence_gpio.pin));

    ret = gpio_add_callback(presence_gpio.port, &presence_callback);
    if (ret < 0) {
        LOG_ERR("Failed to register presence GPIO callback: %d.", ret);
        return ret;
    }

    ret = gpio_pin_interrupt_configure_dt(&presence_gpio, GPIO_INT_EDGE_BOTH);
    if (ret < 0) {
        LOG_ERR("Failed to configure presence GPIO interrupt: %d.", ret);
        return ret;
    }

    ret = radar_ctrl_init();
    if (ret < 0) {
        LOG_ERR("Application startup aborted: radar controller initialization failed (%d).", ret);
        return ret;
    }

    ret = target_mgmt_init();
    if (ret < 0) {
        LOG_ERR("Application startup aborted: target management initialization failed (%d).", ret);
        return ret;
    }

    ret = bluetooth_ctrl_init();
    if (ret < 0) {
        LOG_ERR("Application startup aborted: Bluetooth control initialization failed (%d).", ret);
        return ret;
    }

    ret = modem_mngr_init();
    if (ret < 0) {
        LOG_ERR("Application startup aborted: modem manager initialization failed (%d).", ret);
        return ret;
    }

    ret = modem_mngr_connect();
    if (ret < 0) {
        LOG_ERR("Application startup aborted: modem connection failed (%d).", ret);
        return ret;
    }

    ret = lwm2m_client_init();
    if (ret < 0) {
        LOG_ERR("Application startup aborted: lwm2m client initialization failed (%d).", ret);
        return ret;
    }    

    LOG_INF("Application initialization finished.");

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