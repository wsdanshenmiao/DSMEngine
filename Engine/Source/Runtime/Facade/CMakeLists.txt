set(DSM_FACADE_LIBRARIES EngineAssimp EngineDXC)
if(DSM_ENABLE_STREAMLINE)
    list(APPEND DSM_FACADE_LIBRARIES
        "${CMAKE_SOURCE_DIR}/Engine/Source/ThirdParty/Streamline/lib/x64/sl.interposer.lib")
endif()

dsm_add_runtime_facade(
    DSMEngineRuntime
    "${CMAKE_CURRENT_SOURCE_DIR}/EngineModule.cpp"
    PRIVATE_LIBRARIES ${DSM_FACADE_LIBRARIES}
    EXTERNAL_SYSTEMS DXC Streamline
    FEATURES streamline)
