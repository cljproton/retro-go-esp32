idf_component_register(
    SRCS "webui.c"
    INCLUDE_DIRS "."
    REQUIRES retro-go esp_http_server esp_wifi
)
rg_setup_compile_options()

# launcher 额外联动其 GUI 与应用列表
if(RG_PROJECT_APP STREQUAL "launcher")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE RG_WEBUI_LAUNCHER)
    target_include_directories(${COMPONENT_LIB} PRIVATE "${CMAKE_CURRENT_LIST_DIR}/../../launcher/main")
endif()
