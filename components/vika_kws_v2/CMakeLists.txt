idf_component_register(
    SRCS
        "src/vika_kws_v2.cpp"
        "src/vika_frontend.c"
    INCLUDE_DIRS
        "include"
    PRIV_INCLUDE_DIRS
        "src"
    REQUIRES
        esp_timer
        esp_system
        log
        heap
        espressif__esp-tflite-micro
)

target_compile_options(${COMPONENT_LIB} PRIVATE -O3 -ffast-math)

