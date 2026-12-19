set(DSM_THIRD_PARTY_DIR "${CMAKE_CURRENT_SOURCE_DIR}")

foreach(required IN ITEMS assimp glfw dxc entt imgui ImGuizmo json spdlog stb_image DDSTextureLoader)
    if(NOT EXISTS "${DSM_THIRD_PARTY_DIR}/${required}")
        message(FATAL_ERROR "缺少本地第三方依赖: ${DSM_THIRD_PARTY_DIR}/${required}")
    endif()
endforeach()

# Assimp 只在 DSMEngine.dll 内部使用，保持静态可避免额外 DLL 和导出 ABI。
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(ASSIMP_BUILD_ASSIMP_TOOLS OFF CACHE BOOL "" FORCE)
set(ASSIMP_BUILD_SAMPLES OFF CACHE BOOL "" FORCE)
set(ASSIMP_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(ASSIMP_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(ASSIMP_BUILD_FRAMEWORK OFF CACHE BOOL "" FORCE)
set(ASSIMP_BUILD_ZLIB ON CACHE BOOL "" FORCE)
set(ASSIMP_NO_EXPORT ON CACHE BOOL "" FORCE)
set(ASSIMP_INSTALL OFF CACHE BOOL "" FORCE)
set(ASSIMP_WARNINGS_AS_ERRORS OFF CACHE BOOL "" FORCE)
set(ASSIMP_INJECT_DEBUG_POSTFIX OFF CACHE BOOL "" FORCE)
add_subdirectory(assimp EXCLUDE_FROM_ALL)
add_library(EngineAssimp INTERFACE)
target_link_libraries(EngineAssimp INTERFACE assimp::assimp)

# GLFW 以 OBJECT library 编译后并入 EngineThirdParty.dll，确保 Windows 导出标记生效。
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
set(GLFW_LIBRARY_TYPE OBJECT CACHE STRING "" FORCE)
add_subdirectory(glfw EXCLUDE_FROM_ALL)
target_compile_definitions(glfw PRIVATE _GLFW_BUILD_DLL)

add_library(EngineEnTT INTERFACE)
target_include_directories(EngineEnTT INTERFACE "${DSM_THIRD_PARTY_DIR}/entt/single_include")
add_library(EngineJson INTERFACE)
target_include_directories(EngineJson INTERFACE "${DSM_THIRD_PARTY_DIR}/json/include")
add_library(EngineSpdlog INTERFACE)
target_include_directories(EngineSpdlog INTERFACE "${DSM_THIRD_PARTY_DIR}/spdlog/include")
add_library(EngineStbImage INTERFACE)
target_include_directories(EngineStbImage INTERFACE "${DSM_THIRD_PARTY_DIR}/stb_image")

add_library(EngineDXC INTERFACE)
target_include_directories(EngineDXC INTERFACE "${DSM_THIRD_PARTY_DIR}/dxc/include")
target_link_libraries(EngineDXC INTERFACE dxcompiler)

add_library(EngineThirdParty SHARED
    $<TARGET_OBJECTS:glfw>
    imgui/imgui.cpp
    imgui/imgui_draw.cpp
    imgui/imgui_tables.cpp
    imgui/imgui_widgets.cpp
    imgui/backends/imgui_impl_dx12.cpp
    imgui/backends/imgui_impl_glfw.cpp
    imgui/backends/imgui_impl_win32.cpp
    ImGuizmo/ImGuizmo.cpp
    ImGuizmo/ImCurveEdit.cpp
    ImGuizmo/ImGradient.cpp
    ImGuizmo/ImSequencer.cpp
    ImGuizmo/GraphEditor.cpp
    DDSTextureLoader/DDSTextureLoader12.cpp)
target_compile_options(EngineThirdParty PRIVATE /utf-8)
target_compile_definitions(EngineThirdParty
    PRIVATE ENGINETHIRDPARTY_EXPORTS
    INTERFACE
        GLFW_DLL)
target_compile_options(EngineThirdParty PUBLIC
    "/FI${DSM_THIRD_PARTY_DIR}/DsmImguiConfig.h")
target_include_directories(EngineThirdParty PUBLIC
    "${DSM_THIRD_PARTY_DIR}/glfw/include"
    "${DSM_THIRD_PARTY_DIR}/imgui"
    "${DSM_THIRD_PARTY_DIR}/ImGuizmo"
    "${DSM_THIRD_PARTY_DIR}/DDSTextureLoader"
    "${DSM_THIRD_PARTY_DIR}/stb_image")
target_link_libraries(EngineThirdParty
    PRIVATE d3d12 dxgi gdi32 shell32
    PUBLIC EngineEnTT EngineJson EngineSpdlog EngineStbImage)
set_target_properties(EngineThirdParty PROPERTIES
    WINDOWS_EXPORT_ALL_SYMBOLS TRUE
    RUNTIME_OUTPUT_DIRECTORY "${DSM_THIRDPARTY_OUTPUT_DIR}"
    ARCHIVE_OUTPUT_DIRECTORY "${DSM_THIRDPARTY_OUTPUT_DIR}"
    PDB_OUTPUT_DIRECTORY "${DSM_THIRDPARTY_OUTPUT_DIR}")
