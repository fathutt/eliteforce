/*
===========================================================================
Copyright (C) 1999 - 2005, Id Software, Inc.
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors

This file is part of the OpenJK source code.

OpenJK is free software; you can redistribute it and/or modify it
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

#include "q_shared.h"
#include "qcommon.h"

/*
loopback packet header:
4	outgoing sequence (-1 = out-of-band)
4	acknowledge sequence
*/

#define	PACKET_HEADER			8
#define MAX_LOOPDATA            (128 * 1024)

#if (MAX_LOOPDATA < MAX_MSGLEN + PACKET_HEADER + 4)
#error MAX_LOOPDATA must fit at least one full sequenced packet
#endif

cvar_t		*showpackets;
cvar_t		*showdrop;

static const char *netsrcString[2] = {
	"client",
	"server"
};

typedef struct {
	char loopData[MAX_LOOPDATA];
	int			get, send;
} loopback_t;

static loopback_t	*loopbacks = NULL;


void Netchan_Init( void ) {
	if (!loopbacks)
	{
		loopbacks = (loopback_t*) Z_Malloc(sizeof(loopback_t) * 2, TAG_NEWDEL, qtrue);
	}

	showpackets = Cvar_Get ("showpackets", "0", CVAR_TEMP,
		"print every packet sent and received" );
	showdrop = Cvar_Get ("showdrop", "0", CVAR_TEMP,
		"print a line whenever a packet is dropped" );
}

void Netchan_Shutdown()
{
	if (loopbacks)
	{
		Z_Free(loopbacks);
		loopbacks = 0;
	}
}

void Netchan_Setup( netsrc_t sock, netchan_t *chan, netadr_t adr ) {
	memset (chan, 0, sizeof(*chan));

	chan->sock = sock;
	chan->remoteAddress = adr;
	chan->incomingSequence = 0;
	chan->outgoingSequence = 1;
}

void Netchan_Transmit( netchan_t *chan, int length, const byte *data ) {
	msg_t		send;
	byte		send_buf[MAX_MSGLEN + PACKET_HEADER];

	if ( length < 0 || length > MAX_MSGLEN ) {
		Com_Error( ERR_DROP, "Netchan_Transmit: invalid length %i (max %i)", length, MAX_MSGLEN );
	}

	MSG_Init( &send, send_buf, sizeof(send_buf) );
	MSG_WriteLong( &send, chan->outgoingSequence );
	MSG_WriteLong( &send, chan->incomingSequence );
	chan->outgoingSequence++;

	MSG_WriteData( &send, data, length );
	NET_SendPacket( chan->sock, send.cursize, send.data, chan->remoteAddress );

	if ( showpackets->integer ) {
		Com_Printf( "%s send %4i : s=%i ack=%i\n"
			, netsrcString[ chan->sock ]
			, send.cursize
			, chan->outgoingSequence - 1
			, chan->incomingSequence );
	}
}

qboolean Netchan_Process( netchan_t *chan, msg_t *msg ) {
	int			sequence, sequence_ack;

	MSG_BeginReading( msg );
	sequence = MSG_ReadLong( msg );
	sequence_ack = MSG_ReadLong( msg );

	if ( showpackets->integer ) {
		Com_Printf( "%s recv %4i : s=%i ack=%i\n"
			, netsrcString[ chan->sock ]
			, msg->cursize
			, sequence
			, sequence_ack );
	}

	if ( sequence <= chan->incomingSequence ) {
		if ( showdrop->integer || showpackets->integer ) {
			Com_Printf( "%s:Out of order packet %i at %i\n"
				, NET_AdrToString( chan->remoteAddress )
				, sequence
				, chan->incomingSequence );
		}
		return qfalse;
	}

	chan->dropped = sequence - (chan->incomingSequence + 1);
	if ( chan->dropped > 0 ) {
		if ( showdrop->integer || showpackets->integer ) {
			Com_Printf( "%s:Dropped %i packets at %i\n"
			, NET_AdrToString( chan->remoteAddress )
			, chan->dropped
			, sequence );
		}
	}

	chan->incomingSequence = sequence;
	chan->incomingAcknowledged = sequence_ack;

	return qtrue;
}


//==============================================================================

/*
===================
NET_CompareBaseAdr

Compares without the port
===================
*/
qboolean	NET_CompareBaseAdr (netadr_t a, netadr_t b)
{
	if (a.type != b.type)
		return qfalse;

	if (a.type == NA_LOOPBACK)
		return qtrue;

	Com_Printf ("NET_CompareBaseAdr: bad address type\n");
	return qfalse;
}

const char	*NET_AdrToString (netadr_t a)
{
	static	char	s[64];

	if (a.type == NA_LOOPBACK) {
		Com_sprintf (s, sizeof(s), "loopback");
	}

	return s;
}


qboolean	NET_CompareAdr (netadr_t a, netadr_t b)
{
	if (a.type != b.type)
		return qfalse;

	if (a.type == NA_LOOPBACK)
		return qtrue;

	Com_Printf ("NET_CompareAdr: bad address type\n");
	return qfalse;
}


qboolean	NET_IsLocalAddress( netadr_t adr ) {
	return (qboolean)(adr.type == NA_LOOPBACK);
}



/*
=============================================================================

LOOPBACK BUFFERS FOR LOCAL PLAYER

=============================================================================
*/

qboolean	NET_GetLoopPacket (netsrc_t sock, netadr_t *net_from, msg_t *net_message)
{
	int		i;
	loopback_t	*loop;

	loop = &loopbacks[sock];

	//If read and write positions are the same, nothing left to read.
	if (loop->get == loop->send)
		return qfalse;

	//Get read position.  Wrap if too close to end.
	i = loop->get;
	if(i > MAX_LOOPDATA - 4) {
		i = 0;
	}

	// Get length of packet. Copied, not aliased - see the matching write below,
	// which put it at whatever offset the previous packet happened to end at.
	int length;
	memcpy( &length, &loop->loopData[i], sizeof( length ) );
	i += 4;

	//See if entire packet is at end of buffer or part is at the beginning.
	if(i + length <= MAX_LOOPDATA) {
		//Everything fits, full copy.
		memcpy (net_message->data, loop->loopData + i, length);
		net_message->cursize = length;
		i += length;
		loop->get = i;
	} else {
		//Doesn't all fit, partial copy
		const int copyToEnd = MAX_LOOPDATA - i;
		memcpy (net_message->data, loop->loopData + i, copyToEnd);
		memcpy ((char*)net_message->data + copyToEnd,
				loop->loopData, length - copyToEnd);
		net_message->cursize = length;
		loop->get = length - copyToEnd;
	}

	memset (net_from, 0, sizeof(*net_from));
	net_from->type = NA_LOOPBACK;

	return qtrue;
}


void NET_SendLoopPacket (netsrc_t sock, int length, const void *data, netadr_t to)
{
	int		i;
	loopback_t	*loop;

	loop = &loopbacks[sock^1];

	//Make sure there is enough free space in the buffer.
#ifdef _DEBUG
	int freeSpace;
	if(loop->send >= loop->get) {
		freeSpace = MAX_LOOPDATA - (loop->send - loop->get);
	} else {
		freeSpace = loop->get - loop->send;
	}

	assert(freeSpace > length);
#endif // _DEBUG

	//Get write position.  Wrap around if too close to end.
	i = loop->send;
	if(i > MAX_LOOPDATA - 4) {
		i = 0;
	}

	// Write length of packet.
	//
	// Copied rather than aliased. i is wherever the previous packet ended, so
	// it is only aligned by luck, and casting the byte at it to a type that
	// wants four-byte alignment is undefined even where the hardware tolerates
	// it. UndefinedBehaviorSanitizer says so on the first map load:
	//
	//   net_chan.cpp:513: member access within misaligned address for type
	//   'union byteAlias_t', which requires 4 byte alignment
	memcpy( &loop->loopData[i], &length, sizeof( length ) );
	i += 4;

	//See if the whole packet will fit on the end of the buffer or if we
	//need to write part of it back at the beginning.
	if(i + length <= MAX_LOOPDATA) {
		//Everything fits, full copy.
		memcpy (loop->loopData + i, data, length);
		i += length;
		loop->send = i;
	} else {
		//Doesn't all fit, partial copy
		int copyToEnd = MAX_LOOPDATA - i;
		memcpy(loop->loopData + i, data, copyToEnd);
		memcpy(loop->loopData, (char*)data + copyToEnd, length - copyToEnd);
		loop->send = length - copyToEnd;
	}
}

//=============================================================================


void NET_SendPacket( netsrc_t sock, int length, const void *data, netadr_t to ) {

	// sequenced packets are shown in netchan, so just show oob
	if ( showpackets->integer && *(int *)data == -1 )	{
		Com_Printf ("send packet %4i\n", length);
	}

	if ( to.type == NA_LOOPBACK ) {
		NET_SendLoopPacket (sock, length, data, to);
		return;
	}
}

/*
===============
NET_OutOfBandPrint

Sends a text message in an out-of-band datagram
================
*/
void QDECL NET_OutOfBandPrint( netsrc_t sock, netadr_t adr, const char *format, ... ) {
	va_list		argptr;
	char		string[MAX_MSGLEN];

	// set the header
	string[0] = (char) 0xff;
	string[1] = (char) 0xff;
	string[2] = (char) 0xff;
	string[3] = (char) 0xff;

	va_start( argptr, format );
	Q_vsnprintf( string+4, sizeof(string)-4, format, argptr );
	va_end( argptr );

	// send the datagram
	NET_SendPacket( sock, strlen( string ), string, adr );
}



/*
=============
NET_StringToAdr

Traps "localhost" for loopback, passes everything else to system
=============
*/
qboolean	NET_StringToAdr( const char *s, netadr_t *a ) {
	if (!strcmp (s, "localhost")) {
		memset (a, 0, sizeof(*a));
		a->type = NA_LOOPBACK;
		return qtrue;
	}

	a->type = NA_BAD;
	return qfalse;
}

