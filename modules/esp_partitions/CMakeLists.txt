idf_component_register(SRCS "list.cpp" INCLUDE_DIRS "include"
    REQUIRES NaWServer PRIV_REQUIRES esp_partition)
target_compile_features(${COMPONENT_LIB} PRIVATE cxx_std_17)
target_include_directories(${COMPONENT_LIB} PRIVATE "${NABOOTLOADER_KEY_DIR}" "../web")
