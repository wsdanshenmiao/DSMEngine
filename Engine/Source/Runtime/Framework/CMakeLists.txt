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

option(DSM_BUILD_TESTS "构建 DSMEngine 单元测试" ON)
if(DSM_BUILD_TESTS)
    enable_testing()
    add_executable(DSMFrameworkTests
        "${CMAKE_CURRENT_SOURCE_DIR}/Tests/ValueCodecTests.cpp")
    target_compile_features(DSMFrameworkTests PRIVATE cxx_std_23)
    target_compile_options(DSMFrameworkTests PRIVATE /utf-8)
    target_include_directories(DSMFrameworkTests PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/Public"
        "${CMAKE_CURRENT_SOURCE_DIR}/Public/Common"
        "${CMAKE_CURRENT_SOURCE_DIR}/Public/Ecs")
    target_link_libraries(DSMFrameworkTests PRIVATE
        DSMMath
        DSMCore
        EngineBoostPfr
        EngineEnTT)
    add_test(NAME DSMFrameworkTests COMMAND DSMFrameworkTests)
endif()
