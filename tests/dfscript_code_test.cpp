/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

This file is part of the DF3 Engine source code.

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// Unit tests for tools/migrate/dfscript_code.{h,cpp} (ICA-10):
// base DF2 @kind script grammar + DF-Shared-Script.md s3/s8 sequence
// extensions (task, affect, on signal, loop) + @include/@extend/super().

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "tools/migrate/dfscript_code.h"

namespace
{
int g_passed = 0;
int g_failed = 0;

void Check(bool cond, const char* what, const std::string& detail = {})
{
	if (cond)
	{
		g_passed++;
	}
	else
	{
		g_failed++;
		std::fprintf(stderr, "FAIL: %s%s%s\n", what, detail.empty() ? "" : " -- ", detail.c_str());
	}
}

const char kHead[] = "@version 1\n@kind script\n";

bool ParseBody(const std::string& body, dfscript::Script& out, std::string& err)
{
	const std::string full = std::string(kHead) + body;
	return dfscript::ParseScript(full.data(), full.size(), "t.dfscript", out, err);
}

bool Refused(const std::string& body, const char* wantSubstr, int wantLine)
{
	dfscript::Script s;
	std::string err;
	const bool ok = ParseBody(body, s, err);
	const std::string prefix = "t.dfscript:" + std::to_string(wantLine) + ":";
	if (!ok && err.find(prefix) == 0 && err.find(wantSubstr) != std::string::npos)
	{
		return true;
	}
	std::fprintf(stderr, "  expected refusal %s containing `%s`, got: %s\n", prefix.c_str(), wantSubstr,
				 ok ? "(parsed ok)" : err.c_str());
	return false;
}

void TestHeaderAndBaseGrammar()
{
	dfscript::Script s;
	std::string err;

	// Wrong @kind refused.
	{
		const std::string dataFile = "@version 1\n@kind data\nweapons { }\n";
		const bool ok = dfscript::ParseScript(dataFile.data(), dataFile.size(), "d.dfscript", s, err);
		Check(!ok && err.find("d.dfscript:2:") == 0 && err.find("@kind script") != std::string::npos,
			  "wrong @kind refused with line 2", err);
	}

	// Full DF2-style cog with params, attributes, per-difficulty, messages, flags, fn.
	{
		const char* body =
			"door {\n"
			"    @flags [local, no_sync];\n"
			"    param leaf: thing[2] { mask: actor, player; link: 7; desc: \"the leaf\" };\n"
			"    param speed: float = { easy: 4.0; normal: 6.0; hard: 8.0 };\n"
			"    state count: int = 3;\n"
			"    const dir: vector = (0, -1.5, 2);\n"
			"    message poke(a: int) -> float = user2;\n"
			"    on startup once {\n"
			"        local k = 1 + 2 * 3;\n"
			"        surface_anim(leaf[0], 2.0, [loop, skip_first]);\n"
			"        if (k > 0) { count = k; } else { count = 0; }\n"
			"        while (count > 0) { count = count - 1; }\n"
			"    }\n"
			"    fn twice(x: int) -> int { return x * 2; }\n"
			"}\n";
		const bool ok = ParseBody(body, s, err);
		Check(ok, "base DF2 cog parses", err);
		Check(s.cogs.size() == 1, "one cog");
		if (s.cogs.size() == 1)
		{
			const dfscript::Cog& c = s.cogs[0];
			Check(c.bFlags && c.flags.size() == 2 && c.flags[0] == "local" && c.flags[1] == "no_sync",
				  "@flags parsed");
			Check(c.decls.size() == 5, "five declarations");
			Check(c.decls[0].count == 2 && c.decls[0].attrs.size() == 3, "array decl + 3 attrs");
			Check(c.decls[1].perDiff.size() == 3 && c.decls[1].perDiff[2].second == "8.0",
				  "per-difficulty value");
			Check(c.decls[3].vec.size() == 3 && c.decls[3].vec[1] == "-1.5", "vector literal decl");
			Check(c.decls[4].kind == dfscript::Decl::Kind::Message && c.decls[4].alias == "user2" &&
					  c.decls[4].type == "float" && c.decls[4].params.size() == 1,
				  "message decl");
			Check(c.blocks.size() == 2, "on + fn blocks");
			Check(!c.blocks[0].bFn && c.blocks[0].bOnce && !c.blocks[0].bSignal, "on startup once");
			Check(c.blocks[1].bFn && c.blocks[1].name == "twice" && c.blocks[1].returnType == "int",
				  "fn twice -> int");
		}
	}

	// Disallowed keywords and bit operators.
	for (const char* stmt : {"for (;;) {}", "goto a;", "stop;", "do {} while (1);", "call f;", "break;", "continue;"})
	{
		const std::string body = std::string("c {\n on startup { ") + stmt + " }\n}\n";
		Check(Refused(body, "is not in the language", 4), stmt);
	}
	Check(Refused("c {\n on startup { x = 1 | 2; }\n}\n", "no bit operators", 4), "bit or refused");
	Check(Refused("c {\n on startup { x = 1 & 2; }\n}\n", "no bit operators", 4), "bit and refused");
	Check(Refused("c {\n on startup { x = 1 ^ 2; }\n}\n", "no bit operators", 4), "bit xor refused");
}

void TestSection3Sequences()
{
	dfscript::Script s;
	std::string err;

	// Verbatim example from docs/SHARED/DF-Shared-Script.md section 3.
	{
		const char* body =
			"intro_scene {\n"
			"    on start {\n"
			"        camera_enable();\n"
			"        task pan {\n"
			"            camera_pan((0, 90, 0), 2.0);\n"
			"            camera_move((120, 0, 64), 3.0);\n"
			"        }\n"
			"        start(pan);\n"
			"        affect kyle {\n"
			"            play_anim(stand_talk);\n"
			"            say(kyle_line_01);\n"
			"            wait(2.0);\n"
			"        }\n"
			"        wait_task(pan);\n"
			"        signal(intro_done);\n"
			"    }\n"
			"\n"
			"    on skip { signal(intro_done); }\n"
			"\n"
			"    on signal intro_done {\n"
			"        camera_disable();\n"
			"        end_scene();\n"
			"    }\n"
			"}\n";
		const bool ok = ParseBody(body, s, err);
		Check(ok, "DF-Shared-Script s3 intro_scene parses", err);
		if (ok && s.cogs.size() == 1)
		{
			const dfscript::Cog& c = s.cogs[0];
			Check(c.blocks.size() == 3, "3 handlers in intro_scene");
			const auto& stmts = c.blocks[0].body;
			Check(stmts.size() == 6, "6 statements in on start");
			Check(stmts[1].kind == dfscript::Stmt::Kind::Task && stmts[1].name == "pan" &&
					  stmts[1].body.size() == 2,
				  "task pan with 2 statements");
			Check(stmts[3].kind == dfscript::Stmt::Kind::Affect &&
					  stmts[3].affectMode == dfscript::Stmt::AffectMode::Default &&
					  stmts[3].exprs.size() == 1 && stmts[3].exprs[0].kind == dfscript::Expr::Kind::Name &&
					  stmts[3].exprs[0].text == "kyle" && stmts[3].body.size() == 3,
				  "affect kyle default mode with 3 statements");
			Check(c.blocks[2].bSignal && !c.blocks[2].bOnce && c.blocks[2].name == "intro_done" &&
					  c.blocks[2].body.size() == 2,
				  "on signal intro_done");
		}
	}

	// affect modes, target forms, on signal once, loop (counted & infinite), nested task/affect/loop.
	{
		const char* body =
			"cutscene {\n"
			"    on start {\n"
			"        affect kyle (insert) { wait(0.5); }\n"
			"        affect kyle (flush) {\n"
			"            task inner {\n"
			"                loop (3) { say(line_a); }\n"
			"                loop { wait(1.0); }\n"
			"            }\n"
			"            start_and_wait(inner);\n"
			"        }\n"
			"        affect squad[0] (flush) { kill_self(); }\n"
			"        affect scene.kyle (insert) { wait(0.1); }\n"
			"        affect \"npc_boss\" (flush) { wait(0.2); }\n"
			"        affect (get_target()) (insert) { wait(0.3); }\n"
			"        affect (get_target()) { wait(0.4); }\n"
			"        loop (-1) { play_sound_local(snd, [loop]); }\n"
			"    }\n"
			"    on signal boss_dead once { end_level(); }\n"
			"}\n";
		const bool ok = ParseBody(body, s, err);
		Check(ok, "all affect/task/loop/on signal forms parse", err);
		if (ok && s.cogs.size() == 1)
		{
			const auto& b = s.cogs[0].blocks[0].body;
			Check(b.size() == 8, "8 statements in cutscene.start");
			Check(b[0].kind == dfscript::Stmt::Kind::Affect &&
					  b[0].affectMode == dfscript::Stmt::AffectMode::Insert,
				  "affect (insert)");
			Check(b[1].kind == dfscript::Stmt::Kind::Affect &&
					  b[1].affectMode == dfscript::Stmt::AffectMode::Flush &&
					  b[1].body[0].kind == dfscript::Stmt::Kind::Task &&
					  b[1].body[0].body[0].kind == dfscript::Stmt::Kind::Loop &&
					  b[1].body[0].body[0].exprs.size() == 1 &&
					  b[1].body[0].body[1].kind == dfscript::Stmt::Kind::Loop &&
					  b[1].body[0].body[1].exprs.empty(),
				  "affect (flush) -> task -> counted & infinite loop");
			Check(b[2].exprs[0].kind == dfscript::Expr::Kind::Index, "affect indexed target");
			Check(b[3].exprs[0].kind == dfscript::Expr::Kind::Member && b[3].exprs[0].text == "scene.kyle",
				  "affect member target");
			Check(b[4].exprs[0].kind == dfscript::Expr::Kind::String && b[4].exprs[0].text == "npc_boss",
				  "affect string target");
			Check(b[5].exprs[0].kind == dfscript::Expr::Kind::Call && b[5].exprs[0].text == "get_target" &&
					  b[5].affectMode == dfscript::Stmt::AffectMode::Insert,
				  "affect (expr) (insert)");
			Check(b[6].exprs[0].kind == dfscript::Expr::Kind::Call &&
					  b[6].affectMode == dfscript::Stmt::AffectMode::Default,
				  "affect (expr) default mode");
			Check(b[7].kind == dfscript::Stmt::Kind::Loop && b[7].exprs.size() == 1 &&
					  b[7].body[0].exprs[0].kids[1].kind == dfscript::Expr::Kind::List,
				  "loop (-1) with [loop] flag inside");
			Check(s.cogs[0].blocks[1].bSignal && s.cogs[0].blocks[1].bOnce &&
					  s.cogs[0].blocks[1].name == "boss_dead",
				  "on signal boss_dead once");
		}
	}
	// DF2 compatibility: `loop` as a variable name (actor_go.dfscript) alongside `loop { }`.
	{
		const char* body =
			"actor_go {\n"
			"    state loop: int = 0;\n"
			"    on touched {\n"
			"        if (loop == 1) return;\n"
			"        loop = 1;\n"
			"        loop (2) { wait(0.1); }\n"
			"    }\n"
			"}\n";
		const bool ok = ParseBody(body, s, err);
		Check(ok, "contextual `loop` preserves DF2 variable `loop = 1;`", err);
		if (ok && s.cogs.size() == 1)
		{
			const auto& b = s.cogs[0].blocks[0].body;
			Check(b.size() == 3 && b[1].kind == dfscript::Stmt::Kind::Expr &&
					  b[1].exprs[0].kind == dfscript::Expr::Kind::Assign &&
					  b[2].kind == dfscript::Stmt::Kind::Loop,
				  "loop = 1 parsed as Assign, loop (2) parsed as Loop");
		}
	}
}

void TestSection3Refusals()
{
	Check(Refused("c {\n on signal { wait(1.0); }\n}\n", "a signal name expected", 4), "on signal without name");
	Check(Refused("c {\n on signal once { wait(1.0); }\n}\n", "a signal name expected", 4),
		  "on signal once without name");
	Check(Refused("c {\n on signal done (a: int) { }\n}\n", "`{` expected before a body", 4),
		  "on signal refuses params");
	Check(Refused("c {\n on start { affect kyle (bogus) { } }\n}\n", "affect mode must be `insert` or `flush`", 4),
		  "affect invalid mode");
	Check(Refused("c {\n on start { affect { } }\n}\n", "an affect target expected", 4),
		  "affect missing target");
	Check(Refused("c {\n on start { task { } }\n}\n", "a task name expected", 4), "task missing name");
	Check(Refused("c {\n task pan { }\n}\n", "code stands only inside `on` or `fn`", 4), "task at cog top level");
	Check(Refused("c {\n affect kyle { }\n}\n", "code stands only inside `on` or `fn`", 4),
		  "affect at cog top level");
	Check(Refused("c {\n on start { loop () { } }\n}\n", "an expression expected", 4), "loop empty count");

	// Depth guard covers nested task/affect/loop too.
	{
		std::string deep = "c {\n on start {";
		for (int i = 0; i < 300; i++)
			deep += " affect kyle {";
		Check(Refused(deep + "\n", "nested deeper", 4), "nested affect stops at kMaxDepth");
	}
}

void TestIncludeExtendAndSignalOverride()
{
	const std::map<std::string, std::string> files = {
		{"base.dfscript",
		 "@version 1\n@kind script\n"
		 "%scene_base {\n"
		 "    param delay: float = 1.0;\n"
		 "    on done { a(); }\n"
		 "    on signal done { b(); }\n"
		 "}\n"},
		{"main.dfscript",
		 "@version 1\n@kind script\n"
		 "@include base.dfscript\n"
		 "scene {\n"
		 "    @extend %scene_base\n"
		 "    param delay: float = 2.5;\n"
		 "    on signal done {\n"
		 "        task wrap { super(); }\n"
		 "        c();\n"
		 "    }\n"
		 "}\n"},
	};

	dfscript::Script s;
	std::string err;
	const bool ok = dfscript::LoadScript(
		"main.dfscript",
		[&](const std::string& path, std::string& text, std::string& readErr)
		{
			auto it = files.find(path);
			if (it == files.end())
			{
				readErr = path + ": missing";
				return false;
			}
			text = it->second;
			return true;
		},
		s, err);
	Check(ok, "LoadScript with @include + @extend + on signal + super() inside task", err);
	if (ok)
	{
		const dfscript::Cog* pScene = nullptr;
		for (const auto& c : s.cogs)
			if (c.name == "scene")
				pScene = &c;
		Check(pScene != nullptr, "scene cog found");
		if (pScene)
		{
			Check(pScene->decls.size() == 1 && pScene->decls[0].value == "2.5" && pScene->decls[0].bExtended,
				  "param override preserved");
			// Expect: inherited `on done`, parent `on signal done` (bSuper=true), child `on signal done`.
			Check(pScene->blocks.size() == 3, "event `on done` not clobbered by `on signal done`");
			if (pScene->blocks.size() == 3)
			{
				Check(!pScene->blocks[0].bSignal && pScene->blocks[0].name == "done" && !pScene->blocks[0].bSuper,
					  "inherited event on done");
				Check(pScene->blocks[1].bSignal && pScene->blocks[1].name == "done" && pScene->blocks[1].bSuper,
					  "super signal handler retained because child task calls super()");
				Check(pScene->blocks[2].bSignal && pScene->blocks[2].name == "done" && !pScene->blocks[2].bSuper,
					  "child signal handler");
			}
		}
	}
}

int RunCorpusCheck(const std::string& root)
{
	namespace fs = std::filesystem;
	int checked = 0;
	int failed = 0;
	for (const auto& entry : fs::recursive_directory_iterator(root))
	{
		if (!entry.is_regular_file() || entry.path().extension() != ".dfscript")
			continue;
		std::ifstream in(entry.path(), std::ios::binary);
		std::ostringstream ss;
		ss << in.rdbuf();
		const std::string text = ss.str();
		if (text.find("@kind script") == std::string::npos)
			continue;
		dfscript::Script s;
		std::string err;
		checked++;
		if (!dfscript::ParseScript(text.data(), text.size(), entry.path().string(), s, err))
		{
			failed++;
			if (failed <= 20)
				std::fprintf(stderr, "CORPUS FAIL: %s\n", err.c_str());
		}
	}
	std::printf("corpus %s: %d script(s), %d failure(s)\n", root.c_str(), checked, failed);
	return failed == 0 && checked > 0 ? 0 : 1;
}
} // namespace

int main(int argc, char** argv)
{
	if (argc == 3 && std::strcmp(argv[1], "--corpus") == 0)
	{
		return RunCorpusCheck(argv[2]);
	}

	TestHeaderAndBaseGrammar();
	TestSection3Sequences();
	TestSection3Refusals();
	TestIncludeExtendAndSignalOverride();

	std::printf("dfscript_code_test: %d passed, %d failed\n", g_passed, g_failed);
	return g_failed == 0 ? 0 : 1;
}
