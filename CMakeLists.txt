cmake_minimum_required(VERSION 3.20)
project(zentris LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Under emcmake only the browser player is built; natively everything but the player.
# Pulled into another build (birch's firmware, add_subdirectory) or cross-compiled, only the
# libraries are.
if(EMSCRIPTEN OR CMAKE_CROSSCOMPILING OR NOT CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  set(zentris_native OFF)
else()
  set(zentris_native ON)
endif()
option(ZENTRIS_BUILD_SIM "Build the SDL3 desktop simulator" ${zentris_native})
option(ZENTRIS_BUILD_TOOLS "Build tests and the screenshot tool" ${zentris_native})
# Set by cmake/miyoomini.cmake, the cross-compiling toolchain file.
option(ZENTRIS_BUILD_MIYOO "Build the Miyoo Mini (Onion OS) app" OFF)

# Hardware-independent game core, shared by the simulator, the browser and the device.
add_library(zentris_core STATIC
  src/core/board.cpp
  src/core/game.cpp
  src/core/gfx.cpp
  src/core/next_window.cpp
  src/core/oracle.cpp
  src/core/oracle_lines.cpp
  src/core/oracle_speech.cpp
  src/core/pieces.cpp
  src/core/render.cpp
)
target_include_directories(zentris_core PUBLIC src)
target_compile_options(zentris_core PRIVATE -Wall -Wextra -Wpedantic)

# Hardware-free helpers for the device port (input mapping, dirty-band pushes, records blob),
# tested on the host.
add_library(zentris_platform_common STATIC
  src/platform/common/dirty_bands.cpp
  src/platform/common/pad_input.cpp
)
target_link_libraries(zentris_platform_common PUBLIC zentris_core)
target_compile_options(zentris_platform_common PRIVATE -Wall -Wextra -Wpedantic)

if(ZENTRIS_BUILD_SIM OR ZENTRIS_BUILD_TOOLS OR ZENTRIS_BUILD_MIYOO OR EMSCRIPTEN)
  # A small chip-style synthesizer. Generic: it knows nothing about the game.
  add_library(zentris_audio STATIC
    src/audio/notes.cpp
    src/audio/synth.cpp
  )
  target_include_directories(zentris_audio PUBLIC src)
  target_compile_options(zentris_audio PRIVATE -Wall -Wextra -Wpedantic)

  # The game's adaptive soundtrack and sound effects, on top of the synthesizer, and what
  # in the game triggers them.
  add_library(zentris_soundtrack STATIC
    src/core/game_sound.cpp
    src/core/soundtrack.cpp
  )
  target_link_libraries(zentris_soundtrack PUBLIC zentris_audio zentris_core)
  target_compile_options(zentris_soundtrack PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(ZENTRIS_BUILD_SIM OR ZENTRIS_BUILD_TOOLS OR ZENTRIS_BUILD_MIYOO)
  # Records in a text file (POSIX), for the simulator and the Miyoo Mini.
  add_library(zentris_file_storage STATIC src/platform/common/file_storage.cpp)
  target_link_libraries(zentris_file_storage PUBLIC zentris_core)
  target_compile_options(zentris_file_storage PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(ZENTRIS_BUILD_TOOLS OR ZENTRIS_BUILD_MIYOO)
  # The Miyoo Mini's button mapping, screen scaling and audio pacing: no Linux headers, tested
  # on the host.
  add_library(zentris_miyoo_logic STATIC
    src/platform/miyoo/audio_pump.cpp
    src/platform/miyoo/miyoo_input.cpp
    src/platform/miyoo/screen_blit.cpp
  )
  target_link_libraries(zentris_miyoo_logic PUBLIC zentris_core)
  target_compile_options(zentris_miyoo_logic PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(ZENTRIS_BUILD_MIYOO)
  add_executable(zentris_miyoo src/platform/miyoo/main.cpp)
  target_link_libraries(zentris_miyoo PRIVATE zentris_miyoo_logic zentris_soundtrack zentris_file_storage)
  target_compile_options(zentris_miyoo PRIVATE -Wall -Wextra)
  # The device's libstdc++ may be older than the toolchain's; carry our own.
  target_link_options(zentris_miyoo PRIVATE -static-libstdc++ -static-libgcc)
  set_target_properties(zentris_miyoo PROPERTIES OUTPUT_NAME zentris)

  # <build>/sdcard/App/Zentris: copy the folder to the SD card's root (App/ merges).
  set(miyoo_app ${CMAKE_BINARY_DIR}/sdcard/App/Zentris)
  set(miyoo_pkg ${CMAKE_SOURCE_DIR}/src/platform/miyoo/package)
  add_custom_target(zentris_miyoo_package ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory ${miyoo_app}
    COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:zentris_miyoo> ${miyoo_app}/zentris
    COMMAND ${CMAKE_STRIP} ${miyoo_app}/zentris
    COMMAND ${CMAKE_COMMAND} -E copy ${miyoo_pkg}/config.json ${miyoo_pkg}/launch.sh
            ${miyoo_pkg}/icon.png ${miyoo_app}
    DEPENDS zentris_miyoo
    COMMENT "Packaging the Onion app in ${miyoo_app}"
  )
endif()

if(ZENTRIS_BUILD_SIM)
  find_package(SDL3 REQUIRED CONFIG)
  add_executable(zentris_sim src/platform/sdl/main.cpp)
  target_link_libraries(zentris_sim PRIVATE zentris_soundtrack zentris_file_storage SDL3::SDL3)
  target_compile_options(zentris_sim PRIVATE -Wall -Wextra)
endif()

if(EMSCRIPTEN)
  # Static site in <build>/web: zentris.js + zentris.wasm next to the page files.
  set(web_out ${CMAKE_BINARY_DIR}/web)
  add_executable(zentris_web src/platform/web/main.cpp)
  target_link_libraries(zentris_web PRIVATE zentris_soundtrack)
  target_compile_options(zentris_web PRIVATE -Wall -Wextra)
  set_target_properties(zentris_web PROPERTIES OUTPUT_NAME zentris RUNTIME_OUTPUT_DIRECTORY ${web_out})
  target_link_options(zentris_web PRIVATE
    -sENVIRONMENT=web
    -sMODULARIZE=1
    -sEXPORT_NAME=createZentris
    -sEXPORTED_RUNTIME_METHODS=HEAPU8,HEAPF32
  )
  foreach(page_file index.html player.css player.js audio-worklet.js)
    configure_file(web/${page_file} ${web_out}/${page_file} COPYONLY)
  endforeach()
endif()

if(ZENTRIS_BUILD_TOOLS)
  add_library(zentris_bot STATIC tools/bot.cpp)
  target_link_libraries(zentris_bot PUBLIC zentris_core)
  target_include_directories(zentris_bot PUBLIC tools)

  add_executable(zentris_tests tests/core_tests.cpp)
  target_link_libraries(zentris_tests PRIVATE zentris_bot)
  target_compile_options(zentris_tests PRIVATE -Wall -Wextra)

  add_executable(zentris_shot tools/screenshot.cpp)
  target_link_libraries(zentris_shot PRIVATE zentris_bot zentris_miyoo_logic)

  add_executable(zentris_platform_tests tests/platform_tests.cpp)
  target_link_libraries(zentris_platform_tests PRIVATE zentris_bot zentris_platform_common
                        zentris_miyoo_logic zentris_file_storage)
  target_compile_options(zentris_platform_tests PRIVATE -Wall -Wextra)

  add_executable(zentris_audio_tool tools/render_audio.cpp)
  target_link_libraries(zentris_audio_tool PRIVATE zentris_soundtrack)
  set_target_properties(zentris_audio_tool PROPERTIES OUTPUT_NAME zentris_audio)

  add_executable(zentris_audio_tests tests/audio_tests.cpp)
  target_link_libraries(zentris_audio_tests PRIVATE zentris_soundtrack zentris_bot)
  target_compile_options(zentris_audio_tests PRIVATE -Wall -Wextra)

  enable_testing()
  add_test(NAME core_tests COMMAND zentris_tests)
  add_test(NAME platform_tests COMMAND zentris_platform_tests)
  add_test(NAME audio_tests COMMAND zentris_audio_tests)
endif()
