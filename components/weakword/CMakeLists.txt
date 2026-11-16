idf_component_register(
    SRCS
        "weakword_model.c"
        "weakword_inference.c"
    INCLUDE_DIRS
        "include"
        "."
    REQUIRES
        vika_kws
)

