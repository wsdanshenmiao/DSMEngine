set(DSM_THIRD_PARTY_DIR "${CMAKE_CURRENT_SOURCE_DIR}")

foreach(required IN ITEMS assimp glfw dxc entt imgui ImGuizmo json spdlog stb_image DDSTextureLoader boost/pfr)
    if(NOT EXISTS "${DSM_THIRD_PARTY_DIR}/${required}")
        message(FATAL_ERROR "缺少本地第三方依赖: ${DSM_THIRD_PARTY_DIR}/${required}")
    endif()
endforeach()

# Assimp 只在 DSMEngineRuntime 内部使用，保持静态。
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(ASSIMP_BUILD_ASSIMP_TOOLS OFF CACHE BOOL "" FORCE)
set(ASSIMP_BUILD_ASSIMP_SAMPLES OFF CACHE BOOL "" FORCE)
set(ASSIMP_BUILD_ASSIMP_TESTS OFF CACHE BOOL "" FORCE)
set(ASSIMP_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(ASSIMP_BUILD_FRAMEWORK OFF CACHE BOOL "" FORCE)
set(ASSIMP_BUILD_ZLIB ON CACHE BOOL "" FORCE)
set(ASSIMP_NO_EXPORT ON CACHE BOOL "" FORCE)
set(ASSIMP_INSTALL OFF CACHE BOOL "" FORCE)
set(ASSIMP_WARNINGS_AS_ERRORS OFF CACHE BOOL "" FORCE)
set(ASSIMP_INJECT_DEBUG_POSTFIX OFF CACHE BOOL "" FORCE)
set(DSM_PUGIXML_OVERRIDE
    "${DSM_THIRD_PARTY_DIR}/Overrides/PugixmlConfigOverride.h")
add_library(EnginePugiXml STATIC
    "${DSM_THIRD_PARTY_DIR}/assimp/contrib/pugixml/src/pugixml.cpp")
target_include_directories(EnginePugiXml PUBLIC
    "${DSM_THIRD_PARTY_DIR}/assimp/contrib/pugixml/src")
target_compile_options(EnginePugiXml PRIVATE
    "/FI${DSM_PUGIXML_OVERRIDE}")
add_library(pugixml::pugixml ALIAS EnginePugiXml)
add_subdirectory(assimp EXCLUDE_FROM_ALL)
target_compile_options(assimp PRIVATE
    "/FI${DSM_PUGIXML_OVERRIDE}")
add_library(EngineAssimp INTERFACE)
target_link_libraries(EngineAssimp INTERFACE assimp::assimp)

# GLFW 作为 OBJECT library 私有合入 DSMPlatform，不再生成第三方聚合 DLL。
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
set(GLFW_LIBRARY_TYPE OBJECT CACHE STRING "" FORCE)
add_subdirectory(glfw EXCLUDE_FROM_ALL)

add_library(EngineEnTT INTERFACE)
target_include_directories(EngineEnTT INTERFACE "${DSM_THIRD_PARTY_DIR}/entt/single_include")
add_library(EngineBoostPfr INTERFACE)
target_include_directories(EngineBoostPfr INTERFACE "${DSM_THIRD_PARTY_DIR}/boost/pfr/include")
add_library(EngineJson INTERFACE)
target_include_directories(EngineJson INTERFACE "${DSM_THIRD_PARTY_DIR}/json/include")
add_library(EngineSpdlog INTERFACE)
target_include_directories(EngineSpdlog INTERFACE "${DSM_THIRD_PARTY_DIR}/spdlog/include")
add_library(EngineStbImage INTERFACE)
target_include_directories(EngineStbImage INTERFACE "${DSM_THIRD_PARTY_DIR}/stb_image")
add_library(EngineDDSTextureLoader INTERFACE)
target_include_directories(EngineDDSTextureLoader INTERFACE "${DSM_THIRD_PARTY_DIR}/DDSTextureLoader")
add_library(EngineImGuiHeaders INTERFACE)
target_include_directories(EngineImGuiHeaders INTERFACE "${DSM_THIRD_PARTY_DIR}/imgui")
add_library(EngineImGuizmoHeaders INTERFACE)
target_include_directories(EngineImGuizmoHeaders INTERFACE
    "${DSM_THIRD_PARTY_DIR}/ImGuizmo"
    "${DSM_THIRD_PARTY_DIR}/imgui")

# DXC 固定为 1.8.2405。优先使用显式 kit，其次使用仓库生成的依赖目录；
# 不允许回退到 Windows SDK 中版本不明的 DXC。
set(DSM_DXC_VERSION "1.8.2405")
set(DSM_DXC_KIT_DIR "${DSM_DXC_KIT_DIR}" CACHE PATH "DXC 1.8.2405 kit 目录（含 include/lib/bin）")
if(NOT DSM_DXC_KIT_DIR)
    if(DEFINED ENV{DSM_DXC_KIT_DIR} AND NOT "$ENV{DSM_DXC_KIT_DIR}" STREQUAL "")
        set(DSM_DXC_KIT_DIR "$ENV{DSM_DXC_KIT_DIR}")
    endif()
endif()
if(NOT DSM_DXC_KIT_DIR)
    foreach(candidate IN ITEMS
        "${CMAKE_SOURCE_DIR}/build/dependencies/dxc-${DSM_DXC_VERSION}"
        "${CMAKE_SOURCE_DIR}/build/dependencies/directxshadercompiler-${DSM_DXC_VERSION}"
        "${CMAKE_SOURCE_DIR}/Engine/ThirdParty/dxc-prebuilt/${DSM_DXC_VERSION}")
        if(EXISTS "${candidate}/include/dxcapi.h" AND
            EXISTS "${candidate}/lib/dxcompiler.lib" AND
            EXISTS "${candidate}/bin/dxcompiler.dll" AND
            EXISTS "${candidate}/bin/dxil.dll")
            set(DSM_DXC_KIT_DIR "${candidate}")
            break()
        endif()
    endforeach()
endif()
if(NOT DSM_DXC_KIT_DIR)
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(NOT Python3_Interpreter_FOUND)
        message(FATAL_ERROR
            "未找到 DXC ${DSM_DXC_VERSION} kit，且未找到 Python 3，无法自动安装。"
            "请安装 Python 3 后重新配置，或传入 "
            "-DDSM_DXC_KIT_DIR=<包含 include/lib/bin 的目录>")
    endif()
    message(STATUS "未找到 DXC ${DSM_DXC_VERSION} kit，正在下载并校验...")
    execute_process(
        COMMAND
            "${Python3_EXECUTABLE}"
            "${CMAKE_SOURCE_DIR}/Engine/Tools/dsm.py"
            install-dxc
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
        RESULT_VARIABLE dsm_dxc_install_result
    )
    if(NOT dsm_dxc_install_result EQUAL 0)
        message(FATAL_ERROR
            "自动安装 DXC ${DSM_DXC_VERSION} 失败。请检查网络后重新配置，"
            "或传入 -DDSM_DXC_KIT_DIR=<包含 include/lib/bin 的目录>")
    endif()
    set(DSM_DXC_KIT_DIR
        "${CMAKE_SOURCE_DIR}/build/dependencies/dxc-${DSM_DXC_VERSION}")
    if(NOT EXISTS "${DSM_DXC_KIT_DIR}/include/dxcapi.h" OR
        NOT EXISTS "${DSM_DXC_KIT_DIR}/lib/dxcompiler.lib" OR
        NOT EXISTS "${DSM_DXC_KIT_DIR}/bin/dxcompiler.dll" OR
        NOT EXISTS "${DSM_DXC_KIT_DIR}/bin/dxil.dll")
        message(FATAL_ERROR
            "自动安装后的 DXC ${DSM_DXC_VERSION} kit 不完整: ${DSM_DXC_KIT_DIR}")
    endif()
endif()
set(DSM_DXC_KIT_DIR "${DSM_DXC_KIT_DIR}" CACHE PATH "" FORCE)
set(DSM_DXC_INCLUDE_DIR "${DSM_DXC_KIT_DIR}/include")
set(DSM_DXC_LIBRARY "${DSM_DXC_KIT_DIR}/lib/dxcompiler.lib")
set(DSM_DXC_BIN_DIR "${DSM_DXC_KIT_DIR}/bin")
foreach(required_file IN ITEMS
    "${DSM_DXC_INCLUDE_DIR}/dxcapi.h"
    "${DSM_DXC_LIBRARY}"
    "${DSM_DXC_BIN_DIR}/dxcompiler.dll"
    "${DSM_DXC_BIN_DIR}/dxil.dll")
    if(NOT EXISTS "${required_file}")
        message(FATAL_ERROR "固定版本 DXC 包不完整: ${required_file}")
    endif()
endforeach()
add_library(EngineDXC INTERFACE)
target_include_directories(EngineDXC INTERFACE "${DSM_DXC_INCLUDE_DIR}")
target_link_libraries(EngineDXC INTERFACE "${DSM_DXC_LIBRARY}")
