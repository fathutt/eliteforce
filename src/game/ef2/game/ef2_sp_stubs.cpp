// Single-player stubs for removed EF2 Holomatch MP & Quake 3 BotLib subsystems (per SCOPE.md).

#include "g_local.h"
#include "mp_manager.hpp"

MultiplayerManager multiplayerManager;
str playersLastTeam[ MAX_CLIENTS ];

CLASS_DECLARATION( Class, MultiplayerManager, NULL )
{
	{ NULL, NULL }
};

MultiplayerManager::MultiplayerManager()
	: _inMultiplayerGame( false )
	, _gameStarted( false )
	, _gameOver( false )
	, _multiplayerGame( NULL )
	, _allowFighting( true )
	, _playerData( NULL )
	, _awardSystem( NULL )
	, _voteTime( 0.0f )
	, _voteYes( 0 )
	, _voteNo( 0 )
	, _numVoters( 0 )
	, _declareWinnerTime( 0.0f )
	, _declaredWinner( false )
	, _needToAddBots( false )
	, _inMatch( false )
	, _talkingIconIndex( 0 )
	, _waitingToRespawnIconIndex( 0 )
	, _restartMatchTime( 0.0f )
	, _respawnTime( 0.0f )
	, _oldFlags( 0 )
{
}

MultiplayerManager::~MultiplayerManager() {}

void MultiplayerManager::init( void ) {}
void MultiplayerManager::cleanup( qboolean ) {}
void MultiplayerManager::update( float ) {}
bool MultiplayerManager::inMultiplayer( void ) { return false; }
bool MultiplayerManager::checkFlag( unsigned int ) { return false; }
bool MultiplayerManager::isFightingAllowed( void ) { return true; }
bool MultiplayerManager::fullCollision( void ) { return false; }

void MultiplayerManager::initMultiplayerGame( void ) {}
void MultiplayerManager::initItems( void ) {}
void MultiplayerManager::addPlayer( Player * ) {}
void MultiplayerManager::removePlayer( Player * ) {}

void MultiplayerManager::applySpeedModifiers( Player *, int * ) {}
void MultiplayerManager::applyJumpModifiers( Player *, int * ) {}
void MultiplayerManager::applyAirAccelerationModifiers( Player *, int * ) {}

bool MultiplayerManager::canPickup( Player *, MultiplayerItemType, const char * ) { return true; }
void MultiplayerManager::pickedupItem( Player *, MultiplayerItemType, const char * ) {}

void MultiplayerManager::changePlayerModel( Player *, const char *, bool ) {}
void MultiplayerManager::changePlayerName( Player *, const str & ) {}
void MultiplayerManager::playerDead( Player * ) {}
void MultiplayerManager::playerKilled( Player *, Player *, Entity *, int ) {}
float MultiplayerManager::playerDamaged( Player *, Player *, float damage, int ) { return damage; }
void MultiplayerManager::playerTookDamage( Player *, Player *, float, int ) {}
void MultiplayerManager::playerFired( Player * ) {}
float MultiplayerManager::getModifiedKnockback( Player *, Player *, float knockback ) { return knockback; }

void MultiplayerManager::itemTouched( Player *, MultiplayerItem * ) {}
void MultiplayerManager::itemDestroyed( Player *, MultiplayerItem * ) {}
float MultiplayerManager::itemDamaged( MultiplayerItem *, Player *, float damage, int ) { return damage; }
void MultiplayerManager::itemUsed( Entity *, MultiplayerItem * ) {}
void MultiplayerManager::playerUsed( Player *, Player *, Equipment * ) {}

void MultiplayerManager::score( Player * ) {}
void MultiplayerManager::respawnPlayer( Player *, bool ) {}
Entity *MultiplayerManager::getSpawnPoint( Player * ) { return NULL; }

bool MultiplayerManager::isPlayerSpectator( Player *, SpectatorTypes ) { return false; }
Player *MultiplayerManager::getPlayerSpectating( Player * ) { return NULL; }

int MultiplayerManager::getPoints( Player * ) { return 0; }
int MultiplayerManager::getKills( Player * ) { return 0; }
int MultiplayerManager::getDeaths( Player * ) { return 0; }
int MultiplayerManager::getTeamPoints( const str & ) { return 0; }

int MultiplayerManager::getStat( Player *, int ) { return 0; }
int MultiplayerManager::getIcon( Player *, int ) { return 0; }
int MultiplayerManager::getInfoIcon( Player *, int ) { return 0; }

void MultiplayerManager::callVote( Player *, const str &, const str & ) {}
void MultiplayerManager::vote( Player *, const str & ) {}
void MultiplayerManager::joinTeam( Player *, const str & ) {}
void MultiplayerManager::say( Player *, const str &, bool ) {}
void MultiplayerManager::tell( Player *, const str &, int ) {}

float MultiplayerManager::getItemRespawnMultiplayer( void ) { return 1.0f; }
float MultiplayerManager::getWeaponRespawnMultiplayer( void ) { return 1.0f; }
float MultiplayerManager::getPowerupRespawnMultiplayer( void ) { return 1.0f; }

void MultiplayerManager::playerCommand( Player *, const char *, const char * ) {}
void MultiplayerManager::playerInput( Player *, int ) {}
void MultiplayerManager::HUDPrint( int, const str & ) {}
bool MultiplayerManager::checkRule( const char *, bool defaultValue, Player * ) { return defaultValue; }
void MultiplayerManager::playerEventNotification( const char *, const char *, Player * ) {}
bool MultiplayerManager::skipWeaponReloads( void ) { return false; }

// BotLib single-player stubs
int BotAISetup( int ) { return 0; }
int BotAIShutdown( int ) { return 0; }
int BotAILoadMap( int ) { return 0; }
int BotAIStartFrame( int ) { return 0; }
int BotAIShutdownClient( int, qboolean ) { return 0; }
void G_InitBots( qboolean ) {}
qboolean G_BotConnect( int, qboolean ) { return qfalse; }
void SV_AddBot_f( void ) {}
