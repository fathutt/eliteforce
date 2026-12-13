/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#pragma once

// Unified navigation debug rendering for both JA and JO (NAV-01).

void CG_DrawNode( vec3_t origin, int type )
{
	localEntity_t *ex = CG_AllocLocalEntity();
	ex->leType = LE_SPRITE;
	ex->startTime = cg.time;
	ex->endTime = ex->startTime + DF3_MsToUs( 51 );
	VectorCopy( origin, ex->refEntity.origin );
	ex->refEntity.customShader = cgi_R_RegisterShader( "gfx/misc/nav_node" );
	ex->radius = ( type == NODE_FLOATING || type == NODE_GOAL ) ? 32.0f : 16.0f;

	switch ( type )
	{
	case NODE_FLOATING: ex->color[0] = 0;   ex->color[1] = 255; ex->color[2] = 255; break;
	case NODE_GOAL:     ex->color[0] = 255; ex->color[1] = 0;   ex->color[2] = 0;   break;
	case NODE_NAVGOAL:  ex->color[0] = 0;   ex->color[1] = 255; ex->color[2] = 0;   break;
	default:            ex->color[0] = 255; ex->color[1] = 255; ex->color[2] = 0;   break;
	}
}

void CG_DrawRadius( vec3_t origin, unsigned int radius, int type )
{
	(void)type;
	localEntity_t *ex = CG_AllocLocalEntity();
	ex->leType = LE_QUAD;
	ex->radius = (float)radius;
	ex->startTime = cg.time;
	ex->endTime = ex->startTime + DF3_MsToUs( 51 );
	VectorCopy( origin, ex->refEntity.origin );
	ex->refEntity.customShader = cgi_R_RegisterShader( "gfx/misc/nav_radius" );
	ex->color[0] = 0;
	ex->color[1] = 255;
	ex->color[2] = 0;
}

void CG_DrawEdge( vec3_t start, vec3_t end, int type )
{
	vec3_t color = { 155, 155, 155 };
	int64_t duration = DF3_MsToUs( 151 );
	float width = 2.0f;

	switch ( type )
	{
	case EDGE_PATH:
		VectorSet( color, 0, 128, 255 );
		width = 4.0f;
		break;
	case EDGE_PATHBLOCKED:
	case EDGE_BLOCKED:
	case EDGE_FAILED:
	case EDGE_IMPACT_POSSIBLE:
		VectorSet( color, 255, 0, 0 );
		width = 3.0f;
		break;
	case EDGE_FOLLOWPOS:
	case EDGE_VELOCITY:
		VectorSet( color, 0, 255, 0 );
		width = 3.0f;
		break;
	case EDGE_RED_ONESECOND:
	case EDGE_RED_TWOSECOND:
		VectorSet( color, 255, 0, 0 );
		duration = DF3_MsToUs( 1500 );
		width = 3.0f;
		break;
	case EDGE_WHITE_ONESECOND:
	case EDGE_WHITE_TWOSECOND:
		VectorSet( color, 200, 200, 200 );
		duration = DF3_MsToUs( 1500 );
		width = 3.0f;
		break;
	default:
		break;
	}

	FX_AddLine( start, end, width, 1.0f, 0.0f, 1.0f, 1.0f, color, color, duration,
				cgi_R_RegisterShader( "gfx/misc/whiteline2" ), 0 );
}

void CG_DrawCombatPoint( vec3_t origin, int type )
{
	(void)type;
	localEntity_t *ex = CG_AllocLocalEntity();
	ex->leType = LE_SPRITE;
	ex->startTime = cg.time;
	ex->endTime = ex->startTime + DF3_MsToUs( 51 );
	ex->radius = 8.0f;
	VectorCopy( origin, ex->refEntity.origin );
	ex->refEntity.customShader = cgi_R_RegisterShader( "gfx/misc/nav_cpoint" );
	ex->color[0] = 255;
	ex->color[1] = 0;
	ex->color[2] = 255;
}
