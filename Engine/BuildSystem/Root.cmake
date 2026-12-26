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

option(DSM_BUILD_HOST_TOOLS
    "构建原生 DSM Host 工具；交叉编译目标架构时必须关闭并提供 DSM_HOST_TOOL"
    ON)
set(DSM_HOST_TOOL "" CACHE FILEPATH
    "显式指定原生 DSMTool 可执行文件；交叉编译时必须提供，不能使用目标架构工具")

if(CMAKE_CROSSCOMPILING AND DSM_BUILD_HOST_TOOLS)
    message(FATAL_ERROR
        "交叉编译时不能构建并执行目标架构 DSMTool。"
        "请设置 -DDSM_BUILD_HOST_TOOLS=OFF，并通过 "
        "-DDSM_HOST_TOOL=<原生 DSMTool 可执行文件> 指定 Host 工具。")
endif()
if(NOT DSM_BUILD_HOST_TOOLS AND NOT DSM_HOST_TOOL)
    message(FATAL_ERROR
        "DSM_BUILD_HOST_TOOLS=OFF 时必须通过 DSM_HOST_TOOL 指定原生 DSMTool。")
endif()
if(DSM_HOST_TOOL)
    get_filename_component(dsm_host_tool_absolute "${DSM_HOST_TOOL}" ABSOLUTE
        BASE_DIR "${CMAKE_BINARY_DIR}")
    if(NOT EXISTS "${dsm_host_tool_absolute}" OR IS_DIRECTORY "${dsm_host_tool_absolute}")
        message(FATAL_ERROR "DSM_HOST_TOOL 不存在或不是文件: ${dsm_host_tool_absolute}")
    endif()
    set(DSM_HOST_TOOL "${dsm_host_tool_absolute}" CACHE FILEPATH "" FORCE)
endif()

function(dsm_resolve_host_tool out_var)
    if(DSM_HOST_TOOL)
        set(${out_var} "${DSM_HOST_TOOL}" PARENT_SCOPE)
    elseif(TARGET DSMTool)
        set(${out_var} "$<TARGET_FILE:DSMTool>" PARENT_SCOPE)
    else()
        message(FATAL_ERROR "未配置 DSM_HOST_TOOL，且当前构建未提供 DSMTool target")
    endif()
endfunction()

if(DSM_BUILD_HOST_TOOLS)
    add_subdirectory(Engine/Tools/DSMTools)
endif()

function(dsm_stage_target_closure target_name module_id)
    dsm_resolve_host_tool(dsm_host_tool)
    set(stage_command
        "${dsm_host_tool}"
        stage-runtime
        --target "${module_id}"
        --source-directory "$<TARGET_FILE_DIR:${target_name}>"
        --destination "$<TARGET_FILE_DIR:${target_name}>"
        --config-directory "$<CONFIG>${DSM_RUNTIME_OUTPUT_SUFFIX}"
        --manifest "${DSM_GENERATED_MODULES_MANIFEST}"
        --streamline "${DSM_STREAMLINE_STAGE_ARGUMENT}"
        --root "${CMAKE_SOURCE_DIR}")
    if(DSM_DXC_RUNTIME_DIR)
        list(APPEND stage_command --dxc-runtime-directory "${DSM_DXC_RUNTIME_DIR}")
    elseif(DEFINED DSM_DXC_KIT_DIR AND DSM_DXC_KIT_DIR)
        list(APPEND stage_command --dxc-runtime-directory "${DSM_DXC_KIT_DIR}/bin")
    endif()
    if(TARGET DSMTool)
        add_dependencies(${target_name} DSMTool)
    endif()
    add_custom_command(TARGET ${target_name} POST_BUILD
        COMMAND ${stage_command}
        VERBATIM)
endfunction()

add_subdirectory(Engine)
if(DSM_BUILD_PROJECTS)
    include(DSMProjects)
    dsm_add_projects_from_manifests()
endif()
dsm_finalize_engine_module_graph()
