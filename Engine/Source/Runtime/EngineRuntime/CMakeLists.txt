file(GLOB_RECURSE DSM_RUNTIME_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")

dsm_add_engine_module(
    ID DSMRuntime
    ROLE runtime
    SOURCES ${DSM_RUNTIME_SOURCES}
    PUBLIC_DEPS DSMPlatform DSMRender DSMFramework
    PRIVATE_DEPS DSMProject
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

if(DSM_BUILD_TESTS)
    enable_testing()
    add_executable(DSMEngineRuntimeSchemaTests
        "${CMAKE_CURRENT_SOURCE_DIR}/Tests/ComponentSchemaCatalogTests.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/Private/ComponentSchemaCatalog.cpp")
    target_compile_features(DSMEngineRuntimeSchemaTests PRIVATE cxx_std_23)
    target_compile_options(DSMEngineRuntimeSchemaTests PRIVATE /utf-8)
    target_include_directories(DSMEngineRuntimeSchemaTests PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/Private"
        "${CMAKE_SOURCE_DIR}/Engine/Source/Runtime/Framework/Public"
        "${CMAKE_SOURCE_DIR}/Engine/Source/Runtime/Framework/Public/Common"
        "${CMAKE_SOURCE_DIR}/Engine/Source/Runtime/Framework/Public/Ecs"
        "${CMAKE_SOURCE_DIR}/Engine/Source/ThirdParty/boost/pfr/include"
        "${CMAKE_SOURCE_DIR}/Engine/Source/ThirdParty/entt/single_include")
    target_link_libraries(DSMEngineRuntimeSchemaTests PRIVATE
        DSMMath
        DSMCore)
    add_test(NAME DSMEngineRuntimeSchemaTests
        COMMAND DSMEngineRuntimeSchemaTests)
endif()
