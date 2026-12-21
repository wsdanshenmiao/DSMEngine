file(GLOB_RECURSE DSM_ASSETS_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")
list(APPEND DSM_ASSETS_SOURCES
    "${CMAKE_SOURCE_DIR}/Engine/Source/ThirdParty/DDSTextureLoader/DDSTextureLoader12.cpp")

dsm_add_engine_module(
    ID DSMAssets
    ROLE runtime
    SOURCES ${DSM_ASSETS_SOURCES}
    PUBLIC_DEPS DSMCore DSMGraphics DSMRenderCore
    PRIVATE_LIBRARIES EngineAssimp
    EXTERNAL_SYSTEMS Assimp DDSTextureLoader stb_image)
