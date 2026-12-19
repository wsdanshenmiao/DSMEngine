file(GLOB_RECURSE DSM_GAUSSIAN_SPLATTING_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/Source/GaussianSplatting/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Source/GaussianSplatting/*.h")
add_executable(GaussianSplatting ${DSM_GAUSSIAN_SPLATTING_SOURCES})
target_link_libraries(GaussianSplatting PRIVATE DSMEditor)
target_include_directories(GaussianSplatting PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/Source/GaussianSplatting")
dsm_stage_runtime(GaussianSplatting TRUE)
target_compile_options(GaussianSplatting PRIVATE /utf-8)
set_target_properties(GaussianSplatting PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/Binaries/$<CONFIG>")
