cmake_minimum_required(VERSION 3.13)

# Board: pico_w (RP2040) by default. Override for Pico 2 W:
#   cmake -DPICO_BOARD=pico2_w ..
if(NOT DEFINED PICO_BOARD)
    set(PICO_BOARD pico_w)
endif()

include(pico_sdk_import.cmake)

project(bt_bridge C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

pico_sdk_init()

add_executable(bt_bridge
    src/main.c
    src/usb_descriptors.c
    src/flash_store.c
    src/bt_init.c
    src/bt_bonds.c
    src/bt_classic_hid.c
    src/bt_ble_hogp.c
    src/usb_hid_out.c
    src/led.c
    src/button.c
    src/cli.c
    src/msc_disk.c
)

target_include_directories(bt_bridge PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/src
    ${CMAKE_CURRENT_LIST_DIR}/include
    ${CMAKE_CURRENT_LIST_DIR}
)

target_link_libraries(bt_bridge PRIVATE
    pico_stdlib
    pico_multicore
    pico_cyw43_arch_none      # CYW43 driver, no lwIP, no WiFi
    pico_btstack_classic      # Classic Bluetooth
    pico_btstack_ble          # BLE
    pico_btstack_cyw43        # BT HCI transport over CYW43
    pico_btstack_flash_bank   # TLV-on-flash bond storage (Classic + BLE)
    tinyusb_device
    tinyusb_board
    hardware_flash
    hardware_sync
    pico_flash            # flash_safe_execute for multicore-safe writes
)

# Enable Bluetooth on the CYW43 chip (off by default on cyw43_arch_none).
# Push BTstack's TLV flash bank to two sectors BELOW our state sector so we
# don't collide. Default is the last two sectors; we want the last for ours.
target_compile_definitions(bt_bridge PRIVATE
    CYW43_ENABLE_BLUETOOTH=1
    PICO_FLASH_BANK_TOTAL_SIZE=8192
    "PICO_FLASH_BANK_STORAGE_OFFSET=(PICO_FLASH_SIZE_BYTES - FLASH_SECTOR_SIZE - 8192)"
)

# We own the USB descriptors; don't let pico_stdio steal CDC.
pico_enable_stdio_usb(bt_bridge 0)
pico_enable_stdio_uart(bt_bridge 0)

pico_add_extra_outputs(bt_bridge)
