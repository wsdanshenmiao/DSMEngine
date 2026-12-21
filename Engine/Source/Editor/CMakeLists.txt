file(GLOB_RECURSE DSM_EDITOR_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")
list(FILTER DSM_EDITOR_SOURCES EXCLUDE REGEX "/Source/Editor/(ImGui|Launch)/")

add_library(DSMEditor SHARED ${DSM_EDITOR_SOURCES})
target_compile_features(DSMEditor PRIVATE cxx_std_23)
target_compile_options(DSMEditor PRIVATE /utf-8)
target_compile_definitions(DSMEditor PRIVATE DSMEDITOR_EXPORTS)
target_include_directories(DSMEditor PUBLIC
    "${CMAKE_SOURCE_DIR}/Engine/Source"
    "${CMAKE_SOURCE_DIR}/Engine")
target_link_libraries(DSMEditor PUBLIC
    DSMEngineRuntime
    DSMImGui
    EngineImGuiHeaders
    EngineImGuizmoHeaders)
set_target_properties(DSMEditor PROPERTIES
    WINDOWS_EXPORT_ALL_SYMBOLS FALSE
    RUNTIME_OUTPUT_DIRECTORY "${DSM_ENGINE_BINARIES_DIR}"
    ARCHIVE_OUTPUT_DIRECTORY "${DSM_ENGINE_BINARIES_DIR}"
    PDB_OUTPUT_DIRECTORY "${DSM_ENGINE_BINARIES_DIR}")

dsm_register_engine_target(
    TARGET DSMEditor
    ID DSMEditor
    TYPE shared
    ROLE editor
    PUBLIC_DEPS DSMEngineRuntime DSMImGui
    EXTERNAL_SYSTEMS ImGui)
