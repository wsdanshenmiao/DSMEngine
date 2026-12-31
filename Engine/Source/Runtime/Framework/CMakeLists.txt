file(GLOB_RECURSE DSM_FRAMEWORK_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/Private/*.cpp")

dsm_add_engine_module(
    ID DSMFramework
    ROLE runtime
    SOURCES ${DSM_FRAMEWORK_SOURCES}
    PUBLIC_DEPS DSMMath DSMCore
    PRIVATE_LIBRARIES EngineBoostPfr
    DEFINES DSM_MODULE_ID=\"DSMEngineRuntime\"
    PUBLIC_INCLUDES
        "${CMAKE_SOURCE_DIR}/Engine/Source/ThirdParty/boost/pfr/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/Public/Common"
        "${CMAKE_CURRENT_SOURCE_DIR}/Public/Ecs"
        "${CMAKE_CURRENT_SOURCE_DIR}/Public/Gameplay")
