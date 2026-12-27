/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Custom <model> RmlUi element with data-driven live 3D orbiting starship backdrop (UI-96 / UI-03).

#include "cl_rml_local.h"
#include "asset/space_cin.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#ifdef DF3_RMLUI

class Df3ModelElement : public Rml::Element
{
public:
	explicit Df3ModelElement( const Rml::String &tag ) : Rml::Element( tag ) {}

	~Df3ModelElement() override
	{
		ReleaseModel();
	}

	void ProcessDefaultAction( Rml::Event &event ) override
	{
		Rml::Element::ProcessDefaultAction( event );

		if ( event == Rml::EventId::Dragstart ) {
			dragX = event.GetParameter<float>( "mouse_x", 0.0f );
			dragFrom = turned;
			return;
		}

		if ( event != Rml::EventId::Drag ) {
			return;
		}

		const float x = event.GetParameter<float>( "mouse_x", 0.0f );
		turned = dragFrom + ( x - dragX );
		while ( turned >= 360.0f ) {
			turned -= 360.0f;
		}
		while ( turned < 0.0f ) {
			turned += 360.0f;
		}
	}

	void OnRender() override
	{
		const bool gameShipMode = ( GetAttribute<int>( "game_ship", 0 ) != 0 ) ||
			( GetAttribute<Rml::String>( "model", "" ) == "auto_ship" );
		const bool orbitMode = ( GetAttribute<int>( "orbit", 0 ) != 0 ) || gameShipMode;

		Rml::String targetKey;
		Rml::String skinName = GetAttribute<Rml::String>( "skin", "" );
		Rml::String skyCandidate = GetAttribute<Rml::String>( "skydome", "" );
		const char *gid = Com_GameId();
		const Rml::String activeGame = ( gid && gid[0] ) ? gid : "";

		if ( gameShipMode ) {
			targetKey = Rml::String( "scene:" ) + activeGame;
		} else {
			targetKey = GetAttribute<Rml::String>( "model", "" );
		}

		if ( targetKey.empty() ) {
			return;
		}

		if ( model != targetKey || skin != skinName || skyRequested != skyCandidate ) {
			ReleaseModel();
			model = targetKey;
			skin = skinName;
			skyRequested = skyCandidate;

			if ( gameShipMode ) {
				LoadShipFromOpeningScene( skyCandidate );
			} else {
				if ( !skyCandidate.empty() ) {
					skyHandle = re.RegisterModel( skyCandidate.c_str() );
				}
				if ( IsGhoul2( targetKey ) ) {
					re.G2API_InitGhoul2Model( ghoul2, targetKey.c_str(), 0, 0, 0, 0, 0 );
					g2valid = re.G2API_HaveWeGhoul2Models( ghoul2 );
					if ( g2valid && !skin.empty() ) {
						skinHandle = re.RegisterSkin( skin.c_str() );
						re.G2API_SetSkin( &ghoul2[0], 0, skinHandle );
					}
				} else {
					handle = re.RegisterModel( targetKey.c_str() );
				}
			}
		}

		if ( !handle && !g2valid && partHandles.empty() ) {
			return;
		}

		const Rml::Vector2f pos = GetAbsoluteOffset( Rml::BoxArea::Border );
		const Rml::Vector2f size = GetBox().GetSize( Rml::BoxArea::Border );
		if ( size.x < 1.0f || size.y < 1.0f || rml_spaceW < 1.0f || rml_spaceH < 1.0f ) {
			return;
		}

		const float vidW = (float)cls.glconfig.vidWidth;
		const float vidH = (float)cls.glconfig.vidHeight;
		const float sx = vidW / rml_spaceW;
		const float sy = vidH / rml_spaceH;

		refdef_t refdef;
		memset( &refdef, 0, sizeof( refdef ) );
		refdef.rdflags = RDF_NOWORLDMODEL;
		AxisClear( refdef.viewaxis );

		refdef.x = (int)( pos.x * sx );
		refdef.y = (int)( pos.y * sy );
		refdef.width = (int)( size.x * sx );
		refdef.height = (int)( size.y * sy );
		const float aspect = ( refdef.height > 0 ) ? ( (float)refdef.width / (float)refdef.height ) : ( 16.0f / 9.0f );
		const float fovY = (float)Q_atof( GetAttribute<Rml::String>( "fov", gameShipMode ? "38" : "45" ).c_str() );
		const float clampedFovY = Com_Clamp( 20.0f, 85.0f, fovY );
		const float tanHalfY = tanf( clampedFovY * ( (float)M_PI / 360.0f ) );
		refdef.fov_y = clampedFovY;
		refdef.fov_x = atanf( tanHalfY * aspect ) * ( 360.0f / (float)M_PI );
		refdef.time = DF3_UsToMs( cls.realtime );

		vec3_t mins = { -50.0f, -50.0f, -25.0f };
		vec3_t maxs = { 50.0f, 50.0f, 25.0f };

		if ( g2valid ) {
			VectorSet( mins, -16.0f, -16.0f, -24.0f );
			VectorSet( maxs, 16.0f, 16.0f, 32.0f );
			const Rml::String box = GetAttribute<Rml::String>( "bounds", "" );
			if ( !box.empty() ) {
				float b[6];
				if ( sscanf( box.c_str(), "%f %f %f %f %f %f",
						&b[0], &b[1], &b[2], &b[3], &b[4], &b[5] ) == 6 ) {
					VectorSet( mins, b[0], b[1], b[2] );
					VectorSet( maxs, b[3], b[4], b[5] );
				}
			}
		} else if ( !partHandles.empty() ) {
			VectorSet( mins, 1e6f, 1e6f, 1e6f );
			VectorSet( maxs, -1e6f, -1e6f, -1e6f );
			for ( qhandle_t ph : partHandles ) {
				vec3_t pmin, pmax;
				re.ModelBounds( ph, pmin, pmax );
				for ( int k = 0; k < 3; ++k ) {
					if ( pmin[k] < mins[k] ) mins[k] = pmin[k];
					if ( pmax[k] > maxs[k] ) maxs[k] = pmax[k];
				}
			}
		} else {
			re.ModelBounds( handle, mins, maxs );
		}

		const float spanX = maxs[0] - mins[0];
		const float spanY = maxs[1] - mins[1];
		const float spanZ = maxs[2] - mins[2];
		const float maxSpan = std::max( spanX, std::max( spanY, spanZ ) );
		const float baseYaw = (float)Q_atof( GetAttribute<Rml::String>( "yaw", gameShipMode ? "138" : "180" ).c_str() );
		const float orbitSpeed = (float)Q_atof( GetAttribute<Rml::String>( "orbit_speed", "5.0" ).c_str() );
		const float tSec = (float)( (double)cls.realtime * 1e-6 );
		const float orbitYaw = orbitMode ? ( tSec * orbitSpeed ) : 0.0f;
		const float pitch = orbitMode ? ( 11.0f + 2.5f * sinf( tSec * 0.42f ) ) : 0.0f;
		const float roll = orbitMode ? ( -6.0f + 2.2f * cosf( tSec * 0.35f ) ) : 0.0f;
		const float yaw = baseYaw + turned + orbitYaw;

		vec3_t angles = { pitch, yaw, roll };
		vec3_t shipAxis[3];
		AnglesToAxis( angles, shipAxis );

		const float shipScale = gameShipMode ? ( 240.0f / std::max( 1.0f, maxSpan ) ) : 1.0f;
		vec3_t shipCenter;
		if ( gameShipMode ) {
			const float scaledSpan = maxSpan * shipScale;
			const float dist = std::max( 240.0f, ( scaledSpan * 0.5f ) / std::max( 0.15f, tanHalfY ) * 1.35f );
			VectorSet( shipCenter, dist, 0.0f, 0.0f );
		} else {
			float len = 0.5f * spanZ;
			if ( spanX > spanZ ) {
				len = 0.5f * spanX;
			}
			VectorSet( shipCenter, len / 0.268f, 0.5f * ( mins[1] + maxs[1] ), -0.5f * ( mins[2] + maxs[2] ) );
		}

		const vec3_t localMid = {
			0.5f * ( mins[0] + maxs[0] ),
			0.5f * ( mins[1] + maxs[1] ),
			0.5f * ( mins[2] + maxs[2] ),
		};

		vec3_t tintColor = { 255.0f, 255.0f, 255.0f };
		{
			const Rml::String tint = GetAttribute<Rml::String>( "tint", "" );
			if ( !tint.empty() ) {
				int r = 255, g = 255, b = 255;
				if ( sscanf( tint.c_str(), "%i %i %i", &r, &g, &b ) == 3 ) {
					tintColor[0] = (float)Com_Clampi( 0, 255, r );
					tintColor[1] = (float)Com_Clampi( 0, 255, g );
					tintColor[2] = (float)Com_Clampi( 0, 255, b );
				}
			}
		}

		re.ClearScene();

		if ( skyHandle > 0 ) {
			vec3_t smin, smax;
			re.ModelBounds( skyHandle, smin, smax );
			const float sr = std::max( { 10.0f, 0.5f * ( smax[0] - smin[0] ), 0.5f * ( smax[1] - smin[1] ), 0.5f * ( smax[2] - smin[2] ) } );
			// RDF_NOWORLDMODEL clamps zFar to 2048; keep skydome radius safely inside 2048.
			const float skyScale = 1200.0f / sr;
			refEntity_t sky{};
			sky.reType = RT_MODEL;
			sky.hModel = skyHandle;
			VectorCopy( refdef.vieworg, sky.origin );
			VectorCopy( refdef.vieworg, sky.oldorigin );
			VectorCopy( refdef.vieworg, sky.lightingOrigin );
			vec3_t skyAng = { 0.0f, tSec * 0.45f, 0.0f };
			AnglesToAxis( skyAng, sky.axis );
			VectorScale( sky.axis[0], skyScale, sky.axis[0] );
			VectorScale( sky.axis[1], skyScale, sky.axis[1] );
			VectorScale( sky.axis[2], skyScale, sky.axis[2] );
			sky.nonNormalizedAxes = qtrue;
			sky.renderfx = RF_LIGHTING_ORIGIN | RF_NOSHADOW;
			sky.shaderRGBA[0] = sky.shaderRGBA[1] = sky.shaderRGBA[2] = sky.shaderRGBA[3] = 255;
			re.AddRefEntityToScene( &sky );
		}

		if ( gameShipMode ) {
			vec3_t keyPos = { shipCenter[0] - 420.0f, shipCenter[1] - 340.0f, shipCenter[2] + 320.0f };
			vec3_t rimPos = { shipCenter[0] + 380.0f, shipCenter[1] + 290.0f, shipCenter[2] - 180.0f };
			re.AddLightToScene( keyPos, 2400.0f, 1.00f, 0.94f, 0.86f );
			re.AddLightToScene( rimPos, 1800.0f, 0.34f, 0.58f, 0.96f );
		} else if ( g2valid ) {
			re.AddLightToScene( refdef.vieworg, 500.0f, 0.50f, 0.50f, 0.50f );
		}

		auto submitPart = [&]( qhandle_t hPart ) {
			refEntity_t ent{};
			if ( g2valid ) {
				ent.ghoul2 = &ghoul2;
				ent.radius = 1000.0f;
			} else {
				ent.hModel = hPart;
			}
			ent.renderfx = RF_LIGHTING_ORIGIN | RF_NOSHADOW;
			ent.shaderRGBA[0] = (byte)tintColor[0];
			ent.shaderRGBA[1] = (byte)tintColor[1];
			ent.shaderRGBA[2] = (byte)tintColor[2];
			ent.shaderRGBA[3] = 255;

			AxisCopy( shipAxis, ent.axis );
			if ( gameShipMode ) {
				VectorScale( ent.axis[0], shipScale, ent.axis[0] );
				VectorScale( ent.axis[1], shipScale, ent.axis[1] );
				VectorScale( ent.axis[2], shipScale, ent.axis[2] );
				ent.nonNormalizedAxes = qtrue;
				for ( int c = 0; c < 3; ++c ) {
					ent.origin[c] = shipCenter[c] - (
						localMid[0] * ent.axis[0][c] +
						localMid[1] * ent.axis[1][c] +
						localMid[2] * ent.axis[2][c] );
				}
			} else {
				VectorCopy( shipCenter, ent.origin );
			}
			VectorCopy( ent.origin, ent.oldorigin );
			VectorCopy( shipCenter, ent.lightingOrigin );
			re.AddRefEntityToScene( &ent );
		};

		if ( !partHandles.empty() ) {
			for ( qhandle_t ph : partHandles ) {
				submitPart( ph );
			}
		} else {
			submitPart( handle );
		}

		re.RenderScene( &refdef );
		re.Set2DSpace( 1, 0.0f );
	}

private:
	void LoadShipFromOpeningScene( const Rml::String &skyOverride )
	{
		const char *scenePath = "cinematics/opening_credits.dfscript";
		void *buf = nullptr;
		const long len = FS_ReadFile( scenePath, &buf );
		if ( len <= 0 || !buf ) {
			return;
		}
		std::string text( static_cast<const char *>( buf ), static_cast<size_t>( len ) );
		FS_FreeFile( buf );

		df3::cin::SpaceScene sc;
		std::string err;
		if ( !df3::cin::ParseSpaceScene( text.c_str(), scenePath, sc, err ) ) {
			return;
		}

		if ( !skyOverride.empty() ) {
			skyHandle = re.RegisterModel( skyOverride.c_str() );
		}
		if ( !skyHandle && !sc.skydome.empty() ) {
			// Skip UI stardomes that already bake a static ship silhouette (causes double hull).
			const bool isUiDiorama = ( sc.skydome.find( "sky_ui-" ) != std::string::npos );
			if ( isUiDiorama ) {
				static const char *const kPureDomes[] = {
					"model/sky/sky_stardome-nebula.dfo",
					"model/sky/sky_stardome-black.dfo",
					"model/sky/neb1-stardome.dfo",
				};
				for ( const char *dome : kPureDomes ) {
					if ( FS_ReadFile( dome, nullptr ) > 0 ) {
						skyHandle = re.RegisterModel( dome );
						if ( skyHandle > 0 ) {
							break;
						}
					}
				}
			}
			if ( !skyHandle ) {
				skyHandle = re.RegisterModel( sc.skydome.c_str() );
			}
		}

		for ( const df3::cin::SpaceActor &actor : sc.actors ) {
			if ( actor.startMs == 0 && !actor.model.empty()
				&& actor.model.find( "-04.dfo" ) == std::string::npos ) {
				const qhandle_t ph = re.RegisterModel( actor.model.c_str() );
				if ( ph > 0 ) {
					partHandles.push_back( ph );
				}
			}
		}
	}

	static qboolean IsGhoul2( const Rml::String &name )
	{
		const size_t len = name.size();
		return ( len > 4 && !Q_stricmp( name.c_str() + len - 4, ".glm" ) )
			? qtrue : qfalse;
	}

	void ReleaseModel( void )
	{
		if ( g2valid ) {
			re.G2API_CleanGhoul2Models( ghoul2 );
			g2valid = qfalse;
		}

		handle = 0;
		skyHandle = 0;
		skinHandle = 0;
		partHandles.clear();
		model.clear();
		skin.clear();
		skyRequested.clear();
	}

	float					turned = 0.0f;
	float					dragFrom = 0.0f;
	float					dragX = 0.0f;

	Rml::String				model;
	Rml::String				skin;
	Rml::String				skyRequested;

	qhandle_t				handle = 0;
	qhandle_t				skyHandle = 0;
	qhandle_t				skinHandle = 0;
	std::vector<qhandle_t>	partHandles;
	qboolean				g2valid = qfalse;
	CGhoul2Info_v			ghoul2;
};

static Rml::ElementInstancerGeneric<Df3ModelElement> rml_model_instancer;

void CL_RmlRegisterElements( void )
{
	Rml::Factory::RegisterElementInstancer( "model", &rml_model_instancer );
	CL_RmlRegisterMapElement();
}

#endif // DF3_RMLUI
