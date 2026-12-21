if(NOT WIN32 OR NOT MSVC)
    message(FATAL_ERROR "DSMEngine 当前仅支持 Windows/MSVC")
endif()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
add_compile_options(/FS)

option(DSM_BUILD_PROJECTS "构建仓库内示例项目" ON)
option(DSM_BUILD_EDITOR "构建编辑器" ON)
option(DSM_BUILD_VALIDATION "构建验证目标" ON)
option(DSM_ENABLE_STREAMLINE "启用 NVIDIA Streamline 和 DLSS" ON)
set(DSM_DXC_VERSION "1.8.2405")
set(DSM_PROJECT_FILE "" CACHE FILEPATH "作为构建入口的 .dsmproj 文件")
set(DSM_DXC_RUNTIME_DIR "" CACHE PATH "包含 dxcompiler.dll 和 dxil.dll 的目录")

list(APPEND CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/Engine/BuildSystem")
include(DSMEngineTargets)
dsm_begin_engine_module_graph()

add_compile_definitions(
    UNICODE
    _UNICODE
    SPDLOG_WCHAR_TO_UTF8_SUPPORT
    SPDLOG_UTF8_TO_WCHAR_CONSOLE)

set(DSM_RUNTIME_OUTPUT_SUFFIX "")
if(NOT DSM_ENABLE_STREAMLINE)
    set(DSM_RUNTIME_OUTPUT_SUFFIX "-Capture")
endif()
set(DSM_STREAMLINE_STAGE_ARGUMENT "ON")
if(NOT DSM_ENABLE_STREAMLINE)
    set(DSM_STREAMLINE_STAGE_ARGUMENT "OFF")
endif()

set(DSM_ENGINE_OUTPUT_DIR
    "${CMAKE_BINARY_DIR}/engine/$<CONFIG>${DSM_RUNTIME_OUTPUT_SUFFIX}")
set(DSM_ENGINE_BINARIES_DIR
    "${CMAKE_SOURCE_DIR}/Engine/Binaries/$<CONFIG>${DSM_RUNTIME_OUTPUT_SUFFIX}")
set(DSM_GENERATED_MODULES_MANIFEST
    "${CMAKE_BINARY_DIR}/generated/dsm_modules.json")

find_program(DSM_PWSH_EXECUTABLE
    NAMES pwsh powershell
    PATHS "$ENV{SystemRoot}/System32/WindowsPowerShell/v1.0"
    REQUIRED)

function(dsm_stage_target_closure target_name module_id)
    set(stage_command
        "${DSM_PWSH_EXECUTABLE}"
        -NoLogo
        -NoProfile
        -NonInteractive
        -File
        "${CMAKE_SOURCE_DIR}/Engine/Tools/StageRuntimeClosure.ps1"
        -Target "${module_id}"
        -SourceDirectory "$<TARGET_FILE_DIR:${target_name}>"
        -Destination "$<TARGET_FILE_DIR:${target_name}>"
        -ConfigDirectory "$<CONFIG>${DSM_RUNTIME_OUTPUT_SUFFIX}"
        -Manifest "${DSM_GENERATED_MODULES_MANIFEST}"
        -Streamline "${DSM_STREAMLINE_STAGE_ARGUMENT}")
    if(DSM_DXC_RUNTIME_DIR)
        list(APPEND stage_command -DxcRuntimeDirectory "${DSM_DXC_RUNTIME_DIR}")
    elseif(DEFINED DSM_DXC_KIT_DIR AND DSM_DXC_KIT_DIR)
        list(APPEND stage_command -DxcRuntimeDirectory "${DSM_DXC_KIT_DIR}/bin")
    endif()
    add_custom_command(TARGET ${target_name} POST_BUILD
        COMMAND ${stage_command}
        VERBATIM)
endfunction()

add_subdirectory(Engine)
if(DSM_BUILD_VALIDATION)
    add_subdirectory(Engine/Tests)
endif()
if(DSM_BUILD_PROJECTS)
    include(DSMProjects)
    dsm_add_projects_from_manifests()
endif()
dsm_finalize_engine_module_graph()
