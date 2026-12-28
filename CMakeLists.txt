cmake_minimum_required(VERSION 3.16)

# On Windows with vcpkg (VCPKG_ROOT set), use its toolchain even when none is
# given, so that a plain "cmake -S . -B build" builds with vcpkg.json too.
if(CMAKE_HOST_WIN32 AND NOT DEFINED CMAKE_TOOLCHAIN_FILE AND DEFINED ENV{VCPKG_ROOT}
   AND EXISTS "$ENV{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake")
  file(TO_CMAKE_PATH "$ENV{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake" _glove_vcpkg_toolchain)
  set(CMAKE_TOOLCHAIN_FILE "${_glove_vcpkg_toolchain}" CACHE FILEPATH "vcpkg toolchain")
endif()

# With vcpkg and Visual Studio, link SDL2 and the C++ runtime statically, so that
# the game is a single .exe. -DVCPKG_TARGET_TRIPLET=x64-windows uses DLLs instead.
if(CMAKE_GENERATOR MATCHES "Visual Studio" AND NOT DEFINED VCPKG_TARGET_TRIPLET
   AND (NOT CMAKE_GENERATOR_PLATFORM OR CMAKE_GENERATOR_PLATFORM STREQUAL "x64"))
  set(VCPKG_TARGET_TRIPLET x64-windows-static CACHE STRING "vcpkg target triplet")
endif()

project(MetalGlove VERSION 0.1.0 LANGUAGES CXX)

# Must match the runtime that the vcpkg packages are built with.
if(MSVC AND VCPKG_TARGET_TRIPLET MATCHES "-windows-static$")
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(GLOVE_BUILD_GAME "Build the SDL2 game" ON)
option(GLOVE_BUILD_TESTS "Build the simulation tests" ON)
option(GLOVE_FETCH_SDL "Download and build SDL2 when it is not installed" ON)

if(MSVC)
  add_compile_options(/W4 /permissive- /utf-8)
  add_compile_definitions(_CRT_SECURE_NO_WARNINGS NOMINMAX)
else()
  add_compile_options(-Wall -Wextra)
endif()

# ---------------------------------------------------------------- core (no SDL)
# Levels, heroes, monsters, the rules and the autopilot.
add_library(glove_core STATIC
  src/core/heroes.cpp
  src/core/levels.cpp
  src/core/world.cpp
  src/core/autopilot.cpp
)
target_include_directories(glove_core PUBLIC src)

# ---------------------------------------------------------------- art (no SDL)
add_library(glove_art STATIC
  src/gfx/canvas.cpp
  src/gfx/art.cpp
  src/gfx/font.cpp
)
target_include_directories(glove_art PUBLIC src)

# ---------------------------------------------------------------- tests
if(GLOVE_BUILD_TESTS)
  enable_testing()
  add_executable(glove_tests tests/test_core.cpp)
  target_link_libraries(glove_tests PRIVATE glove_core)
  add_test(NAME core COMMAND glove_tests)
endif()

# ---------------------------------------------------------------- game
if(GLOVE_BUILD_GAME)
  # SDL2 from the system / vcpkg / Homebrew if available, otherwise built from source.
  find_package(SDL2 CONFIG QUIET)
  if(NOT SDL2_FOUND)
    if(NOT GLOVE_FETCH_SDL)
      message(FATAL_ERROR "SDL2 not found. Install it (e.g. libsdl2-dev, brew install sdl2, vcpkg) "
                          "or configure with -DGLOVE_FETCH_SDL=ON.")
    endif()
    message(STATUS "SDL2 not found - downloading and building it")
    include(FetchContent)
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    set(SDL_TEST OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(SDL2
      URL https://github.com/libsdl-org/SDL/releases/download/release-2.30.9/SDL2-2.30.9.tar.gz)
    FetchContent_MakeAvailable(SDL2)
  endif()

  if(TARGET SDL2::SDL2)
    set(GLOVE_SDL_TARGET SDL2::SDL2)
  elseif(TARGET SDL2::SDL2-static)
    set(GLOVE_SDL_TARGET SDL2::SDL2-static)
  elseif(DEFINED SDL2_LIBRARIES)
    # Very old sdl2-config.cmake files only provide variables.
    add_library(glove_sdl2 INTERFACE)
    target_include_directories(glove_sdl2 INTERFACE ${SDL2_INCLUDE_DIRS})
    target_link_libraries(glove_sdl2 INTERFACE ${SDL2_LIBRARIES})
    set(GLOVE_SDL_TARGET glove_sdl2)
  else()
    message(FATAL_ERROR "Found SDL2 but no usable CMake target")
  endif()

  set(GAME_SOURCES
    src/app/main.cpp
    src/app/game.cpp
    src/app/render.cpp
    src/app/audio.cpp
    src/app/save.cpp
  )

  if(WIN32 AND NOT CMAKE_CROSSCOMPILING)
    # Embed the procedurally drawn icon in the .exe.
    add_executable(glove_icongen tools/icongen.cpp)
    target_link_libraries(glove_icongen PRIVATE glove_art)
    set(ICON_FILE ${CMAKE_CURRENT_BINARY_DIR}/metalglove.ico)
    add_custom_command(
      OUTPUT ${ICON_FILE}
      COMMAND glove_icongen ${ICON_FILE}
      DEPENDS glove_icongen
      COMMENT "Drawing application icon")
    set(RC_FILE ${CMAKE_CURRENT_BINARY_DIR}/metalglove.rc)
    file(WRITE ${RC_FILE} "IDI_ICON1 ICON \"${ICON_FILE}\"\n")
    set_source_files_properties(${RC_FILE} PROPERTIES OBJECT_DEPENDS ${ICON_FILE})
    list(APPEND GAME_SOURCES ${RC_FILE} ${ICON_FILE})
  endif()

  add_executable(metalglove WIN32 ${GAME_SOURCES})
  target_compile_definitions(metalglove PRIVATE GLOVE_VERSION="${PROJECT_VERSION}")
  target_link_libraries(metalglove PRIVATE glove_core glove_art)
  if(TARGET SDL2::SDL2main)
    target_link_libraries(metalglove PRIVATE SDL2::SDL2main)
  endif()
  target_link_libraries(metalglove PRIVATE ${GLOVE_SDL_TARGET})

  # Put SDL2.dll next to the game on Windows.
  if(WIN32 AND TARGET ${GLOVE_SDL_TARGET})
    get_target_property(_sdl_type ${GLOVE_SDL_TARGET} TYPE)
    if(_sdl_type STREQUAL "SHARED_LIBRARY")
      add_custom_command(TARGET metalglove POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:${GLOVE_SDL_TARGET}> $<TARGET_FILE_DIR:metalglove>)
    endif()
  endif()

  install(TARGETS metalglove RUNTIME DESTINATION bin)
endif()
