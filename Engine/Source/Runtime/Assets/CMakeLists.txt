file(GLOB_RECURSE DSM_ASSETS_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")

dsm_add_engine_module(
    ID DSMAssets
    ROLE runtime
    SOURCES ${DSM_ASSETS_SOURCES}
    PUBLIC_DEPS DSMCore DSMGraphics DSMRenderCore DSMFramework
    PRIVATE_LIBRARIES EngineAssimp
    EXTERNAL_SYSTEMS Assimp DDSTextureLoader stb_image)
