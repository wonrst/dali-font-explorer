# SPDX-FileCopyrightText: 2026 Bowon Ryu
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.16)
project(dali-font-explorer LANGUAGES CXX)
if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
add_compile_options(-Wall -Wextra -Wpedantic)

# Let FindPkgConfig search the SDK selected by -DCMAKE_INSTALL_PREFIX.
list(PREPEND CMAKE_PREFIX_PATH "${CMAKE_INSTALL_PREFIX}")
find_package(PkgConfig REQUIRED)
pkg_check_modules(ENGINE REQUIRED IMPORTED_TARGET fontconfig freetype2 harfbuzz icu-uc>=70)
add_library(explorer src/font/catalog.cpp src/font/face.cpp src/font/raster.cpp src/unicode/unicode.cpp src/unicode/emoji.cpp)
target_include_directories(explorer PUBLIC src)
target_link_libraries(explorer PUBLIC PkgConfig::ENGINE)
# Distributions can backport the paint and clip APIs independently of the version.
include(CheckCXXSourceCompiles)
set(CMAKE_REQUIRED_LIBRARIES PkgConfig::ENGINE)
check_cxx_source_compiles("
  #include <ft2build.h>
  #include FT_FREETYPE_H
  #include FT_COLOR_H
  int main()
  {
    FT_Face face{};
    FT_OpaquePaint root{};
    FT_COLR_Paint paint{};
    FT_ColorStop stop{};
    FT_ClipBox clip{};
    FT_Palette_Data info{};
    FT_Color* palette{};
    FT_Palette_Data_Get(face, &info);
    FT_Palette_Select(face, 0, &palette);
    FT_Get_Color_Glyph_Paint(face, 0, FT_COLOR_NO_ROOT_TRANSFORM, &root);
    FT_Get_Paint(face, root, &paint);
    FT_Get_Paint_Layers(face, &paint.u.colr_layers.layer_iterator, &root);
    FT_Get_Colorline_Stops(face, &stop, &paint.u.linear_gradient.colorline.color_stop_iterator);
    FT_Get_Color_Glyph_ClipBox(face, 0, &clip);
  }" HAVE_FT_COLRV1)
unset(CMAKE_REQUIRED_LIBRARIES)
if(HAVE_FT_COLRV1)
  target_sources(explorer PRIVATE src/font/colr.cpp)
  target_compile_definitions(explorer PRIVATE HAVE_FT_COLRV1)
endif()

add_library(workspace src/ui/theme.cpp src/ui/workspace.cpp src/ui/fonts.cpp
  src/ui/fallback.cpp src/ui/languages.cpp src/ui/pipeline.cpp src/ui/comparison.cpp src/ui/characters.cpp
  src/ui/sequences.cpp src/ui/sequence-analysis.cpp
  src/ui/shaping.cpp)
target_link_libraries(workspace PUBLIC explorer)

option(BUILD_DESKTOP "Build the DALi UI desktop application" ON)
if(BUILD_DESKTOP)
  pkg_check_modules(DALI REQUIRED IMPORTED_TARGET dali3-ui-foundation dali3-adaptor)
  find_package(Threads REQUIRED)
  function(configure_desktop target)
    target_sources(${target} PRIVATE src/main.cpp src/ui/canvas.cpp)
    target_link_libraries(${target} PRIVATE workspace PkgConfig::DALI Threads::Threads)
    set_target_properties(${target} PROPERTIES BUILD_RPATH "${DALI_LIBRARY_DIRS}")
    target_link_options(${target} PRIVATE "LINKER:--disable-new-dtags")
  endfunction()
  add_executable(dali-font-explorer)
  configure_desktop(dali-font-explorer)
  set_target_properties(dali-font-explorer PROPERTIES BUILD_WITH_INSTALL_RPATH TRUE INSTALL_RPATH_USE_LINK_PATH TRUE)

  include(GNUInstallDirs)
  install(FILES data/UNICODE-LICENSE.txt DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/dali-font-explorer)
  install(TARGETS dali-font-explorer RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
  install(FILES data/dali-font-explorer.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
  install(FILES data/dali-font-explorer.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
endif()
include(CTest)
if(BUILD_TESTING)
  add_executable(workspace-tests tests/workspace.cpp)
  target_link_libraries(workspace-tests PRIVATE workspace)
  add_test(NAME workspace COMMAND workspace-tests)
  add_executable(backend-tests tests/backend.cpp)
  target_link_libraries(backend-tests PRIVATE explorer)
  add_test(NAME backend COMMAND backend-tests)
  find_package(Python3 COMPONENTS Interpreter)
  find_program(FC_MATCH fc-match)
  if(Python3_Interpreter_FOUND AND FC_MATCH)
    add_executable(hb-test tests/hb.cpp)
    target_link_libraries(hb-test PRIVATE explorer)
    find_program(HB_SHAPE hb-shape)
    if(HB_SHAPE)
      add_test(NAME hb-shape COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/harfbuzz.py $<TARGET_FILE:hb-test> ${HB_SHAPE})
    endif()
    add_executable(match-test tests/match.cpp)
    target_link_libraries(match-test PRIVATE explorer)
    add_test(NAME fc-match COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/fontconfig.py $<TARGET_FILE:match-test>)
  endif()
  add_executable(scalability-tests tests/scalability.cpp)
  target_link_libraries(scalability-tests PRIVATE workspace)
  add_test(NAME scalability COMMAND scalability-tests)

  set(COLRV1_TEST_FONT "" CACHE FILEPATH "Optional Noto Color Emoji COLRv1 fixture")
  if(COLRV1_TEST_FONT)
    if(NOT HAVE_FT_COLRV1)
      message(FATAL_ERROR "COLRV1_TEST_FONT requires FreeType paint and clip APIs")
    endif()
    add_executable(colr-tests tests/colr.cpp)
    target_link_libraries(colr-tests PRIVATE workspace)
    add_test(NAME colr COMMAND colr-tests "${COLRV1_TEST_FONT}")
  endif()
  if(BUILD_DESKTOP)
    # Run explicitly. Timings depend on the environment.
    add_executable(explorer-scale EXCLUDE_FROM_ALL)
    configure_desktop(explorer-scale)
    target_compile_definitions(explorer-scale PRIVATE EXPLORER_SCALE_TEST)
    target_include_directories(explorer-scale PRIVATE tests)
  endif()
  add_executable(explorer-performance EXCLUDE_FROM_ALL tests/performance.cpp)
  target_link_libraries(explorer-performance PRIVATE workspace)
endif()
