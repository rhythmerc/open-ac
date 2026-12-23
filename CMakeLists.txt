cmake_minimum_required(VERSION 3.21)
project(OpenAC VERSION 0.6.1 LANGUAGES C CXX)

# open-ac: an open racing simulator for Assetto Corsa's cars and tracks, read from the player's own install and mods.

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(OPENAC_BUILD_TESTS "Build the unit tests" ON)

# The engine (engine/revisited-engine, a submodule): revisited::engine, revisited::ui.
set(GT3R_BUILD_TESTS OFF CACHE BOOL "" FORCE)
# (libarchive's zlib below is cached for its own finder alone: left over from a configure before, the engine's finder
# would take the target's name for a library of the system's and never fetch zlib)
if(ZLIB_LIBRARY STREQUAL "zlibstatic")
  unset(ZLIB_LIBRARY CACHE)
  unset(ZLIB_INCLUDE_DIR CACHE)
endif()
add_subdirectory(engine/revisited-engine)
set(REVISITED_DIR ${CMAKE_SOURCE_DIR}/engine/revisited-engine)

# A preview's version is project()'s with a suffix (a tag v0.2.0-beta.1: "-beta.1"; CI's), so that what it says it is
# matches its release (docs/UPDATES.md). OPENAC_UPDATES: the launcher looks for open-ac's updates (a release's: the
# Quest's APK and open-ac Manager; a debug build's key is not the release's, so Android would refuse the update).
set(OPENAC_VERSION_SUFFIX "" CACHE STRING "A preview's version suffix, such as -beta.1")
option(OPENAC_UPDATES "The launcher looks for open-ac's updates (a release's)" OFF)
set(OPENAC_FULL_VERSION "${PROJECT_VERSION}${OPENAC_VERSION_SUFFIX}")
if(OPENAC_UPDATES)
  set(OPENAC_UPDATES_ON 1)
else()
  set(OPENAC_UPDATES_ON 0)
endif()
configure_file(${CMAKE_SOURCE_DIR}/cmake/openac_version.h.in ${CMAKE_BINARY_DIR}/generated/openac_version.h @ONLY)

# meshoptimizer's simplifier (third_party/meshoptimizer, MIT): models brought to a triangle budget.
add_library(openac_meshoptimizer STATIC third_party/meshoptimizer/src/allocator.cpp
            third_party/meshoptimizer/src/indexgenerator.cpp third_party/meshoptimizer/src/simplifier.cpp
            third_party/meshoptimizer/src/vfetchoptimizer.cpp)
target_include_directories(openac_meshoptimizer SYSTEM PUBLIC third_party/meshoptimizer/src)

# Arm's ASTC encoder (third_party/astc-encoder, Apache 2.0): a track pack's pictures for the Quest (docs/STREAMING.md).
# On x86-64 with SSE 4.1 and POPCNT (any PC since 2008), else its plain code or NEON (Arm), as its headers find.
file(GLOB OPENAC_ASTC_SOURCES ${CMAKE_SOURCE_DIR}/third_party/astc-encoder/Source/astcenc_*.cpp)
add_library(openac_astcenc STATIC ${OPENAC_ASTC_SOURCES})
target_include_directories(openac_astcenc SYSTEM PUBLIC third_party/astc-encoder/Source)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64|amd64" AND NOT MSVC)
  target_compile_options(openac_astcenc PRIVATE -msse4.1 -mpopcnt)
endif()
set_target_properties(openac_astcenc PROPERTIES CXX_VISIBILITY_PRESET hidden)

# The game's library: every src/openac/*.cpp.
file(GLOB_RECURSE OPENAC_SOURCES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/src/openac/*.cpp)
# The physics' sources' hash (cmake/physics_hash.cmake), made again whenever one of them changes: what is measured with
# the physics and kept between drives (openac/feel/torque_levels.h) is measured again with other physics.
file(GLOB OPENAC_PHYSICS_SOURCES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/src/openac/sim/*.cpp ${CMAKE_SOURCE_DIR}/src/openac/sim/*.h
     ${CMAKE_SOURCE_DIR}/src/openac/formats/ac/ac_text.* ${CMAKE_SOURCE_DIR}/src/openac/feel/torque_levels.*
     ${CMAKE_SOURCE_DIR}/src/openac/feel/steering_push.*)
set(OPENAC_PHYSICS_HASH_H ${CMAKE_BINARY_DIR}/generated/openac/physics_hash.h)
set(OPENAC_PHYSICS_LIST ${CMAKE_BINARY_DIR}/generated/physics_sources.txt)
file(CONFIGURE OUTPUT ${OPENAC_PHYSICS_LIST} CONTENT "${OPENAC_PHYSICS_SOURCES}")
add_custom_command(OUTPUT ${OPENAC_PHYSICS_HASH_H}
  COMMAND ${CMAKE_COMMAND} -DLIST=${OPENAC_PHYSICS_LIST} -DOUT=${OPENAC_PHYSICS_HASH_H} -P ${CMAKE_SOURCE_DIR}/cmake/physics_hash.cmake
  DEPENDS ${OPENAC_PHYSICS_SOURCES} ${OPENAC_PHYSICS_LIST} ${CMAKE_SOURCE_DIR}/cmake/physics_hash.cmake
  COMMENT "Hashing the physics' sources" VERBATIM)
add_library(openac STATIC ${OPENAC_SOURCES} ${OPENAC_PHYSICS_HASH_H})
target_include_directories(openac PUBLIC src ${CMAKE_BINARY_DIR}/generated)
# stb_image (third_party/stb): PNG, JPEG and TGA pictures; stb_truetype (the engine's): readout glyphs; bcdec
# (third_party/bcdec, MIT): BC7 pictures.
target_include_directories(openac SYSTEM PRIVATE third_party/stb third_party/bcdec ${REVISITED_DIR}/third_party/stb)
target_link_libraries(openac PUBLIC revisited::engine PRIVATE openac_meshoptimizer openac_astcenc)
# Sending to the headset on Linux through KDE's own MTP service, on D-Bus by GIO (docs/HEADSET_TRANSFER.md): with GIO
# found, OPENAC_KMTP (openac/transfer/kmtp_device.h).
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT ANDROID)
  find_package(PkgConfig QUIET)
  if(PkgConfig_FOUND)
    pkg_check_modules(OPENAC_GIO QUIET IMPORTED_TARGET gio-2.0 gio-unix-2.0)
  endif()
  if(OPENAC_GIO_FOUND)
    target_link_libraries(openac PRIVATE PkgConfig::OPENAC_GIO)
    target_compile_definitions(openac PUBLIC OPENAC_KMTP=1)
  endif()
endif()
# On Windows through Windows Portable Devices (openac/transfer/wpd_device.h), with mingw-w64's newer headers.
if(WIN32)
  target_include_directories(openac SYSTEM PRIVATE third_party/mingw-w64-wpd)
  target_link_libraries(openac PRIVATE ole32 uuid cfgmgr32)
endif()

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

if(POLICY CMP0135)
  cmake_policy(SET CMP0135 NEW) # fetched archives' files dated when extracted
endif()
# RmlUi (MIT; fetched at a pinned release) with FreeType (FreeType License; the same): the HUD (docs/HUD.md), drawn
# through our own render interface on SDL's 2D renderer (src/openac/ui). Both static; no scripting, plugins or samples.
set(FT_DISABLE_ZLIB ON CACHE BOOL "" FORCE)
set(FT_DISABLE_BZIP2 ON CACHE BOOL "" FORCE)
set(FT_DISABLE_PNG ON CACHE BOOL "" FORCE)
set(FT_DISABLE_HARFBUZZ ON CACHE BOOL "" FORCE)
set(FT_DISABLE_BROTLI ON CACHE BOOL "" FORCE)
set(SKIP_INSTALL_ALL ON)
set(BUILD_SHARED_LIBS OFF)
FetchContent_Declare(freetype
    URL https://github.com/freetype/freetype/archive/refs/tags/VER-2-13-3.tar.gz
    URL_HASH SHA256=bc5c898e4756d373e0d991bab053036c5eb2aa7c0d5c67e8662ddc6da40c4103)
FetchContent_MakeAvailable(freetype)
add_library(Freetype::Freetype ALIAS freetype)
set(CMAKE_DISABLE_FIND_PACKAGE_Freetype ON) # RmlUi takes the target above
set(RMLUI_FONT_ENGINE freetype CACHE STRING "" FORCE)
set(RMLUI_PRECOMPILED_HEADERS OFF CACHE BOOL "" FORCE)
FetchContent_Declare(rmlui
    URL https://github.com/mikke89/RmlUi/archive/refs/tags/6.3.tar.gz
    URL_HASH SHA256=d977298bb6147610e5984d5db85ddf284020d655a8713913f6982074f1dbdede)
FetchContent_MakeAvailable(rmlui)
unset(BUILD_SHARED_LIBS)
target_link_libraries(openac PUBLIC RmlUi::Core)

# Steam (docs/STEAM.md): Mbed TLS (Apache-2.0; fetched at a pinned LTS release) for TLS, AES and SHA-1; the LZMA SDK's
# decoder (third_party/lzma, public domain) for depot chunks; QR Code generator (third_party/qrcodegen, MIT) for login.
set(ENABLE_PROGRAMS OFF CACHE BOOL "" FORCE)
set(ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(GEN_FILES OFF CACHE BOOL "" FORCE)
set(MBEDTLS_FATAL_WARNINGS OFF CACHE BOOL "" FORCE)
set(DISABLE_PACKAGE_CONFIG_AND_INSTALL ON CACHE BOOL "" FORCE)
FetchContent_Declare(mbedtls
    URL https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-3.6.8/mbedtls-3.6.8.tar.bz2
    URL_HASH SHA256=bc54b818e87f49c0b3281dd85d24adaede0e63b4e822e3fbd49c005a38b9595b)
FetchContent_MakeAvailable(mbedtls)
add_library(openac_lzma STATIC third_party/lzma/LzmaDec.c)
target_include_directories(openac_lzma SYSTEM PUBLIC third_party/lzma)
add_library(openac_qrcodegen STATIC third_party/qrcodegen/qrcodegen.cpp)
target_include_directories(openac_qrcodegen SYSTEM PUBLIC third_party/qrcodegen)
# The install's Ed25519 key for the lobby service (openac/net/identity.h): Monocypher (BSD-2-Clause or CC0).
add_library(openac_monocypher STATIC third_party/monocypher/monocypher.c third_party/monocypher/monocypher-ed25519.c)
target_include_directories(openac_monocypher SYSTEM PUBLIC third_party/monocypher)
target_link_libraries(openac PRIVATE mbedtls mbedx509 mbedcrypto openac_lzma openac_qrcodegen openac_monocypher)

# Mods' archives (openac/mods): libarchive (BSD-2-Clause) reads zip, 7z and RAR (4 and 5); liblzma from XZ Utils (0BSD)
# decodes 7z's LZMA and LZMA2; zlib (the engine's) zip's deflate. Both fetched at pinned releases, static, without their
# programs or anything else they could find on the system.
set(XZ_TOOL_XZ OFF CACHE BOOL "" FORCE)
set(XZ_TOOL_XZDEC OFF CACHE BOOL "" FORCE)
set(XZ_TOOL_LZMADEC OFF CACHE BOOL "" FORCE)
set(XZ_TOOL_LZMAINFO OFF CACHE BOOL "" FORCE)
set(XZ_TOOL_SCRIPTS OFF CACHE BOOL "" FORCE)
set(XZ_TOOL_SYMLINKS OFF CACHE BOOL "" FORCE)
set(XZ_TOOL_SYMLINKS_LZMA OFF CACHE BOOL "" FORCE)
set(XZ_NLS OFF CACHE BOOL "" FORCE)
set(XZ_DOC OFF CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF)
FetchContent_Declare(xz
    URL https://github.com/tukaani-project/xz/releases/download/v5.8.5/xz-5.8.5.tar.gz
    URL_HASH SHA256=7393bd41ebac79c9817547f27b599a55db5574978f5902453f5a9e6665fec789
    EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(xz)
set(LIBLZMA_INCLUDE_DIR ${xz_SOURCE_DIR}/src/liblzma/api CACHE PATH "" FORCE)
set(LIBLZMA_LIBRARY liblzma CACHE STRING "" FORCE)
foreach(has LIBLZMA_HAS_AUTO_DECODER LIBLZMA_HAS_EASY_ENCODER LIBLZMA_HAS_LZMA_PRESET) # (CMake's finder looks for them
  set(${has} TRUE CACHE BOOL "" FORCE)                                               # in a file, not a target)
endforeach()
if(NOT ZLIB_FOUND AND TARGET zlibstatic) # (the engine fetched zlib: libarchive takes that one)
  set(ZLIB_INCLUDE_DIR "${zlib_SOURCE_DIR};${zlib_BINARY_DIR}" CACHE STRING "" FORCE)
  set(ZLIB_LIBRARY zlibstatic CACHE STRING "" FORCE)
endif()
foreach(off ENABLE_MBEDTLS ENABLE_NETTLE ENABLE_OPENSSL ENABLE_MD ENABLE_LIBB2 ENABLE_LZ4 ENABLE_LZO ENABLE_ZSTD ENABLE_BZip2
            ENABLE_LIBXML2 ENABLE_BSDXML ENABLE_EXPAT ENABLE_WIN32_XMLLITE ENABLE_PCREPOSIX ENABLE_PCRE2POSIX ENABLE_LIBGCC
            ENABLE_CNG ENABLE_TAR ENABLE_CPIO ENABLE_CAT ENABLE_UNZIP ENABLE_XATTR ENABLE_ACL ENABLE_ICONV ENABLE_TEST
            ENABLE_INSTALL ENABLE_WERROR)
  set(${off} OFF CACHE BOOL "" FORCE)
endforeach()
set(POSIX_REGEX_LIB NONE CACHE STRING "" FORCE) # (only its pattern matching wants one; MinGW has none)
set(ENABLE_LZMA ON CACHE BOOL "" FORCE)
set(ENABLE_ZLIB ON CACHE BOOL "" FORCE)
FetchContent_Declare(libarchive
    URL https://github.com/libarchive/libarchive/releases/download/v3.8.11/libarchive-3.8.11.tar.gz
    URL_HASH SHA256=900fe9fc7237c2b04f090f3c3648de8fe597525771f5035016537ce2d667d12b
    EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(libarchive)
unset(BUILD_SHARED_LIBS)
if(ZLIB_LIBRARY STREQUAL "zlibstatic")
  unset(ZLIB_LIBRARY CACHE)
  unset(ZLIB_INCLUDE_DIR CACHE)
endif()
target_compile_definitions(archive_static PRIVATE LZMA_API_STATIC)
target_include_directories(archive_static SYSTEM INTERFACE ${libarchive_SOURCE_DIR}/libarchive)
target_link_libraries(openac PRIVATE archive_static)

# The app's own files (assets/: the fonts, the screens, the HUD's packages): in the source tree on a PC, packed into the
# APK on the Quest (android/app/build.gradle). OPENAC_EMBED_ASSETS (a release's): built into the programs instead
# (cmake/embed_assets.cmake; openac/ui/rml.h), so each is one file.
option(OPENAC_EMBED_ASSETS "Build the app's own files (assets/) into the programs" OFF)
if(OPENAC_EMBED_ASSETS AND NOT ANDROID)
  file(GLOB_RECURSE OPENAC_ASSET_FILES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/assets/*)
  set(OPENAC_BUILT_IN_ASSETS ${CMAKE_BINARY_DIR}/generated/built_in_assets.cpp)
  add_custom_command(OUTPUT ${OPENAC_BUILT_IN_ASSETS}
                     COMMAND ${CMAKE_COMMAND} -DASSETS=${CMAKE_SOURCE_DIR}/assets -DOUT=${OPENAC_BUILT_IN_ASSETS}
                             -P ${CMAKE_SOURCE_DIR}/cmake/embed_assets.cmake
                     DEPENDS ${OPENAC_ASSET_FILES} ${CMAKE_SOURCE_DIR}/cmake/embed_assets.cmake
                     COMMENT "Building assets/ into the programs" VERBATIM)
  target_sources(openac PRIVATE ${OPENAC_BUILT_IN_ASSETS})
  target_compile_definitions(openac PRIVATE OPENAC_EMBED_ASSETS)
elseif(NOT ANDROID)
  target_compile_definitions(openac PRIVATE OPENAC_SOURCE_ASSETS="${CMAKE_SOURCE_DIR}/assets")
endif()

# The app. On a PC its sources but main.cpp are a library that open-ac and open-ac-manager (src/manager: the launcher's
# Headset screen alone) both link.
file(GLOB OPENAC_APP_SOURCES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/src/app/*.cpp)
if(ANDROID)
  add_library(main SHARED ${OPENAC_APP_SOURCES})
  set(OPENAC_APP_TARGET main)
  target_link_libraries(main PRIVATE openac revisited::ui openac_imgui openac_qrcodegen)
else()
  list(REMOVE_ITEM OPENAC_APP_SOURCES ${CMAKE_SOURCE_DIR}/src/app/main.cpp)
  add_library(openac_app STATIC ${OPENAC_APP_SOURCES})
  target_include_directories(openac_app PUBLIC src/app)
  target_link_libraries(openac_app PUBLIC openac revisited::ui openac_imgui openac_qrcodegen)
  set(OPENAC_APP_TARGET openac_app)
  add_executable(open-ac src/app/main.cpp)
  target_link_libraries(open-ac PRIVATE openac_app)
  add_executable(open-ac-manager src/manager/main.cpp)
  target_link_libraries(open-ac-manager PRIVATE openac_app)
  if(WIN32)
    set_target_properties(open-ac open-ac-manager PROPERTIES WIN32_EXECUTABLE TRUE)
    enable_language(RC) # (the icon, packaging/open-ac.rc)
    target_sources(open-ac PRIVATE packaging/open-ac.rc)
    target_sources(open-ac-manager PRIVATE packaging/open-ac.rc)
  endif()
endif()
option(OPENAC_DEBUG_PANEL "The headset's pause screen has a button for the debug panel (off for a release)" ON)
if(OPENAC_DEBUG_PANEL)
  target_compile_definitions(${OPENAC_APP_TARGET} PRIVATE OPENAC_DEBUG_PANEL)
  if(TARGET open-ac)
    target_compile_definitions(open-ac PRIVATE OPENAC_DEBUG_PANEL)
  endif()
endif()

# Unit tests, on the engine's test runner (engine/revisited-engine/tests/test_main.cpp).
if(OPENAC_BUILD_TESTS AND NOT ANDROID AND NOT IOS)
  enable_testing()
  file(GLOB OPENAC_TEST_SOURCES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/tests/*.cpp)
  # (with the headset's debug panel, src/app/headset_menu.cpp: its layout is checked; args.txt's lines, args_file.cpp; the hints, controls_hints.cpp)
  add_executable(openac_tests ${OPENAC_TEST_SOURCES} ${CMAKE_SOURCE_DIR}/src/app/headset_menu.cpp ${CMAKE_SOURCE_DIR}/src/app/args_file.cpp
                              ${CMAKE_SOURCE_DIR}/src/app/headset_settings.cpp ${CMAKE_SOURCE_DIR}/src/app/launcher_lobby.cpp
                              ${CMAKE_SOURCE_DIR}/src/app/controls_hints.cpp
                              ${CMAKE_SOURCE_DIR}/src/app/car_files.cpp ${CMAKE_SOURCE_DIR}/src/app/car_lod_files.cpp
                              ${REVISITED_DIR}/tests/test_main.cpp)
  target_include_directories(openac_tests PRIVATE ${REVISITED_DIR}/tests ${CMAKE_SOURCE_DIR}/src/app)
  target_include_directories(openac_tests SYSTEM PRIVATE third_party/stb third_party/bcdec)
  target_compile_definitions(openac_tests PRIVATE OPENAC_TEST_GOLDEN="${CMAKE_SOURCE_DIR}/tests/golden"
                                                OPENAC_TEST_DESIGN="${CMAKE_SOURCE_DIR}/design")
  target_link_libraries(openac_tests PRIVATE openac revisited::ui openac_imgui archive_static) # (archive_static: tests write archives)
  add_test(NAME unit COMMAND openac_tests)
endif()
