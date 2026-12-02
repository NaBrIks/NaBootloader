idf_component_register(SRCS "storage.cpp" "../web/access.cpp" INCLUDE_DIRS "../web"
    PRIV_REQUIRES nvs_flash freertos)
target_compile_features(${COMPONENT_LIB} PUBLIC cxx_std_17)
include("${CMAKE_CURRENT_LIST_DIR}/../web/access.cmake")
nabootloader_access_default_key(${COMPONENT_LIB})
