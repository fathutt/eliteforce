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

#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "q_shared.h"
#include "level_state.h"

// Direct in-memory server <-> client link for single-player (ENG-10).
// Replaces Quake 3 loopback packets, netchan sequencing, and bit-level delta
// serialization while preserving Com_EventLoop's frame-order delivery points.

constexpr int DF3_MAX_LOCAL_USERCMDS = 32;

struct df3LocalServerCommand_t {
	int seq = 0;
	std::string text;
};

struct df3LocalGamestate_t {
	int serverCommandSequence = 0;
	df3LevelState_t levelState;
};

struct df3LocalSnapshot_t {
	int reliableAcknowledge = 0;
	int64_t serverTime = 0;
	int messageNum = 0;
	int cmdNum = 0;
	int snapFlags = 0;
	byte areamask[MAX_MAP_AREA_BYTES] = {};
	playerState_t ps = {};
};

struct df3LocalClientCommand_t {
	int seq = 0;
	std::string text;
};

struct df3LocalUserMove_t {
	int serverCommandSequence = 0;
	int serverId = 0;
	int cmdNum = 0;
	int cmdCount = 0;
	usercmd_t cmds[DF3_MAX_LOCAL_USERCMDS] = {};
};

enum class df3SvToClKind {
	ConnectResponse,
	Print,
	Disconnect,
	Gamestate,
	ServerCommand,
	Snapshot,
};

struct df3SvToClMsg_t {
	df3SvToClKind kind = df3SvToClKind::ConnectResponse;
	std::string text;
	// Heap-allocated only for Gamestate messages so per-frame Snapshot/ServerCommand
	// messages avoid constructing ~5,483 std::strings (~176 KB) in df3LevelState_t.
	std::unique_ptr<df3LocalGamestate_t> gamestate;
	df3LocalServerCommand_t serverCommand;
	df3LocalSnapshot_t snapshot;
};

enum class df3ClToSvKind {
	Connect,
	ClientCommand,
	UserMove,
};

struct df3ClToSvMsg_t {
	df3ClToSvKind kind = df3ClToSvKind::Connect;
	std::string userinfo;
	df3LocalClientCommand_t clientCommand;
	df3LocalUserMove_t userMove;
};

void LocalLink_Shutdown( void );
void LocalLink_Clear( void );

void LocalLink_SendToServer( df3ClToSvMsg_t &&msg );
bool LocalLink_PopForServer( df3ClToSvMsg_t &out );

void LocalLink_SendToClient( df3SvToClMsg_t &&msg );
bool LocalLink_PopForClient( df3SvToClMsg_t &out );
