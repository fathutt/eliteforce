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

#include "local_link.h"

#include <deque>
#include <utility>

namespace {

std::deque<df3ClToSvMsg_t> g_clToSvQueue;
std::deque<df3SvToClMsg_t> g_svToClQueue;

} // namespace

void LocalLink_Clear( void ) {
	g_clToSvQueue.clear();
	g_svToClQueue.clear();
}

void LocalLink_Shutdown( void ) {
	g_clToSvQueue.clear();
	g_svToClQueue.clear();
}

void LocalLink_SendToServer( df3ClToSvMsg_t &&msg ) {
	g_clToSvQueue.push_back( std::move( msg ) );
}

bool LocalLink_PopForServer( df3ClToSvMsg_t &out ) {
	if ( g_clToSvQueue.empty() ) {
		return false;
	}
	out = std::move( g_clToSvQueue.front() );
	g_clToSvQueue.pop_front();
	return true;
}

void LocalLink_SendToClient( df3SvToClMsg_t &&msg ) {
	g_svToClQueue.push_back( std::move( msg ) );
}

bool LocalLink_PopForClient( df3SvToClMsg_t &out ) {
	if ( g_svToClQueue.empty() ) {
		return false;
	}
	out = std::move( g_svToClQueue.front() );
	g_svToClQueue.pop_front();
	return true;
}
