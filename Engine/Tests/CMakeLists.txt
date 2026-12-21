set(DSM_VERIFICATION_ROOT "${CMAKE_SOURCE_DIR}/build/verification")

function(dsm_add_unit_test target_name source_file output_directory)
    add_executable(${target_name} "${source_file}")
    target_compile_features(${target_name} PRIVATE cxx_std_23)
    target_compile_options(${target_name} PRIVATE /utf-8)
    target_include_directories(${target_name} PRIVATE
        "${CMAKE_SOURCE_DIR}/Engine/Source"
        "${CMAKE_SOURCE_DIR}/Engine")
    target_link_libraries(${target_name} PRIVATE DSMEngineRuntime)
    dsm_register_engine_target(
        TARGET ${target_name}
        ID ${target_name}
        TYPE executable
        ROLE test
        PUBLIC_DEPS DSMEngineRuntime)
    dsm_stage_target_closure(${target_name} ${target_name})
    set_target_properties(${target_name} PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${output_directory}"
        PDB_OUTPUT_DIRECTORY "${output_directory}")
endfunction()

dsm_add_unit_test(VirtualFileSystemTests
    Unit/VirtualFileSystem/VirtualFileSystemTests.cpp
    "${DSM_VERIFICATION_ROOT}/virtual-path-2026-09-28")
dsm_add_unit_test(SceneBoundsTests
    Unit/SceneBounds/SceneBoundsTests.cpp
    "${DSM_VERIFICATION_ROOT}/scene-bounds")
dsm_add_unit_test(TemporalAATests
    Unit/TemporalAA/TemporalAATests.cpp
    "${DSM_VERIFICATION_ROOT}/temporal-aa")
dsm_add_unit_test(ShaderCacheTests
    Unit/ShaderCache/ShaderCacheTests.cpp
    "${DSM_VERIFICATION_ROOT}/shader-cache")
dsm_add_unit_test(RenderGraphCompilerTests
    Unit/RenderGraph/RenderGraphCompilerTests.cpp
    "${DSM_VERIFICATION_ROOT}/render-graph")
dsm_add_unit_test(RenderGraphTests
    Unit/RenderGraph/RenderGraphTests.cpp
    "${DSM_VERIFICATION_ROOT}/render-graph")

if(DSM_BUILD_EDITOR)
    add_executable(ImGuiInputTests Unit/ImGui/ImGuiInputTests.cpp)
    target_compile_features(ImGuiInputTests PRIVATE cxx_std_23)
    target_compile_options(ImGuiInputTests PRIVATE /utf-8)
    target_include_directories(ImGuiInputTests PRIVATE
        "${CMAKE_SOURCE_DIR}/Engine/Source"
        "${CMAKE_SOURCE_DIR}/Engine/Source/Public"
        "${CMAKE_SOURCE_DIR}/Engine")
    target_link_libraries(ImGuiInputTests PRIVATE DSMImGui DSMEngineRuntime)
    dsm_register_engine_target(
        TARGET ImGuiInputTests
        ID ImGuiInputTests
        TYPE executable
        ROLE test
        PUBLIC_DEPS DSMImGui DSMEngineRuntime)
    dsm_stage_target_closure(ImGuiInputTests ImGuiInputTests)
    set_target_properties(ImGuiInputTests PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${DSM_VERIFICATION_ROOT}/imgui-input"
        PDB_OUTPUT_DIRECTORY "${DSM_VERIFICATION_ROOT}/imgui-input")
endif()

set(DSM_PLUGIN_FIXTURE_ROOT
    "${DSM_VERIFICATION_ROOT}/plugin-contract/fixtures")

function(dsm_add_plugin_fixture target_name plugin_id mode manifest_name)
    set(output_directory "${DSM_PLUGIN_FIXTURE_ROOT}/${target_name}")
    add_library(${target_name} SHARED
        "${CMAKE_CURRENT_SOURCE_DIR}/Fixtures/PluginFixture/PluginFixture.cpp")
    target_compile_features(${target_name} PRIVATE cxx_std_23)
    target_compile_options(${target_name} PRIVATE /utf-8)
    target_compile_definitions(${target_name} PRIVATE
        DSM_PLUGIN_BUILD
        DSM_CONTRACT_MODE=${mode}
        "DSM_CONTRACT_PLUGIN_ID=\"${plugin_id}\"")
    target_include_directories(${target_name} PRIVATE
        "${CMAKE_SOURCE_DIR}/Engine/Source/Public")
    set_target_properties(${target_name} PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${output_directory}"
        ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/plugin-import-libs/${target_name}"
        PDB_OUTPUT_DIRECTORY "${output_directory}")
    add_custom_command(TARGET ${target_name} POST_BUILD
        COMMAND "${DSM_PWSH_EXECUTABLE}"
            -NoLogo
            -NoProfile
            -NonInteractive
            -File "${CMAKE_SOURCE_DIR}/Engine/Tools/StagePluginArtifact.ps1"
            -Target "${target_name}"
            -ModulePath "$<TARGET_FILE:${target_name}>"
            -SourceManifest
                "${CMAKE_CURRENT_SOURCE_DIR}/Fixtures/PluginFixture/${manifest_name}"
            -OutputDirectories "${output_directory}"
            -BuildId development
        VERBATIM)
endfunction()

dsm_add_plugin_fixture(
    DSMContractRegisterFail
    dsm.contract.register-fail
    1
    RegisterFail.dsmplugin.json)
dsm_add_plugin_fixture(
    DSMContractStartupFail
    dsm.contract.startup-fail
    2
    StartupFail.dsmplugin.json)
dsm_add_plugin_fixture(
    DSMContractLeakToken
    dsm.contract.leak-token
    3
    LeakToken.dsmplugin.json)

add_executable(PluginContractTests Contract/PluginContractTests.cpp)
target_compile_features(PluginContractTests PRIVATE cxx_std_23)
target_compile_options(PluginContractTests PRIVATE /utf-8)
target_include_directories(PluginContractTests PRIVATE
    "${CMAKE_SOURCE_DIR}/Engine/Source/Public")
target_link_libraries(PluginContractTests PRIVATE DSMEngineRuntime)
dsm_register_engine_target(
    TARGET PluginContractTests
    ID PluginContractTests
    TYPE executable
    ROLE test
    PUBLIC_DEPS DSMEngineRuntime)
dsm_stage_target_closure(PluginContractTests PluginContractTests)
set_target_properties(PluginContractTests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${DSM_VERIFICATION_ROOT}/plugin-contract/bin"
    PDB_OUTPUT_DIRECTORY "${DSM_VERIFICATION_ROOT}/plugin-contract/bin")
