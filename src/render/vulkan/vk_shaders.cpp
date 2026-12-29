/*
===========================================================================
Copyright (C) 1999 - 2005, Id Software, Inc.
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors

This file is part of the OpenJK source code.

OpenJK is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, see <http://www.gnu.org/licenses/>.
===========================================================================
*/

#include "tr_local.h"
#include "vk_shader_pak.h"
#include "vk_spv_validate.h"
#include "client/cl_hotreload.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

// SPIR-V comes from assets/shaders.pak, built by tools/shadergen/shadergen.py.
// The slot table shader_slots.inl maps each vk.shaders slot to a variant name;
// the bytes live in the pak.

static void *s_pakData;
static ShaderPak s_pak;

static void vk_open_shader_pak( void )
{
	if ( s_pak.isOpen() ) {
		return;
	}

	const long size = FS_ReadFile( "shaders.pak", &s_pakData );
	if ( s_pakData == nullptr || size <= 0 ) {
		Com_Error( ERR_FATAL, "Vulkan: shaders.pak is missing. It is produced by the build; "
			"see tools/shadergen/shadergen.py" );
		return;
	}

	char err[192];
	if ( !s_pak.open( s_pakData, (size_t)size, err, sizeof( err ) ) ) {
		FS_FreeFile( s_pakData );
		s_pakData = nullptr;
		Com_Error( ERR_FATAL, "Vulkan: %s", err[0] ? err : "shaders.pak is corrupt" );
	}
}

static void vk_close_shader_pak( void )
{
	s_pak.close();
	if ( s_pakData != nullptr ) {
		FS_FreeFile( s_pakData );
		s_pakData = nullptr;
	}
}

static bool vk_try_create_module( const ShaderPak &pak, const char *name, bool fatalOnError, VkShaderModule *outModule )
{
	size_t size = 0;
	const uint32_t *code = pak.find( name, &size );

	if ( code == nullptr ) {
		if ( fatalOnError ) {
			Com_Error( ERR_FATAL, "Vulkan: shader variant '%s' is not in shaders.pak", name );
		} else {
			CL_RefPrintf( PRINT_WARNING, "HotReload: shader variant '%s' is missing from shaders.pak\n", name );
		}
		*outModule = VK_NULL_HANDLE;
		return false;
	}

	char valErr[160];
	if ( !df3::ValidateSpirvBinary( code, size, valErr, sizeof( valErr ) ) ) {
		if ( fatalOnError ) {
			Com_Error( ERR_FATAL, "Vulkan: invalid SPIR-V for '%s': %s", name, valErr );
		} else {
			CL_RefPrintf( PRINT_WARNING, "HotReload: invalid SPIR-V for '%s' (%s)\n", name, valErr );
		}
		*outModule = VK_NULL_HANDLE;
		return false;
	}

	VkShaderModuleCreateInfo desc;
	desc.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
	desc.pNext = nullptr;
	desc.flags = 0;
	desc.codeSize = size;
	desc.pCode = code;

	VkShaderModule module = VK_NULL_HANDLE;
	const VkResult res = vkCreateShaderModule( vk.device, &desc, nullptr, &module );
	if ( res != VK_SUCCESS ) {
		if ( fatalOnError ) {
			vk_check_result( res, "vkCreateShaderModule", __FILE__, __LINE__ );
		} else {
			CL_RefPrintf( PRINT_WARNING, "HotReload: vkCreateShaderModule failed for '%s' (%s)\n",
				name, vk_result_string( res ) );
		}
		*outModule = VK_NULL_HANDLE;
		return false;
	}

	VK_SET_OBJECT_NAME( module, name, VK_DEBUG_REPORT_OBJECT_TYPE_SHADER_MODULE_EXT );
	*outModule = module;
	return true;
}

// SHD-18: Single source of truth for all shader slots (shader_slots.inl + named slots).
// Keeps the LOAD_NAMED invocations verbatim for shadergen.py verify --strict.
template <typename VisitFn>
static void vk_visit_shader_slots( VisitFn &&visit )
{
#define DF3_SHADER_SLOT( slot, name ) visit( &(slot), (name), nullptr );
#include "shader_slots.inl"
#undef DF3_SHADER_SLOT

#define LOAD_NAMED( slot, variantName, debugLabel ) visit( &(slot), #variantName, (debugLabel) )

#ifdef USE_VBO_SS
	LOAD_NAMED( vk.shaders.surface_sprite_fs[0], frag_surface_sprites, "surface sprite fragment module" );
	LOAD_NAMED( vk.shaders.surface_sprite_fs[1], frag_surface_sprites_fog, "surface sprite fog fragment module" );
	LOAD_NAMED( vk.shaders.surface_sprite_vs[0], vert_surface_sprites, "surface sprite vertex module" );
	LOAD_NAMED( vk.shaders.surface_sprite_vs[1], vert_surface_sprites_fog, "surface sprite fog vertex module" );
#endif

	LOAD_NAMED( vk.shaders.frag.gen0_df, frag_tx0_df, "single-texture df fragment module" );
	LOAD_NAMED( vk.shaders.vert.gen0_ident, vert_tx0_ident, "single-texture ident.color vertex module" );
	LOAD_NAMED( vk.shaders.frag.gen0_ident, frag_tx0_ident, "single-texture ident.color fragment module" );

	LOAD_NAMED( vk.shaders.color_fs, color_frag_spv, "single-color fragment module" );
	LOAD_NAMED( vk.shaders.color_vs, color_vert_spv, "single-color vertex module" );

	LOAD_NAMED( vk.shaders.msdf_fs, msdf_frag_spv, "distance field text fragment module" );

	LOAD_NAMED( vk.shaders.skycube_vs, skycube_vert_spv, "sky cubemap vertex module" );
	LOAD_NAMED( vk.shaders.skycube_fs, skycube_frag_spv, "sky cubemap fragment module" );
	LOAD_NAMED( vk.shaders.skyfullscreen_vs, skyfullscreen_vert_spv, "fullscreen sky vertex module" );
	LOAD_NAMED( vk.shaders.skyhorizon_fs, skyhorizon_frag_spv, "2.5D sky horizon ring fragment module" );
	LOAD_NAMED( vk.shaders.skyorbital_fs, skyorbital_frag_spv, "orbital planet sky fragment module" );

	LOAD_NAMED( vk.shaders.flare_vs, flare_vert_spv, "flare vertex module" );
	LOAD_NAMED( vk.shaders.flare_fs, flare_frag_spv, "flare fragment module" );
	LOAD_NAMED( vk.shaders.volumetric_cone_vs, volumetric_cone_vert_spv, "volumetric cone vertex module" );
	LOAD_NAMED( vk.shaders.volumetric_cone_fs, volumetric_cone_frag_spv, "volumetric cone fragment module" );
	LOAD_NAMED( vk.shaders.fx_particle_vs, fx_particle_vert_spv, "instanced FX particle vertex module" );
	LOAD_NAMED( vk.shaders.fx_particle_fs, fx_particle_frag_spv, "instanced FX particle fragment module" );

	LOAD_NAMED( vk.shaders.bloom_fs, bloom_frag_spv, "bloom extraction fragment module" );
	LOAD_NAMED( vk.shaders.bloom_down_fs, bloom_down_frag_spv, "bloom CoD:AW downsample fragment module" );
	LOAD_NAMED( vk.shaders.bloom_up_fs, bloom_up_frag_spv, "bloom CoD:AW upsample fragment module" );
	LOAD_NAMED( vk.shaders.bloom_blend_fs, bloom_blend_frag_spv, "bloom pyramid blend fragment module" );
	LOAD_NAMED( vk.shaders.dof_coc_fs, dof_coc_frag_spv, "dof CoC downsample fragment module" );
	LOAD_NAMED( vk.shaders.dof_bokeh_fs, dof_bokeh_frag_spv, "dof disc bokeh gather fragment module" );
	LOAD_NAMED( vk.shaders.dof_composite_fs, dof_composite_frag_spv, "dof composite fragment module" );
	LOAD_NAMED( vk.shaders.underwater_fs, underwater_frag_spv, "underwater post-process fragment module" );
	LOAD_NAMED( vk.shaders.motion_blur_fs, motion_blur_frag_spv, "motion blur post-process fragment module" );
	LOAD_NAMED( vk.shaders.smaa_edge_fs, smaa_edge_frag_spv, "smaa edge detection fragment module" );
	LOAD_NAMED( vk.shaders.smaa_weights_fs, smaa_weights_frag_spv, "smaa blend weights fragment module" );
	LOAD_NAMED( vk.shaders.smaa_blend_fs, smaa_blend_frag_spv, "smaa neighborhood blend fragment module" );
	LOAD_NAMED( vk.shaders.godrays_march_fs, godrays_march_frag_spv, "godrays raymarch fragment module" );
	LOAD_NAMED( vk.shaders.godrays_blur_fs, godrays_blur_frag_spv, "godrays bilateral blur fragment module" );
	LOAD_NAMED( vk.shaders.godrays_apply_fs, godrays_apply_frag_spv, "godrays composite fragment module" );
	LOAD_NAMED( vk.shaders.kawase_down_fs, kawase_down_frag_spv, "Dual Kawase downsample fragment module" );
	LOAD_NAMED( vk.shaders.kawase_up_fs, kawase_up_frag_spv, "Dual Kawase upsample fragment module" );
	LOAD_NAMED( vk.shaders.upscale_lanczos_fs, upscale_lanczos_frag_spv, "Lanczos2 upscaler fragment module" );
	LOAD_NAMED( vk.shaders.fsr_easu_fs, fsr_easu_frag_spv, "FSR 1.0 EASU fragment module" );
	LOAD_NAMED( vk.shaders.fsr_rcas_fs, fsr_rcas_frag_spv, "FSR 1.0 RCAS fragment module" );

	LOAD_NAMED( vk.shaders.gamma_fs, gamma_frag_spv, "gamma post-processing fragment module" );
	LOAD_NAMED( vk.shaders.tonemap_fs, tonemap_frag_spv, nullptr );
	LOAD_NAMED( vk.shaders.ao_fs, ao_frag_spv, nullptr );
	LOAD_NAMED( vk.shaders.ao_blur_fs, aoblur_frag_spv, nullptr );
	LOAD_NAMED( vk.shaders.ao_apply_fs, aoapply_frag_spv, nullptr );
	LOAD_NAMED( vk.shaders.ao_debug_fs, ao_debug_frag_spv, nullptr );
	LOAD_NAMED( vk.shaders.shadowmap_fs, shadowmap_frag_spv, nullptr );
	LOAD_NAMED( vk.shaders.gamma_vs, gamma_vert_spv, "gamma post-processing vertex module" );

#ifdef VK_PBR_BRDFLUT
	LOAD_NAMED( vk.shaders.brdflut_fs, brdflut_frag_spv, "brdf LUT fragment module" );
#endif

	LOAD_NAMED( vk.shaders.filtercube_vs, filtercube_vert_spv, "filter cube vertex module" );
	LOAD_NAMED( vk.shaders.prefilterenvmap_fs, prefilterenvmap_frag_spv, "prefilter env map fragment module" );
	LOAD_NAMED( vk.shaders.irradiancecube_fs, irradiancecube_frag_spv, "irradiance cube fragment module" );

#undef LOAD_NAMED
}

static bool vk_load_all_shader_modules( const ShaderPak &pak, bool fatalOnError )
{
	bool ok = true;
	vk_visit_shader_slots( [&]( VkShaderModule *slot, const char *variantName, const char *debugLabel ) {
		if ( !ok ) {
			return;
		}
		if ( !vk_try_create_module( pak, variantName, fatalOnError, slot ) ) {
			ok = false;
		} else if ( debugLabel ) {
			VK_SET_OBJECT_NAME( *slot, debugLabel, VK_DEBUG_REPORT_OBJECT_TYPE_SHADER_MODULE_EXT );
		}
	} );
	return ok;
}

static VkShaderModule *vk_find_shader_slot( const char *variantName, const char **outDebugLabel )
{
	VkShaderModule *found = nullptr;
	const char *foundLabel = nullptr;
	vk_visit_shader_slots( [&]( VkShaderModule *slot, const char *name, const char *debugLabel ) {
		if ( !found && Q_stricmp( name, variantName ) == 0 ) {
			found = slot;
			foundLabel = debugLabel;
		}
	} );
	if ( outDebugLabel ) {
		*outDebugLabel = foundLabel;
	}
	return found;
}

static void destroy_if_valid( VkShaderModule &m )
{
	if ( m != VK_NULL_HANDLE ) {
		vkDestroyShaderModule( vk.device, m, nullptr );
		m = VK_NULL_HANDLE;
	}
}

using VkShaderSet = decltype( vk.shaders );

static void vk_destroy_shader_module_set( VkShaderSet &set )
{
	int i, j, k, l, m, n;

	for ( i = 0; i < 3; i++ ) {
		for ( k = 0; k < (int)ARRAY_LEN( set.frag.gen ); k++ ) {
			for ( l = 0; l < 2; l++ ) {
				for ( m = 0; m < 2; m++ ) {
					for ( n = 0; n < 2; n++ ) {
						destroy_if_valid( set.vert.gen[i][k][l][m][n] );
					}
				}
			}
		}
	}

	for ( k = 0; k < (int)ARRAY_LEN( set.frag.gen ); k++ ) {
		for ( l = 0; l < 2; l++ ) {
			for ( m = 0; m < 2; m++ ) {
				for ( n = 0; n < 2; n++ ) {
					destroy_if_valid( set.frag.gen[k][l][m][n] );
				}
			}
		}
	}

	for ( i = 0; i < 3; i++ ) {
		destroy_if_valid( set.frag.fog[i] );
		for ( j = 0; j < 3; j++ ) {
			destroy_if_valid( set.vert.fog[j][i] );
		}
	}

	for ( i = 0; i < 3; i++ ) {
		for ( j = 0; j < 2; j++ ) {
			destroy_if_valid( set.vert.inst[i][j] );
		}
	}

	destroy_if_valid( set.vert.gen0_ident );
	destroy_if_valid( set.frag.gen0_ident );
	destroy_if_valid( set.frag.gen0_df );
	destroy_if_valid( set.msdf_fs );
	destroy_if_valid( set.skycube_vs );
	destroy_if_valid( set.skycube_fs );
	destroy_if_valid( set.skyfullscreen_vs );
	destroy_if_valid( set.skyhorizon_fs );
	destroy_if_valid( set.skyorbital_fs );
	destroy_if_valid( set.color_fs );
	destroy_if_valid( set.color_vs );

	for ( i = 0; i < 3; i++ ) {
		destroy_if_valid( set.refraction_vs[i] );
	}
	destroy_if_valid( set.refraction_fs );

	for ( i = 0; i < 2; i++ ) {
		destroy_if_valid( set.depth_resolve_fs[i] );
		destroy_if_valid( set.forcesight_fs[i] );
	}

	destroy_if_valid( set.liquid_vs );
	destroy_if_valid( set.liquid_fs );
	destroy_if_valid( set.flare_vs );
	destroy_if_valid( set.flare_fs );
	destroy_if_valid( set.volumetric_cone_vs );
	destroy_if_valid( set.volumetric_cone_fs );
	destroy_if_valid( set.fx_particle_vs );
	destroy_if_valid( set.fx_particle_fs );
	destroy_if_valid( set.bloom_fs );
	destroy_if_valid( set.bloom_down_fs );
	destroy_if_valid( set.bloom_up_fs );
	destroy_if_valid( set.bloom_blend_fs );
	destroy_if_valid( set.dof_coc_fs );
	destroy_if_valid( set.dof_bokeh_fs );
	destroy_if_valid( set.dof_composite_fs );
	destroy_if_valid( set.underwater_fs );
	destroy_if_valid( set.motion_blur_fs );
	destroy_if_valid( set.smaa_edge_fs );
	destroy_if_valid( set.smaa_weights_fs );
	destroy_if_valid( set.smaa_blend_fs );
	destroy_if_valid( set.godrays_march_fs );
	destroy_if_valid( set.godrays_blur_fs );
	destroy_if_valid( set.godrays_apply_fs );
	destroy_if_valid( set.kawase_down_fs );
	destroy_if_valid( set.kawase_up_fs );
	destroy_if_valid( set.upscale_lanczos_fs );
	destroy_if_valid( set.fsr_easu_fs );
	destroy_if_valid( set.fsr_rcas_fs );
	destroy_if_valid( set.gamma_vs );
	destroy_if_valid( set.gamma_fs );
	destroy_if_valid( set.tonemap_fs );
	destroy_if_valid( set.ao_fs );
	destroy_if_valid( set.ao_blur_fs );
	destroy_if_valid( set.ao_apply_fs );
	destroy_if_valid( set.ao_debug_fs );
	destroy_if_valid( set.shadowmap_fs );

#ifdef VK_PBR_BRDFLUT
	destroy_if_valid( set.brdflut_fs );
#endif

	destroy_if_valid( set.filtercube_vs );
	destroy_if_valid( set.prefilterenvmap_fs );
	destroy_if_valid( set.irradiancecube_fs );

#ifdef USE_VBO_SS
	for ( i = 0; i < 2; i++ ) {
		destroy_if_valid( set.surface_sprite_fs[i] );
		destroy_if_valid( set.surface_sprite_vs[i] );
	}
#endif
}

void vk_create_shader_modules( void )
{
	vk_open_shader_pak();
	vk_load_all_shader_modules( s_pak, true );
	vk_close_shader_pak();
}

void vk_destroy_shader_modules( void )
{
	vk_destroy_shader_module_set( vk.shaders );
}

template <typename SwapFn>
static void vk_rebuild_pipelines_after_shader_swap( SwapFn &&swapModules )
{
	R_ImagePipeDrain();
	vk_flush_staging_buffer( qfalse );
	vk_wait_idle();

	vk_destroy_pipelines( qfalse );
	if ( vk.cubemapActive ) {
		vk_destroy_cubemap_prefilter();
	}

	swapModules();

	vk_reset_pipeline_cache();

	for ( int i = 0; i < NUM_COMMAND_BUFFERS; ++i ) {
		vk.tess[i].last_pipeline = VK_NULL_HANDLE;
		vk.tess[i].dyn_state_valid = qfalse;
	}

	vk_update_post_process_pipelines();
	if ( vk.cubemapActive ) {
		vk_create_cubemap_prefilter();
	}
}

static bool vk_read_os_file_bytes( const char *osPath, std::vector<uint8_t> &outBytes )
{
	constexpr size_t kMaxSpvBytes = 16u * 1024u * 1024u;
	outBytes.clear();
	if ( !osPath || !osPath[0] ) {
		return false;
	}
	std::FILE *f = std::fopen( osPath, "rb" );
	if ( !f ) {
		return false;
	}
	if ( std::fseek( f, 0, SEEK_END ) != 0 ) {
		std::fclose( f );
		return false;
	}
	const long len = std::ftell( f );
	if ( len <= 0 || static_cast<size_t>( len ) > kMaxSpvBytes ) {
		std::fclose( f );
		return false;
	}
	std::rewind( f );
	outBytes.resize( static_cast<size_t>( len ) );
	const size_t got = std::fread( outBytes.data(), 1, outBytes.size(), f );
	std::fclose( f );
	if ( got != outBytes.size() ) {
		outBytes.clear();
		return false;
	}
	return true;
}

static bool vk_read_spv_bytes( const char *pathOrVariant, const char *variantName, std::vector<uint8_t> &outBytes )
{
	if ( vk_read_os_file_bytes( pathOrVariant, outBytes ) ) {
		return true;
	}

	auto tryVfs = [&]( const char *vfsPath ) -> bool {
		if ( !vfsPath || !vfsPath[0] ) {
			return false;
		}
		void *raw = nullptr;
		const long len = FS_ReadFile( vfsPath, &raw );
		if ( !raw || len <= 0 ) {
			if ( raw ) {
				FS_FreeFile( raw );
			}
			return false;
		}
		outBytes.resize( static_cast<size_t>( len ) );
		std::memcpy( outBytes.data(), raw, static_cast<size_t>( len ) );
		FS_FreeFile( raw );
		return true;
	};

	if ( tryVfs( pathOrVariant ) ) {
		return true;
	}
	if ( variantName && variantName[0] ) {
		if ( tryVfs( va( "shaders/spv/%s.spv", variantName ) ) ) {
			return true;
		}
	}
	return false;
}

qboolean RE_ReloadShaderPak( void )
{
	if ( !tr.inited ) {
		return qfalse;
	}

	void *rawPak = nullptr;
	const long size = FS_ReadFile( "shaders.pak", &rawPak );
	if ( rawPak == nullptr || size <= 0 ) {
		if ( rawPak != nullptr ) {
			FS_FreeFile( rawPak );
		}
		CL_RefPrintf( PRINT_WARNING, "HotReload: shaders.pak unreadable - keeping existing shaders\n" );
		return qfalse;
	}

	ShaderPak freshPak;
	char err[192];
	if ( !freshPak.open( rawPak, (size_t)size, err, sizeof( err ) ) ) {
		FS_FreeFile( rawPak );
		CL_RefPrintf( PRINT_WARNING, "HotReload: invalid shaders.pak (%s) - keeping existing shaders\n",
			err[0] ? err : "corrupt" );
		return qfalse;
	}

	// Null-GPU mode: validate pak integrity cleanly without touching Vulkan device.
	if ( vk.device == VK_NULL_HANDLE ) {
		freshPak.close();
		FS_FreeFile( rawPak );
		CL_RefPrintf( PRINT_ALL, "HotReload: validated shaders.pak (null-gpu)\n" );
		return qtrue;
	}

	// Build the entire new module set before quiescing or destroying existing pipelines,
	// so any missing variant or invalid SPIR-V preserves the last-known-good state.
	VkShaderSet oldShaders = vk.shaders;
	Com_Memset( &vk.shaders, 0, sizeof( vk.shaders ) );

	const bool loaded = vk_load_all_shader_modules( freshPak, false );
	freshPak.close();
	FS_FreeFile( rawPak );

	if ( !loaded ) {
		vk_destroy_shader_module_set( vk.shaders );
		vk.shaders = oldShaders;
		CL_RefPrintf( PRINT_WARNING, "HotReload: shaders.pak reload aborted - keeping existing shaders\n" );
		return qfalse;
	}

	vk_rebuild_pipelines_after_shader_swap( [&]() {
		vk_destroy_shader_module_set( oldShaders );
	} );

	CL_RefPrintf( PRINT_ALL, "HotReload: reloaded shaders.pak and invalidated Vulkan pipelines\n" );
	return qtrue;
}

int RE_ReloadShaderSpvBatch( const char *const *paths, int count )
{
	if ( !tr.inited || !paths || count <= 0 ) {
		return 0;
	}

	struct PendingSpv {
		VkShaderModule *slot = nullptr;
		VkShaderModule newModule = VK_NULL_HANDLE;
		std::string variantName;
		const char *debugLabel = nullptr;
	};

	std::vector<PendingSpv> pending;
	pending.reserve( static_cast<size_t>( count ) );
	int validatedNullGpu = 0;

	for ( int i = 0; i < count; ++i ) {
		const char *path = paths[i];
		if ( !path || !path[0] ) {
			continue;
		}
		const std::string variant = df3::ExtractShaderVariantName( path );
		if ( variant.empty() ) {
			CL_RefPrintf( PRINT_WARNING, "HotReload: ignoring invalid .spv name '%s'\n", path );
			continue;
		}

		const char *debugLabel = nullptr;
		VkShaderModule *slot = vk_find_shader_slot( variant.c_str(), &debugLabel );
		if ( !slot ) {
			CL_RefPrintf( PRINT_WARNING, "HotReload: unknown .spv shader variant '%s' (%s)\n",
				variant.c_str(), path );
			continue;
		}

		std::vector<uint8_t> bytes;
		if ( !vk_read_spv_bytes( path, variant.c_str(), bytes ) ) {
			CL_RefPrintf( PRINT_WARNING, "HotReload: unreadable .spv '%s' - keeping existing shader\n", path );
			continue;
		}

		char valErr[160];
		if ( !df3::ValidateSpirvBinary( bytes.data(), bytes.size(), valErr, sizeof( valErr ) ) ) {
			CL_RefPrintf( PRINT_WARNING, "HotReload: invalid .spv '%s' (%s) - keeping existing shader\n",
				variant.c_str(), valErr );
			continue;
		}

		if ( vk.device == VK_NULL_HANDLE ) {
			++validatedNullGpu;
			continue;
		}

		// Copy into uint32_t storage to guarantee 4-byte alignment for vkCreateShaderModule.
		std::vector<uint32_t> words( bytes.size() / sizeof( uint32_t ) );
		std::memcpy( words.data(), bytes.data(), bytes.size() );

		VkShaderModuleCreateInfo desc{};
		desc.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
		desc.codeSize = bytes.size();
		desc.pCode = words.data();

		VkShaderModule mod = VK_NULL_HANDLE;
		const VkResult res = vkCreateShaderModule( vk.device, &desc, nullptr, &mod );
		if ( res != VK_SUCCESS ) {
			CL_RefPrintf( PRINT_WARNING, "HotReload: vkCreateShaderModule failed for '%s' (%s) - keeping existing shader\n",
				variant.c_str(), vk_result_string( res ) );
			continue;
		}
		VK_SET_OBJECT_NAME( mod, debugLabel ? debugLabel : variant.c_str(),
			VK_DEBUG_REPORT_OBJECT_TYPE_SHADER_MODULE_EXT );

		// Deduplicate multiple writes to the same slot within a single batch.
		bool replaced = false;
		for ( PendingSpv &p : pending ) {
			if ( p.slot == slot ) {
				destroy_if_valid( p.newModule );
				p.newModule = mod;
				replaced = true;
				break;
			}
		}
		if ( !replaced ) {
			pending.push_back( PendingSpv{ slot, mod, variant, debugLabel } );
		}
	}

	if ( vk.device == VK_NULL_HANDLE ) {
		if ( validatedNullGpu > 0 ) {
			CL_RefPrintf( PRINT_ALL, "HotReload: validated %d loose .spv shader(s) (null-gpu)\n", validatedNullGpu );
		}
		return validatedNullGpu;
	}

	if ( pending.empty() ) {
		return 0;
	}

	vk_rebuild_pipelines_after_shader_swap( [&]() {
		for ( PendingSpv &p : pending ) {
			destroy_if_valid( *p.slot );
			*p.slot = p.newModule;
			p.newModule = VK_NULL_HANDLE;
		}
	} );

	if ( pending.size() == 1 ) {
		CL_RefPrintf( PRINT_ALL, "HotReload: reloaded .spv '%s' and invalidated Vulkan pipelines\n",
			pending[0].variantName.c_str() );
	} else {
		CL_RefPrintf( PRINT_ALL, "HotReload: reloaded %zu loose .spv shaders and invalidated Vulkan pipelines\n",
			pending.size() );
	}
	return static_cast<int>( pending.size() );
}

qboolean RE_ReloadShaderSpv( const char *pathOrVariant )
{
	if ( !pathOrVariant || !pathOrVariant[0] ) {
		return qfalse;
	}
	return RE_ReloadShaderSpvBatch( &pathOrVariant, 1 ) > 0 ? qtrue : qfalse;
}
