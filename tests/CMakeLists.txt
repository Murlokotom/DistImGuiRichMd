# The smoke test drives the plugin through the free functions in richmd.hpp.
add_executable(richmd_smoke_test smoke/main.cpp)
target_compile_options(richmd_smoke_test PRIVATE -Wall -Wextra -Wpedantic)
target_include_directories(richmd_smoke_test PRIVATE "${PROJECT_SOURCE_DIR}/include")
target_link_libraries(richmd_smoke_test PRIVATE
    DistImgui::imgui_core
    DistImgui::imgui_widgets
    DistImgui::imgui_fonts_stb
    DistImgui::imgui_renderer_null
    DistImgui::dist_imgui_loader
    DistImgui::dist_imgui_host_services
    DistImgui::dist_imgui_widget_tunnel
    DistImgui::dist_imgui_abi)
add_dependencies(richmd_smoke_test distimgui_richmd_plugin)
add_test(NAME richmd_smoke COMMAND richmd_smoke_test $<TARGET_FILE:distimgui_richmd_plugin>)

find_program(DISTRICHMD_PYTHON NAMES python python3)
find_program(DISTRICHMD_OBJDUMP NAMES objdump HINTS "C:/msys64/ucrt64/bin")
if(DISTRICHMD_PYTHON AND DISTRICHMD_OBJDUMP)
    add_test(NAME richmd_no_host_imports
        COMMAND "${DISTRICHMD_PYTHON}" "${PROJECT_SOURCE_DIR}/tools/check_isolated.py"
                --binary $<TARGET_FILE:distimgui_richmd_plugin>
                --objdump "${DISTRICHMD_OBJDUMP}"
                --forbid imgui dist_imgui)
endif()

# The same plugin in the broker process: the host talks to the plugin over shared memory and the
# plugin's Dear ImGui calls travel back to the host through the UI tunnel over IPC.
if(WIN32 AND EXISTS "${DISTRICHMD_BROKER_EXE}")
    add_executable(richmd_broker_test broker_smoke/main.cpp)
    target_compile_options(richmd_broker_test PRIVATE -Wall -Wextra -Wpedantic)
    target_include_directories(richmd_broker_test PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_link_libraries(richmd_broker_test PRIVATE
        DistImgui::imgui_core
        DistImgui::imgui_widgets
        DistImgui::imgui_fonts_stb
        DistImgui::imgui_renderer_null
        DistImgui::dist_imgui_host_services
        DistImgui::dist_imgui_broker_client
        DistImgui::dist_imgui_widget_tunnel
        DistImgui::dist_imgui_abi)
    add_dependencies(richmd_broker_test distimgui_richmd_plugin)
    add_test(NAME richmd_broker
        COMMAND richmd_broker_test "${DISTRICHMD_BROKER_EXE}" $<TARGET_FILE:distimgui_richmd_plugin>)
endif()
