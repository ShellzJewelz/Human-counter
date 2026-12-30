#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>

#include <nrf_errno.h>
#include <modem/lte_lc.h>
#include <modem/nrf_modem_lib.h>

#define STACK_SIZE 512
#define THREAD_PRIORITY 7

#define MAX_CONNECTION_ATTEMPTS 3

#define RECONNECTION_GRACE_PERIOD_HOURS 1
#define NEXT_REATTEMPT_PERIOD_HOURS 24

#define LTE_INIT_REGISTRATION_TIMEOUT_SECONDS (3 * SEC_PER_MIN) 
#define LTE_NOT_REGISTERED_TIMEOUT_SECONDS 30
#define LTE_SEARCHING_TIMEOUT_SECONDS (2 * SEC_PER_MIN)
#define LTE_REGISTRATION_DENIED_TIMEOUT_SECONDS (3 * SEC_PER_MIN)
#define LTE_UICC_FAIL_TIMEOUT_SECONDS (5 * SEC_PER_MIN)

#define PSM_REQUESTED_TAU_SECONDS (24 * SEC_PER_HOUR)
#define PSM_REQUESTED_ACTIVE_TIME_SECONDS (3)

LOG_MODULE_REGISTER(modem_mngr, CONFIG_MODEM_MNGR_LOG_LEVEL);

K_THREAD_STACK_DEFINE(modem_mngr_stack, STACK_SIZE);

static atomic_t is_initialised = ATOMIC_INIT(false);
static k_tid_t thread_id;
static struct k_thread mngr_thread;

static atomic_t is_modem_registered = ATOMIC_INIT(false);
static struct k_sem registration_update_sem;
static enum lte_lc_nw_reg_status last_reg_status;

enum modem_mngr_state
{
    MODEM_MNGR_NOT_SET,
    MODEM_MNGR_NORMAL,
    MODEM_MNGR_OFFLINE,
    MODEM_MNGR_POWERED_OFF
};

static atomic_t modem_state = ATOMIC_INIT(MODEM_MNGR_NOT_SET);
static atomic_t connections_attempt = ATOMIC_INIT(0);
static struct k_work_delayable connection_dwork;
static struct k_work_delayable connection_timeout_dwork;
static struct k_work_delayable retry_connection_dwork;

static int modem_mngr_configure(void);
static int modem_mngr_configure_pdn(void);
static void modem_mngr_thread_func(void* param1, void* param2, void* param3);
static void modem_mngr_lte_handler(const struct lte_lc_evt* const evt);
static int modem_mngr_offline(void);
static int modem_mngr_power_off(void);

static void modem_mngr_schedule_next_attempt(void);
static void modem_mngr_connection_handler(struct k_work* work);
static void modem_mngr_connection_timeout_handler(struct k_work* work);
static void modem_mngr_retry_connection_handler(struct k_work* work);

int modem_mngr_init(void)
{
    if (atomic_get(&is_initialised) == true)
    {
        return -EALREADY;
    }

    int retval;

    LOG_INF("Turning modem on.");
    retval = nrf_modem_lib_init();
    if (retval < 0 && retval != -NRF_EPERM)
    {
        LOG_ERR("Failed to turn modem on: %d", retval);
        return retval;        
    }

    k_sleep(K_MSEC(100));

    LOG_INF("Configuring modem.");
    retval = modem_mngr_configure();
    if (retval)
    {
        nrf_modem_lib_shutdown();
        return retval;
    }

    lte_lc_register_handler(modem_mngr_lte_handler);

    LOG_INF("Starting modem manager thread.");
    k_sem_init(&registration_update_sem, 0, 1);

    k_work_init_delayable(&connection_dwork, modem_mngr_connection_handler);
    k_work_init_delayable(&connection_timeout_dwork, modem_mngr_connection_timeout_handler);
    k_work_init_delayable(&retry_connection_dwork, modem_mngr_retry_connection_handler);
    

    thread_id = k_thread_create(&mngr_thread, modem_mngr_stack, K_THREAD_STACK_SIZEOF(modem_mngr_stack),
        modem_mngr_thread_func, NULL, NULL, NULL, THREAD_PRIORITY, 0, K_NO_WAIT);

    atomic_set(&is_initialised, true);

    return 0;
}

int modem_mngr_connect(void)
{
    if (atomic_get(&is_initialised) == false)
    {
        return -EAGAIN;
    }

    LOG_INF("Connecting to LTE network.");
    int retval = lte_lc_connect_async(NULL);
    if (retval)
    {
        LOG_ERR("Failed to set connect to LTE network: %d", retval);
        return retval;
    }

    atomic_set(&modem_state, MODEM_MNGR_NORMAL);

    k_work_reschedule(&connection_timeout_dwork, K_SECONDS(LTE_INIT_REGISTRATION_TIMEOUT_SECONDS));

    return retval;
}

int modem_mngr_deinit(void)
{
    if (atomic_get(&is_initialised) == false)
    {
        return -EAGAIN;
    }

    int retval;

    k_work_cancel_delayable(&connection_dwork);
    k_work_cancel_delayable(&connection_timeout_dwork);
    k_work_cancel_delayable(&retry_connection_dwork);

    retval = modem_mngr_power_off();
    if (retval)
    {
        return retval;
    }

    k_sleep(K_MSEC(100));

    LOG_INF("Turning modem off.");
    retval = nrf_modem_lib_shutdown();
    if (retval < 0 && retval != -NRF_EPERM)
    {
        LOG_ERR("Failed to turn modem off: %d", retval);
        return retval;        
    }

    k_sleep(K_MSEC(100));

    lte_lc_deregister_handler(modem_mngr_lte_handler);

    LOG_INF("Stopping modem manager thread.");
    k_thread_abort(thread_id);

    return 0;
}

static int modem_mngr_configure(void)
{
    int retval;

    LOG_INF("Setting modem system mode.");
    retval = lte_lc_system_mode_set(
        LTE_LC_SYSTEM_MODE_LTEM_NBIOT_GPS, LTE_LC_SYSTEM_MODE_PREFER_AUTO);
    if (retval) 
    {
        LOG_ERR("Failed to configure modem system mode: %d", retval);
        return retval;
    }

    LOG_INF("Configuring PSM settings.");
    retval = lte_lc_psm_param_set_seconds(
        PSM_REQUESTED_TAU_SECONDS, PSM_REQUESTED_ACTIVE_TIME_SECONDS);
    if (retval) 
    {
        LOG_ERR("Failed to set PSM paramerts: %d", retval);
        return retval;
    }

    LOG_INF("Enabling PSM.");
    retval = lte_lc_psm_req(true);
    if (retval) 
    {
        LOG_ERR("PSM request failed: %d", retval);
        return retval;
    }

    LOG_INF("Enabling proprietary PSM.");
    retval = lte_lc_proprietary_psm_req(true);
    if (retval) 
    {
        LOG_ERR("Proprietary PSM request failed: %d", retval);
        return retval;
    }

    LOG_INF("Configuring PDN context.");
    retval = modem_mngr_configure_pdn();
    if (retval)
    { 
        return retval;
    }

    return 0;
}

static int modem_mngr_configure_pdn(void)
{
    int retval;

    /* Configure default PDP context for IPv4 only */
    retval = lte_lc_pdn_ctx_configure(0, NULL, LTE_LC_PDN_FAM_IPV4, NULL);
    if (retval) 
    {
        LOG_ERR("PDN configuration failed: %d", retval);
        return retval;
    }

    LOG_INF("Default PDP context configured.");

    return 0;
}

static void modem_mngr_thread_func(void* param1, void* param2, void* param3)
{
    while (true)
    {
        k_sem_take(&registration_update_sem, K_FOREVER);
        enum lte_lc_nw_reg_status registration_status = last_reg_status;

        if (atomic_get(&modem_state) != MODEM_MNGR_NORMAL)
        {
            return;
        }

        switch (registration_status)
        {
            case LTE_LC_NW_REG_REGISTERED_HOME:
            case LTE_LC_NW_REG_REGISTERED_ROAMING:
            {
                const char* network_type = 
                    registration_status == LTE_LC_NW_REG_REGISTERED_HOME ? "home" : "roaming";
                LOG_INF("Modem registered to %s network.", network_type);
                atomic_set(&is_modem_registered, true);
                k_work_cancel_delayable(&connection_timeout_dwork);
                break;
            }

            case LTE_LC_NW_REG_NOT_REGISTERED:
            case LTE_LC_NW_REG_UNKNOWN:
            {
                LOG_INF("Modem not registered to network / in unknown state.");
                /* Modem might not be actively searching for suitable network. */
                k_work_reschedule(&connection_timeout_dwork, K_SECONDS(LTE_NOT_REGISTERED_TIMEOUT_SECONDS));
                break;
            }

            case LTE_LC_NW_REG_SEARCHING:
            {
                LOG_INF("Modem is searching for a suitable network.");
                /* Modem is actively searching for suitable network. */
                k_work_reschedule(&connection_timeout_dwork, K_SECONDS(LTE_SEARCHING_TIMEOUT_SECONDS));
                break;
            }

            case LTE_LC_NW_REG_REGISTRATION_DENIED:
            {
                LOG_WRN("Modem registration denied by the network.");
                /* Network rejected registration. This can be temporary or permenent. */
                k_work_reschedule(&connection_timeout_dwork, K_SECONDS(LTE_REGISTRATION_DENIED_TIMEOUT_SECONDS));
                break;
            }

            case LTE_LC_NW_REG_UICC_FAIL:
            {
                LOG_WRN("Modem not registered due to UICC failure.");
                k_work_reschedule(&connection_timeout_dwork, K_SECONDS(LTE_UICC_FAIL_TIMEOUT_SECONDS));
                break;
            }

            case LTE_LC_NW_REG_RX_ONLY_NOT_REGISTERED:
            case LTE_LC_NW_REG_RX_ONLY_REGISTERED_HOME:
            case LTE_LC_NW_REG_RX_ONLY_SEARCHING:
            case LTE_LC_NW_REG_RX_ONLY_REGISTRATION_DENIED:
            case LTE_LC_NW_REG_RX_ONLY_UNKNOWN:
            case LTE_LC_NW_REG_RX_ONLY_REGISTERED_ROAMING:
            case LTE_LC_NW_REG_NO_SUITABLE_CELL:
            {
                /*
                 *  Ignore as this is only supported by mfw_nrf9151-ntn modem firmware
                */
                break;
            }

            default:
            {
                break;
            }
        }
    }
}

static void modem_mngr_lte_handler(const struct lte_lc_evt* const evt)
{
    switch (evt->type)
    {
        case LTE_LC_EVT_NW_REG_STATUS:
        {
            last_reg_status = evt->nw_reg_status;
            k_sem_give(&registration_update_sem);
            break;
        }
        case LTE_LC_EVT_PSM_UPDATE:
        {
            LOG_INF("PSM parameter update: TAU: %d, Active time: %d seconds",
                evt->psm_cfg.tau, evt->psm_cfg.active_time);
            break;
        }
        case LTE_LC_EVT_EDRX_UPDATE: 
        {
            LOG_INF("eDRX parameter update: eDRX: %.2f, PTW: %.2f",
                (double)evt->edrx_cfg.edrx, (double)evt->edrx_cfg.ptw);
            break;
        }
        case LTE_LC_EVT_RRC_UPDATE:
        {
            LOG_INF("RRC mode: %s", evt->rrc_mode == LTE_LC_RRC_MODE_CONNECTED ? "Connected" : "Idle");
            break;
        }
        case LTE_LC_EVT_CELL_UPDATE:
        {
            LOG_INF("Cell update: Cell ID: %d, Tracking Area Code: %d, Physical Cell ID: %d",
                evt->cell.id, evt->cell.tac, evt->cell.phys_cell_id);
            break;
        }
        case LTE_LC_EVT_LTE_MODE_UPDATE:
        {
            /* The currently active LTE mode is updated. If a system mode that
             * enables both LTE-M and NB-IoT is configured, the modem may change
             * the currently active LTE mode based on the system mode preference
             * and network availability. This event will then indicate which
             * LTE mode is currently used by the modem. */
            const char* current_system_mode = "Unknown";
            switch (evt->lte_mode)
            {
                case LTE_LC_LTE_MODE_NONE:
                    current_system_mode = "None";
                    break;
                case LTE_LC_LTE_MODE_LTEM:
                    current_system_mode = "LTE-M";
                    break;
                case LTE_LC_LTE_MODE_NBIOT:
                    current_system_mode = "NB-IoT";
                    break;
                case LTE_LC_LTE_MODE_NTN_NBIOT:
                    current_system_mode = "NTN NB-IoT";
                    break;
            }
            LOG_INF("Currently active system mode: %s", current_system_mode);
            break;
        }
        #if defined(CONFIG_LTE_LC_TAU_PRE_WARNING_NOTIFICATIONS)
        case LTE_LC_EVT_TAU_PRE_WARNING:
        {
            /* Tracking Area Update pre-warning.
             * This event will be received a configurable amount of time before TAU is
             * scheduled to occur. This gives the application the opportunity to send data
             * over the network before the TAU happens, thus saving power by avoiding
             * sending data and the TAU separately. */
            LOG_INF("TAU pre warning: time %lld", evt->time);
            break;
        }
        #endif
        case LTE_LC_EVT_RAI_UPDATE:
        {
            LOG_INF("RAI configuration update: Cell ID: %d, MCC: %d, MNC: %d, AS-RAI: %d, CP-RAI: %d",
                evt->rai_cfg.cell_id, evt->rai_cfg.mcc, evt->rai_cfg.mnc, evt->rai_cfg.as_rai, evt->rai_cfg.cp_rai);
            break;
        }
        case LTE_LC_EVT_PDN:
        {
            const char* pdn_event;
            switch (evt->pdn.type)
            {
                case LTE_LC_EVT_PDN_ACTIVATED: 
                    pdn_event = "activated";
                    break;
                case LTE_LC_EVT_PDN_DEACTIVATED: 
                    pdn_event = "deactivated";
                    break;
                case LTE_LC_EVT_PDN_IPV6_UP: 
                    pdn_event = "IPv6 up";
                    break;
                case LTE_LC_EVT_PDN_IPV6_DOWN: 
                    pdn_event = "IPv6 down";
                    break;
                case LTE_LC_EVT_PDN_SUSPENDED: 
                    pdn_event = "suspended";
                    break;
                case LTE_LC_EVT_PDN_RESUMED: 
                    pdn_event = "resumed";
                    break;
                case LTE_LC_EVT_PDN_NETWORK_DETACH: 
                    pdn_event = "network detach";
                    break;
                case LTE_LC_EVT_PDN_APN_RATE_CONTROL_ON: 
                    pdn_event = "APN rate control on";
                    break;
                case LTE_LC_EVT_PDN_APN_RATE_CONTROL_OFF: 
                    pdn_event = "APN rate control off";
                    break;
                case LTE_LC_EVT_PDN_CTX_DESTROYED:
                    pdn_event = "context destroyed";
                    break;
            }

            LOG_INF("PDN event: PDP context %d %s", evt->pdn.cid, pdn_events[evt->pdn.type]);
            break;            
        }
        default:
            break;
	}
}

static int modem_mngr_offline(void)
{
    if (atomic_get(&is_initialised) == false)
    {
        return -EAGAIN;
    }

    int retval;

    LOG_INF("Setting modem to offline mode.");
    retval = lte_lc_offline();
    if (retval) 
    {
        LOG_ERR("Failed to set modem mode: %d", retval);
        return retval;
    }

    atomic_set(&modem_state, MODEM_MNGR_OFFLINE);

    return 0;
}

static int modem_mngr_power_off(void)
{
    if (atomic_get(&is_initialised) == false)
    {
        return -EAGAIN;
    }

    int retval;

    LOG_INF("Setting modem to powered off mode.");
    retval = lte_lc_power_off();
    if (retval) 
    {
        LOG_ERR("Failed to set modem mode: %d", retval);
        return retval;
    }

    atomic_set(&modem_state, MODEM_MNGR_POWERED_OFF);

    return 0;
}

static void modem_mngr_schedule_next_attempt(void)
{
    atomic_t attempts = atomic_get(&connections_attempt);
    int next_reattempt_hours = NEXT_REATTEMPT_PERIOD_HOURS - attempts * RECONNECTION_GRACE_PERIOD_HOURS;
    atomic_set(&connections_attempt, 0);

    LOG_INF("Scheduling another connection attempt in a different time. Next attemp in %d hours.", next_reattempt_hours);
    k_work_reschedule(&connection_dwork, K_HOURS(next_reattempt_hours));    
}

static void modem_mngr_connection_handler(struct k_work* work)
{
    atomic_inc(&connections_attempt);
    modem_mngr_connect();
}

static void modem_mngr_connection_timeout_handler(struct k_work* work)
{
    size_t attempts = (size_t)atomic_get(&connections_attempt);

    if (attempts < MAX_CONNECTION_ATTEMPTS)
    {
        LOG_INF("Connection attempt %u/%u. Next attempt in %u hours.",
            attempts + 1, MAX_CONNECTION_ATTEMPTS, RECONNECTION_GRACE_PERIOD_HOURS);
        modem_mngr_offline();
        k_work_reschedule(&retry_connection_dwork, K_HOURS(RECONNECTION_GRACE_PERIOD_HOURS));
    }
    else
    {
        LOG_INF("Connection attempt %u/%u. Attempting reconnection later.",
            attempts + 1, MAX_CONNECTION_ATTEMPTS);
        modem_mngr_power_off();
        modem_mngr_schedule_next_attempt();
    }
}

static void modem_mngr_retry_connection_handler(struct k_work* work)
{
    atomic_inc(&connections_attempt);
    int retval = modem_mngr_connect();
    if (retval)
    {
        LOG_ERR("Failed to reconnect to LTE network: %d", retval);
        modem_mngr_schedule_next_attempt();
    }
}