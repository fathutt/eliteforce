/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".

The shape of this tool -- inventory, manifest, plan, the pure half under a
test and the reading of retail containers apart from it -- and several of its
functions are taken from DF2 Engine's df2migrate (tools/migrate), by the
owner's decision of 24 September 2026 (AMG-01). Same licence.
===========================================================================
*/

#ifndef DF3_TOOLS_MIGRATE_H
#define DF3_TOOLS_MIGRATE_H

// df3migrate -- the ONE-TIME migration of the two games' retail data into our
// own asset sources under data/ (AMG-01, docs/DF3/Asset-Migration-Plan.md). It
// runs once, and then it is deleted, and every retail-format reader it carries
// is deleted with it. The permanent half -- sources into what the engine loads
// -- is a different program (df3convert), so that deleting this one touches
// nothing of that one.
//
// Subcommands, in the order they are used:
//   inventory  what the two games ship, and the consolidation manifest: for
//              every path both games ship, whether the two files are the same,
//              the same thing written differently, or different, and what is
//              to be done with it;
//   plan       where every retail file lands in data/ (shared/, jo/, ja/);
//   run        the plan written out (the next slice).
//
// THE SPLIT. Everything that decides something -- normalising text,
// comparing, classifying, the consolidation rules, placing a file -- is a
// function here, under tests/migrate_test.cpp, on fixtures that test writes
// itself. Only reading the retail containers needs retail data, and it
// decides nothing.

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include <map>
#include <string>
#include <vector>

namespace df3migrate
{

// ---------------------------------------------------------------------------
// Pure functions: no files.

// SHA-1 as 40 lower-case hex digits. For the manifest: bytes that no longer
// hash to what it recorded are not the bytes its verdict was about.
std::string Sha1Hex(const void* pData, size_t size);

// A container path as the inventory keys it: lower case, forward slashes, no
// leading "./" or "/". The engine's own lookup is case-insensitive.
std::string NormalisePath(const std::string& name);

// Rewrite a relative data path's top-level directory to singular form per
// DF-Shared-Formats section 6 (FMT-10): models/ -> model/, textures/ -> texture/,
// effects/ -> effect/, scripts/ -> script/, levelshots/ -> levelshot/,
// powerups/ -> powerup/, sprites/ -> sprite/, maps/ -> level/,
// shaders/ -> material/, strings/|strip/ -> text/, ext_data/ -> template/.
std::string SingularDataPath(const std::string& relPath);

// Same rewrite on a layered path ("<layer>/<relPath>", e.g. "shared/models/...").
std::string SingularLayerPath(const std::string& layeredPath);

// The extension of a normalised path, with its dot, or "" when there is none.
std::string Ext(const std::string& path);

// The formats of the two games that are written as text, where two files can
// differ only in how they are written. Script bytecode (.ibi), fonts and
// every picture, model and map are binary.
bool IsTextExt(const std::string& ext);

// Text reduced to what a reader of it takes from it: CR dropped, // and /* */
// comments cut outside quotes, runs of white space made one space, empty lines
// dropped, and every number written one way -- `0.50` and `.5` are the same
// number, `-0` and `0` the same zero.
std::string NormaliseText(const uint8_t* pData, size_t size);

enum class Verdict
{
    Same,     // byte for byte
    Spelling, // text that normalises to the same thing
    Different
};

Verdict Compare(const std::string& path, const std::vector<uint8_t>& jo, const std::vector<uint8_t>& ja);
const char* VerdictName(Verdict v);

// What kind of difference two Different files have. `category` is one of a
// fixed set, so that a summary can count it; `detail` says the specifics.
struct Diff
{
    std::string category;
    std::string detail;
};
Diff Describe(const std::string& path, const std::vector<uint8_t>& jo, const std::vector<uint8_t>& ja);

// What the consolidation does with one shared path, and why.
//   MERGE             one file serves both games, from Academy's bytes;
//   MERGE-PICK(jo)    one file serves both, from Outcast's;
//   MERGE-PICK(ja)    one file serves both, from Academy's;
//   KEEP-BOTH         each game keeps its own;
//   ART-PASS          each keeps its own until the art pass decides by eye;
//   PER-MATERIAL      a .shader file: decided material by material when it is
//                     written (owner, 24.09) -- see CollectMaterials;
//   OPEN              no rule covers it -- the owner decides, the tool does not.
struct Action
{
    const char* pAction;
    const char* pReason;
};
// `category` is Describe's, for a Different pair; the sound rule reads it.
Action Rule(const std::string& path, Verdict v, const std::string& category = std::string());

// What two differing sounds are to each other (the owner's rule of 24.09 is
// in migrate.cpp, above CompareSound).
enum class SoundMatch
{
    Unread,     // not a sound this reads
    TagsOnly,   // the audio is the same; tags or other chunks differ
    SameLength, // the same length within 30 ms, other audio bytes
    OtherLength
};
SoundMatch CompareSound(const std::string& path, const std::vector<uint8_t>& jo, const std::vector<uint8_t>& ja,
                        std::string* pDetail);

// Retail files that are not assets of either game, each with its reason:
// saves, configuration a player's install writes, the executables' modules,
// multiplayer. They are not listed at all -- neither placed nor asked about.
// NULL when the path is an asset.
const char* NotAnAsset(const std::string& path);

// ---------------------------------------------------------------------------
// The manifest: data/manifest/consolidation.tsv.

struct ManifestRow
{
    std::string path;
    std::string action;
    std::string joSha1;
    std::string jaSha1;
};

extern const char kManifestHeader[];

// `#` lines, the header row, then one tab-separated row per shared path.
// Fails, naming the line, on a row with the wrong number of columns, a path
// given twice, and a header that is not this one: a manifest from another
// version of the tool is not read by guessing.
bool ParseManifest(const std::string& text, std::map<std::string, ManifestRow>& out, std::string& err);

// Do the retail bytes still hash to what the manifest recorded.
bool RowMatches(const ManifestRow& row, const std::string& joSha1, const std::string& jaSha1, std::string& err);

// ---------------------------------------------------------------------------
// Placing: where one retail path lands under data/.

enum class Side
{
    Jo,
    Ja
};

struct Placement
{
    std::string dest; // under data/
    Side from;
};

// `pRow` is the path's manifest row, or NULL. A path both games ship MUST
// have one; a path one game ships must NOT (the manifest is of shared paths
// only, so such a row means manifest and containers disagree). OPEN, an
// unknown action and a missing row all fail: the migration stops, it does
// not choose.
bool Place(const std::string& path, bool bJo, bool bJa, const ManifestRow* pRow, std::vector<Placement>& out,
           std::string& err);

// ---------------------------------------------------------------------------
// Containers. A pk3 is a ZIP archive; its central directory is the index.

struct ZipEntry
{
    std::string name; // as the archive spells it
    uint32_t method = 0;
    uint32_t crc = 0;
    uint32_t packed = 0;
    uint32_t size = 0;
    uint32_t localOffset = 0;
};

// The central directory of a ZIP archive held in `f`. Fails, and says why, on
// anything that is not a ZIP, a damaged directory, or ZIP64 (no retail pk3 is
// one, and one that was would be read wrongly rather than refused).
bool ZipList(FILE* f, std::vector<ZipEntry>& out, std::string& err);

// One member, stored or deflated, checked against the directory's CRC-32.
bool ZipRead(FILE* f, const ZipEntry& e, std::vector<uint8_t>& out, std::string& err);

// One game as the engine sees its base/ directory. FS_AddGameDirectory puts
// the pk3s over the loose directory and sorts them by name, the last one
// searched first -- so a path is what the LAST pk3 that has it says, and a
// loose file counts only where no pk3 has the path (fs_dirbeforepak off, the
// default).
struct Entry
{
    int container = -1;  // index into Game::containers; -1 for a loose file
    size_t zipIndex = 0; // into Game::zips[container]
    std::string loosePath;
    uint32_t size = 0;
    uint32_t crc = 0; // from the directory; 0 for a loose file
    // Copies of the path the engine never reads, because a container searched
    // earlier has it: "NAME", or "NAME!" when that copy differs.
    std::string shadowed;
};

struct Game
{
    std::string dir;
    std::vector<std::string> containers; // pk3 file names, sorted as the engine sorts them
    std::vector<FILE*> files;
    std::vector<std::vector<ZipEntry>> zips;
    std::map<std::string, Entry> entries;       // normalised path -> the copy the engine reads
    std::map<std::string, std::string> skipped; // not an asset -> why
};

bool OpenGame(const std::string& baseDir, Game& game, std::string& err);
void CloseGame(Game& game);
bool ReadEntry(const Game& game, const Entry& e, std::vector<uint8_t>& out, std::string& err);

} // namespace df3migrate

#endif // DF3_TOOLS_MIGRATE_H
