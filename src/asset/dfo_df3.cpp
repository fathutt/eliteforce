/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "dfo_df3.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <utility>

namespace dfo_df3
{

namespace
{

struct Writer
{
	std::vector<uint8_t> b;

	void U8(uint8_t v) { b.push_back(v); }
	void U16(uint16_t v)
	{
		U8((uint8_t)(v & 0xFFu));
		U8((uint8_t)((v >> 8) & 0xFFu));
	}
	void U32(uint32_t v)
	{
		U16((uint16_t)(v & 0xFFFFu));
		U16((uint16_t)((v >> 16) & 0xFFFFu));
	}
	void I32(int32_t v) { U32((uint32_t)v); }
	void F32(float f)
	{
		uint32_t v = 0;
		std::memcpy(&v, &f, 4);
		U32(v);
	}
	void Pad()
	{
		while (b.size() & 3u)
			U8(0);
	}
	void Str(const std::string& s)
	{
		U16((uint16_t)s.size());
		b.insert(b.end(), s.begin(), s.end());
		Pad();
	}
};

struct Reader
{
	const uint8_t* p = nullptr;
	size_t size = 0;
	size_t at = 0;
	bool bad = false;

	Reader(const uint8_t* data, size_t n) : p(data), size(n) {}

	bool Has(size_t n)
	{
		if (bad || n > size - at)
		{
			bad = true;
			return false;
		}
		return true;
	}
	uint8_t U8()
	{
		if (!Has(1))
			return 0;
		return p[at++];
	}
	uint16_t U16()
	{
		if (!Has(2))
			return 0;
		const uint16_t v = (uint16_t)(p[at] | ((uint16_t)p[at + 1] << 8));
		at += 2;
		return v;
	}
	uint32_t U32()
	{
		const uint32_t lo = U16();
		return lo | ((uint32_t)U16() << 16);
	}
	int32_t I32() { return (int32_t)U32(); }
	float F32()
	{
		const uint32_t v = U32();
		float f = 0.0f;
		std::memcpy(&f, &v, 4);
		return f;
	}
	void Pad()
	{
		while ((at & 3u) && !bad)
			U8();
	}
	std::string Str(uint32_t maxLen)
	{
		const uint16_t n = U16();
		if (bad || n > maxLen || !Has(n))
		{
			bad = true;
			return std::string();
		}
		std::string s((const char*)p + at, n);
		at += n;
		Pad();
		return s;
	}
	uint32_t Count(size_t each, uint32_t limit)
	{
		const uint32_t n = U32();
		if (bad || n > limit || (size_t)n > (size - at) / (each ? each : 1))
		{
			bad = true;
			return 0;
		}
		return n;
	}
	bool AtEnd() const { return !bad && at == size; }
};

bool FiniteAll(const float* p, size_t n)
{
	for (size_t i = 0; i < n; ++i)
	{
		if (!std::isfinite(p[i]))
			return false;
	}
	return true;
}

bool ValidWeightCount(uint8_t wc)
{
	return wc == 0 || wc == 1 || wc == 2 || wc == 4;
}

std::vector<uint8_t> EncodeSkin(const SkinData& skin)
{
	Writer w;
	w.U32(kSkinVersion);
	const uint32_t ibmCount = (uint32_t)(skin.inverseBindMatrices.size() / 16);
	w.U32(ibmCount);
	for (float f : skin.inverseBindMatrices)
		w.F32(f);
	w.U32((uint32_t)skin.geosets.size());
	for (const auto& gs : skin.geosets)
	{
		w.U32((uint32_t)gs.size());
		for (const MeshSkin& ms : gs)
		{
			w.U32((uint32_t)ms.weightCount);
			if (ms.weightCount == 0)
				continue;
			const uint32_t nv = (uint32_t)(ms.joints.size() / ms.weightCount);
			w.U32(nv);
			for (uint16_t j : ms.joints)
				w.U16(j);
			w.Pad();
			for (float wt : ms.weights)
				w.F32(wt);
		}
	}
	return w.b;
}

bool DecodeSkin(const uint8_t* data, size_t size, const DfoAsset& dfo, SkinData& out, std::string& err)
{
	out = SkinData();
	Reader r(data, size);
	const uint32_t version = r.U32();
	if (r.bad)
		return err = "SKIN chunk truncated", false;
	if (version != kSkinVersion)
		return err = "SKIN chunk version " + std::to_string(version) + " is not supported", false;

	const uint32_t ibmCount = r.Count(64, DF2DFO_MAX_NODES);
	if (r.bad)
		return err = "SKIN inverse bind matrix count invalid", false;
	if (ibmCount != 0 && ibmCount != dfo.nodes.size())
		return err = "SKIN inverse bind matrix count does not match NODE count", false;
	out.inverseBindMatrices.resize((size_t)ibmCount * 16);
	for (float& f : out.inverseBindMatrices)
		f = r.F32();

	const uint32_t numGeos = r.Count(4, DF2DFO_MAX_GEOSETS);
	if (r.bad)
		return err = "SKIN geoset count invalid", false;
	if (numGeos != 0 && numGeos != dfo.geosets.size())
		return err = "SKIN geoset count does not match GEOS", false;
	out.geosets.resize(numGeos);
	for (uint32_t g = 0; g < numGeos && !r.bad; ++g)
	{
		const uint32_t numMeshes = r.Count(4, DF2DFO_MAX_MESHES);
		if (r.bad || numMeshes != dfo.geosets[g].size())
			return err = "SKIN mesh count does not match GEOS", false;
		out.geosets[g].resize(numMeshes);
		for (uint32_t m = 0; m < numMeshes && !r.bad; ++m)
		{
			MeshSkin& ms = out.geosets[g][m];
			const uint32_t wc = r.U32();
			if (r.bad || wc > 4 || !ValidWeightCount((uint8_t)wc))
				return err = "SKIN invalid weightCount " + std::to_string(wc), false;
			ms.weightCount = (uint8_t)wc;
			if (wc == 0)
				continue;
			const uint32_t nv = r.Count((size_t)wc * 6, DF2DFO_MAX_VERTICES);
			if (r.bad || nv != dfo.geosets[g][m].VertexCount())
				return err = "SKIN vertex count does not match GEOS mesh", false;
			const size_t total = (size_t)nv * wc;
			ms.joints.resize(total);
			for (uint16_t& j : ms.joints)
				j = r.U16();
			r.Pad();
			ms.weights.resize(total);
			for (float& wt : ms.weights)
				wt = r.F32();
		}
	}
	if (r.bad || !r.AtEnd())
		return err = "SKIN chunk truncated or has trailing bytes", false;
	return true;
}

std::vector<uint8_t> EncodeTangents(const TangentData& tang)
{
	Writer w;
	w.U32(kTangVersion);
	w.U32((uint32_t)tang.geosets.size());
	for (const auto& gs : tang.geosets)
	{
		w.U32((uint32_t)gs.size());
		for (const auto& mt : gs)
		{
			const uint32_t nv = (uint32_t)(mt.size() / 4);
			w.U32(nv);
			for (float f : mt)
				w.F32(f);
		}
	}
	return w.b;
}

bool DecodeTangents(const uint8_t* data, size_t size, const DfoAsset& dfo, TangentData& out, std::string& err)
{
	out = TangentData();
	Reader r(data, size);
	const uint32_t version = r.U32();
	if (r.bad)
		return err = "TANG chunk truncated", false;
	if (version != kTangVersion)
		return err = "TANG chunk version " + std::to_string(version) + " is not supported", false;

	const uint32_t numGeos = r.Count(4, DF2DFO_MAX_GEOSETS);
	if (r.bad || numGeos != dfo.geosets.size())
		return err = "TANG geoset count does not match GEOS", false;
	out.geosets.resize(numGeos);
	for (uint32_t g = 0; g < numGeos && !r.bad; ++g)
	{
		const uint32_t numMeshes = r.Count(4, DF2DFO_MAX_MESHES);
		if (r.bad || numMeshes != dfo.geosets[g].size())
			return err = "TANG mesh count does not match GEOS", false;
		out.geosets[g].resize(numMeshes);
		for (uint32_t m = 0; m < numMeshes && !r.bad; ++m)
		{
			const uint32_t nv = r.Count(16, DF2DFO_MAX_VERTICES);
			if (r.bad)
				return err = "TANG vertex count invalid", false;
			if (nv != 0 && nv != dfo.geosets[g][m].VertexCount())
				return err = "TANG vertex count does not match GEOS mesh", false;
			out.geosets[g][m].resize((size_t)nv * 4);
			for (float& f : out.geosets[g][m])
				f = r.F32();
		}
	}
	if (r.bad || !r.AtEnd())
		return err = "TANG chunk truncated or has trailing bytes", false;
	return true;
}

std::vector<uint8_t> EncodeSubtree(const SubtreeData& sub)
{
	Writer w;
	w.U32(kSubtVersion);
	w.U32((uint32_t)sub.nodes.size());
	for (const SubtreeNode& n : sub.nodes)
	{
		w.Str(n.name);
		w.I32(n.parent);
		w.U32(n.flags);
		w.I32(n.dominantNode);
	}
	return w.b;
}

bool DecodeSubtree(const uint8_t* data, size_t size, SubtreeData& out, std::string& err)
{
	out = SubtreeData();
	Reader r(data, size);
	const uint32_t version = r.U32();
	if (r.bad)
		return err = "SUBT chunk truncated", false;
	if (version != kSubtVersion)
		return err = "SUBT chunk version " + std::to_string(version) + " is not supported", false;

	const uint32_t count = r.Count(16, kMaxSubtreeNodes);
	if (r.bad)
		return err = "SUBT node count invalid", false;
	out.nodes.resize(count);
	for (uint32_t i = 0; i < count && !r.bad; ++i)
	{
		SubtreeNode& n = out.nodes[i];
		n.name = r.Str(kMaxStringBytes);
		n.parent = r.I32();
		n.flags = r.U32();
		n.dominantNode = r.I32();
	}
	if (r.bad || !r.AtEnd())
		return err = "SUBT chunk truncated or has trailing bytes", false;
	return true;
}

std::vector<uint8_t> EncodeSkeletonRef(const SkeletonRef& skel)
{
	Writer w;
	w.U32(kSkelVersion);
	w.Str(skel.name);
	w.F32(skel.scale);
	w.U32(skel.flags);
	w.U32((uint32_t)skel.nodeScales.size());
	for (float s : skel.nodeScales)
		w.F32(s);
	return w.b;
}

bool DecodeSkeletonRef(const uint8_t* data, size_t size, SkeletonRef& out, std::string& err)
{
	out = SkeletonRef();
	Reader r(data, size);
	const uint32_t version = r.U32();
	if (r.bad)
		return err = "SKEL chunk truncated", false;
	if (version != kSkelVersion)
		return err = "SKEL chunk version " + std::to_string(version) + " is not supported", false;

	out.name = r.Str(kMaxStringBytes);
	out.scale = r.F32();
	out.flags = r.U32();
	if (!r.bad && !r.AtEnd())
	{
		const uint32_t numScales = r.Count(4, DF2DFO_MAX_NODES);
		if (r.bad)
			return err = "SKEL nodeScales count invalid", false;
		out.nodeScales.resize(numScales);
		for (float& s : out.nodeScales)
			s = r.F32();
	}
	if (r.bad || !r.AtEnd())
		return err = "SKEL chunk truncated or has trailing bytes", false;
	return true;
}

std::vector<uint8_t> EncodeVariants(const VariantData& vars)
{
	Writer w;
	w.U32(kVarsVersion);
	w.U32((uint32_t)vars.variants.size());
	for (const VariantDef& v : vars.variants)
	{
		w.Str(v.name);
		w.U32((uint32_t)v.materials.size());
		for (const VariantMaterialOverride& m : v.materials)
		{
			w.U32(m.mesh);
			w.U32(m.surface);
			w.I32(m.material);
		}
		w.U32((uint32_t)v.hiddenSubtrees.size());
		for (uint32_t sub : v.hiddenSubtrees)
			w.U32(sub);
	}
	return w.b;
}

bool DecodeVariants(const uint8_t* data, size_t size, VariantData& out, std::string& err)
{
	out = VariantData();
	Reader r(data, size);
	const uint32_t version = r.U32();
	if (r.bad)
		return err = "VARS chunk truncated", false;
	if (version != kVarsVersion)
		return err = "VARS chunk version " + std::to_string(version) + " is not supported", false;

	const uint32_t numVars = r.Count(12, kMaxVariants);
	if (r.bad)
		return err = "VARS variant count invalid", false;
	out.variants.resize(numVars);
	for (uint32_t i = 0; i < numVars && !r.bad; ++i)
	{
		VariantDef& v = out.variants[i];
		v.name = r.Str(kMaxStringBytes);
		const uint32_t numMats = r.Count(12, kMaxVariantOverrides);
		if (r.bad)
			return err = "VARS material override count invalid", false;
		v.materials.resize(numMats);
		for (uint32_t k = 0; k < numMats && !r.bad; ++k)
		{
			v.materials[k].mesh = r.U32();
			v.materials[k].surface = r.U32();
			v.materials[k].material = r.I32();
		}
		const uint32_t numHidden = r.Count(4, kMaxSubtreeNodes);
		if (r.bad)
			return err = "VARS hidden subtree count invalid", false;
		v.hiddenSubtrees.resize(numHidden);
		for (uint32_t k = 0; k < numHidden && !r.bad; ++k)
			v.hiddenSubtrees[k] = r.U32();
	}
	if (r.bad || !r.AtEnd())
		return err = "VARS chunk truncated or has trailing bytes", false;
	return true;
}

std::vector<uint8_t> EncodeClipMeta(const ClipMeta& cm)
{
	Writer w;
	const bool v2 = cm.hasTotalDelta || !cm.frameMeta.empty();
	w.U32(v2 ? kClipVersionFrameMeta : kClipVersion);
	w.I32(cm.loopFrame);
	w.U32(cm.flags);
	w.U32((uint32_t)cm.notes.size());
	for (const ClipNote& note : cm.notes)
	{
		w.F32(note.time);
		w.Str(note.text);
	}
	if (v2)
	{
		w.F32(cm.totalDelta[0]);
		w.F32(cm.totalDelta[1]);
		w.F32(cm.totalDelta[2]);
		w.U32((uint32_t)cm.frameMeta.size());
		for (const ClipFrameMeta& fm : cm.frameMeta)
		{
			w.F32(fm.boundsMin[0]);
			w.F32(fm.boundsMin[1]);
			w.F32(fm.boundsMin[2]);
			w.F32(fm.boundsMax[0]);
			w.F32(fm.boundsMax[1]);
			w.F32(fm.boundsMax[2]);
			w.F32(fm.radius);
			w.F32(fm.delta[0]);
			w.F32(fm.delta[1]);
			w.F32(fm.delta[2]);
		}
	}
	return w.b;
}

bool DecodeClipMeta(const uint8_t* data, size_t size, ClipMeta& out, std::string& err)
{
	out = ClipMeta();
	Reader r(data, size);
	const uint32_t version = r.U32();
	if (r.bad)
		return err = "DF3C chunk truncated", false;
	if (version != kClipVersion && version != kClipVersionFrameMeta)
		return err = "DF3C chunk version " + std::to_string(version) + " is not supported", false;

	out.loopFrame = r.I32();
	out.flags = r.U32();
	const uint32_t numNotes = r.Count(8, kMaxClipNotes);
	if (r.bad)
		return err = "DF3C note count invalid", false;
	out.notes.resize(numNotes);
	for (uint32_t i = 0; i < numNotes && !r.bad; ++i)
	{
		out.notes[i].time = r.F32();
		out.notes[i].text = r.Str(kMaxStringBytes);
	}
	if (version == kClipVersionFrameMeta && !r.bad)
	{
		out.totalDelta[0] = r.F32();
		out.totalDelta[1] = r.F32();
		out.totalDelta[2] = r.F32();
		out.hasTotalDelta = true;
		const uint32_t numFrames = r.Count(40, kMaxClipFrames);
		if (r.bad)
			return err = "DF3C frameMeta count invalid", false;
		out.frameMeta.resize(numFrames);
		for (uint32_t i = 0; i < numFrames && !r.bad; ++i)
		{
			ClipFrameMeta& fm = out.frameMeta[i];
			fm.boundsMin[0] = r.F32();
			fm.boundsMin[1] = r.F32();
			fm.boundsMin[2] = r.F32();
			fm.boundsMax[0] = r.F32();
			fm.boundsMax[1] = r.F32();
			fm.boundsMax[2] = r.F32();
			fm.radius = r.F32();
			fm.delta[0] = r.F32();
			fm.delta[1] = r.F32();
			fm.delta[2] = r.F32();
		}
	}
	if (r.bad || !r.AtEnd())
		return err = "DF3C chunk truncated or has trailing bytes", false;
	return true;
}

std::vector<uint8_t> EncodeMorphs(const MorphData& md)
{
	Writer w;
	w.U32(kMrphVersion);
	w.U32((uint32_t)md.geosets.size());
	for (const auto& gs : md.geosets)
	{
		w.U32((uint32_t)gs.size());
		for (const MeshMorphs& mm : gs)
		{
			w.U32((uint32_t)mm.targets.size());
			for (const MorphTarget& mt : mm.targets)
			{
				w.Str(mt.name);
				w.F32(mt.defaultWeight);
				w.U32((uint32_t)mt.deltas.size());
				for (const MorphDelta& d : mt.deltas)
				{
					w.U32(d.vertex);
					w.F32(d.dp[0]);
					w.F32(d.dp[1]);
					w.F32(d.dp[2]);
					w.F32(d.dn[0]);
					w.F32(d.dn[1]);
					w.F32(d.dn[2]);
				}
			}
		}
	}
	return w.b;
}

bool DecodeMorphs(const uint8_t* data, size_t size, const DfoAsset& dfo, MorphData& out, std::string& err)
{
	out = MorphData();
	Reader r(data, size);
	const uint32_t version = r.U32();
	if (r.bad)
		return err = "MRPH chunk truncated", false;
	if (version != kMrphVersion)
		return err = "MRPH chunk version " + std::to_string(version) + " is not supported", false;

	const uint32_t numGeosets = r.U32();
	if (r.bad || numGeosets != dfo.geosets.size())
		return err = "MRPH geoset count does not match GEOS", false;

	out.geosets.resize(numGeosets);
	for (uint32_t g = 0; g < numGeosets; ++g)
	{
		const uint32_t numMeshes = r.U32();
		if (r.bad || numMeshes != dfo.geosets[g].size())
			return err = "MRPH mesh count does not match GEOS", false;
		out.geosets[g].resize(numMeshes);
		for (uint32_t m = 0; m < numMeshes; ++m)
		{
			const size_t nv = dfo.geosets[g][m].VertexCount();
			const uint32_t numTargets = r.Count(10, kMaxMorphTargetsPerMesh);
			if (r.bad)
				return err = "MRPH target count invalid", false;
			auto& targets = out.geosets[g][m].targets;
			targets.resize(numTargets);
			for (uint32_t t = 0; t < numTargets && !r.bad; ++t)
			{
				MorphTarget& mt = targets[t];
				mt.name = r.Str(kMaxStringBytes);
				mt.defaultWeight = r.F32();
				const uint32_t numDeltas = r.Count(28, nv);
				if (r.bad)
					return err = "MRPH delta count invalid or exceeds vertex count", false;
				mt.deltas.resize(numDeltas);
				for (uint32_t k = 0; k < numDeltas && !r.bad; ++k)
				{
					MorphDelta& d = mt.deltas[k];
					d.vertex = r.U32();
					d.dp[0] = r.F32();
					d.dp[1] = r.F32();
					d.dp[2] = r.F32();
					d.dn[0] = r.F32();
					d.dn[1] = r.F32();
					d.dn[2] = r.F32();
				}
			}
		}
	}
	if (r.bad || !r.AtEnd())
		return err = "MRPH chunk truncated or has trailing bytes", false;
	return true;
}

} // namespace

void InitModelDefaults(DfoAsset& dfo)
{
	dfo = DfoAsset();
	dfo.profile = kProfile;
	dfo.profileRev = kProfileRev;
	dfo.metresPerUnit = kMetresPerUnit;
	dfo.upAxis = kUpAxis;
	dfo.forwardAxis = kForwardAxis;
	dfo.rightAxis = kRightAxis;
	dfo.bClip = false;
}

void InitClipDefaults(DfoAsset& dfo)
{
	InitModelDefaults(dfo);
	dfo.bClip = true;
}

bool IsDf3Chunk(uint32_t id)
{
	return id == kChunkSkin || id == kChunkTang || id == kChunkSubt || id == kChunkSkel || id == kChunkClip ||
		   id == kChunkVars || id == kChunkMrph;
}

bool ValidateExtension(const DfoAsset& dfo, const Extension& ext, std::string& err)
{
	const int32_t numNodes = (int32_t)dfo.nodes.size();

	// 1. SKIN
	if (!ext.skin.Empty())
	{
		if (dfo.bClip)
			return err = "SKIN chunk is not valid in a clip .dfo", false;
		const size_t ibmFloats = ext.skin.inverseBindMatrices.size();
		if (ibmFloats != 0)
		{
			if (ibmFloats != dfo.nodes.size() * 16)
				return err = "SKIN inverse bind matrix count does not match NODE count", false;
			if (!FiniteAll(ext.skin.inverseBindMatrices.data(), ibmFloats))
				return err = "SKIN inverse bind matrix contains NaN/Inf", false;
		}
		if (!ext.skin.geosets.empty())
		{
			if (ext.skin.geosets.size() != dfo.geosets.size())
				return err = "SKIN geoset count does not match GEOS", false;
			for (size_t g = 0; g < ext.skin.geosets.size(); ++g)
			{
				if (ext.skin.geosets[g].size() != dfo.geosets[g].size())
					return err = "SKIN mesh count does not match GEOS", false;
				for (size_t m = 0; m < ext.skin.geosets[g].size(); ++m)
				{
					const MeshSkin& ms = ext.skin.geosets[g][m];
					const size_t nv = dfo.geosets[g][m].VertexCount();
					if (!ValidWeightCount(ms.weightCount))
						return err = "SKIN weightCount must be 0, 1, 2, or 4", false;
					if (ms.weightCount == 0)
					{
						if (!ms.joints.empty() || !ms.weights.empty())
							return err = "SKIN unskinned mesh carries joint/weight data", false;
						continue;
					}
					if (numNodes <= 0)
						return err = "SKIN skinned mesh has no skeleton NODEs", false;
					const size_t expected = nv * ms.weightCount;
					if (ms.joints.size() != expected || ms.weights.size() != expected)
						return err = "SKIN joint/weight array length disagrees with mesh vertex count", false;
					for (size_t v = 0; v < nv; ++v)
					{
						float sum = 0.0f;
						for (uint8_t k = 0; k < ms.weightCount; ++k)
						{
							const size_t idx = v * ms.weightCount + k;
							const uint16_t j = ms.joints[idx];
							const float wt = ms.weights[idx];
							if ((int32_t)j >= numNodes)
								return err = "SKIN joint index out of NODE range", false;
							if (!std::isfinite(wt) || wt < 0.0f)
								return err = "SKIN weight is negative or non-finite", false;
							sum += wt;
						}
						if (std::fabs(sum - 1.0f) > 1e-2f)
							return err = "SKIN vertex weights do not sum to 1.0", false;
					}
				}
			}
		}
	}

	// 2. TANG
	if (!ext.tangents.Empty())
	{
		if (dfo.bClip)
			return err = "TANG chunk is not valid in a clip .dfo", false;
		if (ext.tangents.geosets.size() != dfo.geosets.size())
			return err = "TANG geoset count does not match GEOS", false;
		for (size_t g = 0; g < ext.tangents.geosets.size(); ++g)
		{
			if (ext.tangents.geosets[g].size() != dfo.geosets[g].size())
				return err = "TANG mesh count does not match GEOS", false;
			for (size_t m = 0; m < ext.tangents.geosets[g].size(); ++m)
			{
				const auto& mt = ext.tangents.geosets[g][m];
				if (mt.empty())
					continue;
				const size_t nv = dfo.geosets[g][m].VertexCount();
				if (mt.size() != nv * 4)
					return err = "TANG array length disagrees with mesh vertex count", false;
				if (!FiniteAll(mt.data(), mt.size()))
					return err = "TANG contains NaN/Inf", false;
				for (size_t v = 0; v < nv; ++v)
				{
					const float sign = mt[v * 4 + 3];
					if (std::fabs(std::fabs(sign) - 1.0f) > 1e-3f)
						return err = "TANG handedness sign must be +1 or -1", false;
				}
			}
		}
	}

	// 3. SUBT
	if (!ext.subtree.Empty())
	{
		if (dfo.bClip)
			return err = "SUBT chunk is not valid in a clip .dfo", false;
		if (ext.subtree.nodes.size() > kMaxSubtreeNodes)
			return err = "SUBT exceeds kMaxSubtreeNodes", false;
		const int32_t subCount = (int32_t)ext.subtree.nodes.size();
		for (int32_t i = 0; i < subCount; ++i)
		{
			const SubtreeNode& n = ext.subtree.nodes[(size_t)i];
			if (n.name.empty() || n.name.size() > kMaxStringBytes)
				return err = "SUBT node has empty or oversized name", false;
			if (n.parent < -1 || n.parent >= subCount || n.parent == i)
				return err = "SUBT node parent out of range", false;
			if ((n.flags & ~kSubtKnownFlags) != 0)
			{
				char msg[96];
				std::snprintf(msg, sizeof(msg), "SUBT node carries unknown flag bits 0x%X",
							  n.flags & ~kSubtKnownFlags);
				return err = msg, false;
			}
			if (n.dominantNode < -1 || n.dominantNode >= numNodes)
				return err = "SUBT dominantNode out of NODE range", false;
		}
		for (int32_t i = 0; i < subCount; ++i)
		{
			int32_t p = ext.subtree.nodes[(size_t)i].parent;
			for (int32_t steps = 0; p >= 0; ++steps)
			{
				if (steps > subCount)
					return err = "SUBT hierarchy contains a cycle", false;
				p = ext.subtree.nodes[(size_t)p].parent;
			}
		}
	}

	// 4. SKEL
	if (!ext.skeleton.Empty())
	{
		if (ext.skeleton.name.size() > kMaxStringBytes)
			return err = "SKEL name too long", false;
		if (!std::isfinite(ext.skeleton.scale) || ext.skeleton.scale <= 0.0f)
			return err = "SKEL scale must be finite and > 0", false;
		if ((ext.skeleton.flags & ~kSkelKnownFlags) != 0)
		{
			char msg[96];
			std::snprintf(msg, sizeof(msg), "SKEL carries unknown flag bits 0x%X",
						  ext.skeleton.flags & ~kSkelKnownFlags);
			return err = msg, false;
		}
		if (!ext.skeleton.nodeScales.empty())
		{
			if (ext.skeleton.nodeScales.size() != dfo.nodes.size())
				return err = "SKEL nodeScales count does not match NODE count", false;
			for (float s : ext.skeleton.nodeScales)
			{
				if (!std::isfinite(s) || s <= 0.0f)
					return err = "SKEL nodeScale must be finite and > 0", false;
			}
		}
	}

	// 5. DF3C
	if (!ext.clipMeta.Empty())
	{
		if (!dfo.bClip)
			return err = "DF3C chunk is only valid in a clip .dfo", false;
		if (ext.clipMeta.loopFrame < -1)
			return err = "DF3C loopFrame must be >= -1", false;
		if ((ext.clipMeta.flags & ~kClipKnownFlags) != 0)
		{
			char msg[96];
			std::snprintf(msg, sizeof(msg), "DF3C carries unknown flag bits 0x%X",
						  ext.clipMeta.flags & ~kClipKnownFlags);
			return err = msg, false;
		}
		if (ext.clipMeta.notes.size() > kMaxClipNotes)
			return err = "DF3C exceeds kMaxClipNotes", false;
		for (const ClipNote& note : ext.clipMeta.notes)
		{
			if (!std::isfinite(note.time) || note.time < 0.0f)
				return err = "DF3C note time must be finite and >= 0", false;
			if (note.text.empty() || note.text.size() > kMaxStringBytes)
				return err = "DF3C note text is empty or too long", false;
		}
		if (ext.clipMeta.hasTotalDelta)
		{
			for (float v : ext.clipMeta.totalDelta)
			{
				if (!std::isfinite(v))
					return err = "DF3C totalDelta must be finite", false;
			}
		}
		if (ext.clipMeta.frameMeta.size() > kMaxClipFrames)
			return err = "DF3C exceeds kMaxClipFrames", false;
		if (!ext.clipMeta.frameMeta.empty() && dfo.clip.frames > 0 &&
			ext.clipMeta.frameMeta.size() != dfo.clip.frames)
		{
			return err = "DF3C frameMeta count does not match clip frame count", false;
		}
		for (const ClipFrameMeta& fm : ext.clipMeta.frameMeta)
		{
			for (float v : fm.boundsMin)
				if (!std::isfinite(v))
					return err = "DF3C frame boundsMin must be finite", false;
			for (float v : fm.boundsMax)
				if (!std::isfinite(v))
					return err = "DF3C frame boundsMax must be finite", false;
			if (!std::isfinite(fm.radius) || fm.radius < 0.0f)
				return err = "DF3C frame radius must be finite and >= 0", false;
			for (float v : fm.delta)
				if (!std::isfinite(v))
					return err = "DF3C frame delta must be finite", false;
		}
	}

	// 6. VARS
	if (!ext.variants.Empty())
	{
		if (dfo.bClip)
			return err = "VARS chunk is not valid in a clip .dfo", false;
		if (ext.variants.variants.size() > kMaxVariants)
			return err = "VARS exceeds kMaxVariants", false;
		const size_t meshSlots = dfo.geosets.empty() ? 0 : dfo.geosets[0].size();
		const size_t subCount = ext.subtree.nodes.size();
		const int32_t matCount = (int32_t)dfo.materials.size();
		for (size_t i = 0; i < ext.variants.variants.size(); ++i)
		{
			const VariantDef& v = ext.variants.variants[i];
			if (v.name.empty() || v.name.size() > kMaxStringBytes)
				return err = "VARS variant has empty or oversized name", false;
			if (v.materials.size() > kMaxVariantOverrides)
				return err = "VARS material override count exceeds ceiling", false;
			for (size_t j = 0; j < i; ++j)
			{
				if (v.name == ext.variants.variants[j].name)
					return err = "VARS contains duplicate variant name", false;
			}
			for (const VariantMaterialOverride& m : v.materials)
			{
				if (m.mesh >= meshSlots)
					return err = "VARS material override mesh index out of range", false;
				if (m.surface >= dfo.geosets[0][m.mesh].surfaces.size())
					return err = "VARS material override surface index out of range", false;
				if (m.material < -1 || m.material >= matCount)
					return err = "VARS material override material index out of range", false;
			}
			for (uint32_t sub : v.hiddenSubtrees)
			{
				if (sub >= subCount)
					return err = "VARS hidden subtree index out of SUBT range", false;
			}
		}
	}

	// 7. MRPH
	if (!ext.morphs.Empty())
	{
		if (dfo.bClip)
			return err = "MRPH chunk is not valid in a clip .dfo", false;
		if (ext.morphs.geosets.size() != dfo.geosets.size())
			return err = "MRPH geoset count does not match GEOS", false;
		for (size_t g = 0; g < ext.morphs.geosets.size(); ++g)
		{
			if (ext.morphs.geosets[g].size() != dfo.geosets[g].size())
				return err = "MRPH mesh count does not match GEOS", false;
			for (size_t m = 0; m < ext.morphs.geosets[g].size(); ++m)
			{
				const MeshMorphs& mm = ext.morphs.geosets[g][m];
				if (mm.targets.size() > kMaxMorphTargetsPerMesh)
					return err = "MRPH target count exceeds kMaxMorphTargetsPerMesh", false;
				const size_t nv = dfo.geosets[g][m].VertexCount();
				for (size_t ti = 0; ti < mm.targets.size(); ++ti)
				{
					const MorphTarget& mt = mm.targets[ti];
					if (mt.name.empty() || mt.name.size() > kMaxStringBytes)
						return err = "MRPH target has empty or oversized name", false;
					if (!std::isfinite(mt.defaultWeight))
						return err = "MRPH target defaultWeight is non-finite", false;
					for (size_t tj = 0; tj < ti; ++tj)
					{
						if (mt.name == mm.targets[tj].name)
							return err = "MRPH contains duplicate target name in mesh", false;
					}
					for (size_t k = 0; k < mt.deltas.size(); ++k)
					{
						const MorphDelta& d = mt.deltas[k];
						if (d.vertex >= nv)
							return err = "MRPH delta vertex index out of range", false;
						if (k > 0 && d.vertex <= mt.deltas[k - 1].vertex)
							return err = "MRPH deltas must be strictly sorted by vertex index", false;
						if (!FiniteAll(d.dp, 3) || !FiniteAll(d.dn, 3))
							return err = "MRPH delta contains NaN/Inf", false;
					}
				}
			}
		}
	}

	return true;
}

bool Write(const DfoAsset& dfo, const Extension& ext, std::vector<uint8_t>& out, std::string& err)
{
	if (dfo.profile != kProfile || dfo.profileRev == 0 || dfo.profileRev > kProfileRev)
		return err = "dfo_df3::Write requires profile `DF3` rev 1", false;
	if (!ValidateExtension(dfo, ext, err))
		return false;

	DfoAsset copy = dfo;
	// Strip any stale DF3 chunks before appending fresh encodings; keep all other
	// unknown chunks (e.g. DF1/DF2 cross-project chunks) verbatim.
	std::vector<std::pair<uint32_t, std::vector<uint8_t>>> preserved;
	preserved.reserve(copy.unknown.size() + 6);
	for (auto& u : copy.unknown)
	{
		if (!IsDf3Chunk(u.first))
			preserved.push_back(std::move(u));
	}
	if (!ext.skin.Empty())
		preserved.emplace_back(kChunkSkin, EncodeSkin(ext.skin));
	if (!ext.tangents.Empty())
		preserved.emplace_back(kChunkTang, EncodeTangents(ext.tangents));
	if (!ext.subtree.Empty())
		preserved.emplace_back(kChunkSubt, EncodeSubtree(ext.subtree));
	if (!ext.skeleton.Empty())
		preserved.emplace_back(kChunkSkel, EncodeSkeletonRef(ext.skeleton));
	if (!ext.clipMeta.Empty())
		preserved.emplace_back(kChunkClip, EncodeClipMeta(ext.clipMeta));
	if (!ext.variants.Empty())
		preserved.emplace_back(kChunkVars, EncodeVariants(ext.variants));
	if (!ext.morphs.Empty())
		preserved.emplace_back(kChunkMrph, EncodeMorphs(ext.morphs));
	copy.unknown.swap(preserved);

	return df2Dfo_Write(copy, out, err);
}

bool Read(const uint8_t* pData, size_t size, DfoAsset& dfo, Extension& ext, std::vector<std::string>& warnings,
		  std::string& err, const char* sourceName)
{
	ext = Extension();
	warnings.clear();
	if (!df2Dfo_Read(pData, size, dfo, err, kProfile, kProfileRev))
		return false;

	bool seenSkin = false;
	bool seenTang = false;
	bool seenSubt = false;
	bool seenSkel = false;
	bool seenClip = false;
	bool seenVars = false;
	bool seenMrph = false;

	std::vector<std::pair<uint32_t, std::vector<uint8_t>>> remaining;
	for (auto& u : dfo.unknown)
	{
		const uint32_t id = u.first;
		const auto& payload = u.second;
		if (id == kChunkSkin)
		{
			if (seenSkin)
				return err = "duplicate SKIN chunk", false;
			seenSkin = true;
			if (!DecodeSkin(payload.data(), payload.size(), dfo, ext.skin, err))
				return false;
		}
		else if (id == kChunkTang)
		{
			if (seenTang)
				return err = "duplicate TANG chunk", false;
			seenTang = true;
			if (!DecodeTangents(payload.data(), payload.size(), dfo, ext.tangents, err))
				return false;
		}
		else if (id == kChunkSubt)
		{
			if (seenSubt)
				return err = "duplicate SUBT chunk", false;
			seenSubt = true;
			if (!DecodeSubtree(payload.data(), payload.size(), ext.subtree, err))
				return false;
		}
		else if (id == kChunkSkel)
		{
			if (seenSkel)
				return err = "duplicate SKEL chunk", false;
			seenSkel = true;
			if (!DecodeSkeletonRef(payload.data(), payload.size(), ext.skeleton, err))
				return false;
		}
		else if (id == kChunkClip)
		{
			if (seenClip)
				return err = "duplicate DF3C chunk", false;
			seenClip = true;
			if (!DecodeClipMeta(payload.data(), payload.size(), ext.clipMeta, err))
				return false;
		}
		else if (id == kChunkVars)
		{
			if (seenVars)
				return err = "duplicate VARS chunk", false;
			seenVars = true;
			if (!DecodeVariants(payload.data(), payload.size(), ext.variants, err))
				return false;
		}
		else if (id == kChunkMrph)
		{
			if (seenMrph)
				return err = "duplicate MRPH chunk", false;
			seenMrph = true;
			if (!DecodeMorphs(payload.data(), payload.size(), dfo, ext.morphs, err))
				return false;
		}
		else
		{
			char name[5];
			df2Dfo_ChunkName(id, name);
			std::string warn = "dfo ";
			if (sourceName && *sourceName)
			{
				warn += sourceName;
				warn += ": ";
			}
			warn += "skipping unknown chunk '";
			warn += name;
			warn += "' (" + std::to_string(payload.size()) + " bytes)";
			warnings.push_back(std::move(warn));
			remaining.push_back(std::move(u));
		}
	}
	dfo.unknown.swap(remaining);

	return ValidateExtension(dfo, ext, err);
}

bool ReadInfo(const uint8_t* pData, size_t size, uint32_t& compilerVersion, uint64_t& sourceHash)
{
	return df2Dfo_ReadInfo(pData, size, compilerVersion, sourceHash, kProfile, kProfileRev);
}

} // namespace dfo_df3
