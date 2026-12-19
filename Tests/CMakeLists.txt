add_executable(VirtualFileSystemTests VirtualFileSystem/VirtualFileSystemTests.cpp)
target_compile_features(VirtualFileSystemTests PRIVATE cxx_std_23)
target_compile_options(VirtualFileSystemTests PRIVATE /utf-8)
target_include_directories(VirtualFileSystemTests PRIVATE
    "${CMAKE_SOURCE_DIR}/Engine/Source"
    "${CMAKE_SOURCE_DIR}/Engine")
target_link_libraries(VirtualFileSystemTests PRIVATE DSMEngine)
dsm_stage_runtime(VirtualFileSystemTests FALSE)
set_target_properties(VirtualFileSystemTests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/verification/$<CONFIG>")

add_executable(SceneBoundsTests SceneBounds/SceneBoundsTests.cpp)
target_compile_features(SceneBoundsTests PRIVATE cxx_std_23)
target_compile_options(SceneBoundsTests PRIVATE /utf-8)
target_include_directories(SceneBoundsTests PRIVATE
    "${CMAKE_SOURCE_DIR}/Engine/Source"
    "${CMAKE_SOURCE_DIR}/Engine")
target_link_libraries(SceneBoundsTests PRIVATE DSMEngine)
dsm_stage_runtime(SceneBoundsTests FALSE)
set_target_properties(SceneBoundsTests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/build/verification/scene-bounds/$<CONFIG>")

add_executable(TemporalAATests TemporalAA/TemporalAATests.cpp)
dsm_stage_dxc(TemporalAATests)
target_compile_features(TemporalAATests PRIVATE cxx_std_23)
target_compile_options(TemporalAATests PRIVATE /utf-8)
target_include_directories(TemporalAATests PRIVATE
    "${CMAKE_SOURCE_DIR}/Engine/Source"
    "${CMAKE_SOURCE_DIR}/Engine")
target_link_libraries(TemporalAATests PRIVATE DSMEngine)
dsm_stage_runtime(TemporalAATests FALSE)
set_target_properties(TemporalAATests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/build/verification/temporal-aa/$<CONFIG>")

add_executable(ShaderCacheTests ShaderCache/ShaderCacheTests.cpp)
dsm_stage_dxc(ShaderCacheTests)
target_compile_features(ShaderCacheTests PRIVATE cxx_std_23)
target_compile_options(ShaderCacheTests PRIVATE /utf-8)
target_include_directories(ShaderCacheTests PRIVATE
    "${CMAKE_SOURCE_DIR}/Engine/Source"
    "${CMAKE_SOURCE_DIR}/Engine")
target_link_libraries(ShaderCacheTests PRIVATE DSMEngine)
dsm_stage_runtime(ShaderCacheTests FALSE)
set_target_properties(ShaderCacheTests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/build/verification/shader-cache/$<CONFIG>")

add_executable(RenderGraphCompilerTests RenderGraph/RenderGraphCompilerTests.cpp)
target_compile_features(RenderGraphCompilerTests PRIVATE cxx_std_23)
target_compile_options(RenderGraphCompilerTests PRIVATE /utf-8)
target_include_directories(RenderGraphCompilerTests PRIVATE
    "${CMAKE_SOURCE_DIR}/Engine/Source"
    "${CMAKE_SOURCE_DIR}/Engine")
target_link_libraries(RenderGraphCompilerTests PRIVATE DSMEngine)
dsm_stage_runtime(RenderGraphCompilerTests FALSE)
set_target_properties(RenderGraphCompilerTests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/build/verification/render-graph/$<CONFIG>")

add_executable(RenderGraphTests RenderGraph/RenderGraphTests.cpp)
target_compile_features(RenderGraphTests PRIVATE cxx_std_23)
target_compile_options(RenderGraphTests PRIVATE /utf-8)
target_include_directories(RenderGraphTests PRIVATE
    "${CMAKE_SOURCE_DIR}/Engine/Source"
    "${CMAKE_SOURCE_DIR}/Engine")
target_link_libraries(RenderGraphTests PRIVATE DSMEngine)
dsm_stage_runtime(RenderGraphTests FALSE)
set_target_properties(RenderGraphTests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/build/verification/render-graph/$<CONFIG>")
