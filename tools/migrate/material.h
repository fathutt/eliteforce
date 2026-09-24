/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_TOOLS_MIGRATE_MATERIAL_H
#define DF3_TOOLS_MIGRATE_MATERIAL_H

// Materials for df3migrate (AMG-01, slice 1): a retail .shader file becomes
// one .dfm per material, beside its pictures. Pure functions, under
// tests/migrate_test.cpp. The format is DF2's .dfm with the DF3 profile
// written into docs/DF3/Asset-Migration-Plan.md section 7 and
// DF-Shared-Formats.md ("24.09 -- DF3: the .dfm profile").
//
// WHAT CHANGES AND WHAT DOES NOT. It is a transcription, not a redesign: the
// words a material says are the words the shader said, each on its own line,
// so that a person can hold one next to the other. What changes is the
// container -- one material a file, named by the material, in the layer of
// the game that uses it -- and four things that were the retail format's and
// not the material's:
//   * a picture is named by its STEM, lower case, without the extension
//     (the rule DF1 and DF2 made for their sources): the engine already
//     looks a picture up by stem, and the migration keeps JPEG as JPEG;
//   * editor-only words (qer_*) are dropped, and counted;
//   * words for the map compiler (q3map_*) become `bake ...`: they are the
//     input of a light bake, ours included, and are kept;
//   * shorthands are written out (blendFunc add -> blend one one) and the
//     gl_ prefix goes, so a blend is always two factors.
//
// PRECEDENCE, READ FROM THE ENGINE (tr_shader.cpp, ScanAndLoadShaderFiles):
// the shader files are listed sorted and concatenated in REVERSE, and the
// hash table answers with the first match -- so where two files define one
// name, the file later in sorted order wins. Measured 24.09: Outcast has no
// such name, Academy 26 (danger.shader and rbettenbergtest.shader define the
// same seven terrain materials; the latter wins).

#include <stddef.h>

#include <map>
#include <string>
#include <vector>

namespace df3migrate
{

// One line of a shader: its depth (1 = the material's body, 2 = a stage) and
// its tokens, quotes removed.
struct ShaderLine
{
    int depth = 0;
    std::vector<std::string> tokens;
};

struct ShaderDef
{
    std::string name; // lower case, as the engine compares it
    std::vector<ShaderLine> lines;
    std::vector<size_t> stageStarts; // index into lines where each stage begins
};

// Every material a .shader file defines, in file order. Comments are // and
// /* */, a quoted string is one token. Fails, naming the line, on braces
// that do not match or a stage inside a stage.
bool ParseShaderFile(const std::string& text, std::vector<ShaderDef>& out, std::string& err);

struct DfmStats
{
    std::map<std::string, int> dropped; // editor words, by keyword
    std::map<std::string, int> kept;    // words the profile has no name for, kept as they were
};

// The .dfm text of one material.
std::string ToDfm(const ShaderDef& def, DfmStats& stats);

// Where a material's .dfm lands under its layer: the name, lower case, a
// picture extension the engine would strip taken off, and ".dfm". Empty when
// the name is not one a file can have.
std::string DfmPath(const std::string& materialName);

} // namespace df3migrate

#endif // DF3_TOOLS_MIGRATE_MATERIAL_H
