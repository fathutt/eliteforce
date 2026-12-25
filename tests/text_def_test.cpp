/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// Unit tests for src/core/text_def.{h,cpp} and repository localisation packs
// + RML data-l10n coverage (FMT-11, DF-Shared-Formats section 6).

#include "../src/core/text_def.h"

#include <stdio.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace
{

int g_checks = 0;
int g_failures = 0;

#define CHECK( cond )                                                                                                  \
	do {                                                                                                               \
		++g_checks;                                                                                                    \
		if ( !( cond ) ) {                                                                                             \
			fprintf( stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond );                                          \
			++g_failures;                                                                                              \
		}                                                                                                              \
	} while ( 0 )

std::string ReadFile( const std::filesystem::path& p )
{
	std::ifstream f( p, std::ios::binary );
	if ( !f ) {
		return "";
	}
	std::ostringstream ss;
	ss << f.rdbuf();
	return ss.str();
}

void TestParseDefAndEscapes()
{
	const std::string src =
		"# header comment\n"
		"\n"
		"  hello \"Hello\\n\\t\\\"world\\\"\\\\\" # trailing comment\n"
		"LAST \"no trailing newline\"";
	std::vector<df3text::DefEntry> entries;
	std::vector<std::string> warnings;
	const int n = df3text::ParseDef( "gui", src.data(), src.size(), "assets/text/en/gui.def", entries, warnings );
	CHECK( n == 2 && warnings.empty() );
	CHECK( entries.size() == 2 );
	CHECK( entries[0].key == "GUI_HELLO" && entries[0].text == "Hello\n\t\"world\"\\" );
	CHECK( entries[1].key == "GUI_LAST" && entries[1].text == "no trailing newline" );

	// UTF-8 valid (Cyrillic + multi-byte) and invalid sequences.
	const std::string utf8 = "OK \"\xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82\"\n";
	entries.clear();
	warnings.clear();
	CHECK( df3text::ParseDef( "ui", utf8.data(), utf8.size(), "text/ru/ui.def", entries, warnings ) == 1 );
	CHECK( warnings.empty() && entries[0].key == "UI_OK" );

	// Refusals / warnings: bad escape, unterminated quote, trailing junk, invalid UTF-8, duplicate key.
	const std::string bad =
		"A \"bad \\x escape\"\n"
		"B \"no closing quote\n"
		"C \"ok\" trailing\n"
		"D \"\xFF\xFE\"\n"
		"E \"first\"\n"
		"E \"duplicate\"\n";
	entries.clear();
	warnings.clear();
	const int accepted = df3text::ParseDef( "bad", bad.data(), bad.size(), "bad.def", entries, warnings );
	CHECK( accepted == 1 && entries[0].key == "BAD_E" && entries[0].text == "first" );
	CHECK( warnings.size() == 5 );

	// FMT-21: paired quotes validator + round-trip of internal escaped quotes.
	CHECK( df3text::HasPairedQuotes( "" ) );
	CHECK( df3text::HasPairedQuotes( "plain dialogue" ) );
	CHECK( df3text::HasPairedQuotes( "I hate it when you say \"troubling.\"" ) );
	CHECK( !df3text::HasPairedQuotes( "unclosed \"quote here" ) );
	CHECK( !df3text::HasPairedQuotes( "three \"a\" and \"b" ) );

	const std::string quoted =
		"01KYK002 \"I hate it when you say \\\"troubling.\\\"\"\n"
		"BROKEN \"I hate it when you say \"troubling.\"\"\n";
	entries.clear();
	warnings.clear();
	CHECK( df3text::ParseDef( "kejim_post", quoted.data(), quoted.size(), "kejim_post.def", entries, warnings ) == 1 );
	CHECK( warnings.size() == 1 );
	CHECK( entries[0].key == "KEJIM_POST_01KYK002" );
	CHECK( entries[0].text == "I hate it when you say \"troubling.\"" );
	CHECK( df3text::HasPairedQuotes( entries[0].text ) );
}

void TestLangCodeAndOverlay()
{
	CHECK( df3text::LangCodeFor( "english" ) == "en" );
	CHECK( df3text::LangCodeFor( "ENGLISH" ) == "en" );
	CHECK( df3text::LangCodeFor( "russian" ) == "ru" );
	CHECK( df3text::LangCodeFor( "german" ) == "de" );
	CHECK( df3text::LangCodeFor( "french" ) == "fr" );
	CHECK( df3text::LangCodeFor( "taiwanese" ) == "zh" );
	CHECK( df3text::LangCodeFor( "custom_lang" ) == "custom_lang" );

	df3text::Table tbl;
	std::vector<std::string> warnings;
	const std::string base = "A \"one\"\nB \"two\"\n";
	const std::string over = "B \"zwei\"\nC \"drei\"\n";

	CHECK( tbl.LoadDef( "engine", base.data(), base.size(), "assets/text/en/engine.def", warnings ) == 2 );
	CHECK( tbl.LoadDef( "engine", over.data(), over.size(), "ja/text/de/engine.def", warnings ) == 2 );
	CHECK( warnings.empty() );

	CHECK( tbl.Has( "ENGINE_A" ) && *tbl.Find( "engine_a" ) == "one" );
	CHECK( tbl.SourceOf( "ENGINE_A" ) == "assets/text/en/engine.def" );

	CHECK( tbl.Has( "ENGINE_B" ) && *tbl.Find( "ENGINE_B" ) == "zwei" );
	CHECK( tbl.SourceOf( "ENGINE_B" ) == "ja/text/de/engine.def (over assets/text/en/engine.def)" );

	CHECK( tbl.Has( "ENGINE_C" ) && *tbl.Find( "ENGINE_C" ) == "drei" );
	CHECK( tbl.SourceOf( "ENGINE_C" ) == "ja/text/de/engine.def" );

	// Order preserved from first file, then newly introduced keys.
	CHECK( tbl.PackageCount( "engine" ) == 3 );
	CHECK( *tbl.PackageKey( "engine", 0 ) == "ENGINE_A" );
	CHECK( *tbl.PackageKey( "engine", 1 ) == "ENGINE_B" );
	CHECK( *tbl.PackageKey( "engine", 2 ) == "ENGINE_C" );
}

void CheckRmlKeysInDir( const std::filesystem::path& rmlDir, const df3text::Table& tbl )
{
	namespace fs = std::filesystem;
	if ( !fs::is_directory( rmlDir ) ) {
		return;
	}
	for ( const auto& entry : fs::directory_iterator( rmlDir ) ) {
		if ( entry.path().extension() != ".rml" ) {
			continue;
		}
		const std::string txt = ReadFile( entry.path() );
		size_t pos = 0;
		const std::string needle = "data-l10n=\"";
		while ( ( pos = txt.find( needle, pos ) ) != std::string::npos ) {
			pos += needle.size();
			const size_t end = txt.find( '"', pos );
			CHECK( end != std::string::npos );
			if ( end == std::string::npos ) {
				break;
			}
			const std::string key = txt.substr( pos, end - pos );
			if ( !tbl.Has( key ) ) {
				fprintf( stderr, "Missing l10n key '%s' referenced in %s\n",
						 key.c_str(), entry.path().string().c_str() );
			}
			CHECK( tbl.Has( key ) );
			pos = end + 1;
		}
	}
}

void TestRepoPacksAndRmlCoverage( const std::filesystem::path& repoRoot )
{
	namespace fs = std::filesystem;
	df3text::Table platform;
	std::vector<std::string> warnings;

	// Load all assets/text/en/*.def
	const fs::path assetsText = repoRoot / "assets" / "text" / "en";
	int packCount = 0;
	for ( const auto& entry : fs::directory_iterator( assetsText ) ) {
		if ( entry.path().extension() != ".def" ) {
			continue;
		}
		const std::string data = ReadFile( entry.path() );
		const std::string stem = entry.path().stem().string();
		CHECK( platform.LoadDef( stem, data.data(), data.size(), entry.path().string(), warnings ) > 0 );
		packCount++;
	}
	CHECK( packCount == 4 ); // engine, df3_opt, df3_group, df3_bind
	CHECK( warnings.empty() );
	CHECK( platform.Has( "ENGINE_UI_BACK" ) && *platform.Find( "ENGINE_UI_BACK" ) == "Back" );
	CHECK( platform.Has( "DF3_OPT_R_SWAPINTERVAL" ) && *platform.Find( "DF3_OPT_R_SWAPINTERVAL" ) == "vsync" );
	CHECK( platform.Has( "DF3_OPT_R_SWAPINTERVAL_1" ) && *platform.Find( "DF3_OPT_R_SWAPINTERVAL_1" ) == "on" );
	CHECK( platform.Has( "DF3_GROUP_DISPLAY" ) && *platform.Find( "DF3_GROUP_DISPLAY" ) == "Display" );
	CHECK( platform.Has( "DF3_BIND_FORWARD" ) && *platform.Find( "DF3_BIND_FORWARD" ) == "forward" );

	// Every data-l10n key in assets/rml/*.rml must exist in assets/text/en/*.def.
	CheckRmlKeysInDir( repoRoot / "assets" / "rml", platform );

	// JA and JO game packs + RML coverage.
	for ( const char* game : {"ja", "jo"} ) {
		df3text::Table gameTbl = platform;
		const fs::path gameText = repoRoot / "games" / game / "text" / "en" / "ui.def";
		const std::string data = ReadFile( gameText );
		CHECK( gameTbl.LoadDef( "ui", data.data(), data.size(), gameText.string(), warnings ) > 0 );
		CHECK( warnings.empty() );
		CheckRmlKeysInDir( repoRoot / "games" / game / "rml", gameTbl );
	}

	// FMT-21: when game data/ is present, validate every JO/JA .def file has zero
	// parse warnings, paired quotes on all strings, and the 7 fixed dialogue keys intact.
	const fs::path dataRoot = repoRoot / "data";
	if ( fs::exists( dataRoot / "jo" / "text" / "en" ) && fs::exists( dataRoot / "ja" / "text" / "en" ) ) {
		df3text::Table dataTbl;
		for ( const char* game : {"jo", "ja"} ) {
			const fs::path dir = dataRoot / game / "text" / "en";
			for ( const auto& entry : fs::directory_iterator( dir ) ) {
				if ( entry.path().extension() != ".def" ) {
					continue;
				}
				const std::string buf = ReadFile( entry.path() );
				const std::string stem = entry.path().stem().string();
				std::vector<df3text::DefEntry> parsed;
				std::vector<std::string> w;
				df3text::ParseDef( stem, buf.data(), buf.size(), entry.path().string(), parsed, w );
				if ( !w.empty() ) {
					fprintf( stderr, "FMT-21 warning in %s: %s\n",
							 entry.path().string().c_str(), w[0].c_str() );
				}
				CHECK( w.empty() );
				for ( const auto& e : parsed ) {
					if ( !df3text::HasPairedQuotes( e.text ) ) {
						fprintf( stderr, "FMT-21 unpaired quote in %s (%s): %s\n",
								 entry.path().string().c_str(), e.key.c_str(), e.text.c_str() );
					}
					CHECK( df3text::HasPairedQuotes( e.text ) );
					dataTbl.Set( std::string( game ) + ":" + e.key, e.text, entry.path().string() );
				}
			}
		}

		struct FixedKeyCheck { const char* fullKey; const char* expectedSubstr; };
		const FixedKeyCheck kFixes[] = {
			{"jo:KEJIM_POST_01KYK002", "\"troubling.\""},
			{"jo:KEJIM_BASE_02DES003", "\"setback\""},
			{"jo:ARTUS_DETENTION_04PR2001", "\"persuade\""},
			{"jo:YAVIN_TEMPLE_06LUK011", "\"weak\""},
			{"jo:NS_STREETS_09BAR008", "\"Just-A-Guy\""},
			{"jo:CAIRN_BAY_15KYK010", "\"Cortosis\""},
			{"ja:YAVIN2_02KYK015", "\"Pull\""},
		};
		for ( const auto& fx : kFixes ) {
			const std::string* txt = dataTbl.Find( fx.fullKey );
			CHECK( txt != nullptr );
			if ( txt ) {
				const bool found = ( txt->find( fx.expectedSubstr ) != std::string::npos );
				if ( !found ) {
					fprintf( stderr, "FMT-21 truncated key %s: %s\n", fx.fullKey, txt->c_str() );
				}
				CHECK( found );
			}
		}
	}
}

} // namespace

int main( int argc, char** argv )
{
	TestParseDefAndEscapes();
	TestLangCodeAndOverlay();
	if ( argc > 1 ) {
		TestRepoPacksAndRmlCoverage( argv[1] );
	}

	if ( g_failures ) {
		fprintf( stderr, "text_def_test: %d of %d checks failed\n", g_failures, g_checks );
		return 1;
	}
	printf( "text_def_test: %d checks passed\n", g_checks );
	return 0;
}
