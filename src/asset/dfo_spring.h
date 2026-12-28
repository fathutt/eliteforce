/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_ASSET_DFO_SPRING_H
#define DF3_ASSET_DFO_SPRING_H

// PHY-10: Lightweight client-side cosmetic spring/Verlet secondary bone solver
// for humanoid tails (ltail/rtail) and multi-bone cloaks/cloth/skirt/lekku chains.
// Uses a 120 Hz fixed-substep Verlet integrator with entity motion inertia,
// cone limits, body capsule push-out, and teleport snapping.
// Zero engine/Vulkan dependencies; strictly cosmetic (excluded from save/replay).

#include "dfo_anim.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

namespace dfo_anim
{

struct SpringParams
{
	float stiffness = 42.0f;       // Rest-pose spring pull (1/s^2)
	float damping = 6.5f;          // Exponential velocity damping (1/s)
	float gravityUnits = 386.0f;   // Real-world ~9.81 m/s^2 in DF3 units (inches)
	float gravityScale = 0.45f;    // Fraction of gravity applied to cloth/tails
	float inertiaScale = 0.85f;    // Coupling to character world movement
	float maxAngleRad = 0.82f;     // Cone limit around animated bone direction (~47 deg)
	float virtualTipLen = 10.0f;   // Virtual tip length for leaf spring bones (ltail/rtail)
	float teleportDist = 120.0f;   // Snap cleanly when entity teleports > 120 u (~3 m)
};

class SpringBoneSolver
{
public:
	void Reset()
	{
		chains_.clear();
		colliders_.clear();
		pendingMoveWorld_[0] = pendingMoveWorld_[1] = pendingMoveWorld_[2] = 0.0f;
		hasPrevEntity_ = false;
		substepAccum_ = 0.0f;
	}

	void ResetPose()
	{
		for (Chain& c : chains_)
		{
			c.initialized = false;
		}
		pendingMoveWorld_[0] = pendingMoveWorld_[1] = pendingMoveWorld_[2] = 0.0f;
		hasPrevEntity_ = false;
		substepAccum_ = 0.0f;
	}

	bool HasChains() const { return !chains_.empty(); }
	size_t ChainCount() const { return chains_.size(); }
	size_t ColliderCount() const { return colliders_.size(); }

	// Discover spring bone chains and body capsule colliders from skeleton naming.
	void Init(const Skeleton& skel, const SpringParams& params = SpringParams{})
	{
		Reset();
		params_ = params;
		const size_t n = skel.BoneCount();
		if (n == 0)
			return;

		std::vector<uint8_t> isSpring(n, 0);
		std::vector<std::vector<int>> children(n);
		for (size_t i = 0; i < n; ++i)
		{
			const int p = skel.nodes[i].parent;
			if (p >= 0 && (size_t)p < n)
				children[(size_t)p].push_back((int)i);
			if (IsSpringBoneName(skel.nodes[i].name))
				isSpring[i] = 1;
		}

		// Build root-to-tip chains starting from every spring bone whose parent is NOT a spring bone.
		for (size_t i = 0; i < n; ++i)
		{
			if (!isSpring[i])
				continue;
			const int p = skel.nodes[i].parent;
			if (p >= 0 && (size_t)p < n && isSpring[(size_t)p])
				continue;

			Chain chain;
			chain.isTail = IsSingleTailName(skel.nodes[i].name);
			chain.maxAngleRad = chain.isTail ? std::min(params_.maxAngleRad, 0.72f) : params_.maxAngleRad;
			chain.stiffness = chain.isTail ? (params_.stiffness * 1.35f) : params_.stiffness;

			// Follow linear spring child chain (or branch per direct spring child).
			int cur = (int)i;
			while (cur >= 0)
			{
				chain.bones.push_back(cur);
				int nextSpring = -1;
				for (int ch : children[(size_t)cur])
				{
					if (isSpring[(size_t)ch])
					{
						nextSpring = ch;
						break;
					}
				}
				cur = nextSpring;
			}

			// Compute local tip direction & segment lengths from rest pose.
			std::vector<BonePose> restLocal;
			std::vector<Mat3x4> restWorld;
			FillRestPose(skel, restLocal);
			ComputeWorldMatrices(skel, restLocal, restWorld);

			const size_t bCount = chain.bones.size();
			chain.segLengths.resize(bCount, params_.virtualTipLen);
			chain.tipLocalDir[0] = 0.0f;
			chain.tipLocalDir[1] = -0.25f;
			chain.tipLocalDir[2] = -0.968f;
			for (size_t k = 0; k < bCount; ++k)
			{
				const int b = chain.bones[k];
				float p0[3] = { restWorld[(size_t)b].m[3], restWorld[(size_t)b].m[7], restWorld[(size_t)b].m[11] };
				if (k + 1 < bCount)
				{
					const int nb = chain.bones[k + 1];
					float p1[3] = { restWorld[(size_t)nb].m[3], restWorld[(size_t)nb].m[7], restWorld[(size_t)nb].m[11] };
					const float d[3] = { p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2] };
					const float len = Len3(d);
					chain.segLengths[k] = (len > 0.5f) ? len : 6.0f;
				}
				else
				{
					// Leaf bone: derive natural local axis from its offset relative to parent.
					float dirModel[3] = { 0.0f, -0.2f, -1.0f };
					if (k > 0)
					{
						const int pb = chain.bones[k - 1];
						dirModel[0] = p0[0] - restWorld[(size_t)pb].m[3];
						dirModel[1] = p0[1] - restWorld[(size_t)pb].m[7];
						dirModel[2] = p0[2] - restWorld[(size_t)pb].m[11];
					}
					else if (skel.nodes[(size_t)b].parent >= 0)
					{
						const int pb = skel.nodes[(size_t)b].parent;
						dirModel[0] = p0[0] - restWorld[(size_t)pb].m[3];
						dirModel[1] = p0[1] - restWorld[(size_t)pb].m[7];
						dirModel[2] = p0[2] - restWorld[(size_t)pb].m[11];
					}
					if (Len3(dirModel) < 0.25f)
					{
						dirModel[0] = 0.0f; dirModel[1] = -0.25f; dirModel[2] = -0.968f;
					}
					Normalize3(dirModel);
					// Express direction in bone's rest local frame (transpose of 3x3 rotation).
					InvRotate3x4(restWorld[(size_t)b], dirModel, chain.tipLocalDir);
					Normalize3(chain.tipLocalDir);
					chain.segLengths[k] = chain.isTail ? params_.virtualTipLen : (params_.virtualTipLen * 0.85f);
				}
			}

			// Allocate particles: bCount + 1 (node 0 = root bone pivot, node bCount = leaf virtual tip).
			chain.curPos.assign(bCount + 1, Vec3{});
			chain.prevPos.assign(bCount + 1, Vec3{});
			chain.restPos.assign(bCount + 1, Vec3{});
			chains_.push_back(std::move(chain));
		}

		// Auto-resolve humanoid capsule colliders so tails/cloaks never clip through thighs/torso.
		auto findAny = [&](std::initializer_list<const char*> names) -> int {
			for (const char* name : names)
			{
				const int idx = skel.FindBone(name);
				if (idx >= 0)
					return idx;
			}
			return -1;
		};
		auto addCap = [&](std::initializer_list<const char*> aNames,
		                  std::initializer_list<const char*> bNames,
		                  float radius) {
			const int ba = findAny(aNames);
			const int bb = findAny(bNames);
			if (ba >= 0 && bb >= 0 && ba != bb)
			{
				colliders_.push_back({ ba, bb, radius });
			}
		};
		addCap({ "Hips", "pelvis", "Bip01 Pelvis" }, { "Spine2", "thoracic", "Bip01 Spine2", "Bip01 Spine1" }, 7.2f);
		addCap({ "LeftUpLeg", "lfemuryz", "Bip01 L Thigh" }, { "LeftLeg", "ltibia", "Bip01 L Calf" }, 5.0f);
		addCap({ "RightUpLeg", "rfemuryz", "Bip01 R Thigh" }, { "RightLeg", "rtibia", "Bip01 R Calf" }, 5.0f);
		const int head = findAny({ "Head", "cranium", "Bip01 Head" });
		if (head >= 0)
		{
			colliders_.push_back({ head, head, 5.2f });
		}
	}

	// Step spring chains in model space and update affected entries of `worldMatrices`
	// in-place (call after ComputeWorldMatrices and before ComputeSkinMatrices).
	// `entityOrigin` (3 floats) and `entityAxis` (9 floats: 3 orthonormal row vectors
	// forward/left/up in DF3 convention) are optional; pass nullptr if stationary.
	void Step(const Skeleton& skel,
	          std::vector<Mat3x4>& worldMatrices,
	          float dtSec,
	          const float* entityOrigin = nullptr,
	          const float* entityAxis = nullptr,
	          bool snap = false)
	{
		if (chains_.empty() || worldMatrices.size() < skel.BoneCount())
			return;

		// Compute entity movement delta in current model space for drag/inertia.
		float moveDeltaModel[3] = { 0.0f, 0.0f, 0.0f };
		bool teleported = snap;

		float curOrigin[3] = { 0.0f, 0.0f, 0.0f };
		float curAxis[9] = { 1, 0, 0,  0, 1, 0,  0, 0, 1 };
		if (entityOrigin)
		{
			std::memcpy(curOrigin, entityOrigin, sizeof(curOrigin));
		}
		if (entityAxis)
		{
			std::memcpy(curAxis, entityAxis, sizeof(curAxis));
		}

		if (entityOrigin)
		{
			if (!hasPrevEntity_)
			{
				teleported = true;
			}
			else
			{
				// World delta from current origin to previous origin = apparent inertia shift.
				const float dWorld[3] = {
					prevEntityOrigin_[0] - curOrigin[0],
					prevEntityOrigin_[1] - curOrigin[1],
					prevEntityOrigin_[2] - curOrigin[2],
				};
				if (Len3(dWorld) > params_.teleportDist)
				{
					teleported = true;
					pendingMoveWorld_[0] = pendingMoveWorld_[1] = pendingMoveWorld_[2] = 0.0f;
				}
				else
				{
					// Accumulate entity displacement across frames so >120 FPS substeps==0 frames
					// never discard movement inertia (REF-01).
					pendingMoveWorld_[0] += dWorld[0];
					pendingMoveWorld_[1] += dWorld[1];
					pendingMoveWorld_[2] += dWorld[2];
				}
			}
			std::memcpy(prevEntityOrigin_, curOrigin, sizeof(prevEntityOrigin_));
			hasPrevEntity_ = true;
		}

		// Gravity in model space: world (0, 0, -g) projected onto curAxis rows.
		const float gMag = params_.gravityUnits * params_.gravityScale;
		const float gravModel[3] = {
			-curAxis[2] * gMag,
			-curAxis[5] * gMag,
			-curAxis[8] * gMag,
		};

		// Gather active capsule endpoints in model space once per frame.
		struct ActiveCap { float a[3]; float b[3]; float r; };
		std::vector<ActiveCap> caps;
		caps.reserve(colliders_.size());
		for (const Collider& col : colliders_)
		{
			if ((size_t)col.boneA >= worldMatrices.size() || (size_t)col.boneB >= worldMatrices.size())
				continue;
			const Mat3x4& ma = worldMatrices[(size_t)col.boneA];
			const Mat3x4& mb = worldMatrices[(size_t)col.boneB];
			caps.push_back({ { ma.m[3], ma.m[7], ma.m[11] }, { mb.m[3], mb.m[7], mb.m[11] }, col.radius });
		}

		// 120 Hz fixed-substep Verlet (matching KOTOR's framerate-independent dangly solver).
		constexpr float kSubstep = 1.0f / 120.0f;
		constexpr int kMaxSubsteps = 6;
		int substeps = 0;
		if (!teleported && dtSec > 0.0f)
		{
			const float clampedDt = std::min(dtSec, 0.05f);
			substepAccum_ += clampedDt;
			substeps = std::min(static_cast<int>(substepAccum_ / kSubstep), kMaxSubsteps);
			substepAccum_ -= static_cast<float>(substeps) * kSubstep;
			if (substeps == kMaxSubsteps && substepAccum_ > kSubstep)
			{
				substepAccum_ = 0.0f;
			}
		}

		if (!teleported && substeps > 0)
		{
			moveDeltaModel[0] = (pendingMoveWorld_[0] * curAxis[0] + pendingMoveWorld_[1] * curAxis[1] + pendingMoveWorld_[2] * curAxis[2]) * params_.inertiaScale;
			moveDeltaModel[1] = (pendingMoveWorld_[0] * curAxis[3] + pendingMoveWorld_[1] * curAxis[4] + pendingMoveWorld_[2] * curAxis[5]) * params_.inertiaScale;
			moveDeltaModel[2] = (pendingMoveWorld_[0] * curAxis[6] + pendingMoveWorld_[1] * curAxis[7] + pendingMoveWorld_[2] * curAxis[8]) * params_.inertiaScale;
			pendingMoveWorld_[0] = pendingMoveWorld_[1] = pendingMoveWorld_[2] = 0.0f;
		}

		const float dampFactor = std::exp(-params_.damping * kSubstep);

		for (Chain& chain : chains_)
		{
			const size_t bCount = chain.bones.size();
			if (bCount == 0)
				continue;

			// Compute animated rest target positions for all chain nodes + virtual tip.
			for (size_t k = 0; k < bCount; ++k)
			{
				const Mat3x4& wm = worldMatrices[(size_t)chain.bones[k]];
				chain.restPos[k] = { wm.m[3], wm.m[7], wm.m[11] };
			}
			{
				const Mat3x4& lastM = worldMatrices[(size_t)chain.bones.back()];
				float tipDirModel[3];
				Rotate3x4(lastM, chain.tipLocalDir, tipDirModel);
				Normalize3(tipDirModel);
				const float tipLen = chain.segLengths.back();
				chain.restPos[bCount] = {
					chain.restPos[bCount - 1].x + tipDirModel[0] * tipLen,
					chain.restPos[bCount - 1].y + tipDirModel[1] * tipLen,
					chain.restPos[bCount - 1].z + tipDirModel[2] * tipLen,
				};
			}

			if (!chain.initialized || teleported)
			{
				chain.curPos = chain.restPos;
				chain.prevPos = chain.restPos;
				chain.initialized = true;
			}
			else if (substeps > 0)
			{
				const float invSub = 1.0f / static_cast<float>(substeps);
				const float stepDx = moveDeltaModel[0] * invSub;
				const float stepDy = moveDeltaModel[1] * invSub;
				const float stepDz = moveDeltaModel[2] * invSub;
				const float cosLimit = std::cos(chain.maxAngleRad);

				for (int s = 0; s < substeps; ++s)
				{
					// Root node 0 is pinned to its animated parent pivot.
					chain.curPos[0] = chain.restPos[0];
					chain.prevPos[0] = chain.restPos[0];

					for (size_t k = 1; k <= bCount; ++k)
					{
						// Apply entity inertia shift + Verlet integration.
						const float vx = (chain.curPos[k].x - chain.prevPos[k].x) * dampFactor;
						const float vy = (chain.curPos[k].y - chain.prevPos[k].y) * dampFactor;
						const float vz = (chain.curPos[k].z - chain.prevPos[k].z) * dampFactor;

						chain.prevPos[k] = chain.curPos[k];
						const float ax = (chain.restPos[k].x - chain.curPos[k].x) * chain.stiffness + gravModel[0];
						const float ay = (chain.restPos[k].y - chain.curPos[k].y) * chain.stiffness + gravModel[1];
						const float az = (chain.restPos[k].z - chain.curPos[k].z) * chain.stiffness + gravModel[2];

						chain.curPos[k].x += vx + stepDx + ax * (kSubstep * kSubstep);
						chain.curPos[k].y += vy + stepDy + ay * (kSubstep * kSubstep);
						chain.curPos[k].z += vz + stepDz + az * (kSubstep * kSubstep);
					}

					// Constraint relaxation (2 iterations): segment length, cone limit, body capsules.
					for (int iter = 0; iter < 2; ++iter)
					{
						chain.curPos[0] = chain.restPos[0];
						for (size_t k = 1; k <= bCount; ++k)
						{
							const float segLen = chain.segLengths[k - 1];
							float d[3] = {
								chain.curPos[k].x - chain.curPos[k - 1].x,
								chain.curPos[k].y - chain.curPos[k - 1].y,
								chain.curPos[k].z - chain.curPos[k - 1].z,
							};
							float restDir[3] = {
								chain.restPos[k].x - chain.restPos[k - 1].x,
								chain.restPos[k].y - chain.restPos[k - 1].y,
								chain.restPos[k].z - chain.restPos[k - 1].z,
							};
							Normalize3(restDir);
							if (Len3(d) < 1e-4f)
							{
								d[0] = restDir[0]; d[1] = restDir[1]; d[2] = restDir[2];
							}
							else
							{
								Normalize3(d);
							}

							// Cone clamp around animated segment direction.
							const float dot = d[0] * restDir[0] + d[1] * restDir[1] + d[2] * restDir[2];
							if (dot < cosLimit)
							{
								// Project d onto cone boundary around restDir.
								float perp[3] = {
									d[0] - restDir[0] * dot,
									d[1] - restDir[1] * dot,
									d[2] - restDir[2] * dot,
								};
								const float plen = Len3(perp);
								const float sinLimit = std::sqrt(std::max(0.0f, 1.0f - cosLimit * cosLimit));
								if (plen > 1e-5f)
								{
									const float invP = sinLimit / plen;
									d[0] = restDir[0] * cosLimit + perp[0] * invP;
									d[1] = restDir[1] * cosLimit + perp[1] * invP;
									d[2] = restDir[2] * cosLimit + perp[2] * invP;
								}
								else
								{
									d[0] = restDir[0]; d[1] = restDir[1]; d[2] = restDir[2];
								}
							}

							chain.curPos[k].x = chain.curPos[k - 1].x + d[0] * segLen;
							chain.curPos[k].y = chain.curPos[k - 1].y + d[1] * segLen;
							chain.curPos[k].z = chain.curPos[k - 1].z + d[2] * segLen;

							// Push particle out of body capsules (legs/torso/head).
							for (const ActiveCap& cap : caps)
							{
								PushOutOfCapsule(chain.curPos[k], cap.a, cap.b, cap.r);
							}

							// Re-enforce exact segment length after capsule push-out.
							float d2[3] = {
								chain.curPos[k].x - chain.curPos[k - 1].x,
								chain.curPos[k].y - chain.curPos[k - 1].y,
								chain.curPos[k].z - chain.curPos[k - 1].z,
							};
							if (Len3(d2) > 1e-5f)
							{
								Normalize3(d2);
								chain.curPos[k].x = chain.curPos[k - 1].x + d2[0] * segLen;
								chain.curPos[k].y = chain.curPos[k - 1].y + d2[1] * segLen;
								chain.curPos[k].z = chain.curPos[k - 1].z + d2[2] * segLen;
							}
						}
					}
				}
			}

			// Write simulated chain back to worldMatrices[bone] via shortest-arc swing rotation.
			for (size_t k = 0; k < bCount; ++k)
			{
				const int boneIdx = chain.bones[k];
				Mat3x4& wm = worldMatrices[(size_t)boneIdx];

				float restDir[3] = {
					chain.restPos[k + 1].x - chain.restPos[k].x,
					chain.restPos[k + 1].y - chain.restPos[k].y,
					chain.restPos[k + 1].z - chain.restPos[k].z,
				};
				float simDir[3] = {
					chain.curPos[k + 1].x - chain.curPos[k].x,
					chain.curPos[k + 1].y - chain.curPos[k].y,
					chain.curPos[k + 1].z - chain.curPos[k].z,
				};
				if (Len3(restDir) > 1e-4f && Len3(simDir) > 1e-4f)
				{
					Normalize3(restDir);
					Normalize3(simDir);
					float swingR[9];
					ShortestArcMat3(restDir, simDir, swingR);
					ApplyRotationTo3x4(swingR, wm);
				}
				wm.m[3] = chain.curPos[k].x;
				wm.m[7] = chain.curPos[k].y;
				wm.m[11] = chain.curPos[k].z;
			}
		}
	}

private:
	struct Vec3 { float x = 0.0f, y = 0.0f, z = 0.0f; };

	struct Chain
	{
		std::vector<int> bones;
		std::vector<float> segLengths;
		float tipLocalDir[3] = { 0.0f, -0.25f, -0.968f };
		std::vector<Vec3> curPos;
		std::vector<Vec3> prevPos;
		std::vector<Vec3> restPos;
		float stiffness = 42.0f;
		float maxAngleRad = 0.82f;
		bool isTail = false;
		bool initialized = false;
	};

	struct Collider
	{
		int boneA = -1;
		int boneB = -1;
		float radius = 5.0f;
	};

	static std::string ToLowerAscii(const std::string& s)
	{
		std::string out;
		out.reserve(s.size());
		for (unsigned char c : s)
			out.push_back(static_cast<char>(std::tolower(c)));
		return out;
	}

	static bool IsSingleTailName(const std::string& name)
	{
		const std::string lo = ToLowerAscii(name);
		return lo == "ltail" || lo == "rtail";
	}

	static bool IsSpringBoneName(const std::string& name)
	{
		const std::string lo = ToLowerAscii(name);
		if (lo == "ltail" || lo == "rtail" || lo == "bip01 tail" || lo.rfind("bip01 tail", 0) == 0)
			return true;
		return lo.find("cloth") != std::string::npos ||
		       lo.find("cloak") != std::string::npos ||
		       lo.find("cape") != std::string::npos ||
		       lo.find("skirt") != std::string::npos ||
		       lo.find("tail_") != std::string::npos ||
		       lo.find("lekku") != std::string::npos ||
		       lo.find("braid") != std::string::npos ||
		       lo.find("ribbon") != std::string::npos ||
		       lo.find("ponytail") != std::string::npos ||
		       lo.find("antenna") != std::string::npos ||
		       lo.find("tentacle") != std::string::npos ||
		       lo.find("hair_") != std::string::npos ||
		       lo.find("hair0") != std::string::npos;
	}

	static float Len3(const float v[3])
	{
		return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
	}

	static void Normalize3(float v[3])
	{
		const float l = Len3(v);
		if (l > 1e-6f)
		{
			v[0] /= l; v[1] /= l; v[2] /= l;
		}
	}

	static void Rotate3x4(const Mat3x4& m, const float in[3], float out[3])
	{
		out[0] = m.m[0] * in[0] + m.m[1] * in[1] + m.m[2] * in[2];
		out[1] = m.m[4] * in[0] + m.m[5] * in[1] + m.m[6] * in[2];
		out[2] = m.m[8] * in[0] + m.m[9] * in[1] + m.m[10] * in[2];
	}

	static void InvRotate3x4(const Mat3x4& m, const float in[3], float out[3])
	{
		out[0] = m.m[0] * in[0] + m.m[4] * in[1] + m.m[8] * in[2];
		out[1] = m.m[1] * in[0] + m.m[5] * in[1] + m.m[9] * in[2];
		out[2] = m.m[2] * in[0] + m.m[6] * in[1] + m.m[10] * in[2];
	}

	static void PushOutOfCapsule(Vec3& p, const float a[3], const float b[3], float radius)
	{
		const float abx = b[0] - a[0], aby = b[1] - a[1], abz = b[2] - a[2];
		const float abLenSq = abx * abx + aby * aby + abz * abz;
		float t = 0.0f;
		if (abLenSq > 1e-6f)
		{
			t = ((p.x - a[0]) * abx + (p.y - a[1]) * aby + (p.z - a[2]) * abz) / abLenSq;
			t = std::clamp(t, 0.0f, 1.0f);
		}
		const float cx = a[0] + abx * t;
		const float cy = a[1] + aby * t;
		const float cz = a[2] + abz * t;
		const float dx = p.x - cx, dy = p.y - cy, dz = p.z - cz;
		const float distSq = dx * dx + dy * dy + dz * dz;
		if (distSq < radius * radius && distSq > 1e-8f)
		{
			const float dist = std::sqrt(distSq);
			const float scale = radius / dist;
			p.x = cx + dx * scale;
			p.y = cy + dy * scale;
			p.z = cz + dz * scale;
		}
	}

	static void ShortestArcMat3(const float from[3], const float to[3], float outR[9])
	{
		const float cx = from[1] * to[2] - from[2] * to[1];
		const float cy = from[2] * to[0] - from[0] * to[2];
		const float cz = from[0] * to[1] - from[1] * to[0];
		const float d = std::clamp(from[0] * to[0] + from[1] * to[1] + from[2] * to[2], -1.0f, 1.0f);
		if (d > 0.99995f)
		{
			outR[0] = 1; outR[1] = 0; outR[2] = 0;
			outR[3] = 0; outR[4] = 1; outR[5] = 0;
			outR[6] = 0; outR[7] = 0; outR[8] = 1;
			return;
		}
		// Rodrigues formula: R = I + [v]x + [v]x^2 * (1 / (1 + d)).
		const float denom = std::max(1.0f + d, 1e-4f);
		const float k = 1.0f / denom;
		outR[0] = 1.0f - (cy * cy + cz * cz) * k;
		outR[1] = cx * cy * k - cz;
		outR[2] = cx * cz * k + cy;
		outR[3] = cx * cy * k + cz;
		outR[4] = 1.0f - (cx * cx + cz * cz) * k;
		outR[5] = cy * cz * k - cx;
		outR[6] = cx * cz * k - cy;
		outR[7] = cy * cz * k + cx;
		outR[8] = 1.0f - (cx * cx + cy * cy) * k;
	}

	static void ApplyRotationTo3x4(const float R[9], Mat3x4& m)
	{
		const float old[9] = {
			m.m[0], m.m[1], m.m[2],
			m.m[4], m.m[5], m.m[6],
			m.m[8], m.m[9], m.m[10],
		};
		for (int row = 0; row < 3; ++row)
		{
			for (int col = 0; col < 3; ++col)
			{
				m.m[row * 4 + col] =
					R[row * 3 + 0] * old[0 * 3 + col] +
					R[row * 3 + 1] * old[1 * 3 + col] +
					R[row * 3 + 2] * old[2 * 3 + col];
			}
		}
	}

	SpringParams params_{};
	std::vector<Chain> chains_;
	std::vector<Collider> colliders_;
	float prevEntityOrigin_[3] = { 0.0f, 0.0f, 0.0f };
	float pendingMoveWorld_[3] = { 0.0f, 0.0f, 0.0f };
	bool hasPrevEntity_ = false;
	float substepAccum_ = 0.0f;
};

} // namespace dfo_anim

#endif // DF3_ASSET_DFO_SPRING_H
