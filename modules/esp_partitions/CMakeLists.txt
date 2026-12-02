idf_component_register(SRCS "list.cpp" INCLUDE_DIRS "include"
    REQUIRES NaWServer PRIV_REQUIRES esp_access esp_partition)
target_compile_features(${COMPONENT_LIB} PRIVATE cxx_std_17)
