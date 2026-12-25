file(GLOB_RECURSE DSM_GRAPHICS_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")
list(APPEND DSM_GRAPHICS_SOURCES
    "${CMAKE_SOURCE_DIR}/Engine/Source/ThirdParty/DDSTextureLoader/DDSTextureLoader12.cpp")

dsm_add_engine_module(
    ID DSMGraphics
    ROLE runtime
    SOURCES ${DSM_GRAPHICS_SOURCES}
    PUBLIC_DEPS DSMCore DSMMath
    PRIVATE_DEPS DSMPlatform
    PRIVATE_LIBRARIES d3d12 dxgi d3dcompiler dxguid
    EXTERNAL_SYSTEMS D3D12 DXGI)
