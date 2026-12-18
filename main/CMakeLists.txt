# Chon backend thoai theo Kconfig: chi mot implementation duoc bien dich.
#
# Luu y: o pha CMAKE_BUILD_EARLY_EXPANSION (IDF quet REQUIRES truoc), cac bien
# CONFIG_* CHUA ton tai. Pha do khong dung SRCS nen chon gi cung duoc; chi o pha
# that moi kiem tra va chon dung backend.
if(CMAKE_BUILD_EARLY_EXPANSION)
    set(VOICE_BACKEND_SRCS "network/legacy_backend.c")
else()
    # Chot chan: neu Kconfig khong duoc nap (vi du Kconfig.projbuild dat sai cho,
    # phai o goc component main/), CMake se am tham roi ve nhanh else va build
    # nham backend ma khong bao gi. Bao loi thay vi vay.
    if(NOT CONFIG_VOICE_BACKEND_VIKA AND NOT CONFIG_VOICE_BACKEND_LEGACY)
        message(FATAL_ERROR
            "Khong thay CONFIG_VOICE_BACKEND_*. Kiem tra main/Kconfig.projbuild "
            "co nam o thu muc goc cua component main khong.")
    endif()

    if(CONFIG_VOICE_BACKEND_VIKA)
        set(VOICE_BACKEND_SRCS "network/vika_backend.c" "network/vika_protocol.c" "network/uplink_diag.c")
    else()
        set(VOICE_BACKEND_SRCS "network/legacy_backend.c")
    endif()
endif()

# Dieu khien thiet bi qua home gateway. Tat CONFIG_DEVICE_CONTROL_ENABLE thi
# khong bien dich file nao trong control/ -> firmware y nhu truoc.
set(DEVICE_CONTROL_SRCS "")
if(NOT CMAKE_BUILD_EARLY_EXPANSION AND CONFIG_DEVICE_CONTROL_ENABLE)
    set(DEVICE_CONTROL_SRCS
        "control/control_proto.c"
        "control/control_channel.c"
        "control/device_catalogue.c"
        "control/gw_discovery.c"
        "control/gw_bridge.c")
    if(CONFIG_SCHEDULE_ENABLE)
        list(APPEND DEVICE_CONTROL_SRCS
            "sched/sched_rule.c"
            "sched/sched_canon.c"
            "sched/sched_audio.c"
            "sched/scheduler.c")
    endif()
endif()

idf_component_register(
    SRCS
        "main.c"
        "audio/inmp441.c"
        "audio/audio_input.c"
        "audio/audio_output.c"
        "board/user_button.c"
        "board/touch_sensor.c"
        "board/volume_buttons.c"
        "network/wifi_manager.c"
        "network/websocket_client.c"
        "app/voice_session.c"
        "audio/audio_dispatcher.c"
        "audio/ack_voices.c"
        "audio/ack_voices_data.c"
        ${VOICE_BACKEND_SRCS}
        ${DEVICE_CONTROL_SRCS}
    INCLUDE_DIRS
        "."
        "board"
        "audio"
        "network"
        "app"
        "control"
        "sched"
    REQUIRES
        esp_driver_i2s
        esp_driver_gpio
        esp_wifi
        esp_event
        esp_netif
        nvs_flash
        esp_websocket_client
        esp_ringbuf
        esp_psram
        vika_kws_v2
        espressif__esp-tflite-micro
        espressif__cjson
        espressif__mqtt
        esp_timer
        mbedtls
        lwip
        esp_http_client
        esp_partition
)
