cmake_minimum_required(VERSION 3.24)
project(slipblocks VERSION 0.1.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()
option(STATIC_SDL "Build SDL3 into the game instead of using the installed one" OFF)
set(BUNDLE_ID "dev.slipblocks.game" CACHE STRING "App identifier on iOS")

add_library(core STATIC core/board.cpp core/solver.cpp)
target_compile_options(core PRIVATE -Wall -Wextra)

# The desktop uses an installed SDL3; phones build it in.
if(NOT IOS AND NOT ANDROID AND NOT STATIC_SDL)
  find_package(SDL3 QUIET CONFIG)
endif()
if(NOT SDL3_FOUND)
  include(FetchContent)
  set(SDL_SHARED OFF CACHE BOOL "" FORCE)
  set(SDL_STATIC ON CACHE BOOL "" FORCE)
  set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(SDL3 GIT_REPOSITORY https://github.com/libsdl-org/SDL.git GIT_TAG release-3.4.22 GIT_SHALLOW ON)
  FetchContent_MakeAvailable(SDL3)
endif()

set(PACK ${CMAKE_CURRENT_BINARY_DIR}/pack.cpp)
add_custom_command(OUTPUT ${PACK}
  COMMAND ${CMAKE_COMMAND} -DIN=${CMAKE_CURRENT_SOURCE_DIR}/levels/levels.txt -DOUT=${PACK} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake
  DEPENDS levels/levels.txt cmake/embed.cmake)
add_executable(slipblocks game/main.cpp game/app.cpp game/draw.cpp game/sound.cpp ${PACK})
target_include_directories(slipblocks PRIVATE game)
target_compile_options(slipblocks PRIVATE -Wall -Wextra)
target_compile_definitions(slipblocks PRIVATE VERSION="${PROJECT_VERSION}")
target_link_libraries(slipblocks PRIVATE core SDL3::SDL3)

if(IOS)
  target_sources(slipblocks PRIVATE ios/Assets.xcassets)
  set_source_files_properties(ios/Assets.xcassets PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
  set_target_properties(slipblocks PROPERTIES
    MACOSX_BUNDLE ON
    MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/ios/Info.plist.in
    XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER ${BUNDLE_ID}
    XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2"
    XCODE_ATTRIBUTE_ASSETCATALOG_COMPILER_APPICON_NAME AppIcon
    XCODE_ATTRIBUTE_CODE_SIGN_STYLE Automatic)
elseif(NOT ANDROID)
  add_executable(levelgen tools/levelgen.cpp)
  target_link_libraries(levelgen PRIVATE core)
  add_executable(tests tests/tests.cpp)
  target_link_libraries(tests PRIVATE core)
  enable_testing()
  add_test(NAME pack COMMAND tests ${CMAKE_CURRENT_SOURCE_DIR}/levels/levels.txt)
endif()
