# Unmodified upstream imgui_rich_md (+ md4c, MicroTeX, stb_image, embedded fonts and images),
# compiled against the host's Dear ImGui headers for types only.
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

add_library(richmd_upstream STATIC ${DISTRICHMD_MD4C_SOURCES} ${DISTRICHMD_UPSTREAM_SOURCES})
target_compile_features(richmd_upstream PUBLIC cxx_std_17)
target_compile_definitions(richmd_upstream PUBLIC
    IMGUI_RICHMD_WITH_MERMAID
    IMGUI_RICHMD_WITH_LATEX
    IMGUI_RICHMD_EMBED_ASSETS)
target_include_directories(richmd_upstream PUBLIC
    "${DISTRICHMD_UPSTREAM_DIR}"
    "${DISTRICHMD_LIB_DIR}")
target_include_directories(richmd_upstream PRIVATE
    "${DISTRICHMD_MD4C_DIR}/src"
    "${DISTRICHMD_GENERATED_DIR}"
    "${DISTIMGUICT_IMGUI_INCLUDE_DIR}"
    "${DISTIMGUI_INCLUDE_DIR}")
set_target_properties(richmd_upstream PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    C_STANDARD 99
    C_STANDARD_REQUIRED ON
    CXX_VISIBILITY_PRESET hidden
    C_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
    POSITION_INDEPENDENT_CODE ON)

# LaTeX backend: imgui_rich_md's MicroTeX + FreeType wrapper (RGBA formula bitmaps).
add_library(richmd_latex STATIC
    "${DISTRICHMD_LIB_DIR}/backends/latex/rich_md_latex.cpp"
    "${DISTRICHMD_LIB_DIR}/backends/latex/internal/graphic_freetype.cpp")
target_compile_features(richmd_latex PUBLIC cxx_std_17)
target_include_directories(richmd_latex PUBLIC
    "${DISTRICHMD_UPSTREAM_DIR}"
    "${DISTRICHMD_LIB_DIR}")
target_include_directories(richmd_latex PRIVATE
    "${DISTIMGUICT_IMGUI_INCLUDE_DIR}"
    "${DISTIMGUI_INCLUDE_DIR}")
target_link_libraries(richmd_latex PUBLIC microtex Freetype::Freetype)
set_target_properties(richmd_latex PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
    POSITION_INDEPENDENT_CODE ON)
target_link_libraries(richmd_upstream PUBLIC richmd_latex)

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

# The plugin: tunnel adapters plus the Dear ImGui API adapter over the host UI tunnel. No Dear ImGui
# source is compiled or linked here.
add_library(distimgui_richmd_plugin SHARED
    plugin.cpp
    imgui_tunnel_shim.cpp)
target_include_directories(distimgui_richmd_plugin PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${DISTIMGUI_INCLUDE_DIR}"
    "${DISTIMGUICT_IMGUI_INCLUDE_DIR}"
    "${DISTRICHMD_UPSTREAM_DIR}"
    "${DISTRICHMD_LIB_DIR}")
target_compile_options(distimgui_richmd_plugin PRIVATE -Wall -Wextra -Wpedantic)
set_target_properties(distimgui_richmd_plugin PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
    POSITION_INDEPENDENT_CODE ON)
target_link_libraries(distimgui_richmd_plugin PRIVATE richmd_upstream)
if(WIN32)
    target_link_libraries(distimgui_richmd_plugin PRIVATE shell32)
    target_link_options(distimgui_richmd_plugin PRIVATE
        -static-libgcc -static-libstdc++
        -Wl,--no-undefined
        -Wl,--exclude-libs,ALL
        -Wl,--enable-runtime-pseudo-reloc)
else()
    target_link_options(distimgui_richmd_plugin PRIVATE
        -static-libgcc -static-libstdc++
        -Wl,-z,defs
        -Wl,-z,nodelete
        -Wl,--exclude-libs,ALL)
endif()
