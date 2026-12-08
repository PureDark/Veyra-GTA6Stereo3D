cmake_minimum_required(VERSION 3.24)
project(VeyraReShadeRuntime LANGUAGES C CXX RC)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreaded)
set(R "" CACHE PATH "Prepared pinned ReShade source (run prepare.py)")
set(D "" CACHE PATH "Pinned ReShade checkout deps directory with initialized submodules")
if(NOT EXISTS "${R}/source/runtime.cpp" OR NOT EXISTS "${D}/CMakeLists.txt")
  message(FATAL_ERROR "Set R to prepared source and D to its matching dependency checkout")
endif()
add_subdirectory("${D}" deps EXCLUDE_FROM_ALL)
file(GLOB FX "${R}/source/effect_*.cpp")
add_library(ReShadeFX STATIC ${FX})
target_include_directories(ReShadeFX PRIVATE "${R}/include" "${R}/source" "${D}/spirv/include")
target_link_libraries(ReShadeFX PRIVATE SPIRV)
target_compile_definitions(ReShadeFX PRIVATE _UNICODE UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
add_library(veyra_reshade_runtime SHARED
  offscreen.cpp
  "${R}/source/runtime.cpp" "${R}/source/runtime_api.cpp"
  "${R}/source/runtime_update_check.cpp"
  "${R}/source/platform_utils_windows.cpp" "${R}/source/ini_file.cpp" "${R}/source/input.cpp"
  "${R}/source/input_windows.cpp" "${R}/source/input_windows_xinput.cpp"
  "${R}/source/dll_log.cpp" "${R}/source/dll_resources.cpp"
  "${R}/source/d3d12/d3d12_impl_device.cpp"
  "${R}/source/d3d12/d3d12_impl_command_list.cpp"
  "${R}/source/d3d12/d3d12_impl_command_list_immediate.cpp"
  "${R}/source/d3d12/d3d12_impl_command_queue.cpp"
  "${R}/source/d3d12/d3d12_impl_type_convert.cpp"
  "${R}/source/d3d12/d3d12_pix.cpp"
  "${CMAKE_CURRENT_BINARY_DIR}/resources.rc")
target_include_directories(veyra_reshade_runtime PRIVATE "${R}/include" "${R}/source" "${R}/res")
target_compile_definitions(veyra_reshade_runtime PRIVATE _AMD64_ RESHADE_GUI=0 RESHADE_ADDON=0 RESHADE_LOCALIZATION=0
  RESHADE_TEST_APPLICATION _UNICODE UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _SILENCE_ALL_CXX17_DEPRECATION_WARNINGS)
target_link_libraries(veyra_reshade_runtime PRIVATE ReShadeFX D3D12On7 fpng jxl stb utfcpp d3d12 dxgi dxguid d3dcompiler user32 shell32 shlwapi ole32 version winmm xinput9_1_0)
foreach(t ReShadeFX veyra_reshade_runtime)
  target_compile_options(${t} PRIVATE /utf-8 /Zc:char8_t- /bigobj)
endforeach()

find_program(FXC_EXECUTABLE fxc REQUIRED)
set(resource_outputs)
foreach(pair "copy_ps;ps_5_0" "fullscreen_vs;vs_5_0" "mipmap_cs_5_0;cs_5_0")
  list(GET pair 0 shader)
  list(GET pair 1 profile)
  add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/${shader}.cso"
    COMMAND "${FXC_EXECUTABLE}" /nologo /O3 /T ${profile} /E main /Fo "${CMAKE_CURRENT_BINARY_DIR}/${shader}.cso" "${R}/res/shaders/${shader}.hlsl"
    DEPENDS "${R}/res/shaders/${shader}.hlsl" VERBATIM)
  list(APPEND resource_outputs "${CMAKE_CURRENT_BINARY_DIR}/${shader}.cso")
endforeach()
configure_file(resources.rc "${CMAKE_CURRENT_BINARY_DIR}/resources.rc" COPYONLY)
set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/resources.rc" PROPERTIES OBJECT_DEPENDS "${resource_outputs}")
target_include_directories(veyra_reshade_runtime PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
add_custom_target(embedded_shaders DEPENDS ${resource_outputs})
add_dependencies(veyra_reshade_runtime embedded_shaders)
