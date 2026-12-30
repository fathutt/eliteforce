/*
===========================================================================
Copyright (C) 2026 DF2 Engine contributors
Copyright (C) 2026 DF3 Engine contributors

Ported from DF2 Engine's src/core/dfscript_code.h (COG-37) to DF3 Engine
and extended with DF-Shared-Script.md s3/s8 sequence grammar (ICA-10).
DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_CORE_DFSCRIPT_CODE_H
#define DF3_CORE_DFSCRIPT_CODE_H

// .dfscript, @kind script (docs/SHARED/DF-Shared-Script.md s1-s3, s8):
// a file of cogs, each a block of declarations and of `on`/`fn` blocks,
// including sequence constructs (`task`, `affect`, `on signal`, `loop`).
// Text in, a tree out, or `file:line: reason`. Like core/dfscript.h it holds
// no engine header: what a verb, a type or an event is belongs to the game
// profile and its compiler/VM.

#include <string>
#include <utility>
#include <vector>

#include "core/dfscript.h"

namespace dfscript
{
struct Expr
{
	enum class Kind
	{
		Int,    // text: the literal
		Float,  // text: the literal
		Vector, // x, y, z in vec
		String, // text: without the quotes
		Name,   // text
		Member, // text: `a.b`
		Index,  // kids: base, index
		Call,   // text: the name; kids: the arguments
		Unary,  // text: `-` `!`; kids: operand
		Binary, // text: the operator; kids: left, right
		Assign, // kids: target, value
		Comma,  // kids: left, right; only the inside of a vector literal
		List    // kids: `[a, b]`
	};
	Kind kind = Kind::Int;
	int line = 0;
	std::string text;
	std::vector<std::string> vec;
	std::vector<Expr> kids;
};

struct Stmt
{
	enum class Kind
	{
		Expr,   // exprs[0]
		If,     // exprs[0]; body; elseBody when bElse
		While,  // exprs[0]; body
		Loop,   // optional exprs[0] (count); body (s8 / ICARUS ID_LOOP)
		Task,   // name; body (s3: `task pan { ... }`)
		Affect, // exprs[0] (target); affectMode; body (s3: `affect kyle (insert) { ... }`)
		Return, // exprs[0] when there is a value
		Block,  // body
		Local   // name = exprs[0]
	};
	enum class AffectMode
	{
		Default, // omitted: profile/VM defaults to insert
		Insert,  // explicit `(insert)`
		Flush    // explicit `(flush)`
	};
	Kind kind = Kind::Expr;
	AffectMode affectMode = AffectMode::Default;
	int line = 0;
	std::string name;
	std::vector<Expr> exprs;
	std::vector<Stmt> body;
	std::vector<Stmt> elseBody;
	bool bElse = false;
};

struct Attr
{
	std::string key;
	std::vector<std::string> values;
	int line = 0;
};

struct Param
{
	std::string name;
	std::string type;
};

struct Decl
{
	enum class Kind
	{
		Param,
		State,
		Const,
		Message
	};
	Kind kind = Kind::State;
	int line = 0;
	std::string name;
	std::string type; // Message: the type of the answer, may be empty
	int count = 0;    // `thing[4]`; 0: not an array
	std::vector<Attr> attrs;
	bool bValue = false;
	bool bString = false;                                     // the value was quoted
	std::string value;                                        // the text of the value
	std::vector<std::string> vec;                             // a vector value
	std::vector<std::pair<std::string, std::string>> perDiff; // `= { easy: 1; hard: 2 }`
	std::vector<Param> params;                                // Message
	std::string alias;                                        // Message: `= user2`
	bool bExtended = false;                                   // an @extend gave it a value
};

struct Block
{
	bool bFn = false;
	bool bOnce = false;
	bool bSignal = false; // s3: `on signal <name> [once] { ... }`
	int line = 0;
	int endLine = 0;
	std::string name;
	std::vector<Param> params;
	std::string returnType;
	std::vector<Stmt> body;
	bool bSuper = false; // a base's handler a child's super() reaches
};

struct Cog
{
	int line = 0;
	std::string file;
	std::string name; // `%name` for a base
	std::string extends;
	int extendsLine = 0;
	std::vector<std::string> flags; // `@flags [local, no_sync]`
	bool bFlags = false;
	std::vector<Decl> decls;
	std::vector<Block> blocks;
	bool IsBase() const
	{
		return !name.empty() && name[0] == '%';
	}
};

struct Script
{
	std::string path;
	std::vector<std::string> includes;
	std::vector<int> includeLines;
	std::vector<Cog> cogs;
};

// One file. Grammar only: an undeclared name is the compiler's to refuse.
bool ParseScript(const char* pText, size_t len, const std::string& path, Script& out, std::string& err);

// A file and what it @includes: `out` holds every cog of them, @extend
// resolved -- a child's param replaces the default in its place, its handler
// replaces the parent's, and the parent's stays as `bSuper` if the child
// calls super(). An @extend of a name not there, and a cycle, are refusals.
bool LoadScript(const std::string& path, const ReadFn& read, Script& out, std::string& err);
} // namespace dfscript

#endif // DF3_CORE_DFSCRIPT_CODE_H
