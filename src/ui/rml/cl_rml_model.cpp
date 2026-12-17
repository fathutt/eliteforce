/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Saber .dfscript catalog and custom <model> RmlUi element (UI-96).

#include "cl_rml_local.h"
#include "core/saber_catalog.h"
#include "client/cl_players.h"
#include "client/cl_moves.h"

// FMT-18: Single shared .dfscript saber catalog backing RmlUi screens and `sabers` cmd.
namespace {

df3::saber::Catalog s_rmlSabers;
bool s_rmlSabersLoaded = false;

void RmlSabersLoadFile( const char *vfsPath )
{
	char *buf = nullptr;
	const int len = FS_ReadFile( vfsPath, (void **)&buf );
	if ( len <= 0 || !buf ) {
		if ( buf ) FS_FreeFile( buf );
		return;
	}
	std::string err;
	if ( !s_rmlSabers.LoadFromText( buf, (size_t)len, vfsPath, err ) ) {
		Com_Printf( S_COLOR_YELLOW "sabers: failed to parse %s: %s\n", vfsPath, err.c_str() );
	}
	FS_FreeFile( buf );
}

void RmlSabersEnsure( void )
{
	if ( s_rmlSabersLoaded ) {
		return;
	}
	s_rmlSabersLoaded = true;
	s_rmlSabers.Clear();

	int fileCount = 0;
	char **files = FS_ListFiles( "template/sabers", ".dfscript", &fileCount );
	if ( files ) {
		for ( int i = 0; i < fileCount; ++i ) {
			RmlSabersLoadFile( va( "template/sabers/%s", files[i] ) );
		}
		FS_FreeFileList( files );
	}
	RmlSabersLoadFile( "sabers.dfscript" );
}

} // namespace

int CL_SaberCount( void )
{
	RmlSabersEnsure();
	return (int)s_rmlSabers.Count();
}

const char *CL_SaberName( int saber )
{
	RmlSabersEnsure();
	if ( saber < 0 || (size_t)saber >= s_rmlSabers.Count() ) {
		return "";
	}
	return s_rmlSabers.At( (size_t)saber ).id.c_str();
}

int CL_SaberIndex( const char *name )
{
	RmlSabersEnsure();
	return s_rmlSabers.IndexOf( name );
}

static const char *CL_SaberModel( const char *saberName )
{
	RmlSabersEnsure();
	const df3::saber::SaberDef *def = s_rmlSabers.Find( saberName );
	return ( def && !def->model.empty() ) ? def->model.c_str() : "models/weapons2/saber/saber_w.glm";
}

static const char *CL_SaberSkin( const char *saberName )
{
	RmlSabersEnsure();
	const df3::saber::SaberDef *def = s_rmlSabers.Find( saberName );
	return ( def && !def->customSkin.empty() ) ? def->customSkin.c_str() : "";
}

const char *CL_SaberProperName( const char *saberName )
{
	RmlSabersEnsure();
	const df3::saber::SaberDef *def = s_rmlSabers.Find( saberName );
	if ( def && !def->name.empty() ) {
		return def->name.c_str();
	}
	return saberName ? saberName : "";
}

static saberType_t CL_SaberType( const char *saberName )
{
	RmlSabersEnsure();
	const df3::saber::SaberDef *def = s_rmlSabers.Find( saberName );
	return def ? (saberType_t)df3::saber::ParseSaberTypeId( def->type.c_str() ) : SABER_SINGLE;
}

static int CL_SaberNumBlades( const char *saberName )
{
	RmlSabersEnsure();
	const df3::saber::SaberDef *def = s_rmlSabers.Find( saberName );
	return def ? def->numBlades : 1;
}

static qboolean CL_SaberBladeShown( const char *saberName, int blade )
{
	RmlSabersEnsure();
	const df3::saber::SaberDef *def = s_rmlSabers.Find( saberName );
	if ( !def || blade < 0 || blade >= df3::saber::kMaxBlades ) {
		return qtrue;
	}
	return def->bladeShown[blade] ? qtrue : qfalse;
}

static float CL_SaberBladeLength( const char *saberName, int blade )
{
	RmlSabersEnsure();
	const df3::saber::SaberDef *def = s_rmlSabers.Find( saberName );
	if ( !def || blade < 0 || blade >= df3::saber::kMaxBlades ) {
		return 40.0f;
	}
	return def->bladeLength[blade];
}

static float CL_SaberBladeRadius( const char *saberName, int blade )
{
	RmlSabersEnsure();
	const df3::saber::SaberDef *def = s_rmlSabers.Find( saberName );
	if ( !def || blade < 0 || blade >= df3::saber::kMaxBlades ) {
		return 3.0f;
	}
	return def->bladeRadius[blade];
}

saber_colors_t CL_SaberColor( const char *name )
{
	return (saber_colors_t)df3::saber::ParseSaberColorId( name );
}

const char *CL_SaberColorName( saber_colors_t color )
{
	return df3::saber::SaberColorName( (int)color );
}

static qboolean Rml_SaberBladeAt( CGhoul2Info_v &ghoul2, int saberModel,
	const char *saberName, saberType_t type, int blade,
	const vec3_t angles, const vec3_t origin, float scale,
	vec3_t bladeOrigin, vec3_t bladeDir )
{
	mdxaBone_t	boltMatrix;
	vec3_t		axis[3];
	qboolean	tagHack = qfalse;

	if ( saberModel < 0 || saberModel >= (int)ghoul2.size() ) {
		return qfalse;
	}

	int bolt = re.G2API_AddBolt( &ghoul2[saberModel], va( "*blade%d", blade + 1 ) );
	if ( bolt == -1 ) {
		tagHack = qtrue;
		bolt = re.G2API_AddBolt( &ghoul2[saberModel], "*flash" );
		if ( bolt == -1 ) {
			static char lastComplaint[MAX_QPATH] = { 0 };
			if ( Q_stricmp( lastComplaint, saberName ) ) {
				Q_strncpyz( lastComplaint, saberName, sizeof( lastComplaint ) );
				Com_Printf( S_COLOR_YELLOW "saber %s: neither *blade%d nor *flash is a bolt, so this hilt has no blade\n",
					saberName, blade + 1 );
			}
			return qfalse;
		}
	}

	re.G2API_GetBoltMatrix( ghoul2, saberModel, bolt, &boltMatrix, angles,
		origin, cls.realtime, nullptr, vec3_origin );

	vec3_t at;
	re.G2API_GiveMeVectorFromMatrix( boltMatrix, ORIGIN, at );
	VectorCopy( at, bladeOrigin );
	re.G2API_GiveMeVectorFromMatrix( boltMatrix, NEGATIVE_X, axis[0] );
	re.G2API_GiveMeVectorFromMatrix( boltMatrix, NEGATIVE_Y, axis[1] );
	re.G2API_GiveMeVectorFromMatrix( boltMatrix, POSITIVE_Z, axis[2] );

	if ( tagHack ) {
		switch ( type ) {
		case SABER_STAFF:
			if ( blade == 1 ) {
				VectorScale( axis[0], -1.0f, axis[0] );
				VectorMA( bladeOrigin, 16.0f * scale, axis[0], bladeOrigin );
			}
			break;
		case SABER_BROAD:
			if ( blade == 0 ) VectorMA( bladeOrigin, -1.0f * scale, axis[1], bladeOrigin );
			else if ( blade == 1 ) VectorMA( bladeOrigin, 1.0f * scale, axis[1], bladeOrigin );
			break;
		case SABER_PRONG:
			if ( blade == 0 ) VectorMA( bladeOrigin, -3.0f * scale, axis[1], bladeOrigin );
			else if ( blade == 1 ) VectorMA( bladeOrigin, 3.0f * scale, axis[1], bladeOrigin );
			break;
		case SABER_SAI:
			if ( blade == 1 ) VectorMA( bladeOrigin, -3.0f * scale, axis[1], bladeOrigin );
			else if ( blade == 2 ) VectorMA( bladeOrigin, 3.0f * scale, axis[1], bladeOrigin );
			break;
		case SABER_CLAW:
			if ( blade >= 0 && blade <= 2 ) {
				VectorMA( bladeOrigin, 2.0f * scale, axis[0], bladeOrigin );
				VectorMA( bladeOrigin, 2.0f * scale, axis[2], bladeOrigin );
				if ( blade == 1 ) VectorMA( bladeOrigin, 2.0f * scale, axis[1], bladeOrigin );
				else if ( blade == 2 ) VectorMA( bladeOrigin, -2.0f * scale, axis[1], bladeOrigin );
			}
			break;
		case SABER_ARC:
			VectorSubtract( axis[1], axis[2], axis[1] );
			VectorNormalize( axis[1] );
			if ( blade == 0 ) {
				VectorMA( bladeOrigin, 8.0f * scale, axis[0], bladeOrigin );
				VectorScale( axis[0], 0.75f, axis[0] );
				VectorScale( axis[1], 0.25f, axis[1] );
				VectorAdd( axis[0], axis[1], axis[0] );
			} else if ( blade == 1 ) {
				VectorScale( axis[0], 0.25f, axis[0] );
				VectorScale( axis[1], 0.75f, axis[1] );
				VectorAdd( axis[0], axis[1], axis[0] );
			} else if ( blade == 2 ) {
				VectorMA( bladeOrigin, -8.0f * scale, axis[0], bladeOrigin );
				VectorScale( axis[0], -0.25f, axis[0] );
				VectorScale( axis[1], 0.75f, axis[1] );
				VectorAdd( axis[0], axis[1], axis[0] );
			} else if ( blade == 3 ) {
				VectorMA( bladeOrigin, -16.0f * scale, axis[0], bladeOrigin );
				VectorScale( axis[0], -0.75f, axis[0] );
				VectorScale( axis[1], 0.25f, axis[1] );
				VectorAdd( axis[0], axis[1], axis[0] );
			}
			break;
		case SABER_STAR:
			if ( blade == 1 ) {
				VectorScale( axis[0], 0.33f, axis[0] ); VectorScale( axis[2], 0.67f, axis[2] );
				VectorAdd( axis[0], axis[2], axis[0] );
			} else if ( blade == 2 ) {
				VectorScale( axis[0], -0.33f, axis[0] ); VectorScale( axis[2], 0.67f, axis[2] );
				VectorAdd( axis[0], axis[2], axis[0] );
			} else if ( blade == 3 ) {
				VectorScale( axis[0], -1.0f, axis[0] );
			} else if ( blade == 4 ) {
				VectorScale( axis[0], -0.33f, axis[0] ); VectorScale( axis[2], -0.67f, axis[2] );
				VectorAdd( axis[0], axis[2], axis[0] );
			} else if ( blade == 5 ) {
				VectorScale( axis[0], 0.33f, axis[0] ); VectorScale( axis[2], -0.67f, axis[2] );
				VectorAdd( axis[0], axis[2], axis[0] );
			}
			VectorMA( bladeOrigin, 8.0f * scale, axis[0], bladeOrigin );
			break;
		case SABER_TRIDENT:
			if ( blade == 0 ) VectorMA( bladeOrigin, 24.0f * scale, axis[0], bladeOrigin );
			else if ( blade == 1 ) {
				VectorMA( bladeOrigin, -6.0f * scale, axis[1], bladeOrigin );
				VectorMA( bladeOrigin, 24.0f * scale, axis[0], bladeOrigin );
			} else if ( blade == 2 ) {
				VectorMA( bladeOrigin, 6.0f * scale, axis[1], bladeOrigin );
				VectorMA( bladeOrigin, 24.0f * scale, axis[0], bladeOrigin );
			} else if ( blade == 3 ) {
				VectorMA( bladeOrigin, -32.0f * scale, axis[0], bladeOrigin );
				VectorScale( axis[0], -1.0f, axis[0] );
			}
			break;
		default:
			break;
		}
	}

	VectorCopy( axis[0], bladeDir );
	return qtrue;
}

static void CL_SaberDrawBlades( CGhoul2Info_v &ghoul2, int saberModel,
	const char *saberName, saber_colors_t color,
	const vec3_t angles, const vec3_t origin, float scale )
{
	if ( !saberName || !saberName[0] ) {
		return;
	}
	const saberType_t type = CL_SaberType( saberName );
	if ( type == SABER_SITH_SWORD ) {
		return;
	}
	const int blades = CL_SaberNumBlades( saberName );
	for ( int i = 0; i < blades; ++i ) {
		if ( !CL_SaberBladeShown( saberName, i ) ) {
			continue;
		}
		vec3_t bladeOrigin, bladeDir;
		if ( !Rml_SaberBladeAt( ghoul2, saberModel, saberName, type, i,
				angles, origin, scale, bladeOrigin, bladeDir ) ) {
			continue;
		}
		const float bladeLength = CL_SaberBladeLength( saberName, i );
		if ( bladeLength >= 0.5f ) {
			refEntity_t saber;
			memset( &saber, 0, sizeof( saber ) );
			saber.reType = RT_SABER;
			VectorCopy( bladeOrigin, saber.origin );
			VectorCopy( bladeDir, saber.axis[0] );
			saber.saberLength = bladeLength;
			saber.radius = CL_SaberBladeRadius( saberName, i );
			saber.skinNum = (int)color;
			saber.shaderTime = (float)( i + 1 ) * 1.37f;
			saber.shaderTexCoord[0] = 0.0f;
			re.AddRefEntityToScene( &saber );
		}
	}
}

static void CL_RmlSabers_f( void )
{
	const int count = CL_SaberCount();
	for ( int i = 0; i < count; ++i ) {
		const char *name = CL_SaberName( i );
		const int blades = CL_SaberNumBlades( name );
		Com_Printf( "sabers: %s, model %s, type %i, %i blade(s), length %.1f, radius %.1f, shown %i\n",
			name,
			CL_SaberModel( name ),
			(int)CL_SaberType( name ),
			blades,
			CL_SaberBladeLength( name, 0 ),
			CL_SaberBladeRadius( name, 0 ),
			CL_SaberBladeShown( name, 0 ) ? 1 : 0 );
		for ( int blade = 1; blade < blades; ++blade ) {
			Com_Printf( "sabers: %s blade %i, length %.1f, radius %.1f, shown %i\n",
				name, blade + 1,
				CL_SaberBladeLength( name, blade ),
				CL_SaberBladeRadius( name, blade ),
				CL_SaberBladeShown( name, blade ) ? 1 : 0 );
		}
	}
	Com_Printf( "sabers: %i hilt(s) in %zu byte(s)\n", count, s_rmlSabers.TotalBytes() );
}

void CL_RmlSabersForget( void )
{
	s_rmlSabers.Clear();
	s_rmlSabersLoaded = false;
}

void CL_RmlInitSabers( void )
{
	Cmd_AddCommand( "sabers", CL_RmlSabers_f );
}


#ifdef DF3_RMLUI

class Df3ModelElement : public Rml::Element
{
public:
	Df3ModelElement( const Rml::String &tag ) : Rml::Element( tag ) {}

	// The renderer is still there when this runs. RmlUi's contexts are removed
	// in CL_RmlRendererLost before CL_ShutdownRef, and Rml::Shutdown happens in
	// CL_RmlShutdown before it too - so a Ghoul2 instance released here is
	// released into a renderer that still owns it. That ordering is the whole
	// reason this destructor is allowed to exist.
	~Df3ModelElement() override
	{
		Release();
	}

	/*
	=================
	TURNED BY DRAGGING, and the model is turned rather than the camera.

	The angle is kept HERE rather than written back into the attribute. An
	attribute is what the document said, and a document that got rewritten
	every frame a mouse moved would be a document nobody could read to find
	out what the screen was set up to show. So the attribute stays the
	starting angle and this is how far the person has turned it from there.

	Around the upright axis only. A preview turned about a horizontal one goes
	over on its side, and the camera here stands back by a distance worked out
	from the bounds of a model that is standing up - so a model laid flat
	reaches past its own element. Turning a character round to look at its
	back is the thing people actually want, and it is the free one.

	The drag events arrive only if the RCSS says "drag: drag" on the element;
	without it RmlUi treats a press inside as a click and nothing else. That is
	a property of the document, so a screen that does not want its preview
	turned simply does not say it.
	=================
	*/
	void ProcessDefaultAction( Rml::Event &event ) override
	{
		Rml::Element::ProcessDefaultAction( event );

		if ( event == Rml::EventId::Dragstart ) {
			dragX = event.GetParameter< float >( "mouse_x", 0.0f );
			dragFrom = turned;
			return;
		}

		if ( event != Rml::EventId::Drag ) {
			return;
		}

		const float x = event.GetParameter< float >( "mouse_x", 0.0f );

		// A DEGREE PER PIXEL of the document, which is not an arbitrary
		// constant: the document is 640 wide, so dragging across the whole of
		// it turns the model most of the way round and dragging across a
		// preview a fifth that wide still turns it far enough to see the side.
		// A rate tied to the element's own width would turn a small preview
		// faster than a large one for the same hand movement.
		turned = dragFrom + ( x - dragX );

		// Kept in one turn so the number stays readable to anything that
		// prints it, and because a value that grows without bound is a value
		// that eventually loses precision where it matters.
		while ( turned >= 360.0f ) {
			turned -= 360.0f;
		}

		while ( turned < 0.0f ) {
			turned += 360.0f;
		}
	}

	void OnRender() override
	{
		Rml::String name = GetAttribute<Rml::String>( "model", "" );
		const Rml::String skinName = GetAttribute<Rml::String>( "skin", "" );

		// THE HILT, and it can be the whole model or a thing in a hand.
		//
		// A screen that shows a sabre on its own says saber= and nothing else,
		// and the hilt becomes the model. A screen that shows a person holding
		// one says both, and the hilt is a SECOND skeleton bolted to the first
		// - which is the arrangement the whole character screen wants: one
		// preview, and every choice on the screen visible in it.
		const Rml::String saberName = GetAttribute<Rml::String>( "saber", "" );
		const Rml::String bladeName = GetAttribute<Rml::String>( "blade", "" );
		const Rml::String animName = GetAttribute<Rml::String>( "anim", "" );

		if ( name.empty() && !saberName.empty() ) {
			name = CL_SaberModel( saberName.c_str() );
		}

		if ( name.empty() ) {
			return;
		}

		// REBUILT WHEN EITHER STRING CHANGES, not once. A screen that offers a
		// choice of model or of skin changes the attribute and expects the next
		// frame to show it, and a cached instance keyed on nothing would show
		// the first thing the document ever said.
		if ( model != name || skin != skinName || saber != saberName ) {
			Release();

			model = name;
			skin = skinName;
			saber = saberName;
			anim.clear();	// a new skeleton has no animation on it yet

			if ( IsGhoul2( name ) ) {
				re.G2API_InitGhoul2Model( ghoul2, name.c_str(), 0, 0, 0, 0, 0 );
				g2valid = re.G2API_HaveWeGhoul2Models( ghoul2 );

				if ( g2valid && !skin.empty() ) {
					skinHandle = re.RegisterSkin( skin.c_str() );

					// The skin goes on the INSTANCE as well as on the entity
					// below, and only the entity's is proven here: removing
					// this call changes nothing the lane can see, removing the
					// entity's turns every model back to the material baked
					// into it. The two do different jobs - this one switches
					// surfaces on and off, the entity's chooses materials - and
					// the fixture's model has ONE surface that is always on, so
					// there is nothing here for a skin to hide. Kept because the
					// old interface makes both calls and real player skins do
					// hide surfaces; recorded as a blind spot rather than left
					// looking checked.
					re.G2API_SetSkin( &ghoul2[0], 0, skinHandle );
				}

				// A SECOND SKELETON IN THE FIRST ONE'S HAND.
				if ( g2valid && !saber.empty()
						&& Q_stricmp( name.c_str(),
							CL_SaberModel( saber.c_str() ) ) == 0 ) {
					// The hilt IS the model. Instance zero, nothing to attach.
					saberModel = 0;
				} else if ( g2valid && !saber.empty() ) {
					const char *hilt = CL_SaberModel( saber.c_str() );

					if ( hilt[0] ) {
						saberModel = re.G2API_InitGhoul2Model( ghoul2, hilt,
							0, 0, 0, 0, 0 );

						if ( saberModel > 0 ) {
							const char *hiltSkin = CL_SaberSkin( saber.c_str() );

							if ( hiltSkin[0] ) {
								re.G2API_SetSkin( &ghoul2[saberModel], 0,
									re.RegisterSkin( hiltSkin ) );
							}

							// WHERE IT HANGS, and the document says.
							const Rml::String boltName =
								GetAttribute<Rml::String>( "bolt", "*r_hand" );
							const int bolt = re.G2API_AddBolt( &ghoul2[0],
								boltName.c_str() );

							if ( bolt < 0 ) {
								Com_Printf( S_COLOR_YELLOW "RmlUi: %s has no "
									"bolt called %s, so the hilt is not in its "
									"hand\n", name.c_str(), boltName.c_str() );
							} else {
								re.G2API_AttachG2Model( &ghoul2[saberModel],
									&ghoul2[0], bolt, 0 );
							}
						} else {
							// SAID, because a hilt that does not load leaves a
							// character standing empty-handed and that looks
							// exactly like a screen that was never asked to
							// show one.
							Com_Printf( S_COLOR_YELLOW "RmlUi: the hilt %s "
								"(%s) did not load\n", saber.c_str(), hilt );
							saberModel = -1;
						}
					}
				}
			} else {
				handle = re.RegisterModel( name.c_str() );
			}
		}

		if ( !handle && !g2valid ) {
			return;
		}

		const Rml::Vector2f pos = GetAbsoluteOffset( Rml::BoxArea::Border );
		const Rml::Vector2f size = GetBox().GetSize( Rml::BoxArea::Border );

		if ( size.x < 1.0f || size.y < 1.0f ) {
			return;
		}

		// The element's box, in window pixels.
		const float vidW = (float)cls.glconfig.vidWidth;
		const float vidH = (float)cls.glconfig.vidHeight;

		if ( rml_spaceW < 1.0f || rml_spaceH < 1.0f ) {
			return;
		}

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
		refdef.fov_x = 45;
		refdef.fov_y = 45;
		refdef.time = DF3_UsToMs( cls.realtime );

		// A MAN-SIZED BOX when nobody can be asked.
		vec3_t mins, maxs;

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
		} else {
			re.ModelBounds( handle, mins, maxs );
		}

		refEntity_t ent;

		memset( &ent, 0, sizeof( ent ) );

		if ( g2valid ) {
			ent.ghoul2 = &ghoul2;
			// UI-58: ghoul2[0].mSkin (and ghoul2[saberModel].mSkin when present)
			// already holds the per-instance renderer skin handle from G2API_SetSkin.
			// Leaving ent.customSkin at 0 avoids bleeding the character's skin onto
			// an attached saber hilt that has no custom skin of its own.

			// A radius the renderer cannot work out for itself, for the same
			// reason as the bounds. Zero means culled.
			ent.radius = 1000.0f;
		} else {
			ent.hModel = handle;
		}

		// The same two flags the old interface used, and no light in the scene.
		// A view with RDF_NOWORLDMODEL has no light grid to sample, so the
		// renderer falls back to fixed constants for the entity - and an
		// entity lit from a point of its own instead is lit by nothing at all.
		// Measured: the first version of this drew a model that was there,
		// registered, and black on a nearly black background.
		ent.renderfx = RF_LIGHTING_ORIGIN | RF_NOSHADOW;

		// THE TINT, and it is not a colour of the whole model.
		ent.shaderRGBA[0] = ent.shaderRGBA[1] = ent.shaderRGBA[2] = 255;
		ent.shaderRGBA[3] = 255;

		{
			const Rml::String tint = GetAttribute<Rml::String>( "tint", "" );

			if ( !tint.empty() ) {
				int r = 255, g = 255, b = 255;

				if ( sscanf( tint.c_str(), "%i %i %i", &r, &g, &b ) == 3 ) {
					ent.shaderRGBA[0] = (byte)Com_Clampi( 0, 255, r );
					ent.shaderRGBA[1] = (byte)Com_Clampi( 0, 255, g );
					ent.shaderRGBA[2] = (byte)Com_Clampi( 0, 255, b );
				}
			}
		}

		// Far enough back that the model nearly fills the box, which is the
		// same arithmetic the old interface used: half the longest dimension
		// divided by the tangent of half the field of view.
		float len = 0.5f * ( maxs[2] - mins[2] );

		if ( maxs[0] - mins[0] > maxs[2] - mins[2] ) {
			len = 0.5f * ( maxs[0] - mins[0] );
		}

		ent.origin[0] = len / 0.268f;
		ent.origin[1] = 0.5f * ( mins[1] + maxs[1] );
		ent.origin[2] = -0.5f * ( mins[2] + maxs[2] );

		// The angle is the document's, and it is not decoration: a model whose
		// faces point away from the camera is drawn, culled and invisible, and
		// there is nothing in the frame to say which of those happened.
		if ( g2valid && animName != anim ) {
			anim = animName;

			if ( !anim.empty() ) {
				clAnimation_t	found;
				const char		*gla = re.G2API_GetGLAName( &ghoul2[0] );

				if ( CL_AnimForName( gla, anim.c_str(), &found ) ) {
					// FREEZE ON THE LAST FRAME OF A MOVE THAT ENDS, and loop
					// one that does not. The old screen called this a special
					// hack for the moves menu; it is the only sensible thing a
					// still preview can do with a jump.
					const int flags = ( found.loopFrames == -1 )
						? ( BONE_ANIM_OVERRIDE_FREEZE | BONE_ANIM_BLEND )
						: ( BONE_ANIM_OVERRIDE_LOOP | BONE_ANIM_BLEND );

					re.G2API_SetBoneAnim( &ghoul2[0], "model_root",
						found.firstFrame, found.firstFrame + found.numFrames,
						flags, 50.0f / (float)found.frameLerp,
						cls.realtime, -1, DF3_MsToUs( 150 ) );

					// SAID, and the frame range is the reason.
					Com_Printf( "model: %s does %s, frames %i..%i\n",
						model.c_str(), anim.c_str(),
						found.firstFrame,
						found.firstFrame + found.numFrames );
				} else {
					Com_Printf( "model: %s has no animation called %s\n",
						model.c_str(), anim.c_str() );
				}
			}
		}

		// Unified .dfo models (characters and props alike) face +X in model
		// space; yaw=180 turns them to face the camera looking down +X.
		const float yaw = (float)Q_atof( GetAttribute<Rml::String>( "yaw", "180" ).c_str() )
			+ turned;
		vec3_t angles = { 0.0f, yaw, 0.0f };

		AnglesToAxis( angles, ent.axis );
		VectorCopy( ent.origin, ent.oldorigin );
		VectorCopy( refdef.vieworg, ent.lightingOrigin );

		re.ClearScene();

		// A LIGHT FOR THE SKELETON AND NONE FOR THE PLAIN MODEL, which reads
		// like an inconsistency and is a measurement. RF_LIGHTING_ORIGIN with
		// no light in a world-less view leaves the renderer's fixed constants,
		// which is what makes the hilt visible; the same treatment on a
		// character is what the old interface never did, and it lights one from
		// the view the way that interface does.
		// PBR-14: R_SetupEntityLighting already provides ambient (~0.35) +
		// directed (~0.59) for RDF_NOWORLDMODEL. Keep the camera fill light
		// moderate (0.50 instead of 1.0) so total lighting stays <= 1.0 instead
		// of blowing out menu characters at 1.58+.
		if ( g2valid ) {
			re.AddLightToScene( refdef.vieworg, 500.0f, 0.50f, 0.50f, 0.50f );
		}

		re.AddRefEntityToScene( &ent );

		// AND THE BLADES, after the thing that carries them and before the
		// scene is rendered.
		if ( g2valid && !saber.empty() && saberModel >= 0 ) {
			CL_SaberDrawBlades( ghoul2, saberModel, saber.c_str(),
				CL_SaberColor( bladeName.c_str() ), angles, ent.origin, 1.0f );
		}

		re.RenderScene( &refdef );

		// The interface's own 2D space, because the scene just replaced it and
		// everything drawn after this element is a rectangle again. SCREEN and
		// not FRAME - it has to be the space the rest of the document is in, and
		// putting the frame back here is how the rows after a <model> ended up
		// laid out against a different width than the rows before it.
		re.Set2DSpace( 1, 0.0f );
	}

private:
	static qboolean IsGhoul2( const Rml::String &name )
	{
		const size_t len = name.size();

		return ( len > 4 && !Q_stricmp( name.c_str() + len - 4, ".glm" ) )
			? qtrue : qfalse;
	}

	void Release( void )
	{
		if ( g2valid ) {
			re.G2API_CleanGhoul2Models( ghoul2 );
			g2valid = qfalse;
		}

		handle = 0;
		skinHandle = 0;
		saberModel = -1;
		model.clear();
		skin.clear();
		saber.clear();
	}

	// How far a person has turned it, and where they started. NOT cleared by
	// Release: changing the skin on a model somebody has turned round should
	// not spin it back to the front.
	float			turned = 0.0f;
	float			dragFrom = 0.0f;
	float			dragX = 0.0f;

	Rml::String		model;
	Rml::String		skin;
	Rml::String		saber;
	Rml::String		anim;

	// Which instance in the vector the hilt is, or -1 for no hilt. Zero is a
	// real answer - a screen showing a sabre alone - so "none" cannot be zero.
	int				saberModel = -1;
	qhandle_t		handle = 0;
	qhandle_t		skinHandle = 0;
	qboolean		g2valid = qfalse;
	CGhoul2Info_v	ghoul2;
};

// The instancer outlives Rml::Shutdown deliberately: RmlUi keeps the pointer it
// was given, and an instancer owned by something that dies on a map load is the
// shape that already cost this project three crashes.
static Rml::ElementInstancerGeneric<Df3ModelElement> rml_model_instancer;

void CL_RmlRegisterElements( void )
{
	Rml::Factory::RegisterElementInstancer( "model", &rml_model_instancer );
	CL_RmlRegisterMapElement();
}

#endif // DF3_RMLUI
