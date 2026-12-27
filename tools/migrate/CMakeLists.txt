# df3migrate -- the one-time migration of both games' retail data into the
# asset sources under data/ (AMG-01, docs/DF3/Asset-Migration-Plan.md). A tool,
# not part of the game: it reads pk3s with zlib and links nothing of the engine,
# and it is deleted, with every retail reader in it, once the migration has run.

add_executable(df3migrate
	"${CMAKE_CURRENT_SOURCE_DIR}/bsp_level.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/ef1_entity_map.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/ef1_icarus.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/ef1_model.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/ef_stitch.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/ef2_model.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/efx_convert.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/game_def.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/gltf.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/ibi.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/image.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/main.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/material.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/model.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/migrate.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/patch_tess.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/text_def.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/tiki_fx_convert.cpp"
	"${CMAKE_SOURCE_DIR}/src/asset/dfls.cpp"
	"${CMAKE_SOURCE_DIR}/src/asset/dfm.cpp"
	"${CMAKE_SOURCE_DIR}/src/core/dfm_load.cpp"
	"${CMAKE_SOURCE_DIR}/src/core/dfscript_code.cpp"
	"${CMAKE_SOURCE_DIR}/src/core/text_def.cpp"
	"${CMAKE_SOURCE_DIR}/src/core/script_vm.cpp"
	)
set_target_properties(df3migrate PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(df3migrate PRIVATE
	"${CMAKE_SOURCE_DIR}"
	"${CMAKE_SOURCE_DIR}/src"
	${ZLIB_INCLUDE_DIR}
	${JPEG_INCLUDE_DIR})
target_link_libraries(df3migrate PRIVATE ${ZLIB_LIBRARIES} ${JPEG_LIBRARIES} df3_convert_lib dffx)
