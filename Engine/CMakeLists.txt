add_subdirectory(ThirdParty)

file(GLOB_RECURSE DSM_RUNTIME_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/Source/Runtime/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Source/Runtime/*.h")
add_library(DSMEngineCore STATIC ${DSM_RUNTIME_SOURCES})
target_compile_features(DSMEngineCore PUBLIC cxx_std_23)
target_compile_options(DSMEngineCore PRIVATE /utf-8)
target_include_directories(DSMEngineCore PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/Source"
    "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_definitions(DSMEngineCore
    PRIVATE DSMENGINE_EXPORTS
    PUBLIC DSM_ENABLE_STREAMLINE=$<BOOL:${DSM_ENABLE_STREAMLINE}>)
target_link_libraries(DSMEngineCore PUBLIC EngineThirdParty)
if(DSM_ENABLE_STREAMLINE)
    target_include_directories(DSMEngineCore PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/ThirdParty/Streamline/include")
    target_link_libraries(DSMEngineCore PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/ThirdParty/Streamline/lib/x64/sl.interposer.lib")
endif()
target_link_libraries(DSMEngineCore PRIVATE
    EngineAssimp EngineDXC
    d3d12 dxgi d3dcompiler dxguid user32 comdlg32)
set_target_properties(DSMEngineCore PROPERTIES
    ARCHIVE_OUTPUT_DIRECTORY "${DSM_ENGINE_OUTPUT_DIR}"
    PDB_OUTPUT_DIRECTORY "${DSM_ENGINE_OUTPUT_DIR}")

add_library(DSMEngine SHARED "${CMAKE_CURRENT_SOURCE_DIR}/Source/EngineModule.cpp")
target_compile_features(DSMEngine PUBLIC cxx_std_23)
target_compile_options(DSMEngine PRIVATE /utf-8)
target_compile_definitions(DSMEngine PRIVATE DSMENGINE_EXPORTS)
target_include_directories(DSMEngine PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/Source"
    "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(DSMEngine
    PUBLIC EngineThirdParty
    PRIVATE DSMEngineCore)

get_filename_component(DSM_MSVC_BIN_DIR "${CMAKE_CXX_COMPILER}" DIRECTORY)
find_program(DSM_DUMPBIN
    NAMES dumpbin.exe
    HINTS "${DSM_MSVC_BIN_DIR}"
    NO_DEFAULT_PATH)
if(NOT DSM_DUMPBIN)
    message(FATAL_ERROR "未找到与 C++ 编译器配套的 dumpbin.exe: ${DSM_MSVC_BIN_DIR}")
endif()

set(DSM_ENGINE_EXPORT_DEF
    "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/DSMEngine.static-runtime.def")
set(DSM_EXPORT_SCRIPT
    "${CMAKE_SOURCE_DIR}/Tools/GenerateStaticLibraryExportDef.ps1")
add_custom_command(OUTPUT "${DSM_ENGINE_EXPORT_DEF}"
    COMMAND powershell.exe
        -NoProfile
        -ExecutionPolicy Bypass
        -File "${DSM_EXPORT_SCRIPT}"
        -DumpBin "${DSM_DUMPBIN}"
        -InputLibrary "$<TARGET_FILE:DSMEngineCore>"
        -OutputFile "${DSM_ENGINE_EXPORT_DEF}"
    DEPENDS DSMEngineCore "${DSM_EXPORT_SCRIPT}"
    COMMENT "生成 DSMEngine 静态运行时导出定义"
    VERBATIM)
add_custom_target(DSMEngineExportDef
    DEPENDS "${DSM_ENGINE_EXPORT_DEF}")
add_dependencies(DSMEngine DSMEngineExportDef)
target_link_options(DSMEngine PRIVATE
    "/DEF:${DSM_ENGINE_EXPORT_DEF}"
    "/WHOLEARCHIVE:$<TARGET_FILE:DSMEngineCore>")
set_target_properties(DSMEngine PROPERTIES
    WINDOWS_EXPORT_ALL_SYMBOLS FALSE
    RUNTIME_OUTPUT_DIRECTORY "${DSM_ENGINE_OUTPUT_DIR}"
    ARCHIVE_OUTPUT_DIRECTORY "${DSM_ENGINE_OUTPUT_DIR}"
    PDB_OUTPUT_DIRECTORY "${DSM_ENGINE_OUTPUT_DIR}")

if(DSM_BUILD_EDITOR)
    file(GLOB_RECURSE DSM_EDITOR_SOURCES CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/Source/Editor/*.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/Source/Editor/*.h")
    add_library(DSMEditor SHARED ${DSM_EDITOR_SOURCES})
    target_compile_options(DSMEditor PRIVATE /utf-8)
    target_compile_definitions(DSMEditor PRIVATE DSMEDITOR_EXPORTS)
    target_include_directories(DSMEditor PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/Source"
        "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(DSMEditor PUBLIC DSMEngine)
    set_target_properties(DSMEditor PROPERTIES
        WINDOWS_EXPORT_ALL_SYMBOLS TRUE
        RUNTIME_OUTPUT_DIRECTORY "${DSM_ENGINE_OUTPUT_DIR}"
        ARCHIVE_OUTPUT_DIRECTORY "${DSM_ENGINE_OUTPUT_DIR}"
        PDB_OUTPUT_DIRECTORY "${DSM_ENGINE_OUTPUT_DIR}")
endif()
