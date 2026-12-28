# df3bake -- standalone multithreaded HDR light baker (FMT-03 .dfw -> .dfl v1.0).
# Engine-neutral core (bake_core / bake_bvh / bake_solver) + thin DF3 adapter.
# Zero engine runtime, Vulkan, SDL, or retail BSP dependencies (AST-16 / LIC-01).

find_package(Threads REQUIRED)

add_library(df3_bake_lib STATIC
	"${CMAKE_CURRENT_SOURCE_DIR}/bake_core.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/bake_bvh.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/bake_solver.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/bake_ibl.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/df3_adapter.cpp"
	"${CMAKE_SOURCE_DIR}/src/asset/dfw.cpp"
	"${CMAKE_SOURCE_DIR}/src/asset/dfl.cpp"
	"${CMAKE_SOURCE_DIR}/src/asset/dfm.cpp"
	"${CMAKE_SOURCE_DIR}/src/core/dfscript.cpp"
	"${CMAKE_SOURCE_DIR}/src/core/dfm_load.cpp"
	"${CMAKE_SOURCE_DIR}/src/asset/dfo.cpp"
	"${CMAKE_SOURCE_DIR}/src/asset/ktx2.cpp"
	"${CMAKE_SOURCE_DIR}/third_party/bc7enc_rdo/bc7decomp.cpp"
	)
set_target_properties(df3_bake_lib PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(df3_bake_lib PUBLIC "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src")
target_include_directories(df3_bake_lib PRIVATE "${CMAKE_SOURCE_DIR}/third_party/bc7enc_rdo")
target_link_libraries(df3_bake_lib PUBLIC Threads::Threads)
if(DF3_HAVE_ZSTD)
	target_include_directories(df3_bake_lib PRIVATE ${DF3_ZSTD_INCLUDE_DIR})
	target_link_libraries(df3_bake_lib PUBLIC ${DF3_ZSTD_LIBRARY})
	target_compile_definitions(df3_bake_lib PRIVATE DF3_HAVE_ZSTD=1)
endif()

add_executable(df3bake
	"${CMAKE_CURRENT_SOURCE_DIR}/main.cpp"
	)
set_target_properties(df3bake PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_link_libraries(df3bake PRIVATE df3_bake_lib)
