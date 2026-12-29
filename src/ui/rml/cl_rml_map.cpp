/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Datapad 2D level-map RmlUi custom element (<levelmap>) with vector rendering
// via re.Draw2DGeometry, zoom/pan, floor selector, markers, and PVS fog-of-war (MAP-04).

#include "cl_rml_local.h"
#include "rml_level_map.h"
#include "asset/dfmap.h"
#include "core/cm_public.h"

#ifdef DF3_RMLUI

void CL_RmlMapBeginScissor( float x, float y, float w, float h );
void CL_RmlMapEndScissor( void );

namespace {

// Strict chunk ceiling below SHADER_MAX_VERTEXES (1000) / SHADER_MAX_INDEXES (6000)
// in tr_mesh2d.cpp so no batch is ever dropped.
constexpr int kBatchMaxVerts = 900;
constexpr int kBatchMaxIndexes = 5400;
// Keep total emitted map primitives well below MAX_RENDER_COMMANDS (512 KB) even
// on 1 MB+ multi-deck .dfmap files.
constexpr int kMaxMapTris = 2200;
constexpr int kMaxMapEdges = 2600;

struct MapBatch2D
{
	r2dVertex_t		verts[kBatchMaxVerts];
	unsigned short	indexes[kBatchMaxIndexes];
	int				numVerts = 0;
	int				numIndexes = 0;

	void Flush()
	{
		if ( numIndexes > 0 && cls.whiteShader ) {
			re.Draw2DGeometry( verts, numVerts, indexes, numIndexes, cls.whiteShader, 0.0f, 0.0f );
		}
		numVerts = 0;
		numIndexes = 0;
	}

	void Reserve( int addV, int addI )
	{
		if ( numVerts + addV > kBatchMaxVerts || numIndexes + addI > kBatchMaxIndexes ) {
			Flush();
		}
	}

	void PushTri( float x0, float y0, float x1, float y1, float x2, float y2,
		byte r, byte g, byte b, byte a )
	{
		Reserve( 3, 3 );
		const unsigned short base = (unsigned short)numVerts;
		auto setV = [&]( int k, float x, float y ) {
			r2dVertex_t &v = verts[base + k];
			v.x = x; v.y = y; v.s = 0.0f; v.t = 0.0f;
			v.colour[0] = r; v.colour[1] = g; v.colour[2] = b; v.colour[3] = a;
		};
		setV( 0, x0, y0 );
		setV( 1, x1, y1 );
		setV( 2, x2, y2 );
		indexes[numIndexes + 0] = base + 0;
		indexes[numIndexes + 1] = base + 1;
		indexes[numIndexes + 2] = base + 2;
		numVerts += 3;
		numIndexes += 3;
	}

	void PushQuad( const float pts[4][2], byte r, byte g, byte b, byte a )
	{
		Reserve( 4, 6 );
		const unsigned short base = (unsigned short)numVerts;
		for ( int k = 0; k < 4; ++k ) {
			r2dVertex_t &v = verts[base + k];
			v.x = pts[k][0]; v.y = pts[k][1]; v.s = 0.0f; v.t = 0.0f;
			v.colour[0] = r; v.colour[1] = g; v.colour[2] = b; v.colour[3] = a;
		}
		indexes[numIndexes + 0] = base + 0;
		indexes[numIndexes + 1] = base + 1;
		indexes[numIndexes + 2] = base + 2;
		indexes[numIndexes + 3] = base + 0;
		indexes[numIndexes + 4] = base + 2;
		indexes[numIndexes + 5] = base + 3;
		numVerts += 4;
		numIndexes += 6;
	}

	void PushDiamond( float cx, float cy, float radius, byte r, byte g, byte b, byte a )
	{
		const float pts[4][2] = {
			{ cx,          cy - radius },
			{ cx + radius, cy          },
			{ cx,          cy + radius },
			{ cx - radius, cy          },
		};
		PushQuad( pts, r, g, b, a );
	}
};

cvar_t				*cg_mapRevealAll = nullptr;
char				s_loadedMapName[MAX_QPATH] = {};
bool				s_mapLoaded = false;
dfmap::Floorplan	s_floorplan;
Df3FogOfWar			s_fog;
df3MapView_t		s_view;
// SAV-22: Pending fog-of-war restored from a savegame before CA_ACTIVE.
char				s_pendingFogMap[MAX_QPATH] = {};
Df3FogOfWar			s_pendingFog;
bool				s_hasPendingFog = false;

void StripMapStem( const char *in, char *out, size_t outSize )
{
	if ( !in || !in[0] ) {
		out[0] = '\0';
		return;
	}
	const char *p = in;
	if ( !Q_stricmpn( p, "maps/", 5 ) ) {
		p += 5;
	} else if ( !Q_stricmpn( p, "level/", 6 ) ) {
		p += 6;
	}
	Q_strncpyz( out, p, (int)outSize );
	char *dot = strrchr( out, '.' );
	if ( dot && ( !Q_stricmp( dot, ".bsp" ) || !Q_stricmp( dot, ".dfw" ) || !Q_stricmp( dot, ".dfmap" ) ) ) {
		*dot = '\0';
	}
}

void EnsureLevelMapLoaded( void )
{
	if ( cls.state != CA_ACTIVE ) {
		return;
	}
	const char *rawName = cl.mapname[0] ? cl.mapname : Cvar_VariableString( "mapname" );
	char stem[MAX_QPATH];
	StripMapStem( rawName, stem, sizeof( stem ) );
	if ( !stem[0] ) {
		return;
	}
	if ( !Q_stricmp( stem, s_loadedMapName ) ) {
		return;
	}

	Q_strncpyz( s_loadedMapName, stem, sizeof( s_loadedMapName ) );
	s_floorplan = dfmap::Floorplan{};
	s_mapLoaded = false;
	s_fog.Reset( CM_NumClusters() );
	if ( s_hasPendingFog && !Q_stricmp( stem, s_pendingFogMap ) ) {
		const int copyClusters = std::min( s_pendingFog.numClusters, s_fog.numClusters );
		for ( int c = 0; c < copyClusters; ++c ) {
			if ( s_pendingFog.IsRevealed( c, false ) ) {
				s_fog.RevealCluster( c );
			}
		}
		s_hasPendingFog = false;
		s_pendingFogMap[0] = '\0';
		s_pendingFog.Reset( 0 );
	}
	s_view = df3MapView_t{};

	char vfsPath[MAX_QPATH];
	Com_sprintf( vfsPath, sizeof( vfsPath ), "level/%s.dfmap", stem );

	void *buf = nullptr;
	const int len = FS_ReadFile( vfsPath, &buf );
	if ( len <= 0 || !buf ) {
		Com_DPrintf( "RmlUi: no floorplan asset at %s\n", vfsPath );
		return;
	}

	std::string err;
	if ( dfmap::Read( (const uint8_t *)buf, (size_t)len, s_floorplan, err ) ) {
		s_mapLoaded = true;
		bool hasSilhouette = false;
		for ( const dfmap::Edge &e : s_floorplan.edges ) {
			if ( ( e.flags & dfmap::kEdgeFlagExteriorSilhouette ) != 0 ) {
				hasSilhouette = true;
				break;
			}
		}
		if ( hasSilhouette || s_floorplan.floors.size() >= 3u ) {
			s_view.mode3D = true;
		}
		Com_DPrintf( "RmlUi: loaded %s (floors=%zu tris=%zu edges=%zu markers=%zu mode3d=%d)\n",
			vfsPath, s_floorplan.floors.size(), s_floorplan.tris.size(),
			s_floorplan.edges.size(), s_floorplan.markers.size(), s_view.mode3D ? 1 : 0 );
	} else {
		Com_Printf( S_COLOR_YELLOW "RmlUi: bad floorplan %s: %s\n", vfsPath, err.c_str() );
	}
	FS_FreeFile( buf );
}

int EffectiveActiveFloor( void )
{
	if ( !s_mapLoaded || s_floorplan.floors.empty() ) {
		return 0;
	}
	if ( s_view.floorIndex >= 0 && s_view.floorIndex < (int)s_floorplan.floors.size() ) {
		return s_view.floorIndex;
	}
	if ( cl.frame.valid ) {
		return dfmap::FloorForZ( s_floorplan, cl.frame.ps.origin[2] );
	}
	return 0;
}

class Df3LevelMapElement final : public Rml::Element
{
public:
	explicit Df3LevelMapElement( const Rml::String &tag ) : Rml::Element( tag ) {}

	void ProcessDefaultAction( Rml::Event &event ) override
	{
		Rml::Element::ProcessDefaultAction( event );

		if ( event == Rml::EventId::Dragstart ) {
			m_dragLastX = event.GetParameter<float>( "mouse_x", 0.0f );
			m_dragLastY = event.GetParameter<float>( "mouse_y", 0.0f );
			m_dragOrbit = ( event.GetParameter<int>( "button", 0 ) == 1 ) ||
						  ( event.GetParameter<int>( "shift_key", 0 ) != 0 );
			m_dragging = true;
		} else if ( event == Rml::EventId::Drag && m_dragging ) {
			const float mx = event.GetParameter<float>( "mouse_x", m_dragLastX );
			const float my = event.GetParameter<float>( "mouse_y", m_dragLastY );
			const float dx = mx - m_dragLastX;
			const float dy = my - m_dragLastY;
			if ( m_dragOrbit && s_view.mode3D ) {
				DF3_MapAdjustOrbit( s_view, dx * 0.45f, dy * 0.35f );
			} else {
				DF3_MapPanByScreenDelta( s_view, dx, dy );
			}
			m_dragLastX = mx;
			m_dragLastY = my;
		} else if ( event == Rml::EventId::Dragend ) {
			m_dragging = false;
			m_dragOrbit = false;
		} else if ( event == Rml::EventId::Mousescroll ) {
			const float delta = event.GetParameter<float>( "wheel_delta_y", 0.0f );
			if ( delta < 0.0f ) {
				DF3_MapAdjustZoom( s_view, 1.22f );
			} else if ( delta > 0.0f ) {
				DF3_MapAdjustZoom( s_view, 1.0f / 1.22f );
			}
		}
	}

	void OnRender() override
	{
		EnsureLevelMapLoaded();

		const Rml::Vector2f pos = GetAbsoluteOffset( Rml::BoxArea::Content );
		const Rml::Vector2f size = GetBox().GetSize( Rml::BoxArea::Content );
		if ( size.x <= 2.0f || size.y <= 2.0f ) {
			return;
		}

		if ( !s_mapLoaded || s_floorplan.verts.empty() ) {
			return;
		}

		if ( s_view.followPlayer && cl.frame.valid ) {
			s_view.centerX = cl.frame.ps.origin[0];
			s_view.centerY = cl.frame.ps.origin[1];
			s_view.centerZ = cl.frame.ps.origin[2];
		}

		const int activeFloor = EffectiveActiveFloor();
		const float activeFloorZ = ( activeFloor >= 0 && activeFloor < (int)s_floorplan.floors.size() )
			? s_floorplan.floors[(size_t)activeFloor].meanZ
			: s_view.centerZ;
		const bool revealAll = ( cg_mapRevealAll && cg_mapRevealAll->integer != 0 );

		auto projectPt = [&]( float wx, float wy, float wz, float &ox, float &oy ) {
			if ( s_view.mode3D ) {
				DF3_MapWorld3DToScreen( s_view, pos.x, pos.y, size.x, size.y, wx, wy, wz, ox, oy );
			} else {
				DF3_MapWorldToScreen( s_view, pos.x, pos.y, size.x, size.y, wx, wy, ox, oy );
			}
		};

		CL_RmlMapBeginScissor( pos.x, pos.y, size.x, size.y );
		MapBatch2D batch;

		const float minX = pos.x - 4.0f;
		const float maxX = pos.x + size.x + 4.0f;
		const float minY = pos.y - 4.0f;
		const float maxY = pos.y + size.y + 4.0f;
		auto rectOutside = [&]( float ax0, float ay0, float ax1, float ay1 ) -> bool {
			return ( ax1 < minX || ax0 > maxX || ay1 < minY || ay0 > maxY );
		};

		// Subtle tactical grid centered on view (flat 2D mode or active deck Z plane).
		const float gridStepWorld = 256.0f;
		const float gridStepPx = gridStepWorld * s_view.zoom;
		if ( !s_view.mode3D && gridStepPx >= 14.0f ) {
			const float minWx = s_view.centerX - ( size.x * 0.5f ) / s_view.zoom;
			const float maxWx = s_view.centerX + ( size.x * 0.5f ) / s_view.zoom;
			const float minWy = s_view.centerY - ( size.y * 0.5f ) / s_view.zoom;
			const float maxWy = s_view.centerY + ( size.y * 0.5f ) / s_view.zoom;
			const float startX = std::floor( minWx / gridStepWorld ) * gridStepWorld;
			const float startY = std::floor( minWy / gridStepWorld ) * gridStepWorld;
			for ( float wx = startX; wx <= maxWx; wx += gridStepWorld ) {
				float sx = 0.0f, sy0 = 0.0f, sy1 = 0.0f;
				projectPt( wx, minWy, activeFloorZ, sx, sy0 );
				projectPt( wx, maxWy, activeFloorZ, sx, sy1 );
				float q[4][2];
				if ( DF3_MapLineQuad( sx, sy0, sx, sy1, 0.5f, q ) ) {
					batch.PushQuad( q, 34, 58, 76, 48 );
				}
			}
			for ( float wy = startY; wy <= maxWy; wy += gridStepWorld ) {
				float sx0 = 0.0f, sx1 = 0.0f, sy = 0.0f;
				projectPt( minWx, wy, activeFloorZ, sx0, sy );
				projectPt( maxWx, wy, activeFloorZ, sx1, sy );
				float q[4][2];
				if ( DF3_MapLineQuad( sx0, sy, sx1, sy, 0.5f, q ) ) {
					batch.PushQuad( q, 34, 58, 76, 48 );
				}
			}
		}

		// Two passes: active floor drawn second (never starved), background floor + hull silhouette capped.
		int triBudget = kMaxMapTris;
		int edgeBudget = kMaxMapEdges;
		int activeTris = 0;
		int activeEdges = 0;
		for ( const dfmap::Tri &t : s_floorplan.tris ) {
			if ( t.floorIdx == activeFloor && s_fog.IsRevealed( t.cluster, revealAll ) ) {
				++activeTris;
			}
		}
		for ( const dfmap::Edge &e : s_floorplan.edges ) {
			if ( ( e.flags & dfmap::kEdgeFlagExteriorSilhouette ) == 0 &&
				 e.floorIdx == activeFloor && s_fog.IsRevealed( e.cluster, revealAll ) ) {
				++activeEdges;
			}
		}
		const int remainingEdgeBudget = std::max( 0, edgeBudget - std::min( edgeBudget, activeEdges ) );
		int silhouetteCap = s_view.mode3D ? std::min( 600, remainingEdgeBudget ) : 0;
		int bgTriCap = std::max( 0, triBudget - std::min( triBudget, activeTris ) );
		int bgEdgeCap = std::max( 0, remainingEdgeBudget - silhouetteCap );

		if ( silhouetteCap > 0 ) {
			int silEmitted = 0;
			for ( const dfmap::Edge &e : s_floorplan.edges ) {
				if ( silEmitted >= silhouetteCap ) {
					break;
				}
				if ( ( e.flags & dfmap::kEdgeFlagExteriorSilhouette ) == 0 ) {
					continue;
				}
				const dfmap::Vertex &v0 = s_floorplan.verts[e.v0];
				const dfmap::Vertex &v1 = s_floorplan.verts[e.v1];
				float x0, y0, x1, y1;
				projectPt( v0.x, v0.y, v0.z, x0, y0 );
				projectPt( v1.x, v1.y, v1.z, x1, y1 );
				if ( rectOutside( std::min( x0, x1 ), std::min( y0, y1 ), std::max( x0, x1 ), std::max( y0, y1 ) ) ) {
					continue;
				}
				const float dx = x1 - x0;
				const float dy = y1 - y0;
				if ( dx * dx + dy * dy < 1.0f ) {
					continue;
				}
				float q[4][2];
				if ( DF3_MapLineQuad( x0, y0, x1, y1, 0.55f, q ) ) {
					batch.PushQuad( q, 64, 154, 198, 72 );
					++silEmitted;
				}
			}
		}

		for ( int pass = 0; pass < 2; ++pass ) {
			const bool drawActive = ( pass == 1 );
			const byte fillR = drawActive ? 36 : 22;
			const byte fillG = drawActive ? 82 : 42;
			const byte fillB = drawActive ? 116 : 62;
			const byte fillA = drawActive ? 168 : 48;

			const byte wallR = drawActive ? 132 : 68;
			const byte wallG = drawActive ? 212 : 108;
			const byte wallB = drawActive ? 248 : 138;
			const byte wallA = drawActive ? 235 : 75;
			const float halfW = drawActive ? 1.15f : 0.7f;

			int trisEmitted = 0;
			const int triCap = drawActive ? triBudget : bgTriCap;
			for ( const dfmap::Tri &t : s_floorplan.tris ) {
				if ( trisEmitted >= triCap ) {
					break;
				}
				if ( ( t.floorIdx == activeFloor ) != drawActive ) {
					continue;
				}
				if ( !s_fog.IsRevealed( t.cluster, revealAll ) ) {
					continue;
				}
				const dfmap::Vertex &v0 = s_floorplan.verts[t.i0];
				const dfmap::Vertex &v1 = s_floorplan.verts[t.i1];
				const dfmap::Vertex &v2 = s_floorplan.verts[t.i2];
				const float fallbackZ = ( t.floorIdx >= 0 && t.floorIdx < (int16_t)s_floorplan.floors.size() )
					? s_floorplan.floors[(size_t)t.floorIdx].meanZ
					: 0.0f;
				const float z0 = ( v0.z != 0.0f || v1.z != 0.0f || v2.z != 0.0f ) ? v0.z : fallbackZ;
				const float z1 = ( v0.z != 0.0f || v1.z != 0.0f || v2.z != 0.0f ) ? v1.z : fallbackZ;
				const float z2 = ( v0.z != 0.0f || v1.z != 0.0f || v2.z != 0.0f ) ? v2.z : fallbackZ;
				float x0, y0, x1, y1, x2, y2;
				projectPt( v0.x, v0.y, z0, x0, y0 );
				projectPt( v1.x, v1.y, z1, x1, y1 );
				projectPt( v2.x, v2.y, z2, x2, y2 );
				const float bx0 = std::min( x0, std::min( x1, x2 ) );
				const float by0 = std::min( y0, std::min( y1, y2 ) );
				const float bx1 = std::max( x0, std::max( x1, x2 ) );
				const float by1 = std::max( y0, std::max( y1, y2 ) );
				if ( rectOutside( bx0, by0, bx1, by1 ) ) {
					continue;
				}
				if ( ( bx1 - bx0 ) < 0.6f && ( by1 - by0 ) < 0.6f ) {
					continue;
				}
				batch.PushTri( x0, y0, x1, y1, x2, y2, fillR, fillG, fillB, fillA );
				++trisEmitted;
			}

			int edgesEmitted = 0;
			const int edgeCap = drawActive ? edgeBudget : bgEdgeCap;
			for ( const dfmap::Edge &e : s_floorplan.edges ) {
				if ( edgesEmitted >= edgeCap ) {
					break;
				}
				if ( ( e.flags & dfmap::kEdgeFlagExteriorSilhouette ) != 0 ) {
					continue;
				}
				if ( ( e.floorIdx == activeFloor ) != drawActive ) {
					continue;
				}
				if ( !s_fog.IsRevealed( e.cluster, revealAll ) ) {
					continue;
				}
				const dfmap::Vertex &v0 = s_floorplan.verts[e.v0];
				const dfmap::Vertex &v1 = s_floorplan.verts[e.v1];
				const float fallbackZ = ( e.floorIdx >= 0 && e.floorIdx < (int16_t)s_floorplan.floors.size() )
					? s_floorplan.floors[(size_t)e.floorIdx].meanZ
					: 0.0f;
				const float z0 = ( v0.z != 0.0f || v1.z != 0.0f ) ? v0.z : fallbackZ;
				const float z1 = ( v0.z != 0.0f || v1.z != 0.0f ) ? v1.z : fallbackZ;
				float x0, y0, x1, y1;
				projectPt( v0.x, v0.y, z0, x0, y0 );
				projectPt( v1.x, v1.y, z1, x1, y1 );
				const float bx0 = std::min( x0, x1 );
				const float by0 = std::min( y0, y1 );
				const float bx1 = std::max( x0, x1 );
				const float by1 = std::max( y0, y1 );
				if ( rectOutside( bx0, by0, bx1, by1 ) ) {
					continue;
				}
				const float dx = x1 - x0;
				const float dy = y1 - y0;
				if ( dx * dx + dy * dy < 0.45f ) {
					continue;
				}
				float q[4][2];
				if ( DF3_MapLineQuad( x0, y0, x1, y1, halfW, q ) ) {
					batch.PushQuad( q, wallR, wallG, wallB, wallA );
					++edgesEmitted;
				}
			}
		}

		// Level markers (start, exits, objectives).
		for ( const dfmap::Marker &m : s_floorplan.markers ) {
			const bool revealed = s_fog.IsRevealed( m.cluster, revealAll );
			// Exits remain visible dimmed even under fog so the player has a goal beacon.
			if ( !revealed && m.kind != dfmap::MarkerKind::Exit && m.kind != dfmap::MarkerKind::Objective ) {
				continue;
			}
			float mx = 0.0f, my = 0.0f;
			projectPt( m.x, m.y, m.z, mx, my );
			const bool sameFloor = ( m.floorIdx == activeFloor );
			const byte alpha = sameFloor ? ( revealed ? 245 : 150 ) : 95;
			if ( m.kind == dfmap::MarkerKind::Exit ) {
				batch.PushDiamond( mx, my, 5.5f, 246, 188, 72, alpha );
			} else if ( m.kind == dfmap::MarkerKind::Objective ) {
				batch.PushDiamond( mx, my, 5.5f, 118, 232, 148, alpha );
			} else {
				batch.PushDiamond( mx, my, 4.5f, 124, 198, 255, alpha );
			}
		}

		// Player directional arrow marker + subtle tactical scan ring.
		if ( cl.frame.valid ) {
			const float pwx = cl.frame.ps.origin[0];
			const float pwy = cl.frame.ps.origin[1];
			const float pwz = cl.frame.ps.origin[2];
			float px = 0.0f, py = 0.0f;
			projectPt( pwx, pwy, pwz, px, py );
			const float ringR = std::clamp( 256.0f * s_view.zoom, 12.0f, 96.0f );
			constexpr int kRingSegs = 24;
			for ( int i = 0; i < kRingSegs; ++i ) {
				const float a0 = ( 6.2831853f * i ) / kRingSegs;
				const float a1 = ( 6.2831853f * ( i + 1 ) ) / kRingSegs;
				float x0 = 0.0f, y0 = 0.0f, x1 = 0.0f, y1 = 0.0f;
				projectPt( pwx + std::cos( a0 ) * 256.0f, pwy + std::sin( a0 ) * 256.0f, pwz, x0, y0 );
				projectPt( pwx + std::cos( a1 ) * 256.0f, pwy + std::sin( a1 ) * 256.0f, pwz, x1, y1 );
				if ( !s_view.mode3D ) {
					x0 = px + std::cos( a0 ) * ringR;
					y0 = py + std::sin( a0 ) * ringR;
					x1 = px + std::cos( a1 ) * ringR;
					y1 = py + std::sin( a1 ) * ringR;
				}
				float q[4][2];
				if ( DF3_MapLineQuad( x0, y0, x1, y1, 0.6f, q ) ) {
					batch.PushQuad( q, 96, 198, 248, 85 );
				}
			}
			const float yawRad = cl.frame.ps.viewangles[YAW] * ( 3.14159265f / 180.0f );
			float fx = std::cos( yawRad );
			float fy = -std::sin( yawRad );
			if ( s_view.mode3D ) {
				float tx = 0.0f, ty = 0.0f;
				projectPt( pwx + std::cos( yawRad ) * 64.0f, pwy + std::sin( yawRad ) * 64.0f, pwz, tx, ty );
				const float dx = tx - px;
				const float dy = ty - py;
				const float len = std::sqrt( dx * dx + dy * dy );
				if ( len > 1e-4f ) {
					fx = dx / len;
					fy = dy / len;
				}
			}
			const float rx = -fy;
			const float ry =  fx;
			const float tipX = px + fx * 9.0f;
			const float tipY = py + fy * 9.0f;
			const float leftX = px - fx * 6.0f + rx * 5.0f;
			const float leftY = py - fy * 6.0f + ry * 5.0f;
			const float rightX = px - fx * 6.0f - rx * 5.0f;
			const float rightY = py - fy * 6.0f - ry * 5.0f;
			batch.PushTri( tipX, tipY, leftX, leftY, rightX, rightY, 124, 244, 156, 255 );
		}

		batch.Flush();
		CL_RmlMapEndScissor();
	}

private:
	bool	m_dragging = false;
	bool	m_dragOrbit = false;
	float	m_dragLastX = 0.0f;
	float	m_dragLastY = 0.0f;
};

Rml::ElementInstancerGeneric<Df3LevelMapElement> rml_levelmap_instancer;

} // namespace

void CL_RmlMapInit( void )
{
	cg_mapRevealAll = Cvar_Get( "cg_mapRevealAll", "0", CVAR_TEMP,
		"reveal all clusters on the datapad level map (0 fog-of-war, 1 reveal all)" );
}

void CL_RmlRegisterMapElement( void )
{
	Rml::Factory::RegisterElementInstancer( "levelmap", &rml_levelmap_instancer );
}

void CL_RmlMapUpdateFog( void )
{
	if ( cls.state != CA_ACTIVE || !cl.frame.valid ) {
		if ( s_loadedMapName[0] ) {
			s_loadedMapName[0] = '\0';
			s_mapLoaded = false;
			s_floorplan = dfmap::Floorplan{};
			s_fog.Reset( 0 );
		}
		return;
	}

	EnsureLevelMapLoaded();

	const int numClusters = CM_NumClusters();
	if ( numClusters > 0 && s_fog.numClusters != numClusters ) {
		s_fog.Reset( numClusters );
	}
	if ( numClusters > 0 ) {
		int cluster = -1;
		CM_PointAreaCluster( cl.frame.ps.origin, nullptr, &cluster );
		if ( cluster >= 0 ) {
			const byte *pvs = CM_ClusterPVS( cluster );
			s_fog.RevealFromPvs( cluster, pvs, numClusters );
		}
	}
}

void CL_RmlMapAction( const char *action )
{
	if ( !action ) {
		return;
	}
	EnsureLevelMapLoaded();

	if ( !strcmp( action, "zoom_in" ) ) {
		DF3_MapAdjustZoom( s_view, 1.35f );
	} else if ( !strcmp( action, "zoom_out" ) ) {
		DF3_MapAdjustZoom( s_view, 1.0f / 1.35f );
	} else if ( !strcmp( action, "center" ) ) {
		s_view.followPlayer = true;
		s_view.floorIndex = -1;
		if ( cl.frame.valid ) {
			s_view.centerX = cl.frame.ps.origin[0];
			s_view.centerY = cl.frame.ps.origin[1];
			s_view.centerZ = cl.frame.ps.origin[2];
		}
	} else if ( !strcmp( action, "toggle_3d" ) ) {
		s_view.mode3D = !s_view.mode3D;
	} else if ( !strcmp( action, "orbit_left" ) ) {
		DF3_MapAdjustOrbit( s_view, -15.0f, 0.0f );
	} else if ( !strcmp( action, "orbit_right" ) ) {
		DF3_MapAdjustOrbit( s_view, 15.0f, 0.0f );
	} else if ( !strcmp( action, "floor_up" ) && !s_floorplan.floors.empty() ) {
		int cur = EffectiveActiveFloor();
		if ( cur + 1 < (int)s_floorplan.floors.size() ) {
			s_view.floorIndex = cur + 1;
		}
	} else if ( !strcmp( action, "floor_down" ) && !s_floorplan.floors.empty() ) {
		int cur = EffectiveActiveFloor();
		if ( cur > 0 ) {
			s_view.floorIndex = cur - 1;
		}
	}
}

void CL_RmlMapStatusText( char *out, size_t outSize )
{
	EnsureLevelMapLoaded();
	if ( !s_mapLoaded || s_floorplan.floors.empty() ) {
		Q_strncpyz( out, CL_RmlText( "ENGINE_UI_MAP_NONE" ), (int)outSize );
		return;
	}
	const int active = EffectiveActiveFloor();
	const int total = (int)s_floorplan.floors.size();
	const int zoomPct = (int)( s_view.zoom * 500.0f + 0.5f );
	Com_sprintf( out, (int)outSize, "%s %d/%d | %s %d%%",
		CL_RmlText( "ENGINE_UI_MAP_FLOOR" ), active + 1, total,
		CL_RmlText( "ENGINE_UI_MAP_ZOOM" ), zoomPct );
}

int CL_RmlMapExportFog( const char *mapName, int *outNumClusters,
	unsigned char *outBits, int outCapacity )
{
	if ( outNumClusters ) {
		*outNumClusters = 0;
	}
	if ( !mapName || !mapName[0] ) {
		return 0;
	}
	char stem[MAX_QPATH];
	StripMapStem( mapName, stem, sizeof( stem ) );
	if ( !stem[0] ) {
		return 0;
	}

	const Df3FogOfWar *src = nullptr;
	if ( s_hasPendingFog && !Q_stricmp( stem, s_pendingFogMap ) && s_pendingFog.numClusters > 0 ) {
		src = &s_pendingFog;
	} else if ( s_loadedMapName[0] && !Q_stricmp( stem, s_loadedMapName ) && s_fog.numClusters > 0 ) {
		src = &s_fog;
	}
	if ( !src ) {
		return 0;
	}

	const int byteCount = ( src->numClusters + 7 ) / 8;
	if ( outNumClusters ) {
		*outNumClusters = src->numClusters;
	}
	if ( !outBits || outCapacity < byteCount || static_cast<int>( src->bits.size() ) < byteCount ) {
		return 0;
	}
	if ( byteCount > 0 ) {
		Com_Memcpy( outBits, src->bits.data(), byteCount );
		const int rem = src->numClusters & 7;
		if ( rem != 0 ) {
			outBits[byteCount - 1] &= static_cast<unsigned char>( ( 1u << rem ) - 1u );
		}
	}
	return byteCount;
}

void CL_RmlMapStagePendingFog( const char *mapName, int numClusters,
	const unsigned char *bits, int byteCount )
{
	CL_RmlMapClearPendingFog();
	if ( !mapName || !mapName[0] || numClusters <= 0 || !bits || byteCount <= 0 ) {
		return;
	}
	char stem[MAX_QPATH];
	StripMapStem( mapName, stem, sizeof( stem ) );
	if ( !stem[0] ) {
		return;
	}

	s_pendingFog.Reset( numClusters );
	const int copyBytes = std::min( byteCount, static_cast<int>( s_pendingFog.bits.size() ) );
	if ( copyBytes > 0 ) {
		Com_Memcpy( s_pendingFog.bits.data(), bits, copyBytes );
		const int rem = numClusters & 7;
		if ( rem != 0 && !s_pendingFog.bits.empty() ) {
			s_pendingFog.bits.back() &= static_cast<uint8_t>( ( 1u << rem ) - 1u );
		}
	}
	Q_strncpyz( s_pendingFogMap, stem, sizeof( s_pendingFogMap ) );
	s_hasPendingFog = true;

	// Force EnsureLevelMapLoaded to consume the staged fog even on same-map quickload.
	if ( s_loadedMapName[0] && !Q_stricmp( stem, s_loadedMapName ) ) {
		s_loadedMapName[0] = '\0';
	}
}

void CL_RmlMapClearPendingFog( void )
{
	s_hasPendingFog = false;
	s_pendingFogMap[0] = '\0';
	s_pendingFog.Reset( 0 );
}

#endif // DF3_RMLUI
