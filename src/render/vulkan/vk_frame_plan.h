/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_RENDER_VULKAN_VK_FRAME_PLAN_H
#define DF3_RENDER_VULKAN_VK_FRAME_PLAN_H

// RG-28: Canonical whole-frame render graph used to derive transient attachment
// lifetimes and memory aliasing directly from rg::Graph::compile() instead of
// hand-coded VK_ISLAND_* enums. Pure bookkeeping (no Vulkan device calls) so it
// is unit-tested directly in render_graph_test.

#include "rg_graph.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace rg
{

enum class FrameResourceRole : uint8_t
{
	Persistent = 0, // dedicated memory (scene colour, msaa, depth, shadow, ao, capture)
	SceneCopy,      // scene colour snapshot at opaque/transparent depth break
	Refraction,     // post-transparent colour extract for distortion pass
	DofCoc,         // half-res CoC + HDR colour downsample (FX-03)
	DofBokeh,       // half-res disc bokeh gather (FX-03)
	GodraysRaw,     // half-res screen-space sun godrays raymarch (VOL-27)
	GodraysBlur,    // half-res bilateral blurred sun godrays (VOL-27)
	BloomMip0,      // CoD:AW 5-mip bloom pyramid (FX-08)
	BloomMip1,
	BloomMip2,
	BloomMip3,
	BloomMip4,
	Tonemap,        // intermediate tone-mapped frame target
	SmaaEdges,      // full-res R8G8_UNORM SMAA edge buffer (FX-06)
	SmaaWeights,    // full-res R8G8B8A8_UNORM SMAA blend weights (FX-06)
	Count
};

constexpr size_t kFrameResourceRoleCount = static_cast<size_t>(FrameResourceRole::Count);

struct FrameAttachmentMemoryReq
{
	FrameResourceRole role = FrameResourceRole::Persistent;
	uint64_t size = 0;
	uint64_t alignment = 1;
	uint32_t memoryTypeBits = ~0u;
	uint32_t attachmentIndex = 0;
};

struct FrameAliasPlan
{
	std::vector<AliasBlock> blocks;
	std::vector<uint32_t> requestAttachmentIndices;
	uint64_t separateBytes = 0;
	uint64_t aliasedBytes = 0;
};

// Builds and compiles the canonical single-frame rg::Graph covering all passes
// from shadow map fill through present. Fills outRoleHandles with the graph's
// ResourceHandle for every transient FrameResourceRole.
inline bool BuildCanonicalFrameGraph(Graph& g, std::array<ResourceHandle, kFrameResourceRoleCount>& outRoleHandles)
{
	g.reset();
	outRoleHandles.fill(kInvalidHandle);

	constexpr VkPipelineStageFlags2 kColorOut = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
	constexpr VkPipelineStageFlags2 kDepthStage =
		VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
	constexpr VkPipelineStageFlags2 kFragment = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
	constexpr VkPipelineStageFlags2 kTransfer = VK_PIPELINE_STAGE_2_TRANSFER_BIT;

	constexpr VkAccessFlags2 kColorWrite = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
	constexpr VkAccessFlags2 kDepthWrite = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
	constexpr VkAccessFlags2 kDepthRead = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
	constexpr VkAccessFlags2 kShaderRead = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
	constexpr VkAccessFlags2 kTransferRead = VK_ACCESS_2_TRANSFER_READ_BIT;
	constexpr VkAccessFlags2 kTransferWrite = VK_ACCESS_2_TRANSFER_WRITE_BIT;

	TextureDesc hdrDesc;
	hdrDesc.width = 1920;
	hdrDesc.height = 1080;
	hdrDesc.format = VK_FORMAT_R16G16B16A16_SFLOAT;
	hdrDesc.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
					VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;

	TextureDesc halfHdr = hdrDesc;
	halfHdr.width = 960;
	halfHdr.height = 540;

	TextureDesc depthDesc;
	depthDesc.width = 1920;
	depthDesc.height = 1080;
	depthDesc.format = VK_FORMAT_D32_SFLOAT;
	depthDesc.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;

	TextureDesc r32Desc = hdrDesc;
	r32Desc.format = VK_FORMAT_R32_SFLOAT;

	TextureDesc aoDesc = halfHdr;
	aoDesc.format = VK_FORMAT_R16G16B16A16_SFLOAT;

	TextureDesc swapDesc = hdrDesc;
	swapDesc.format = VK_FORMAT_B8G8R8A8_UNORM;

	// Persistent resources (not aliased across stages)
	const ResourceHandle shadowAtlas = g.createTexture("shadow_atlas", depthDesc, false);
	const ResourceHandle sceneColor = g.createTexture("scene_color", hdrDesc, false);
	const ResourceHandle sceneDepth = g.createTexture("scene_depth", depthDesc, false);
	const ResourceHandle resolvedDepth = g.createTexture("resolved_depth", r32Desc, false);
	const ResourceHandle aoRaw = g.createTexture("ao_raw", aoDesc, false);
	const ResourceHandle aoBlur = g.createTexture("ao_blur", aoDesc, false);
	const ResourceHandle lumChain = g.createTexture("tonemap_lum", halfHdr, false);
	const ResourceHandle hdrStatsBuf = g.createBuffer("hdr_stats_buf");
	const ResourceHandle captureImg = g.createTexture("capture", swapDesc, false);
	const ResourceHandle swapchain = g.importTexture("swapchain", swapDesc, VK_IMAGE_LAYOUT_UNDEFINED);

	// Transient aliasable resources (lifetimes computed by rg::Graph::compile())
	const ResourceHandle sceneCopy = g.createTexture("scene_copy", hdrDesc, true);
	const ResourceHandle refraction = g.createTexture("refraction_extract", hdrDesc, true);
	const ResourceHandle dofCoc = g.createTexture("dof_coc", halfHdr, true);
	const ResourceHandle dofBokeh = g.createTexture("dof_bokeh", halfHdr, true);
	const ResourceHandle godraysRaw = g.createTexture("godrays_raw", halfHdr, true);
	const ResourceHandle godraysBlur = g.createTexture("godrays_blur", halfHdr, true);
	ResourceHandle bloom[5];
	for (uint32_t i = 0; i < 5; ++i)
	{
		TextureDesc bd = halfHdr;
		bd.width = (halfHdr.width >> i) ? (halfHdr.width >> i) : 1u;
		bd.height = (halfHdr.height >> i) ? (halfHdr.height >> i) : 1u;
		bloom[i] = g.createTexture("bloom_mip_" + std::to_string(i), bd, true);
	}
	const ResourceHandle tonemapImg = g.createTexture("tonemap", hdrDesc, true);
	TextureDesc smaaEdgeDesc = hdrDesc;
	smaaEdgeDesc.format = VK_FORMAT_R8G8_UNORM;
	const ResourceHandle smaaEdges = g.createTexture("smaa_edges", smaaEdgeDesc, true);
	TextureDesc smaaWeightDesc = hdrDesc;
	smaaWeightDesc.format = VK_FORMAT_R8G8B8A8_UNORM;
	const ResourceHandle smaaWeights = g.createTexture("smaa_weights", smaaWeightDesc, true);

	outRoleHandles[static_cast<size_t>(FrameResourceRole::SceneCopy)] = sceneCopy;
	outRoleHandles[static_cast<size_t>(FrameResourceRole::Refraction)] = refraction;
	outRoleHandles[static_cast<size_t>(FrameResourceRole::DofCoc)] = dofCoc;
	outRoleHandles[static_cast<size_t>(FrameResourceRole::DofBokeh)] = dofBokeh;
	outRoleHandles[static_cast<size_t>(FrameResourceRole::GodraysRaw)] = godraysRaw;
	outRoleHandles[static_cast<size_t>(FrameResourceRole::GodraysBlur)] = godraysBlur;
	outRoleHandles[static_cast<size_t>(FrameResourceRole::BloomMip0)] = bloom[0];
	outRoleHandles[static_cast<size_t>(FrameResourceRole::BloomMip1)] = bloom[1];
	outRoleHandles[static_cast<size_t>(FrameResourceRole::BloomMip2)] = bloom[2];
	outRoleHandles[static_cast<size_t>(FrameResourceRole::BloomMip3)] = bloom[3];
	outRoleHandles[static_cast<size_t>(FrameResourceRole::BloomMip4)] = bloom[4];
	outRoleHandles[static_cast<size_t>(FrameResourceRole::Tonemap)] = tonemapImg;
	outRoleHandles[static_cast<size_t>(FrameResourceRole::SmaaEdges)] = smaaEdges;
	outRoleHandles[static_cast<size_t>(FrameResourceRole::SmaaWeights)] = smaaWeights;

	// 1. Shadow map atlas fill
	const PassHandle pShadow = g.addPass("shadow_fill", PassKind::Graphics);
	g.write(pShadow, shadowAtlas, kDepthStage, kDepthWrite, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);

	// 2. Opaque scene geometry
	const PassHandle pOpaque = g.addPass("scene_opaque", PassKind::Graphics);
	g.read(pOpaque, shadowAtlas, kFragment, kShaderRead, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
	g.write(pOpaque, sceneColor, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
	g.write(pOpaque, sceneDepth, kDepthStage, kDepthWrite, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);

	// 3. Mid-frame break: scene colour copy + depth resolve + SSAO + AO blur
	const PassHandle pSceneCopy = g.addPass("scene_color_copy", PassKind::Transfer);
	g.read(pSceneCopy, sceneColor, kTransfer, kTransferRead, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
	g.write(pSceneCopy, sceneCopy, kTransfer, kTransferWrite, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);

	const PassHandle pDepthResolve = g.addPass("depth_resolve", PassKind::Graphics);
	g.read(pDepthResolve, sceneDepth, kFragment, kShaderRead, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
	g.write(pDepthResolve, resolvedDepth, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

	const PassHandle pAo = g.addPass("ao", PassKind::Graphics);
	g.read(pAo, resolvedDepth, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	g.write(pAo, aoRaw, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

	const PassHandle pAoBlur = g.addPass("ao_blur", PassKind::Graphics);
	g.read(pAoBlur, aoRaw, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	g.write(pAoBlur, aoBlur, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

	// 4. Transparent scene geometry (liquids, soft particles)
	const PassHandle pTrans = g.addPass("scene_transparent", PassKind::Graphics);
	g.read(pTrans, sceneCopy, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	g.read(pTrans, resolvedDepth, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	g.read(pTrans, aoBlur, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	g.read(pTrans, sceneDepth, kDepthStage, kDepthRead, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
	g.write(pTrans, sceneColor, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

	// 5. Distortion / refraction extract + draw
	const PassHandle pRefractCopy = g.addPass("refraction_extract", PassKind::Transfer);
	g.read(pRefractCopy, sceneColor, kTransfer, kTransferRead, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
	g.write(pRefractCopy, refraction, kTransfer, kTransferWrite, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);

	const PassHandle pRefractDraw = g.addPass("scene_refraction", PassKind::Graphics);
	g.read(pRefractDraw, refraction, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	g.write(pRefractDraw, sceneColor, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

	// 6. Post-process: DoF (CoC -> bokeh -> composite)
	const PassHandle pDofCoc = g.addPass("dof_coc", PassKind::Graphics);
	g.read(pDofCoc, sceneColor, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	g.read(pDofCoc, resolvedDepth, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	g.write(pDofCoc, dofCoc, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

	const PassHandle pDofBokeh = g.addPass("dof_bokeh", PassKind::Graphics);
	g.read(pDofBokeh, dofCoc, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	g.write(pDofBokeh, dofBokeh, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

	const PassHandle pDofComp = g.addPass("dof_composite", PassKind::Graphics);
	g.read(pDofComp, dofBokeh, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	g.write(pDofComp, sceneColor, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

	// 6b. Post-process: half-res screen-space sun godrays (VOL-27)
	const PassHandle pGodraysMarch = g.addPass("godrays_march", PassKind::Graphics);
	g.read(pGodraysMarch, resolvedDepth, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	g.read(pGodraysMarch, shadowAtlas, kFragment, kShaderRead, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
	g.write(pGodraysMarch, godraysRaw, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

	const PassHandle pGodraysBlur = g.addPass("godrays_blur", PassKind::Graphics);
	g.read(pGodraysBlur, godraysRaw, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	g.read(pGodraysBlur, resolvedDepth, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	g.write(pGodraysBlur, godraysBlur, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

	const PassHandle pGodraysApply = g.addPass("godrays_apply", PassKind::Graphics);
	g.read(pGodraysApply, godraysBlur, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	g.write(pGodraysApply, sceneColor, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

	// 7. Post-process: CoD:AW 5-mip bloom pyramid + additive blend
	const PassHandle pBloomExtract = g.addPass("bloom_extract", PassKind::Graphics);
	g.read(pBloomExtract, sceneColor, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	g.write(pBloomExtract, bloom[0], kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

	for (uint32_t m = 0; m < 4; ++m)
	{
		const PassHandle pDown = g.addPass("bloom_down_" + std::to_string(m + 1), PassKind::Graphics);
		g.read(pDown, bloom[m], kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		g.write(pDown, bloom[m + 1], kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
	}
	for (int m = 3; m >= 0; --m)
	{
		const PassHandle pUp = g.addPass("bloom_up_" + std::to_string(m), PassKind::Graphics);
		g.read(pUp, bloom[static_cast<uint32_t>(m + 1)], kFragment, kShaderRead,
			   VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		g.write(pUp, bloom[static_cast<uint32_t>(m)], kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
	}

	const PassHandle pBloomBlend = g.addPass("bloom_blend", PassKind::Graphics);
	g.read(pBloomBlend, bloom[0], kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	g.write(pBloomBlend, sceneColor, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

	// 8. HDR stats readback + auto-exposure luminance measure + tonemap curve + copy
	const PassHandle pHdrStats = g.addPass("hdr_stats_copy", PassKind::Transfer);
	g.read(pHdrStats, sceneColor, kTransfer, kTransferRead, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
	g.write(pHdrStats, hdrStatsBuf, kTransfer, kTransferWrite, VK_IMAGE_LAYOUT_UNDEFINED);

	const PassHandle pMeasure = g.addPass("tonemap_measure", PassKind::Transfer);
	g.read(pMeasure, sceneColor, kTransfer, kTransferRead, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
	g.write(pMeasure, lumChain, kTransfer, kTransferWrite, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);

	const PassHandle pTonemap = g.addPass("tonemap_curve", PassKind::Graphics);
	g.read(pTonemap, sceneColor, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	// ENG-33 / BUG-6: tonemap_curve samples bloom mip 0 for Kodak 5247 halation + Pro-Mist.
	g.read(pTonemap, bloom[0], kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	g.write(pTonemap, tonemapImg, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

	const PassHandle pTonemapCopy = g.addPass("tonemap_copy", PassKind::Graphics);
	g.read(pTonemapCopy, tonemapImg, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	g.write(pTonemapCopy, sceneColor, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

	// 8b. Spatial SMAA 1x (FX-06): edge -> weights -> neighborhood blend
	const PassHandle pSmaaEdge = g.addPass("smaa_edge", PassKind::Graphics);
	g.read(pSmaaEdge, tonemapImg, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	g.write(pSmaaEdge, smaaEdges, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

	const PassHandle pSmaaWeights = g.addPass("smaa_weights", PassKind::Graphics);
	g.read(pSmaaWeights, smaaEdges, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	g.write(pSmaaWeights, smaaWeights, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

	const PassHandle pSmaaBlend = g.addPass("smaa_blend", PassKind::Graphics);
	g.read(pSmaaBlend, tonemapImg, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	g.read(pSmaaBlend, smaaWeights, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	g.write(pSmaaBlend, sceneColor, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

	// 9. Capture + Present
	const PassHandle pCapture = g.addPass("capture", PassKind::Graphics);
	g.read(pCapture, sceneColor, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	g.write(pCapture, captureImg, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

	const PassHandle pPresent = g.addPass("present", PassKind::Graphics);
	g.read(pPresent, sceneColor, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	g.read(pPresent, captureImg, kFragment, kShaderRead, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	g.read(pPresent, lumChain, kTransfer, kTransferRead, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
	g.read(pPresent, hdrStatsBuf, kTransfer, kTransferRead, VK_IMAGE_LAYOUT_UNDEFINED);
	g.write(pPresent, swapchain, kColorOut, kColorWrite, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

	g.exportTexture(swapchain, VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT, VK_ACCESS_2_NONE,
					VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);

	return g.compile();
}

// Plans memory-aliased VMA blocks for transient attachments using lifetimes
// proven by BuildCanonicalFrameGraph() -> rg::Graph::compile().
inline bool PlanFrameAttachmentAliases(const std::vector<FrameAttachmentMemoryReq>& reqs, FrameAliasPlan& out)
{
	out = FrameAliasPlan{};
	if (reqs.empty())
		return true;

	Graph g;
	std::array<ResourceHandle, kFrameResourceRoleCount> roleHandles;
	if (!BuildCanonicalFrameGraph(g, roleHandles))
		return false;

	std::vector<AliasRequest> aliasReqs;
	aliasReqs.reserve(reqs.size());
	out.requestAttachmentIndices.reserve(reqs.size());

	for (const FrameAttachmentMemoryReq& req : reqs)
	{
		const size_t roleIdx = static_cast<size_t>(req.role);
		if (req.role == FrameResourceRole::Persistent || roleIdx >= kFrameResourceRoleCount)
			continue;
		const ResourceHandle h = roleHandles[roleIdx];
		if (h == kInvalidHandle)
			continue;
		const Resource& res = g.resource(h);
		if (res.firstUse == kInvalidHandle || res.lastUse == kInvalidHandle)
			continue;

		AliasRequest ar;
		ar.size = req.size;
		ar.alignment = req.alignment;
		ar.memoryTypeBits = req.memoryTypeBits;
		ar.first = res.firstUse;
		ar.last = res.lastUse;
		aliasReqs.push_back(ar);
		out.requestAttachmentIndices.push_back(req.attachmentIndex);
		out.separateBytes += req.size;
	}

	if (aliasReqs.empty())
		return true;

	out.blocks = planMemoryAliases(aliasReqs);
	for (const AliasBlock& b : out.blocks)
		out.aliasedBytes += b.size;
	return true;
}

} // namespace rg

#endif // DF3_RENDER_VULKAN_VK_FRAME_PLAN_H
