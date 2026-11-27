cmake_minimum_required(VERSION 3.20)
project(tfx_enh C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

option(TFX_RELEASE_CORE "Build the Linux SDL3 bridge for the released game code" OFF)
if(TFX_RELEASE_CORE)
  set(CMAKE_POSITION_INDEPENDENT_CODE ON)
endif()

add_library(tfx_portable STATIC
  src/host/deflate.c
  src/host/flac.c
  src/host/zip.c
  src/host/sha1.c
  src/host/sha256.c
  src/host/chd.c
  src/host/cdaudio.c
  src/host/dospath.c
  src/host/scancode.c
  src/host/present.c
  src/host/profile.c
  src/host/mixer.c
  src/audio/opl2.c
)
target_include_directories(tfx_portable PUBLIC src include)
if(NOT MSVC)
  target_link_libraries(tfx_portable PUBLIC m)
endif()

enable_testing()
add_executable(test_pack tests/test_pack.c)
target_link_libraries(test_pack PRIVATE tfx_portable)
add_test(NAME pack COMMAND test_pack)

include(GNUInstallDirs)
install(TARGETS tfx_portable ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(FILES include/tfx/core.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/tfx)
install(DIRECTORY src/host/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/host
        FILES_MATCHING PATTERN "*.h" PATTERN "userfiles.h" EXCLUDE PATTERN "settings.h" EXCLUDE)
install(FILES src/audio/opl2.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/audio)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  find_package(Threads REQUIRED)
  add_library(tfx_posix STATIC
    mac/cdaudio.c mac/files.c mac/midi.c mac/mixer.c mac/music.c mac/opl2.c
    mac/pack.c mac/present.c mac/profile.c
  )
  target_link_libraries(tfx_posix PUBLIC tfx_portable Threads::Threads)
  target_include_directories(tfx_posix PUBLIC mac)
  install(TARGETS tfx_posix ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
  install(FILES mac/files.h mac/pack.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/tfx)

  add_executable(test_xdg tests/test_xdg.c)
  target_link_libraries(test_xdg PRIVATE tfx_posix)
  add_test(NAME xdg COMMAND test_xdg)

  option(TFX_SDL3 "Build the SDL3 frontend" OFF)
  if(TFX_SDL3)
    find_package(SDL3 3.2 CONFIG REQUIRED)
    find_package(ALSA REQUIRED)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(FLUIDSYNTH REQUIRED IMPORTED_TARGET fluidsynth)
    set(TFX_DEFAULT_SOUNDFONT "" CACHE FILEPATH "Default SoundFont for Roland MIDI")
    add_library(tfx_sdl_frontend OBJECT src/sdl/main.c src/sdl/joystick.c src/sdl/roland.c
      src/sdl/settings.c mac/gamepad.c)
    target_link_libraries(tfx_sdl_frontend PRIVATE tfx_posix SDL3::SDL3)
    target_link_libraries(tfx_sdl_frontend PUBLIC ALSA::ALSA PkgConfig::FLUIDSYNTH)
    target_compile_definitions(tfx_sdl_frontend PRIVATE TFX_DEFAULT_SOUNDFONT="${TFX_DEFAULT_SOUNDFONT}")
    if(TFX_RELEASE_CORE)
      enable_language(ASM)
      add_library(tfx-sdl-release SHARED src/sdl/cli.c src/sdl/release-core.c
        src/sdl/saves.c src/sdl/release-saves.c
        src/sdl/release-stack-x86_64.S src/sdl/release-jump-x86_64.S
        src/sdl/release-state.c mac/session.c)
      target_compile_definitions(tfx-sdl-release PRIVATE TFX_HAVE_CORE TFX_RELEASE_CORE main=tfx_linux_main)
      target_link_libraries(tfx-sdl-release PRIVATE tfx_sdl_frontend tfx_posix SDL3::SDL3)
      install(TARGETS tfx-sdl-release LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR})
    else()
      add_executable(tfx-sdl src/sdl/cli.c)
      target_link_libraries(tfx-sdl PRIVATE tfx_posix)
      install(TARGETS tfx-sdl RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    endif()
  endif()

  set(TFX_CORE_LIBRARY "" CACHE FILEPATH "Library providing the TFX core and game configuration parser")
  set(TFX_CORE_INCLUDE_DIR "" CACHE PATH "Private source include directory containing config/cfg.h")
  if(TFX_CORE_LIBRARY)
    if(NOT EXISTS "${TFX_CORE_INCLUDE_DIR}/config/cfg.h")
      message(FATAL_ERROR "Set TFX_CORE_INCLUDE_DIR to the directory containing config/cfg.h")
    endif()
    add_library(tfx_session STATIC mac/session.c mac/settings.c)
    target_include_directories(tfx_session PRIVATE "${TFX_CORE_INCLUDE_DIR}")
    target_link_libraries(tfx_session PUBLIC tfx_posix PRIVATE "${TFX_CORE_LIBRARY}")

    add_executable(tfx_headless mac/headless.c)
    target_link_libraries(tfx_headless PRIVATE tfx_session)
    install(TARGETS tfx_headless RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

    if(TFX_SDL3)
      target_compile_definitions(tfx-sdl PRIVATE TFX_HAVE_CORE)
      target_sources(tfx-sdl PRIVATE src/sdl/saves.c src/sdl/native-saves.c mac/userdata.c)
      target_include_directories(tfx-sdl PRIVATE "${TFX_CORE_INCLUDE_DIR}")
      target_link_libraries(tfx-sdl PRIVATE tfx_sdl_frontend tfx_session SDL3::SDL3)
    endif()
  endif()
endif()
