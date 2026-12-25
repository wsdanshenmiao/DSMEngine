add_library(DSMImGui SHARED
    "${CMAKE_CURRENT_SOURCE_DIR}/Private/DSMImGui.cpp"
    "${CMAKE_SOURCE_DIR}/Engine/Source/ThirdParty/imgui/imgui.cpp"
    "${CMAKE_SOURCE_DIR}/Engine/Source/ThirdParty/imgui/imgui_draw.cpp"
    "${CMAKE_SOURCE_DIR}/Engine/Source/ThirdParty/imgui/imgui_tables.cpp"
    "${CMAKE_SOURCE_DIR}/Engine/Source/ThirdParty/imgui/imgui_widgets.cpp"
    "${CMAKE_SOURCE_DIR}/Engine/Source/ThirdParty/imgui/backends/imgui_impl_dx12.cpp"
    "${CMAKE_SOURCE_DIR}/Engine/Source/ThirdParty/imgui/backends/imgui_impl_win32.cpp"
    "${CMAKE_SOURCE_DIR}/Engine/Source/ThirdParty/ImGuizmo/ImGuizmo.cpp"
    "${CMAKE_SOURCE_DIR}/Engine/Source/ThirdParty/ImGuizmo/ImCurveEdit.cpp"
    "${CMAKE_SOURCE_DIR}/Engine/Source/ThirdParty/ImGuizmo/ImGradient.cpp"
    "${CMAKE_SOURCE_DIR}/Engine/Source/ThirdParty/ImGuizmo/ImSequencer.cpp"
    "${CMAKE_SOURCE_DIR}/Engine/Source/ThirdParty/ImGuizmo/GraphEditor.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/DSMImGui.def")
target_compile_features(DSMImGui PRIVATE cxx_std_23)
target_compile_options(DSMImGui PRIVATE
    /utf-8
    "/FI${CMAKE_SOURCE_DIR}/Engine/Source/ThirdParty/DsmImguiConfig.h")
target_compile_definitions(DSMImGui PRIVATE
    DSM_IMGUI_BUILD)
target_include_directories(DSMImGui PUBLIC
    "${CMAKE_SOURCE_DIR}/Engine/Source/Contracts"
    "${CMAKE_CURRENT_SOURCE_DIR}/Public"
    "${CMAKE_SOURCE_DIR}/Engine/Source/Runtime/Render/Public"
    "${CMAKE_SOURCE_DIR}/Engine/Source/ThirdParty/imgui")
target_link_libraries(DSMImGui
    PUBLIC
        DSMEngineRuntime
        EngineImGuiHeaders
    PRIVATE
        d3d12
        dxgi)
set_target_properties(DSMImGui PROPERTIES
    WINDOWS_EXPORT_ALL_SYMBOLS FALSE
    RUNTIME_OUTPUT_DIRECTORY "${DSM_ENGINE_BINARIES_DIR}"
    ARCHIVE_OUTPUT_DIRECTORY "${DSM_ENGINE_BINARIES_DIR}"
    PDB_OUTPUT_DIRECTORY "${DSM_ENGINE_BINARIES_DIR}")

dsm_register_engine_target(
    TARGET DSMImGui
    ID DSMImGui
    TYPE shared
    ROLE editor
    PUBLIC_DEPS DSMEngineRuntime
    EXTERNAL_SYSTEMS ImGui D3D12)
