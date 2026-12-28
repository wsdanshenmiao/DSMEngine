cmake_minimum_required(VERSION 3.24)
project(DSMFrameworkTests LANGUAGES CXX)

if(NOT WIN32 OR NOT MSVC)
    message(FATAL_ERROR "DSMFrameworkTests 仅支持 Windows/MSVC")
endif()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")

set(DSM_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../../../..")
set(DSM_FRAMEWORK_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/..")
file(GLOB_RECURSE DSM_FRAMEWORK_SOURCES CONFIGURE_DEPENDS
    "${DSM_FRAMEWORK_ROOT}/Private/*.cpp")

add_executable(DSMFrameworkTests
    FrameworkTests.cpp
    ${DSM_FRAMEWORK_SOURCES}
    "${DSM_ROOT}/Engine/Source/Runtime/Math/Private/DirectXMath/XMQuaternion.cpp")

target_compile_features(DSMFrameworkTests PRIVATE cxx_std_23)
target_compile_options(DSMFrameworkTests PRIVATE /utf-8)
target_compile_definitions(DSMFrameworkTests PRIVATE
    DSMENGINE_EXPORTS
    DSM_RUNTIME_BUILD)
target_include_directories(DSMFrameworkTests PRIVATE
    "${DSM_ROOT}/Engine/Source/Contracts"
    "${DSM_ROOT}/Engine"
    "${DSM_ROOT}/Engine/Source/Runtime/Core/Public"
    "${DSM_ROOT}/Engine/Source/Runtime/Math/Public"
    "${DSM_ROOT}/Engine/Source/ThirdParty/entt/single_include"
    "${DSM_FRAMEWORK_ROOT}/Public"
    "${DSM_FRAMEWORK_ROOT}/Public/Common"
    "${DSM_FRAMEWORK_ROOT}/Public/Ecs"
    "${DSM_FRAMEWORK_ROOT}/Public/Gameplay"
    "${DSM_FRAMEWORK_ROOT}/Private")

enable_testing()
add_test(NAME DSMFrameworkTests COMMAND DSMFrameworkTests)
