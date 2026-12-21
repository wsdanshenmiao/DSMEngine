file(GLOB_RECURSE DSM_RUNTIME_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")

dsm_add_engine_module(
    ID DSMRuntime
    ROLE runtime
    SOURCES ${DSM_RUNTIME_SOURCES}
    PUBLIC_DEPS DSMPlatform DSMRender
    PRIVATE_DEPS DSMProject
    FEATURES streamline)
