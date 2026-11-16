idf_component_register(
    SRCS
        "src/vika_kws.c"
        "src/vika_features.c"
        "src/vika_nn.c"
    INCLUDE_DIRS
        "include"
    PRIV_INCLUDE_DIRS
        "src"
    REQUIRES
        esp_timer
        esp_system
        log
        heap
)

target_compile_options(${COMPONENT_LIB} PRIVATE -O3 -ffast-math)

