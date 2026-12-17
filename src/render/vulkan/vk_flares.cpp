/*
===========================================================================
Copyright (C) 1999 - 2005, Id Software, Inc.
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// VOL-32: GPU depth-sampled billboard light flares (zero CPU readback, zero
// cross-frame SSBO races, zero descriptor resets).

#include "tr_local.h"
#include "tr_dfw.h"
#include "tr_flare_math.h"

#include <algorithm>
#include <cstring>

namespace
{

struct QueuedFlare
{
	float origin[3];
	float normal[3];
	float color[3];
	shader_t* shader;
};

QueuedFlare s_viewFlares[MAX_FLARES];
int s_numViewFlares = 0;

void FlushFlareBatch(shader_t* sh)
{
	if (tess.numVertexes == 0 || tess.numIndexes == 0 || !sh)
		return;

	// Resolve diffuse image for binding 0 on VK_DESC_TEXTURE0.
	image_t* img = nullptr;
	if (sh->stages[0] && sh->stages[0]->bundle[0].image[0])
		img = sh->stages[0]->bundle[0].image[0];
	if (!img && tr.flareShader && tr.flareShader->stages[0])
		img = tr.flareShader->stages[0]->bundle[0].image[0];
	if (!img)
		img = tr.whiteImage;

	vk_bind_pipeline(vk.std_pipeline.flare_pipeline);
	vk_update_descriptor(VK_DESC_UNIFORM, vk.cmd->uniform_descriptor);
	vk_update_descriptor(VK_DESC_TEXTURE0, img->descriptor_set);
	vk_update_mvp(nullptr);

	vk_bind_index();
	vk_bind_geometry(TESS_XYZ | TESS_RGBA0 | TESS_ST0 | TESS_NNN);
	vk_draw_geometry(DEPTH_RANGE_NORMAL, qtrue);

	tess.numVertexes = 0;
	tess.numIndexes = 0;
}

void EmitFlareQuad(const df3::flare::ProjectedFlare& pf, const vec3_t left, const vec3_t up)
{
	if (tess.numVertexes + 4 > SHADER_MAX_VERTEXES || tess.numIndexes + 6 > SHADER_MAX_INDEXES)
		return;

	const int base = tess.numVertexes;
	const float ox = pf.worldOrigin[0];
	const float oy = pf.worldOrigin[1];
	const float oz = pf.worldOrigin[2];

	tess.xyz[base + 0][0] = ox + left[0] + up[0];
	tess.xyz[base + 0][1] = oy + left[1] + up[1];
	tess.xyz[base + 0][2] = oz + left[2] + up[2];
	tess.xyz[base + 0][3] = 1.0f;

	tess.xyz[base + 1][0] = ox - left[0] + up[0];
	tess.xyz[base + 1][1] = oy - left[1] + up[1];
	tess.xyz[base + 1][2] = oz - left[2] + up[2];
	tess.xyz[base + 1][3] = 1.0f;

	tess.xyz[base + 2][0] = ox - left[0] - up[0];
	tess.xyz[base + 2][1] = oy - left[1] - up[1];
	tess.xyz[base + 2][2] = oz - left[2] - up[2];
	tess.xyz[base + 2][3] = 1.0f;

	tess.xyz[base + 3][0] = ox + left[0] - up[0];
	tess.xyz[base + 3][1] = oy + left[1] - up[1];
	tess.xyz[base + 3][2] = oz + left[2] - up[2];
	tess.xyz[base + 3][3] = 1.0f;

	tess.svars.texcoords[0][base + 0][0] = 0.0f; tess.svars.texcoords[0][base + 0][1] = 0.0f;
	tess.svars.texcoords[0][base + 1][0] = 1.0f; tess.svars.texcoords[0][base + 1][1] = 0.0f;
	tess.svars.texcoords[0][base + 2][0] = 1.0f; tess.svars.texcoords[0][base + 2][1] = 1.0f;
	tess.svars.texcoords[0][base + 3][0] = 0.0f; tess.svars.texcoords[0][base + 3][1] = 1.0f;

	for (int v = 0; v < 4; ++v)
	{
		std::memcpy(tess.svars.colors[0][base + v], pf.rgba, 4);
		tess.normal[base + v][0] = pf.screenUV[0];
		tess.normal[base + v][1] = pf.screenUV[1];
		tess.normal[base + v][2] = pf.clipZ;
		tess.normal[base + v][3] = pf.probeRadiusUV;
	}

	const int idx = tess.numIndexes;
	tess.indexes[idx + 0] = base + 0;
	tess.indexes[idx + 1] = base + 1;
	tess.indexes[idx + 2] = base + 2;
	tess.indexes[idx + 3] = base + 0;
	tess.indexes[idx + 4] = base + 2;
	tess.indexes[idx + 5] = base + 3;

	tess.numVertexes += 4;
	tess.numIndexes += 6;
}

} // namespace

void R_ClearFlares(void)
{
	s_numViewFlares = 0;
}

void RB_AddFlare(void* surface, int fogNum, vec3_t point, vec3_t color, vec3_t normal)
{
	(void)surface;
	(void)fogNum;
	if (!r_flares || !r_flares->integer || s_numViewFlares >= MAX_FLARES)
		return;

	QueuedFlare& q = s_viewFlares[s_numViewFlares++];
	VectorCopy(point, q.origin);
	if (normal)
		VectorCopy(normal, q.normal);
	else
		VectorClear(q.normal);
	VectorCopy(color, q.color);
	q.shader = tess.shader ? tess.shader : tr.flareShader;
	backEnd.pc.c_flareAdds++;
}

void RB_RenderFlares(void)
{
	const int queuedCount = s_numViewFlares;
	s_numViewFlares = 0;

	if (!r_flares || !r_flares->integer)
		return;
	if (backEnd.isHyperspace || vk.renderPassIndex == RENDER_PASS_SCREENMAP || vk.renderPassIndex == RENDER_PASS_SHADOW)
		return;
	if (vk.std_pipeline.flare_pipeline == 0)
		return;

	// Collect native .dfw FLAR world flares in addition to any SF_FLARE drawSurfs.
	const srfFlare_t* worldFlares = nullptr;
	uint32_t worldFlareCount = 0;
	if (tr.world && !(backEnd.refdef.rdflags & (RDF_NOWORLDMODEL | RDF_SKYBOXPORTAL)))
		R_DfwGetWorldFlares(tr.world, &worldFlares, &worldFlareCount);

	if (queuedCount == 0 && worldFlareCount == 0)
		return;

	// Reset entity transform to world space for projection & mvp upload.
	backEnd.ori = backEnd.viewParms.world;
	vk_update_mvp(nullptr);

	const bool depthProbeReady = (backEnd.softParticlesReady != qfalse) && (vk.sceneDepthActive != qfalse);
	const bool isMirror = (backEnd.viewParms.portalView == PV_MIRROR);

	tess.numVertexes = 0;
	tess.numIndexes = 0;
#ifdef USE_VBO
	tess.vbo_model = nullptr;
	tess.vbo_dfw_world = nullptr;
	tess.ibo_model = nullptr;
	tess.multiDrawPrimitives = 0;
	tess.vbo_instance_count = 0;
	tess.vbo_first_instance = 0;
#endif

	shader_t* activeShader = nullptr;

	auto submitOne = [&](const float origin[3], const float normal[3], const float color[3], shader_t* sh) {
		if (!sh)
			sh = tr.flareShader;
		if (!sh)
			return;

		df3::flare::FlareInput in;
		VectorCopy(origin, in.origin);
		VectorCopy(normal, in.normal);
		VectorCopy(color, in.color);
		in.baseSize = (sh->portalRange > 0.0f) ? sh->portalRange : 30.0f;

		df3::flare::ProjectedFlare pf;
		if (!df3::flare::ProjectFlare(
				in, backEnd.viewParms.ori.origin,
				backEnd.viewParms.world.modelViewMatrix,
				backEnd.viewParms.projectionMatrix,
				depthProbeReady, pf))
		{
			return;
		}

		if (activeShader && activeShader != sh)
			FlushFlareBatch(activeShader);
		activeShader = sh;

		vec3_t left, up;
		VectorScale(backEnd.viewParms.ori.axis[1], pf.radius, left);
		VectorScale(backEnd.viewParms.ori.axis[2], pf.radius, up);
		if (isMirror)
			VectorNegate(left, left);

		if (tess.numVertexes + 4 > SHADER_MAX_VERTEXES || tess.numIndexes + 6 > SHADER_MAX_INDEXES)
			FlushFlareBatch(activeShader);

		EmitFlareQuad(pf, left, up);
		backEnd.pc.c_flareRenders++;
	};

	for (int i = 0; i < queuedCount; ++i)
		submitOne(s_viewFlares[i].origin, s_viewFlares[i].normal, s_viewFlares[i].color, s_viewFlares[i].shader);

	for (uint32_t i = 0; i < worldFlareCount; ++i)
		submitOne(worldFlares[i].origin, worldFlares[i].normal, worldFlares[i].color, tr.flareShader);

	FlushFlareBatch(activeShader);
}
