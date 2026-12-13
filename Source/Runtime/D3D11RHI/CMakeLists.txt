add_library(D3D11RHI SHARED Private/D3D11Presentation.cpp)
target_link_libraries(D3D11RHI PRIVATE RHI Core d3d11 dxgi d3dcompiler)
target_compile_definitions(D3D11RHI PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)