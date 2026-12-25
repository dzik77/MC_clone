cmake_minimum_required(VERSION 3.14)
project(IntroductionGame)

# Use modern C++
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Default to Release build if none specified
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# Release optimization flags
set(CMAKE_CXX_FLAGS_RELEASE "-O3 -DNDEBUG")
set(CMAKE_C_FLAGS_RELEASE "-O3 -DNDEBUG")

# --- Dependency Management (FetchContent) ---
include(FetchContent)

# GLFW
FetchContent_Declare(
  glfw
  GIT_REPOSITORY https://github.com/glfw/glfw.git
  GIT_TAG 3.4
)
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(glfw)

# ENet (Cross-platform build from source)
FetchContent_Declare(
  enet
  GIT_REPOSITORY https://github.com/lsalzman/enet.git
  GIT_TAG 5a9c537 # master of 2026-08, newer than the last release
)
FetchContent_MakeAvailable(enet)
target_include_directories(enet PUBLIC ${enet_SOURCE_DIR}/include)

# GLM (Header-only)
FetchContent_Declare(
  glm
  GIT_REPOSITORY https://github.com/g-truc/glm.git
  GIT_TAG 1.0.1
)
FetchContent_MakeAvailable(glm)

# Find OpenGL and Threads
find_package(OpenGL REQUIRED)
find_package(Threads REQUIRED)

# ImGui
FetchContent_Declare(
  imgui
  GIT_REPOSITORY https://github.com/ocornut/imgui.git
  GIT_TAG 33d9ed0d6 # docking branch
)
FetchContent_MakeAvailable(imgui) # only downloads, ImGui has no CMakeLists.txt of its own
add_library(imgui STATIC
  ${imgui_SOURCE_DIR}/imgui.cpp
  ${imgui_SOURCE_DIR}/imgui_demo.cpp
  ${imgui_SOURCE_DIR}/imgui_draw.cpp
  ${imgui_SOURCE_DIR}/imgui_tables.cpp
  ${imgui_SOURCE_DIR}/imgui_widgets.cpp
)
target_include_directories(imgui PUBLIC ${imgui_SOURCE_DIR})

# ImGui Backends
add_library(imgui_backends STATIC
  ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp
)
target_include_directories(imgui_backends PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
target_link_libraries(imgui_backends PUBLIC imgui glfw OpenGL::GL)

# FastNoise2
set(FASTNOISE2_NOISETOOL OFF CACHE BOOL "Build Noise Tool" FORCE)
set(FASTNOISE2_TESTS OFF CACHE BOOL "Build tests" FORCE)

add_subdirectory("deps/FastNoise2")

# --- Project Targets ---

# Runtime checks for test builds: cmake -DSANITIZE=address,undefined (or thread)
set(SANITIZE "" CACHE STRING "Sanitizers to build the game with")
if(SANITIZE)
    add_compile_options(-fsanitize=${SANITIZE} -fno-omit-frame-pointer -g)
    add_link_options(-fsanitize=${SANITIZE})
endif()

# Windows: its headers come first everywhere, see core/include/WindowsHeaders.hpp. The programs bring all libraries along.
set(WINDOWS_RESOURCES "")
if(WIN32)
    enable_language(RC)
    set(WINDOWS_RESOURCES tools/windows.rc)
    if(MINGW)
        add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:SHELL:-include ${CMAKE_CURRENT_SOURCE_DIR}/core/include/WindowsHeaders.hpp>")
        add_link_options(-static)
    endif()
endif()

# 1. Core Library (Shared)
file(GLOB_RECURSE CORE_SRC CONFIGURE_DEPENDS "core/src/*.cpp" "core/src/*.c")
add_library(core_lib STATIC ${CORE_SRC})
target_include_directories(core_lib PUBLIC core/include)
target_link_libraries(core_lib PUBLIC enet glm::glm FastNoise)

# 2. Server Executable
file(GLOB_RECURSE SERVER_SRC CONFIGURE_DEPENDS "server/src/*.cpp" "server/src/*.c")
if(SERVER_SRC)
    add_executable(server_app ${SERVER_SRC} ${WINDOWS_RESOURCES})
    target_include_directories(server_app PRIVATE server/include)
    #target_compile_definitions(server_app PRIVATE PERFORMANCE_DEBUG)
    target_link_libraries(server_app PRIVATE core_lib Threads::Threads)
    if(WIN32)
        target_link_libraries(server_app PRIVATE ws2_32 winmm)
    endif()
endif()

# 3. Client Executable
file(GLOB_RECURSE CLIENT_SRC CONFIGURE_DEPENDS "client/src/*.cpp" "client/src/*.c")
if(CLIENT_SRC)
    add_executable(client_app ${CLIENT_SRC} ${WINDOWS_RESOURCES})
    target_include_directories(client_app PRIVATE client/include)
    #target_compile_definitions(client_app PRIVATE DEBUG)
    target_link_libraries(client_app PRIVATE core_lib glfw OpenGL::GL Threads::Threads imgui_backends)
    if(WIN32)
        target_link_libraries(client_app PRIVATE ws2_32 winmm)
    elseif(UNIX AND NOT APPLE)
        target_link_libraries(client_app PRIVATE dl)
    endif()

    # --- Runtime assets: keep Shaders/ and textures/ next to the binary ---
    # Re-copied automatically whenever any asset file changes (stamp-guarded so
    # untouched builds do no work). CONFIGURE_DEPENDS re-runs CMake when files
    # are added or removed.
    # Pin the binary location so the assets can be staged beside it without
    # depending on client_app itself (that would be a dependency cycle).
    set(CLIENT_RUNTIME_DIR "${CMAKE_CURRENT_BINARY_DIR}")
    set_target_properties(client_app PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "$<1:${CLIENT_RUNTIME_DIR}>")

    file(GLOB_RECURSE CLIENT_ASSETS CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/client/Shaders/*"
        "${CMAKE_CURRENT_SOURCE_DIR}/client/textures/*")

    if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.26)
        set(COPY_DIR_CMD copy_directory_if_different)
    else()
        set(COPY_DIR_CMD copy_directory)
    endif()

    set(CLIENT_ASSETS_STAMP "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/client_assets.stamp")
    add_custom_command(
        OUTPUT ${CLIENT_ASSETS_STAMP}
        COMMAND ${CMAKE_COMMAND} -E ${COPY_DIR_CMD}
                "${CMAKE_CURRENT_SOURCE_DIR}/client/Shaders"
                "${CLIENT_RUNTIME_DIR}/Shaders"
        COMMAND ${CMAKE_COMMAND} -E ${COPY_DIR_CMD}
                "${CMAKE_CURRENT_SOURCE_DIR}/client/textures"
                "${CLIENT_RUNTIME_DIR}/textures"
        COMMAND ${CMAKE_COMMAND} -E touch ${CLIENT_ASSETS_STAMP}
        DEPENDS ${CLIENT_ASSETS}
        COMMENT "Copying Shaders and textures to build directory"
        VERBATIM)

    add_custom_target(client_assets DEPENDS ${CLIENT_ASSETS_STAMP})
    add_dependencies(client_app client_assets)

endif()

# 4. Bots: headless players for load tests
add_executable(bot_app bot/src/main.cpp)
target_link_libraries(bot_app PRIVATE core_lib Threads::Threads)

# --- Tests: run with "ctest --test-dir <build> -j" ---
enable_testing()

add_executable(codec_test tests/codec_test.cpp)
target_link_libraries(codec_test PRIVATE core_lib)

add_executable(physics_test tests/physics_test.cpp)
target_link_libraries(physics_test PRIVATE core_lib)

add_executable(allocator_test tests/allocator_test.cpp client/src/Engine/RangeAllocator.cpp)
target_include_directories(allocator_test PRIVATE client/include)

add_executable(mesher_test tests/mesher_test.cpp client/src/WorldGeneration/ChunkMesher.cpp client/src/WorldGeneration/SectionLight.cpp)
target_include_directories(mesher_test PRIVATE client/include)
target_link_libraries(mesher_test PRIVATE core_lib)

add_executable(terrain_test tests/terrain_test.cpp server/src/TerrainGenerator.cpp server/src/TerrainSpline.cpp)
target_include_directories(terrain_test PRIVATE server/include)
target_link_libraries(terrain_test PRIVATE core_lib Threads::Threads)

# Draws maps and slices of the world into files, see tools/world_map.py
add_executable(world_map tools/world_map.cpp server/src/TerrainGenerator.cpp server/src/TerrainSpline.cpp)
target_include_directories(world_map PRIVATE server/include)
target_link_libraries(world_map PRIVATE core_lib Threads::Threads)

add_executable(village_test tests/village_test.cpp server/src/TerrainGenerator.cpp server/src/TerrainSpline.cpp)
target_include_directories(village_test PRIVATE server/include)
target_link_libraries(village_test PRIVATE core_lib Threads::Threads)

add_executable(quiet_test tests/quiet_test.cpp server/src/QuietPlaces.cpp server/src/TerrainGenerator.cpp server/src/TerrainSpline.cpp)
target_include_directories(quiet_test PRIVATE server/include)
target_link_libraries(quiet_test PRIVATE core_lib Threads::Threads)

add_executable(worker_pool_test tests/worker_pool_test.cpp)
target_link_libraries(worker_pool_test PRIVATE core_lib Threads::Threads)

# The whole server except its main function
set(SERVER_PARTS ${SERVER_SRC})
list(FILTER SERVER_PARTS EXCLUDE REGEX "/main\\.cpp$")
add_executable(network_test tests/network_test.cpp ${SERVER_PARTS})
target_include_directories(network_test PRIVATE server/include)
target_link_libraries(network_test PRIVATE core_lib Threads::Threads)

add_executable(creatures_test tests/creatures_test.cpp ${SERVER_PARTS})
target_include_directories(creatures_test PRIVATE server/include)
target_link_libraries(creatures_test PRIVATE core_lib Threads::Threads)

add_executable(water_test tests/water_test.cpp ${SERVER_PARTS})
target_include_directories(water_test PRIVATE server/include)
target_link_libraries(water_test PRIVATE core_lib Threads::Threads)

add_executable(frustum_test tests/frustum_test.cpp)
target_include_directories(frustum_test PRIVATE client/include)
target_link_libraries(frustum_test PRIVATE core_lib)

add_executable(save_test tests/save_test.cpp server/src/WorldSave.cpp)
target_include_directories(save_test PRIVATE server/include)
target_link_libraries(save_test PRIVATE core_lib Threads::Threads)

add_executable(entities_test tests/entities_test.cpp client/src/Entities/RemoteEntities.cpp)
target_include_directories(entities_test PRIVATE client/include)
target_link_libraries(entities_test PRIVATE core_lib)

add_executable(items_test tests/items_test.cpp)
target_link_libraries(items_test PRIVATE core_lib)

add_executable(inventory_test tests/inventory_test.cpp)
target_link_libraries(inventory_test PRIVATE core_lib)

add_executable(swimming_test tests/swimming_test.cpp client/src/Engine/Player.cpp client/src/Engine/Camera.cpp)
target_include_directories(swimming_test PRIVATE client/include)
target_link_libraries(swimming_test PRIVATE core_lib)

foreach(test water_test village_test creatures_test quiet_test swimming_test inventory_test items_test entities_test save_test frustum_test mesher_test network_test worker_pool_test codec_test physics_test allocator_test terrain_test)
    add_test(NAME ${test} COMMAND ${test})
endforeach()
