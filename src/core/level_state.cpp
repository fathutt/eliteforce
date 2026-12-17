/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

This file is part of the DF3 Engine source code.

DF3 Engine is free software; you can redistribute it and/or modify it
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

#include "level_state.h"

namespace {

const std::string kEmptyString;

std::string *LookupMutable( df3LevelState_t &st, df3StateSlot slot, int index ) {
	const int cap = DF3_LevelStateCapacity( slot );
	if ( index < 0 || index >= cap ) {
		return nullptr;
	}
	switch ( slot ) {
	case df3StateSlot::ServerInfo:        return &st.serverInfo;
	case df3StateSlot::SystemInfo:        return &st.systemInfo;
	case df3StateSlot::Music:             return &st.music;
	case df3StateSlot::Message:           return &st.message;
	case df3StateSlot::Items:             return &st.items;
	case df3StateSlot::AmbientSet:        return &st.ambientSet;
	case df3StateSlot::SkyboxOrg:         return &st.skyboxOrg;
	case df3StateSlot::DynamicMusicState: return &st.dynamicMusicState;
	case df3StateSlot::Models:            return &st.models[index];
	case df3StateSlot::Sounds:            return &st.sounds[index];
	case df3StateSlot::Players:           return &st.players[index];
	case df3StateSlot::LightStyles:       return &st.lightStyles[index];
	case df3StateSlot::BspModels:         return &st.bspModels[index];
	case df3StateSlot::Effects:           return &st.effects[index];
	case df3StateSlot::CharSkins:         return &st.charSkins[index];
	case df3StateSlot::WorldFx:           return &st.worldFx[index];
	default:                              return nullptr;
	}
}

} // namespace

void df3LevelState_t::Clear( void ) {
	serverInfo.clear();
	systemInfo.clear();
	music.clear();
	message.clear();
	items.clear();
	ambientSet.clear();
	skyboxOrg.clear();
	dynamicMusicState.clear();
	for ( auto &s : models ) s.clear();
	for ( auto &s : sounds ) s.clear();
	for ( auto &s : players ) s.clear();
	for ( auto &s : lightStyles ) s.clear();
	for ( auto &s : bspModels ) s.clear();
	for ( auto &s : effects ) s.clear();
	for ( auto &s : charSkins ) s.clear();
	for ( auto &s : worldFx ) s.clear();
}

const std::string &df3LevelState_t::Get( df3StateSlot slot, int index ) const {
	const std::string *p = LookupMutable( const_cast<df3LevelState_t &>( *this ), slot, index );
	return p ? *p : kEmptyString;
}

bool df3LevelState_t::Set( df3StateSlot slot, int index, const char *val ) {
	std::string *p = LookupMutable( *this, slot, index );
	if ( !p ) {
		return false;
	}
	const char *safeVal = val ? val : "";
	if ( *p == safeVal ) {
		return false;
	}
	*p = safeVal;
	return true;
}
