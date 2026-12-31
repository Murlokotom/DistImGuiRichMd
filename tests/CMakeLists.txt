# Tests in every enabled plugin mode. STATIC and SHARED link the plugin directly; IPLUGIN loads
# the isolated DLL through distimgui's loader and UI tunnel. A parity test compares the results of
# all modes; broker and isolation tests apply to IPLUGIN only.

find_package(Python3 COMPONENTS Interpreter)

function(distimgui_richmd_test_target target plugin_target is_iplugin)
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    distimgui_copy_prefix_dlls(${target})
    target_link_libraries(${target} PRIVATE
        ${plugin_target}
        DistImgui::runtime
        DistImgui::imgui_renderer_null
        DistImgui::imgui_fonts_stb
        DistImgui::imgui_fonts_freetype)
    if(is_iplugin)
        target_link_libraries(${target} PRIVATE
            DistImgui::dist_imgui_loader
            DistImgui::dist_imgui_host_services
            DistImgui::dist_imgui_widget_tunnel
            DistImgui::dist_imgui_abi)
        add_dependencies(${target} ${plugin_target})
        distimgui_copy_target_dll(${target} ${plugin_target})
    endif()
endfunction()

set(DISTRICHMD_PARITY_ARGS "")

if(STATIC)
    add_executable(richmd_smoke_static smoke/main.cpp)
    distimgui_richmd_test_target(richmd_smoke_static distimgui_richmd_static FALSE)
    add_test(NAME richmd_smoke_static COMMAND richmd_smoke_static)
    list(APPEND DISTRICHMD_PARITY_ARGS --static-exe $<TARGET_FILE:richmd_smoke_static>)
    add_executable(richmd_upstream_static upstream_smoke/main.cpp)
    distimgui_richmd_test_target(richmd_upstream_static distimgui_richmd_static FALSE)
    add_test(NAME richmd_upstream_static COMMAND richmd_upstream_static)
endif()
if(SHARED)
    add_executable(richmd_smoke_shared smoke/main.cpp)
    distimgui_richmd_test_target(richmd_smoke_shared distimgui_richmd_shared FALSE)
    distimgui_copy_target_dll(richmd_smoke_shared distimgui_richmd_shared)
    add_test(NAME richmd_smoke_shared COMMAND richmd_smoke_shared)
    list(APPEND DISTRICHMD_PARITY_ARGS --shared-exe $<TARGET_FILE:richmd_smoke_shared>)
    add_executable(richmd_upstream_shared upstream_smoke/main.cpp)
    distimgui_richmd_test_target(richmd_upstream_shared distimgui_richmd_shared FALSE)
    distimgui_copy_target_dll(richmd_upstream_shared distimgui_richmd_shared)
    add_test(NAME richmd_upstream_shared COMMAND richmd_upstream_shared)
endif()
if(IPLUGIN)
    add_executable(richmd_smoke_iplugin smoke/main.cpp)
    distimgui_richmd_test_target(richmd_smoke_iplugin distimgui_richmd_iplugin TRUE)
    add_test(NAME richmd_smoke_iplugin
        COMMAND richmd_smoke_iplugin $<TARGET_FILE:distimgui_richmd_iplugin>)
    list(APPEND DISTRICHMD_PARITY_ARGS
        --iplugin-exe $<TARGET_FILE:richmd_smoke_iplugin>
        --iplugin-plugin $<TARGET_FILE:distimgui_richmd_iplugin>)

    find_program(DISTRICHMD_OBJDUMP NAMES objdump)
    if(Python3_Interpreter_FOUND AND DISTRICHMD_OBJDUMP)
        add_test(NAME richmd_no_host_imports
            COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/check_isolated.py"
                    --binary $<TARGET_FILE:distimgui_richmd_iplugin>
                    --objdump "${DISTRICHMD_OBJDUMP}"
                    --forbid imgui dist_imgui)
    endif()

    if(WIN32 AND EXISTS "${DISTRICHMD_BROKER_EXE}")
        add_executable(richmd_broker_test broker_smoke/main.cpp)
        target_compile_options(richmd_broker_test PRIVATE -Wall -Wextra -Wpedantic)
        distimgui_copy_prefix_dlls(richmd_broker_test)
        target_link_libraries(richmd_broker_test PRIVATE
            DistImgui::runtime
            DistImgui::imgui_renderer_null
            DistImgui::imgui_fonts_stb
            DistImgui::imgui_fonts_freetype
            DistImgui::dist_imgui_host_services
            DistImgui::dist_imgui_broker_client
            DistImgui::dist_imgui_widget_tunnel
            DistImgui::dist_imgui_abi)
        add_dependencies(richmd_broker_test distimgui_richmd_iplugin)
        distimgui_copy_target_dll(richmd_broker_test distimgui_richmd_iplugin)
        add_test(NAME richmd_broker
            COMMAND richmd_broker_test "${DISTRICHMD_BROKER_EXE}" $<TARGET_FILE:distimgui_richmd_iplugin>)
    endif()
endif()

set(_mode_count 0)
if(STATIC)
    math(EXPR _mode_count "${_mode_count} + 1")
endif()
if(SHARED)
    math(EXPR _mode_count "${_mode_count} + 1")
endif()
if(IPLUGIN)
    math(EXPR _mode_count "${_mode_count} + 1")
endif()
if(Python3_Interpreter_FOUND AND _mode_count GREATER 1)
    add_test(NAME richmd_mode_parity
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/check_parity.py"
                ${DISTRICHMD_PARITY_ARGS})
endif()
