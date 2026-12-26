file(GLOB_RECURSE DSM_RUNTIME_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")

dsm_add_engine_module(
    ID DSMRuntime
    ROLE runtime
    SOURCES ${DSM_RUNTIME_SOURCES}
    PUBLIC_DEPS DSMPlatform DSMRender
    PRIVATE_DEPS DSMProject
    PRIVATE_INCLUDES
        "${CMAKE_SOURCE_DIR}/Engine/Source/ThirdParty/glfw/deps"
    FEATURES streamline)

set(DSM_FACADE_LIBRARIES EngineAssimp EngineDXC)
if(DSM_ENABLE_STREAMLINE)
    list(APPEND DSM_FACADE_LIBRARIES
        "${CMAKE_SOURCE_DIR}/Engine/Source/ThirdParty/Streamline/lib/x64/sl.interposer.lib")
endif()

dsm_add_runtime_facade(
    DSMEngineRuntime
    PRIVATE_LIBRARIES ${DSM_FACADE_LIBRARIES}
    EXTERNAL_SYSTEMS DXC Streamline
    FEATURES streamline)
