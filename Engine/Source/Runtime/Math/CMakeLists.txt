file(GLOB_RECURSE DSM_MATH_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")

dsm_add_engine_module(
    ID DSMMath
    ROLE foundation
    SOURCES ${DSM_MATH_SOURCES})
