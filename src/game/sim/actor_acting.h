/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef HZ_SIM_ACTOR_ACTING_H
#define HZ_SIM_ACTOR_ACTING_H

#include <cstdint>
#include <vector>

class Archiver;

namespace hz_sim
{

enum class ActingPoseKind : uint8_t
{
	None = 0,
	ConsoleWork = 1,
	PaddHold = 2,
	AtEase = 3,
	ArmsCrossed = 4,
	TricorderScan = 5,
	BriefingGesture = 6,
};

enum FacialProfileFlags : uint32_t
{
	FACIAL_PROFILE_NONE        = 0,
	FACIAL_PROFILE_VULCAN_BROW = ( 1u << 0 ),
	FACIAL_PROFILE_STERN_SQUINT= ( 1u << 1 ),
	FACIAL_PROFILE_EXPRESSIVE  = ( 1u << 2 ),
};

struct ActorActingState
{
	int entNum = -1;
	ActingPoseKind actingPose = ActingPoseKind::None;
	uint8_t emotionTag = 0;
	float emotionWeight = 0.0f;
	uint32_t facialProfileFlags = FACIAL_PROFILE_NONE;
	bool hasHandIk = false;
	uint8_t handIkSide = 1; // 0 = left, 1 = right, 2 = both
	float handIkWorldPos[3]{};
	float handIkWorldNormal[3]{ 0.0f, 0.0f, 1.0f };
	float lcarsTapRateHz = 0.0f;
	bool hasGazeOverride = false;
	float gazeWorldPos[3]{};
};

// ACT-01: per-actor procedural acting, emotion, gaze, and LCARS/PADD Hand IK hints
// consumed by EntitySnapshot -> CharacterPoseStack (Pillar 6).
class ActorActingManager
{
public:
	static ActorActingManager& Get();

	static uint32_t InferFacialProfileFlags( const char* nameOrModel );

	void Reset();
	void AutoBindHubHandIk();
	void SetActingPose( int entNum, ActingPoseKind pose );
	void SetEmotion( int entNum, uint8_t emotionTag, float weight );
	void SetFacialProfileFlags( int entNum, uint32_t flags );
	void SetHandIkTarget( int entNum,
						  uint8_t side,
						  const float worldPos[3],
						  const float worldNormal[3],
						  float lcarsTapRateHz = 2.4f );
	void ClearHandIkTarget( int entNum );
	void SetGazeOverride( int entNum, const float worldPos[3] );
	void ClearGazeOverride( int entNum );
	void RemoveActor( int entNum );

	const ActorActingState* FindActor( int entNum ) const;
	void Archive( Archiver& arc );

private:
	ActorActingState& FindOrCreate( int entNum );
	std::vector<ActorActingState> actors_;
};

} // namespace hz_sim

#endif // HZ_SIM_ACTOR_ACTING_H
