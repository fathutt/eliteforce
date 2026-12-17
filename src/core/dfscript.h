/*
===========================================================================
Copyright (C) 2026 DF2 Engine contributors
Copyright (C) 2026 DF3 Engine contributors

Ported from DF2 Engine's src/core/dfscript.h (FMT-141) to DF3 Engine (FMT-14).
DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_CORE_DFSCRIPT_H
#define DF3_CORE_DFSCRIPT_H

// .dfscript, the shared game description grammar (DF-Shared-Game-Description.md, FMT-14).
// Text and a path in, a tree out, or `file:line: reason`. Standard C++ only and no
// engine header, so unit tests and df3migrate share the exact same parser.
//
//     @version 1                  line 1
//     @kind data                  line 2 (`script`: reserved for unified scripting)
//     @include shared/x.dfscript  only before the first section
//     weapons {                   a section: top level only
//         bryar { @extend %pistol; slot: wp_bryar_pistol; damage: 18 }
//     }

#include <functional>
#include <string>
#include <vector>

namespace dfscript
{
// One comma-separated part of a value: text (words joined by one blank) or a
// vector `(a, b, c)`.
struct Item
{
	std::string text;
	std::vector<std::string> vec;
	bool bVector = false;
};

// A block `name { ... }` or a value `name: items`.
struct Node
{
	std::string name; // `%name` for a base block
	std::string file;
	int line = 0;
	bool bBlock = false;
	std::vector<Item> items; // value
	std::vector<Node> kids;  // block, in the file's order
	std::string extends;     // block: `@extend`, empty when none
	int extendsLine = 0;

	bool IsBase() const
	{
		return !name.empty() && name[0] == '%';
	}
	const Node* Kid(const std::string& n) const;
	std::string Where() const; // "file:line"
};

enum class Kind
{
	Data,
	Script,
	Dfm,
	Music
};

struct File
{
	std::string path;
	int version = 0;
	Kind kind = Kind::Data;
	std::vector<std::string> includes;
	std::vector<int> includeLines;
	std::vector<Node> sections;
	// @kind script: Parse reads the header and stops; script parser resumes here.
	size_t bodyOffset = 0;
	int bodyLine = 0;
};

// Parses one file. A missing or wrong header, an unknown directive, a
// repeated name or key on one level, an unclosed block (with the line it
// opened on) -- each is a refusal.
// @version 1 accepts @kind data | script | music; @version 2 accepts @kind dfm.
// @kind dfm and @kind music allow top-level %base blocks and @extend resolving
// against both sibling blocks and top-level %base blocks (e.g. @include'd
// %common_stingers inside `cue { stingers { @extend %common_stingers } }`).
bool Parse(const char* pText, size_t len, const std::string& path, File& out, std::string& err);

// Reads a file by its path from the data root.
using ReadFn = std::function<bool(const std::string& path, std::string& text, std::string& err)>;

// The description a set of files make: each section once, its objects from
// every file that has the section. @include is followed (depth first, a file
// once); then @extend is resolved everywhere. An object name taken twice, an
// @extend of a name that is not there, and an @extend cycle are refusals.
struct Doc
{
	std::vector<Node> sections;
	std::vector<std::string> files; // in load order
	const Node* Section(const std::string& n) const;
};

bool Load(const std::vector<std::string>& paths, const ReadFn& read, Doc& out, std::string& err);

// Resolves @extend among the kids of one block, recursively; Load calls it.
bool ResolveExtends(std::vector<Node>& kids, std::string& err);

// An object of a section by name. A base block is not an object a level may
// place: bAllowBase false refuses `%name`; a name that is not there is a
// refusal too. `where` names the referrer for the message.
const Node* FindObject(const Doc& doc, const std::string& section, const std::string& name, bool bAllowBase,
					   const std::string& where, std::string& err);

// Refuses a key or block of `block` not in the list (the key reference).
bool CheckKeys(const Node& block, const std::vector<std::string>& allowed, std::string& err);

// `game { difficulty: easy, normal, hard }`: the difficulty names, easiest
// first. No list is a refusal for a reader that needs one.
bool Difficulties(const Doc& doc, std::vector<std::string>& out, std::string& err);

// The value of a key on one difficulty: a value is the same on all of them;
// a block `{ easy: ..; normal: ..; hard: .. }` must name each difficulty once
// and nothing else.
const Node* Pick(const Node& key, const std::vector<std::string>& difficulties, int which, std::string& err);

// Values. Each refuses with `file:line: key: reason`.
bool Int(const Node& v, int& out, std::string& err);
bool Float(const Node& v, double& out, std::string& err);
bool Bool(const Node& v, bool& out, std::string& err);
bool Vector3(const Node& v, double out[3], std::string& err);
bool Word(const Node& v, std::string& out, std::string& err);
} // namespace dfscript

#endif // DF3_CORE_DFSCRIPT_H
