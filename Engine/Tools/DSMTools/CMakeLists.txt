add_library(DSMToolCore STATIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Commands.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Common.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/ModuleGraph.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/SelfTest.cpp")
target_compile_features(DSMToolCore PUBLIC cxx_std_23)
target_compile_options(DSMToolCore PRIVATE /utf-8)
target_include_directories(DSMToolCore
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${CMAKE_SOURCE_DIR}/Engine/Source/ThirdParty/json/include")
set_target_properties(DSMToolCore PROPERTIES
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tools/$<CONFIG>/lib"
    PDB_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tools/$<CONFIG>/lib")

add_executable(DSMTool
    "${CMAKE_CURRENT_SOURCE_DIR}/src/main.cpp")
target_compile_features(DSMTool PRIVATE cxx_std_23)
target_compile_options(DSMTool PRIVATE /utf-8)
target_link_libraries(DSMTool PRIVATE DSMToolCore)
set_target_properties(DSMTool PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tools/$<CONFIG>"
    PDB_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tools/$<CONFIG>")
