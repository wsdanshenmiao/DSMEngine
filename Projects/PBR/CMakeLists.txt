file(GLOB_RECURSE DSM_PBR_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/Source/PBR/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Source/PBR/*.h")
set(DSM_PBR_OUTPUT_SUFFIX "")
if(NOT DSM_ENABLE_STREAMLINE)
    set(DSM_PBR_OUTPUT_SUFFIX "-Capture")
endif()
add_executable(PBR ${DSM_PBR_SOURCES})
target_link_libraries(PBR PRIVATE DSMEditor)
dsm_stage_runtime(PBR TRUE)
target_compile_options(PBR PRIVATE /utf-8)
set_target_properties(PBR PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/Binaries/$<CONFIG>${DSM_PBR_OUTPUT_SUFFIX}")
