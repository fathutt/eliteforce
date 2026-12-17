# df3convert -- permanent source -> runtime asset compiler (FMT-03/04/06, AST-36).
# Links ONLY standalone src/asset/, meshoptimizer (MIT), bc7enc_rdo (MIT), and mikktspace.
# Zero retail BSP code and zero engine runtime dependencies.

set(DF3_BC7ENC_SOURCES
	"${CMAKE_SOURCE_DIR}/third_party/bc7enc_rdo/bc7enc.cpp"
	"${CMAKE_SOURCE_DIR}/third_party/bc7enc_rdo/bc7decomp.cpp"
	"${CMAKE_SOURCE_DIR}/third_party/bc7enc_rdo/rgbcx.cpp"
	)

add_library(df3_bc7enc STATIC ${DF3_BC7ENC_SOURCES})
set_target_properties(df3_bc7enc PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(df3_bc7enc PUBLIC "${CMAKE_SOURCE_DIR}/third_party/bc7enc_rdo")
target_compile_definitions(df3_bc7enc PUBLIC RGBCX_USE_SMALLER_TABLES=1)
if(MSVC)
	target_compile_options(df3_bc7enc PRIVATE /W0)
else()
	target_compile_options(df3_bc7enc PRIVATE -w)
endif()

set(DF3_MESHOPT_SOURCES
	"${CMAKE_SOURCE_DIR}/third_party/meshoptimizer/allocator.cpp"
	"${CMAKE_SOURCE_DIR}/third_party/meshoptimizer/clusterizer.cpp"
	"${CMAKE_SOURCE_DIR}/third_party/meshoptimizer/indexanalyzer.cpp"
	"${CMAKE_SOURCE_DIR}/third_party/meshoptimizer/indexcodec.cpp"
	"${CMAKE_SOURCE_DIR}/third_party/meshoptimizer/indexgenerator.cpp"
	"${CMAKE_SOURCE_DIR}/third_party/meshoptimizer/overdrawoptimizer.cpp"
	"${CMAKE_SOURCE_DIR}/third_party/meshoptimizer/partition.cpp"
	"${CMAKE_SOURCE_DIR}/third_party/meshoptimizer/quantization.cpp"
	"${CMAKE_SOURCE_DIR}/third_party/meshoptimizer/rasterizer.cpp"
	"${CMAKE_SOURCE_DIR}/third_party/meshoptimizer/simplifier.cpp"
	"${CMAKE_SOURCE_DIR}/third_party/meshoptimizer/spatialorder.cpp"
	"${CMAKE_SOURCE_DIR}/third_party/meshoptimizer/stripifier.cpp"
	"${CMAKE_SOURCE_DIR}/third_party/meshoptimizer/vcacheoptimizer.cpp"
	"${CMAKE_SOURCE_DIR}/third_party/meshoptimizer/vertexcodec.cpp"
	"${CMAKE_SOURCE_DIR}/third_party/meshoptimizer/vertexfilter.cpp"
	"${CMAKE_SOURCE_DIR}/third_party/meshoptimizer/vfetchoptimizer.cpp"
	)

add_library(df3_meshoptimizer STATIC ${DF3_MESHOPT_SOURCES})
set_target_properties(df3_meshoptimizer PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(df3_meshoptimizer PUBLIC "${CMAKE_SOURCE_DIR}/third_party/meshoptimizer")
if(MSVC)
	target_compile_options(df3_meshoptimizer PRIVATE /W0)
else()
	target_compile_options(df3_meshoptimizer PRIVATE -w)
endif()

add_library(df3_convert_lib STATIC
	"${CMAKE_CURRENT_SOURCE_DIR}/glb_io.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/gltf_doc.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/level_compile.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/level_src.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/mesh_opt.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/model_compile.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/nav_build.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/floorplan_build.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/texture_compile.cpp"
	"${CMAKE_SOURCE_DIR}/src/asset/dfw.cpp"
	"${CMAKE_SOURCE_DIR}/src/asset/dfl.cpp"
	"${CMAKE_SOURCE_DIR}/src/asset/dfo.cpp"
	"${CMAKE_SOURCE_DIR}/src/asset/dfo_df3.cpp"
	"${CMAKE_SOURCE_DIR}/src/asset/dfnav.cpp"
	"${CMAKE_SOURCE_DIR}/src/asset/dfmap.cpp"
	"${CMAKE_SOURCE_DIR}/src/asset/ktx2.cpp"
	"${CMAKE_SOURCE_DIR}/src/asset/normal_weld.cpp"
	"${CMAKE_SOURCE_DIR}/src/render/vulkan/utils/mikktspace/mikktspace.c"
	)
set_target_properties(df3_convert_lib PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(df3_convert_lib PUBLIC "${CMAKE_SOURCE_DIR}")
target_link_libraries(df3_convert_lib PUBLIC df3_meshoptimizer df3_bc7enc detour recast)
if(DF3_HAVE_ZSTD)
	target_compile_definitions(df3_convert_lib PRIVATE DF3_HAVE_ZSTD=1)
	target_include_directories(df3_convert_lib PRIVATE "${DF3_ZSTD_INCLUDE_DIR}")
	target_link_libraries(df3_convert_lib PUBLIC "${DF3_ZSTD_LIBRARY}")
endif()
if(NOT MSVC)
	find_package(Threads REQUIRED)
	target_link_libraries(df3_convert_lib PUBLIC Threads::Threads)
endif()

add_executable(df3convert
	"${CMAKE_CURRENT_SOURCE_DIR}/main.cpp"
	)
set_target_properties(df3convert PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_link_libraries(df3convert PRIVATE df3_convert_lib)
