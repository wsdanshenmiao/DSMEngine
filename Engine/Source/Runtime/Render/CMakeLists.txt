file(GLOB_RECURSE DSM_RENDER_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")

set(DSM_RENDER_STREAMLINE_LIBRARIES)
if(DSM_ENABLE_STREAMLINE)
    list(APPEND DSM_RENDER_STREAMLINE_LIBRARIES
        "${CMAKE_SOURCE_DIR}/Engine/Source/ThirdParty/Streamline/lib/x64/sl.interposer.lib")
endif()

dsm_add_engine_module(
    ID DSMRender
    ROLE runtime
    SOURCES ${DSM_RENDER_SOURCES}
    PUBLIC_DEPS DSMGraphics DSMRenderCore DSMAssets DSMFramework
    PRIVATE_DEPS DSMPlatform
    PRIVATE_INCLUDES
        "${CMAKE_SOURCE_DIR}/Engine/Source/ThirdParty/Streamline/include"
    PRIVATE_LIBRARIES ${DSM_RENDER_STREAMLINE_LIBRARIES}
    EXTERNAL_SYSTEMS Streamline
    FEATURES streamline)
