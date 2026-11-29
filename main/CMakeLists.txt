idf_component_register(
    SRCS
        "main.cpp"
        "src/app.cpp"
        "src/Control.cpp"
        "src/Motor.cpp"
        "src/Watcher.cpp"
        "src/Thread.cpp"
        "src/hmi_helpers.cpp"
    INCLUDE_DIRS "include"
    REQUIRES arduino_compat stone esp_timer driver nvs_flash
)

# Código heredado de la rama Arduino: sus warnings no deben romper el build.
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-error)
