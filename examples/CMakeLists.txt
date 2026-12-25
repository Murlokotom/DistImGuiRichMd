# The interactive demo: a display module plus the imgui_rich_md plugin; no graphics header in the app.
set(DISTRICHMD_DISPLAY "glfw_gl3" CACHE STRING "Display module used by the rich markdown demo")
set(_display "DistImgui::imgui_display_${DISTRICHMD_DISPLAY}")
if(NOT TARGET ${_display})
    message(FATAL_ERROR "the installed package has no ${_display}; set DISTRICHMD_DISPLAY to a display module this composition provides")
endif()

add_executable(richmd_demo viewer_demo/main.cpp)
target_include_directories(richmd_demo PRIVATE "${PROJECT_SOURCE_DIR}/include")
target_compile_options(richmd_demo PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(richmd_demo PRIVATE
    ${_display}
    DistImgui::imgui_fonts_stb
    DistImgui::dist_imgui_widget_tunnel
    DistImgui::dist_imgui_loader
    DistImgui::dist_imgui_host_services)
add_dependencies(richmd_demo distimgui_richmd_plugin)
