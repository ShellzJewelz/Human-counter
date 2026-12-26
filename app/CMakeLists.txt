cmake_minimum_required(VERSION 3.20.0)

set(ZEPHYR_EXTRA_MODULES
    ${CMAKE_CURRENT_SOURCE_DIR}/../ld2450
)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

project(app)

target_include_directories(app PRIVATE src)

target_sources(app PRIVATE src/main.c)
target_sources(app PRIVATE src/radar_ctrl.c)
target_sources(app PRIVATE src/target_pool.c)
target_sources(app PRIVATE src/target_mgmt.c)
target_sources(app PRIVATE src/bluetooth_ctrl.c)
target_sources(app PRIVATE src/notification_mgmt.c)
target_sources(app PRIVATE src/modem_mngr.c)
target_sources(app PRIVATE src/lwm2m_client.c)