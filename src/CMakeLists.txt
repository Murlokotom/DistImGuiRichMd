# Unmodified upstream imgui_rich_md (+ md4c, MicroTeX, stb_image, embedded fonts and images),
# compiled against the host's Dear ImGui headers. The same archives are linked into every plugin
# mode: in STATIC/SHARED their Dear ImGui calls resolve to the host runtime; in IPLUGIN they
# resolve to imgui_tunnel_shim.cpp.
set(DISTRICHMD_LIB_DIR "${DISTRICHMD_UPSTREAM_DIR}/imgui_rich_md")
set(DISTRICHMD_GENERATED_DIR "${CMAKE_BINARY_DIR}/generated")
file(MAKE_DIRECTORY "${DISTRICHMD_GENERATED_DIR}")

find_package(Freetype REQUIRED)
# MicroTeX (LaTeX backend): static library, glyphs rasterized through FreeType by imgui_rich_md
# (typeface only, no vector paths; fonts are given explicitly from memory).
set(MICROTEX_BUILD_STATIC ON)
set(MICROTEX_GLYPH_RENDER_TYPE 2)
set(MICROTEX_HAVE_AUTO_FONT_FIND OFF)
set(HAVE_LOG OFF)
add_subdirectory("${DISTRICHMD_MICROTEX_DIR}" "${CMAKE_BINARY_DIR}/microtex_build" EXCLUDE_FROM_ALL)
if(NOT WIN32)
    # MicroTeX's utils.cpp constructs std::locale("en_US.UTF-8") on non-Windows platforms,
    # which throws on minimal Linux systems without that locale generated. Its own Windows
    # branch uses the portable "C" locale; select that branch for the locale only.
    target_compile_definitions(microtex PRIVATE __WIN32__)
endif()

set(DISTRICHMD_MD4C_SOURCES
    "${DISTRICHMD_MD4C_DIR}/src/md4c.c"
    "${DISTRICHMD_MD4C_DIR}/src/entity.c")

set(DISTRICHMD_UPSTREAM_SOURCES
    "${DISTRICHMD_LIB_DIR}/rich_md.cpp"
    "${DISTRICHMD_LIB_DIR}/narrative_programming.cpp"
    "${DISTRICHMD_LIB_DIR}/internal/rich_md_renderer.cpp"
    "${DISTRICHMD_LIB_DIR}/internal/rich_md_search.cpp"
    "${DISTRICHMD_LIB_DIR}/backends/mermaid/rich_md_mermaid.cpp"
    "${DISTRICHMD_LIB_DIR}/backends/mermaid/mermaid_parse.cpp"
    "${DISTRICHMD_LIB_DIR}/backends/mermaid/mermaid_layout.cpp"
    "${DISTRICHMD_LIB_DIR}/backends/mermaid/mermaid_draw.cpp"
    "${DISTRICHMD_LIB_DIR}/third_party/stb_image_impl.cpp")

function(districhmd_configure_upstream target)
    target_compile_features(${target} PUBLIC cxx_std_17)
    target_compile_definitions(${target} PUBLIC
        IMGUI_RICHMD_WITH_MERMAID
        IMGUI_RICHMD_WITH_LATEX
        IMGUI_RICHMD_EMBED_ASSETS)
    target_include_directories(${target} PRIVATE
        "${DISTRICHMD_UPSTREAM_DIR}"
        "${DISTRICHMD_LIB_DIR}"
        "${DISTRICHMD_MD4C_DIR}/src"
        "${DISTRICHMD_GENERATED_DIR}"
        "${DISTIMGUICT_IMGUI_INCLUDE_DIR}"
        "${DISTIMGUI_INCLUDE_DIR}")
    target_include_directories(${target} INTERFACE
        "$<INSTALL_INTERFACE:include/imgui_rich_md>")
    set_target_properties(${target} PROPERTIES
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED ON
        C_STANDARD 99
        C_STANDARD_REQUIRED ON
        POSITION_INDEPENDENT_CODE ON)
endfunction()

# Isolated plugin copy: every ImGui call resolves to imgui_tunnel_shim.cpp, so it has no host
# runtime dependency and no exported symbols.
add_library(richmd_upstream STATIC ${DISTRICHMD_MD4C_SOURCES} ${DISTRICHMD_UPSTREAM_SOURCES})
districhmd_configure_upstream(richmd_upstream)
target_link_libraries(richmd_upstream PUBLIC DistImgui::imgui_config)
set_target_properties(richmd_upstream PROPERTIES
    CXX_VISIBILITY_PRESET hidden
    C_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON)

if(STATIC OR SHARED)
    # Direct copy: links the host runtime and exports the unmodified upstream API.
    add_library(richmd_upstream_direct STATIC ${DISTRICHMD_MD4C_SOURCES} ${DISTRICHMD_UPSTREAM_SOURCES})
    districhmd_configure_upstream(richmd_upstream_direct)
    target_link_libraries(richmd_upstream_direct PUBLIC DistImgui::imgui_config DistImgui::runtime)
    set_target_properties(richmd_upstream_direct PROPERTIES
        CXX_VISIBILITY_PRESET default
        C_VISIBILITY_PRESET default
        VISIBILITY_INLINES_HIDDEN OFF)
endif()

# LaTeX backend: imgui_rich_md's MicroTeX + FreeType wrapper (RGBA formula bitmaps).
set(DISTRICHMD_LATEX_SOURCES
    "${DISTRICHMD_LIB_DIR}/backends/latex/rich_md_latex.cpp"
    "${DISTRICHMD_LIB_DIR}/backends/latex/internal/graphic_freetype.cpp")

function(districhmd_configure_latex target)
    target_compile_features(${target} PUBLIC cxx_std_17)
    target_include_directories(${target} PRIVATE
        "${DISTRICHMD_UPSTREAM_DIR}"
        "${DISTRICHMD_LIB_DIR}"
        "${DISTIMGUICT_IMGUI_INCLUDE_DIR}"
        "${DISTIMGUI_INCLUDE_DIR}"
        ${FREETYPE_INCLUDE_DIRS})
    set_target_properties(${target} PROPERTIES
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED ON
        CXX_VISIBILITY_PRESET default
        VISIBILITY_INLINES_HIDDEN OFF
        POSITION_INDEPENDENT_CODE ON)
endfunction()

add_library(richmd_latex STATIC ${DISTRICHMD_LATEX_SOURCES})
districhmd_configure_latex(richmd_latex)
target_link_libraries(richmd_latex PUBLIC microtex Freetype::Freetype)
if(TARGET DistImgui::runtime)
    target_link_libraries(richmd_latex PUBLIC DistImgui::runtime)
endif()

if(IPLUGIN)
    # Static FreeType variant so the isolated plugin has no external FreeType dependency.
    districhmd_provide_bundled_freetype(DISTRICHMD_BUNDLED_FREETYPE)
    add_library(richmd_latex_iplugin STATIC ${DISTRICHMD_LATEX_SOURCES})
    districhmd_configure_latex(richmd_latex_iplugin)
    target_link_libraries(richmd_latex_iplugin PUBLIC microtex ${DISTRICHMD_BUNDLED_FREETYPE})
endif()

# Embed the fonts, the LaTeX math font and the broken-image asset (gzipped at build time by the
# upstream cmake helper).
include("${DISTRICHMD_UPSTREAM_DIR}/cmake/imgui_richmd_embed_files.cmake")
imgui_richmd_embed_files(richmd_upstream imgui_richmd_embedded_assets
    BASE_DIR "${DISTRICHMD_UPSTREAM_DIR}/assets"
    FILES
        fonts/Roboto/Roboto-Regular.ttf
        fonts/Roboto/Roboto-Bold.ttf
        fonts/Roboto/Roboto-RegularItalic.ttf
        fonts/Roboto/Roboto-BoldItalic.ttf
        fonts/Inconsolata-Medium.ttf
        fonts/latex/latinmodern-math.clm1
        fonts/latex/latinmodern-math.otf
        images/markdown_broken_image.png)
if(TARGET richmd_upstream_direct)
    set(DISTRICHMD_EMBEDDED_SOURCE "${CMAKE_CURRENT_BINARY_DIR}/imgui_richmd_embedded_assets.cpp")
    set_source_files_properties("${DISTRICHMD_EMBEDDED_SOURCE}" PROPERTIES GENERATED TRUE)
    target_sources(richmd_upstream_direct PRIVATE "${DISTRICHMD_EMBEDDED_SOURCE}")
    add_dependencies(richmd_upstream_direct richmd_upstream)
endif()

function(distimgui_richmd_configure_target target direct)
    if(direct)
        target_include_directories(${target} PUBLIC
            "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>"
            "$<BUILD_INTERFACE:${DISTRICHMD_UPSTREAM_DIR}>"
            "$<BUILD_INTERFACE:${DISTRICHMD_UPSTREAM_DIR}/imgui_rich_md>"
            "$<INSTALL_INTERFACE:include>"
            "$<INSTALL_INTERFACE:include/imgui_rich_md>")
    else()
        target_include_directories(${target} PUBLIC
            "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>"
            "$<INSTALL_INTERFACE:include>")
    endif()
    target_include_directories(${target} PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${DISTIMGUI_INCLUDE_DIR}"
        "${DISTIMGUICT_IMGUI_INCLUDE_DIR}"
        "${DISTRICHMD_UPSTREAM_DIR}"
        "${DISTRICHMD_LIB_DIR}")
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    target_link_libraries(${target} PUBLIC DistImgui::imgui_config)
    set_target_properties(${target} PROPERTIES
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN ON
        POSITION_INDEPENDENT_CODE ON)
endfunction()

if(STATIC)
    add_library(distimgui_richmd_static STATIC
        "${CMAKE_CURRENT_SOURCE_DIR}/plugin.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/direct.cpp")
    distimgui_richmd_configure_target(distimgui_richmd_static TRUE)
    target_compile_definitions(distimgui_richmd_static PRIVATE
        DISTIMGUIRICHMD_STATIC=1 DISTIMGUIRICHMD_DIRECT=1)
    target_compile_definitions(distimgui_richmd_static INTERFACE DISTIMGUIRICHMD_STATIC=1)
    target_link_libraries(distimgui_richmd_static PUBLIC richmd_upstream_direct richmd_latex DistImgui::runtime)
    if(TARGET DistImgui::dist_imgui_host_services)
        target_link_libraries(distimgui_richmd_static PUBLIC DistImgui::dist_imgui_host_services)
    endif()
    set_target_properties(distimgui_richmd_static PROPERTIES
        CXX_STANDARD ${DISTRICHMD_DIRECT_CXX_STANDARD}
        CXX_STANDARD_REQUIRED ON
        OUTPUT_NAME distimgui_richmd_static
        EXPORT_NAME plugin_static)
endif()

if(SHARED)
    add_library(distimgui_richmd_shared SHARED
        "${CMAKE_CURRENT_SOURCE_DIR}/plugin.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/direct.cpp")
    distimgui_richmd_configure_target(distimgui_richmd_shared TRUE)
    target_compile_definitions(distimgui_richmd_shared PRIVATE
        DISTIMGUIRICHMD_SHARED=1 DISTIMGUIRICHMD_DIRECT=1)
    target_compile_definitions(distimgui_richmd_shared INTERFACE DISTIMGUIRICHMD_SHARED=1)
    target_link_libraries(distimgui_richmd_shared PRIVATE richmd_upstream_direct richmd_latex)
    target_link_libraries(distimgui_richmd_shared PUBLIC DistImgui::runtime)
    if(TARGET DistImgui::dist_imgui_host_services)
        target_link_libraries(distimgui_richmd_shared PUBLIC DistImgui::dist_imgui_host_services)
    endif()
    set_target_properties(distimgui_richmd_shared PROPERTIES
        CXX_VISIBILITY_PRESET default
        VISIBILITY_INLINES_HIDDEN OFF)
    if(WIN32)
        target_link_libraries(distimgui_richmd_shared PRIVATE shell32)
        target_link_options(distimgui_richmd_shared PRIVATE
            -Wl,--export-all-symbols -Wl,--enable-runtime-pseudo-reloc)
    else()
        target_link_options(distimgui_richmd_shared PRIVATE -Wl,-z,defs)
    endif()
    set_target_properties(distimgui_richmd_shared PROPERTIES
        CXX_STANDARD ${DISTRICHMD_DIRECT_CXX_STANDARD}
        CXX_STANDARD_REQUIRED ON
        OUTPUT_NAME distimgui_richmd_shared
        EXPORT_NAME plugin_shared)
endif()

if(IPLUGIN)
    add_library(distimgui_richmd_iplugin SHARED
        "${CMAKE_CURRENT_SOURCE_DIR}/plugin.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/imgui_tunnel_shim.cpp")
    distimgui_richmd_configure_target(distimgui_richmd_iplugin FALSE)
    target_compile_definitions(distimgui_richmd_iplugin PRIVATE DISTIMGUIRICHMD_IPLUGIN=1)
    target_compile_definitions(distimgui_richmd_iplugin INTERFACE DISTIMGUIRICHMD_IPLUGIN=1)
    target_link_libraries(distimgui_richmd_iplugin PRIVATE richmd_upstream richmd_latex_iplugin)
    if(WIN32)
        target_link_libraries(distimgui_richmd_iplugin PRIVATE shell32)
        # Isolated plugin: statically link the C/C++ runtime and winpthread into the DLL.
        target_link_options(distimgui_richmd_iplugin PRIVATE
            -static -Wl,--no-undefined -Wl,--exclude-libs,ALL -Wl,--enable-runtime-pseudo-reloc)
    else()
        target_link_options(distimgui_richmd_iplugin PRIVATE
            -static-libgcc -static-libstdc++ -Wl,-z,defs -Wl,-z,nodelete -Wl,--exclude-libs,ALL)
    endif()
    set_target_properties(distimgui_richmd_iplugin PROPERTIES
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED ON
        OUTPUT_NAME distimgui_richmd_iplugin
        EXPORT_NAME plugin_iplugin)
endif()
