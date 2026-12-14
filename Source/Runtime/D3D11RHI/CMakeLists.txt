add_library(D3D11RHI SHARED 
	Private/D3D11Presentation.cpp
	Private/D3D11DynamicRHI.cpp
	Private/D3D11Resources.cpp
	Private/D3D11Shader.cpp
	Private/D3D11Pipeline.cpp
)
target_link_libraries(D3D11RHI PRIVATE RHI Core d3d11 dxgi d3dcompiler)
target_compile_definitions(D3D11RHI PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)