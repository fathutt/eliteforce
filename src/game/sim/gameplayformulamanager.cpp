//-----------------------------------------------------------------------------
//
//  $Logfile:: /EF2/Code/Shared/qcommon/gameplayformulamanager.cpp           $
// $Revision:: 4                                                              $
//   $Author:: Singlis                                                        $
//     $Date:: 9/26/03 2:36p                                                  $
//
// Copyright (C) 2002 by Ritual Entertainment, Inc.
// All rights reserved.
//
// This source is may not be distributed and/or modified without
// expressly written permission by Ritual Entertainment, Inc.
//
//
// DESCRIPTION:
// GameplayFormulaManager.cpp: implementation of the GameplayFormulaManager class.
//
//////////////////////////////////////////////////////////////////////

#ifdef HAZARD_SIM_MODULE

#include "gameplayformulamanager.h"
#include "gameplaymanager.h"

////////////////////////////////////////////////////////////////
//
//		GameplayFormulaData CLASS
//
////////////////////////////////////////////////////////////////

//--------------------------------------------------------------
//
// Name:			GameplayFormulaData
// Class:			GameplayFormulaData
//
// Description:		Constructor
//
// Parameters:		Entity *primary -- Default 0
//					Entity *secondary -- Default 0
//					Entity *weapon -- Default 0
//					const str& attackType -- Default ""
//
// Returns:			
//
//--------------------------------------------------------------
GameplayFormulaData::GameplayFormulaData( Entity *pPrimary, Entity *pSecondary, Entity *pWeapon, const str& pAttackType )
{
	primary = pPrimary;
	secondary = pSecondary;
	weapon = pWeapon;
	attackType = pAttackType;
}

////////////////////////////////////////////////////////////////
//
//		GameplayFormulaVariable CLASS
//
////////////////////////////////////////////////////////////////

//--------------------------------------------------------------
//
// Name:			GameplayFormulaVariable
// Class:			GameplayFormulaVariable
//
// Description:		Constructor
//
// Parameters:		None
//
// Returns:			None
//
//--------------------------------------------------------------
GameplayFormulaVariable::GameplayFormulaVariable()
{
	_categoryList.ClearObjectList();
}

//--------------------------------------------------------------
//
// Name:			~GameplayFormulaVariable
// Class:			GameplayFormulaVariable
//
// Description:		Destructor
//
// Parameters:		None
//
// Returns:			None
//
//--------------------------------------------------------------
GameplayFormulaVariable::~GameplayFormulaVariable()
{

}

////////////////////////////////////////////////////////////////
//
//		GameplayFormulaOperand CLASS
//
////////////////////////////////////////////////////////////////

//--------------------------------------------------------------
//
// Name:			getResult
// Class:			GameplayFormulaOperand
//
// Description:		Gets the result of the operand given the data
//
// Parameters:		const GameplayFormulaData& formulaData -- Data to use
//
// Returns:			float -- The result, or 1.0 if there's a problem
//
//--------------------------------------------------------------
float GameplayFormulaOperand::getResult(const GameplayFormulaData& formulaData)
{
	float finalResult = _constant; // Constant is factored in here.
	str name;
	GameplayManager *gpm = GameplayManager::getTheGameplayManager();

	char firstobj[255];
	Q_strncpyz( firstobj, _object.c_str(), sizeof( firstobj ) );

	// Defines are a special case
	if ( !strcmp(firstobj,"Defines") )
	{
		finalResult *= gpm->getFloatValue(_property, "value");
		return finalResult;
	}

	if ( !strcmp(firstobj, "Primary") && formulaData.primary )
		name = formulaData.primary->getArchetype();
	if ( !strcmp(firstobj, "Secondary") && formulaData.secondary )
		name = formulaData.secondary->getArchetype();
	if ( !strcmp(firstobj, "Weapon") && formulaData.weapon )
		name = formulaData.weapon->getArchetype();
	if ( !strcmp(firstobj, "AttackType") )
		name = formulaData.attackType;
	
	// The object was not one of the code-keywords, check the database
	// itself for the object and property.
	if ( !name.length() )
	{
		finalResult *= gpm->getFloatValue(_object, _property);
		return finalResult;
	}

	if ( _inverse )
		finalResult *= (1.0f / gpm->getFloatValue(name, _property));
	else
		finalResult *= gpm->getFloatValue(name, _property);
	
	return finalResult;
}

//--------------------------------------------------------------
//
// Name:			paraseOperand
// Class:			GameplayFormulaOperand
//
// Description:		Parses the operand
//
// Parameters:		Script &formulaFile -- The file to parse
//					const str& token -- The first token
//
// Returns:			bool
//
//--------------------------------------------------------------
bool GameplayFormulaOperand::parseOperand(Script &formulaFile, const str& constant)
{
	const char *token;
	_constant = Q_atof(constant);

	if ( !formulaFile.TokenAvailable(false) )
		return false;
	token = formulaFile.GetToken(false);
	if ( token[0] == '/' )
		_inverse = true;

	if ( !formulaFile.TokenAvailable(false) )
		return false;
	token = formulaFile.GetToken(false);
	
	char *sptr, tmpstr[255];
	Q_strncpyz( tmpstr, token, sizeof( tmpstr ) );
	sptr = strrchr(tmpstr,'.');
	if ( sptr )
	{
		*sptr = 0;
		sptr++;
	}

	_object = tmpstr;
	_property = sptr;

	return true;
}

////////////////////////////////////////////////////////////////
//
//		GameplayFormula CLASS
//
////////////////////////////////////////////////////////////////

//--------------------------------------------------------------
//
// Name:			GameplayFormula
// Class:			GameplayFormula
//
// Description:		Constructor
//
// Parameters:		None
//
// Returns:			None
//
//--------------------------------------------------------------
GameplayFormula::GameplayFormula()
{
}

GameplayFormula::~GameplayFormula()
{
}

float GameplayFormula::getResult(const GameplayFormulaData& formulaData)
{
	float finalResult = 1.0f;

	for ( const auto& gpfo : _operandList )
	{
		finalResult *= gpfo->getResult(formulaData);
	}

	return finalResult;
}

bool GameplayFormula::parseFormula(Script &formulaFile, const str& name)
{
	const char *token;
	
	if ( name != "FORMULA" )
		return false;

	if ( !formulaFile.TokenAvailable(false) )
		return false;
	
	token = formulaFile.GetToken(false);
	setName(token);

	// Get the open brace
	token = formulaFile.GetToken(true);
	if ( token[0] != '{' )
		assert(0);

	while (formulaFile.TokenAvailable(true))
	{
		token = formulaFile.GetToken(true);

		// If we have a close brace, we're done.
		if ( token[0] == '}' )
			return true;

		auto gpfo = std::make_unique<GameplayFormulaOperand>();
		if ( gpfo->parseOperand(formulaFile, token) )
			_operandList.push_back(std::move(gpfo));
		else
		{
			return false;
		}
	}

	// Premature end of file, missing close brace.
	return false;
}

GameplayFormulaManager::GameplayFormulaManager()
{
}

GameplayFormulaManager::~GameplayFormulaManager()
{
}

float GameplayFormulaManager::getFormulaResult(const str& formulaName, const GameplayFormulaData& formulaData)
{
	float finalResult = 1.0f;

	for ( const auto& gpf : _formulaList )
	{
		if ( gpf->getName() == formulaName )
		{
			finalResult = gpf->getResult(formulaData);
			return finalResult;
		}
	}

	return finalResult;
}

bool GameplayFormulaManager::parseFile(const str& filename)
{
	Script			formulaFile;
	const char		*token;

	if ( !gi.FS_Exists(filename.c_str()) )
		return false;

	formulaFile.LoadFile(filename.c_str());

	while (formulaFile.TokenAvailable(true))
	{
		token = formulaFile.GetToken(false);
		
		// If the first token isn't a formula, there's a problem
		if ( strcmp(token, "FORMULA") )
			return false;

		auto gpformula = std::make_unique<GameplayFormula>();
		if ( gpformula->parseFormula(formulaFile, token) )
			_formulaList.push_back(std::move(gpformula));
		else
		{
			return false;
		}
	}

	return true;
}

//--------------------------------------------------------------
//
// Name:			hasFormula
// Class:			GameplayFormulaManager
//
// Description:		Checks to see if the formula exists
//
// Parameters:		const str& formulaName
//
// Returns:			bool
//
//--------------------------------------------------------------
bool GameplayFormulaManager::hasFormula(const str& formulaName)
{
	for ( const auto& gpf : _formulaList )
	{
		if ( gpf->getName() == formulaName )
			return true;
	}

	return false;
}

#endif // HAZARD_SIM_MODULE

