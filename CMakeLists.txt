cmake_minimum_required(VERSION 3.16)
project(tiny3d VERSION 0.1.0 LANGUAGES CXX)

option(TINY3D_BUILD_TESTS    "Build tiny3d unit tests" OFF)
option(TINY3D_BUILD_EXAMPLES "Build tiny3d examples"   OFF)

add_library(tiny3d STATIC src/Renderer.cpp)
add_library(tiny3d::tiny3d ALIAS tiny3d)

target_include_directories(tiny3d PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)

target_compile_features(tiny3d PUBLIC cxx_std_20)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(tiny3d PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(TINY3D_BUILD_TESTS)
    enable_testing()
    add_executable(tiny3d_test tests/tiny3d_test.cpp)
    target_link_libraries(tiny3d_test PRIVATE tiny3d::tiny3d)
    add_test(NAME tiny3d_test COMMAND tiny3d_test)
endif()

if(TINY3D_BUILD_EXAMPLES)
    add_executable(tiny3d_spinning_scene examples/spinning_scene.cpp)
    target_link_libraries(tiny3d_spinning_scene PRIVATE tiny3d::tiny3d)

    add_executable(tiny3d_lighting_and_materials examples/lighting_and_materials.cpp)
    target_link_libraries(tiny3d_lighting_and_materials PRIVATE tiny3d::tiny3d)

    add_executable(tiny3d_workshop_bench examples/workshop_bench.cpp)
    target_link_libraries(tiny3d_workshop_bench PRIVATE tiny3d::tiny3d)

    add_executable(tiny3d_shading_comparison examples/shading_comparison.cpp)
    target_link_libraries(tiny3d_shading_comparison PRIVATE tiny3d::tiny3d)
endif()
