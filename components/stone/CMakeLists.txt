idf_component_register(
    SRCS
        "Stone_HMI_Send.cpp"
        "Stone_HMI_Recv.cpp"
        "Stone_HMI_CmdGeneral.cpp"
        "Stone_HMI_CmdSystem.cpp"
        "Stone_HMI_CmdWidget.cpp"
        "yyjson.c"
    INCLUDE_DIRS "."
    REQUIRES arduino_compat
)

# Driver de terceros: no tratar sus warnings como errores.
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-error)
