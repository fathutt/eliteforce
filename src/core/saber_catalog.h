/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#pragma once

// FMT-18: Single shared .dfscript saber catalog used by both the engine UI
// (src/ui/rml/cl_rml.cpp) and the game libraries (src/game/common/sim/wp_saberLoad.cpp),
// replacing the duplicate ext_data/sabers/*.sab parsers (including deleted cl_saber.cpp).

#include <cstddef>
#include <string>
#include <vector>

namespace df3::saber {

constexpr int kMaxBlades = 8;

struct SaberDef {
	std::string id;
	std::string name;
	std::string type = "saber_single";
	std::string model = "models/weapons2/saber/saber_w.glm";
	std::string customSkin;
	std::string soundOn;
	std::string soundLoop;
	std::string soundOff;

	int numBlades = 1;
	float bladeLength[kMaxBlades] = { 40.0f, 40.0f, 40.0f, 40.0f, 40.0f, 40.0f, 40.0f, 40.0f };
	float bladeRadius[kMaxBlades] = { 3.0f, 3.0f, 3.0f, 3.0f, 3.0f, 3.0f, 3.0f, 3.0f };
	std::string bladeColor[kMaxBlades];
	bool bladeShown[kMaxBlades] = { true, true, true, true, true, true, true, true };

	std::string stylesAllowed;
	std::string stylesForbidden;
	std::string singleBladeStyle;
	std::string brokenSaber1;
	std::string brokenSaber2;

	int maxChain = 0;
	int lockBonus = 0;
	int parryBonus = 0;
	int breakParryBonus = 0;
	int disarmBonus = 0;
	float damageScale = 1.0f;
	float knockbackScale = 0.0f;

	bool hasThrowable = false;            bool throwable = true;
	bool hasTwoHanded = false;            bool twoHanded = false;
	bool hasDisarmable = false;           bool disarmable = true;
	bool hasLockable = false;             bool lockable = true;
	bool hasBlocking = false;             bool blocking = true;
	bool hasSingleBladeThrowable = false; bool singleBladeThrowable = false;
	bool notInMp = false;
};

class Catalog {
public:
	void Clear();
	bool LoadFromText( const char* text, size_t len, const std::string& sourceName, std::string& err );

	size_t Count() const { return m_sabers.size(); }
	const SaberDef& At( size_t idx ) const { return m_sabers[idx]; }
	int IndexOf( const char* id ) const;
	const SaberDef* Find( const char* id ) const;
	size_t TotalBytes() const { return m_totalBytes; }

private:
	std::vector<SaberDef> m_sabers;
	size_t m_totalBytes = 0;
};

// Pure helpers matching saber_colors_t (0..5) and saberType_t.
int ParseSaberColorId( const char* name );
const char* SaberColorName( int color );
int ParseSaberTypeId( const char* name );

} // namespace df3::saber
