cmake_minimum_required(VERSION 3.21)
project(OpenAC VERSION 0.1.0 LANGUAGES C CXX)

# open-ac: an open racing simulator for Assetto Corsa's cars and tracks, read from the player's own install and mods.

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(OPENAC_BUILD_TESTS "Build the unit tests" ON)

# The engine (engine/revisited-engine, a submodule): revisited::engine, revisited::ui.
set(GT3R_BUILD_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory(engine/revisited-engine)
set(REVISITED_DIR ${CMAKE_SOURCE_DIR}/engine/revisited-engine)

configure_file(${CMAKE_SOURCE_DIR}/cmake/openac_version.h.in ${CMAKE_BINARY_DIR}/generated/openac_version.h @ONLY)

# meshoptimizer's simplifier (third_party/meshoptimizer, MIT): models brought to a triangle budget.
add_library(openac_meshoptimizer STATIC third_party/meshoptimizer/src/allocator.cpp
            third_party/meshoptimizer/src/indexgenerator.cpp third_party/meshoptimizer/src/simplifier.cpp
            third_party/meshoptimizer/src/vfetchoptimizer.cpp)
target_include_directories(openac_meshoptimizer SYSTEM PUBLIC third_party/meshoptimizer/src)

# The game's library: every src/openac/*.cpp.
file(GLOB_RECURSE OPENAC_SOURCES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/src/openac/*.cpp)
add_library(openac STATIC ${OPENAC_SOURCES})
target_include_directories(openac PUBLIC src ${CMAKE_BINARY_DIR}/generated)
# stb_image (third_party/stb): PNG, JPEG and TGA pictures; stb_truetype (the engine's): readout glyphs.
target_include_directories(openac SYSTEM PRIVATE third_party/stb ${REVISITED_DIR}/third_party/stb)
target_link_libraries(openac PUBLIC revisited::engine PRIVATE openac_meshoptimizer)

# Dear ImGui (MIT; fetched at a pinned release): the headset's settings panel, drawn with SDL's 2D renderer.
include(FetchContent)
FetchContent_Declare(imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG v1.93.1
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(imgui)
add_library(openac_imgui STATIC ${imgui_SOURCE_DIR}/imgui.cpp ${imgui_SOURCE_DIR}/imgui_draw.cpp
            ${imgui_SOURCE_DIR}/imgui_tables.cpp ${imgui_SOURCE_DIR}/imgui_widgets.cpp
            ${imgui_SOURCE_DIR}/backends/imgui_impl_sdlrenderer3.cpp)
target_include_directories(openac_imgui SYSTEM PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
target_compile_definitions(openac_imgui PUBLIC IMGUI_DISABLE_OBSOLETE_FUNCTIONS)
target_link_libraries(openac_imgui PUBLIC revisited::engine)

# The app.
file(GLOB OPENAC_APP_SOURCES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/src/app/*.cpp)
if(ANDROID)
  add_library(main SHARED ${OPENAC_APP_SOURCES})
  set(OPENAC_APP_TARGET main)
else()
  add_executable(open-ac ${OPENAC_APP_SOURCES})
  set(OPENAC_APP_TARGET open-ac)
  if(WIN32)
    set_target_properties(open-ac PROPERTIES WIN32_EXECUTABLE TRUE)
  endif()
endif()
target_link_libraries(${OPENAC_APP_TARGET} PRIVATE openac revisited::ui openac_imgui)

# Unit tests, on the engine's test runner (engine/revisited-engine/tests/test_main.cpp).
if(OPENAC_BUILD_TESTS AND NOT ANDROID AND NOT IOS)
  enable_testing()
  file(GLOB OPENAC_TEST_SOURCES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/tests/*.cpp)
  add_executable(openac_tests ${OPENAC_TEST_SOURCES} ${REVISITED_DIR}/tests/test_main.cpp)
  target_include_directories(openac_tests PRIVATE ${REVISITED_DIR}/tests)
  target_link_libraries(openac_tests PRIVATE openac revisited::ui)
  add_test(NAME unit COMMAND openac_tests)
endif()
