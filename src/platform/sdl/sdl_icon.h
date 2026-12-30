/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as published by
the Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef HAZARD_SDL_ICON_H
#define HAZARD_SDL_ICON_H

#include <cstddef>
#include <cstdint>

typedef struct clientWindowIcon_s {
	uint32_t width;
	uint32_t height;
	uint32_t bytes_per_pixel; /* 3:RGB, 4:RGBA */
	uint8_t  pixel_data[32 * 32 * 4 + 1];
} clientWindowIcon_t;

// Procedurally synthesized 32x32 RGBA Hazard Engine badge (navy disc,
// amber-gold & cyan Starfleet/Hazard rim, central delta chevron).
static const clientWindowIcon_t *Sys_ClientWindowIcon( void )
{
	static clientWindowIcon_t HAZARD_WINDOW_ICON = { 32u, 32u, 4u, { 0 } };
	static bool initialized = false;

	if ( !initialized )
	{
		initialized = true;
		for ( int y = 0; y < 32; ++y )
		{
			const int dy = 2 * y - 31;
			for ( int x = 0; x < 32; ++x )
			{
				const int dx = 2 * x - 31;
				const int adx = ( dx < 0 ) ? -dx : dx;
				const int r2 = dx * dx + dy * dy;

				uint8_t r = 0u, g = 0u, b = 0u, a = 0u;
				if ( r2 <= 29 * 29 )
				{
					a = 255u;
					if ( r2 >= 25 * 25 )
					{
						// Gold outer rim
						r = 232u; g = 178u; b = 56u;
					}
					else if ( r2 >= 22 * 22 )
					{
						// Cyan inner ring
						r = 48u; g = 168u; b = 224u;
					}
					else
					{
						// Deep navy field
						r = 14u; g = 24u; b = 44u;
					}

					// Central Hazard delta chevron
					if ( y >= 6 && y <= 24 )
					{
						const int outerHalf = ( ( y - 5 ) * 7 ) / 5;
						const int notchHalf = ( y > 18 ) ? ( ( ( y - 17 ) * 8 ) / 5 ) : -1;
						if ( adx <= outerHalf && adx > notchHalf )
						{
							r = 248u; g = 204u; b = 72u;
						}
					}
				}

				const std::size_t off = static_cast<std::size_t>( ( y * 32 + x ) * 4 );
				HAZARD_WINDOW_ICON.pixel_data[off + 0] = r;
				HAZARD_WINDOW_ICON.pixel_data[off + 1] = g;
				HAZARD_WINDOW_ICON.pixel_data[off + 2] = b;
				HAZARD_WINDOW_ICON.pixel_data[off + 3] = a;
			}
		}
	}

	return &HAZARD_WINDOW_ICON;
}

#endif // HAZARD_SDL_ICON_H
