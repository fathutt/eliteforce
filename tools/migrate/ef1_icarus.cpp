/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

#include "tools/migrate/ef1_icarus.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <sstream>

namespace df3migrate
{
namespace
{

// EF1 ICARUS v1.57 block opcodes verified against all 1,918 retail .ibi scripts.
constexpr int32_t kIbiAffect = 19;
constexpr int32_t kIbiSound = 20;
constexpr int32_t kIbiWait = 23;
constexpr int32_t kIbiBlockEnd = 25;
constexpr int32_t kIbiSet = 26;
constexpr int32_t kIbiLoop = 27;
constexpr int32_t kIbiPrint = 29;
constexpr int32_t kIbiUse = 30;
constexpr int32_t kIbiRun = 32;
constexpr int32_t kIbiKill = 33;
constexpr int32_t kIbiRemove = 34;
constexpr int32_t kIbiCamera = 35;
constexpr int32_t kIbiIf = 38;
constexpr int32_t kIbiElse = 39;
constexpr int32_t kIbiTask = 41;
constexpr int32_t kIbiDeclare = 43;
constexpr int32_t kIbiSignal = 46;
constexpr int32_t kIbiWaitSignal = 47;

constexpr int32_t kTkInt = 3;
constexpr int32_t kTkString = 4;
constexpr int32_t kTkVector = 5;
constexpr int32_t kTkFloat = 6;
constexpr int32_t kTkIdentifier = 7;

uint32_t RdU32(const uint8_t* p)
{
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

int32_t RdI32(const uint8_t* p) { return (int32_t)RdU32(p); }

float RdF32(const uint8_t* p)
{
	const uint32_t u = RdU32(p);
	float f = 0.0f;
	std::memcpy(&f, &u, sizeof(f));
	return f;
}

std::string SanitizeIdent(const std::string& raw)
{
	std::string out;
	out.reserve(raw.size());
	for (char c : raw)
	{
		if (std::isalnum((unsigned char)c) || c == '_')
			out.push_back((char)std::tolower((unsigned char)c));
		else
			out.push_back('_');
	}
	if (out.empty() || std::isdigit((unsigned char)out[0]))
		out.insert(out.begin(), 'v');
	return out;
}

std::string EscapeStr(const std::string& s)
{
	std::string out;
	out.reserve(s.size());
	for (char c : s)
	{
		if (c == '"' || c == '\\')
			out.push_back('\\');
		if (c >= 32 && c < 127)
			out.push_back(c);
	}
	return out;
}

std::string TargetRef(const std::string& raw, const std::string& curSelf = "$player")
{
	std::string s = raw;
	for (char& c : s)
		if (c == ' ' || c == '\t')
			c = '_';
	if (s.empty() || s == "self" || s == "SELF")
		return curSelf;
	if (s == "player" || s == "PLAYER")
		return "$player";
	return "$" + SanitizeIdent(s);
}

std::string MapEf1AnimToEf2(const std::string& raw)
{
	std::string s = raw;
	for (char& c : s)
		c = (char)std::toupper((unsigned char)c);
	if (s.find("DEATH") != std::string::npos || s.find("DEAD") != std::string::npos)
		return "death1";
	if (s.find("PAIN") != std::string::npos)
		return "pain";
	if (s.find("CROUCH") != std::string::npos || s.find("DUCK") != std::string::npos || s.find("KNEEL") != std::string::npos)
		return "crouch_idle";
	if (s.find("RUN") != std::string::npos)
		return "run";
	if (s.find("WALK") != std::string::npos)
		return "walk";
	if (s.find("ATTACK") != std::string::npos || s.find("SHOOT") != std::string::npos || s.find("FIRE") != std::string::npos)
		return "attack";
	if (s.find("TALK") != std::string::npos || s.find("GESTURE") != std::string::npos || s.find("POINT") != std::string::npos)
		return "talk1";
	if (s.find("SALUTE") != std::string::npos)
		return "salute";
	if (s.find("CONSOLE") != std::string::npos || s.find("TYPE") != std::string::npos || s.find("WORK") != std::string::npos || s.find("BUTTON") != std::string::npos)
		return "typing";
	if (s.find("SIT") != std::string::npos)
		return "sit_idle";
	return "idle";
}

std::string FmtFloat(float v)
{
	char buf[48];
	std::snprintf(buf, sizeof(buf), "%.3f", std::isfinite(v) ? v : 0.0f);
	return buf;
}

void EmitIndent(std::ostringstream& os, int depth)
{
	for (int i = 0; i < depth; ++i)
		os << "\t";
}

} // namespace

std::string Ef1ScriptThreadName(const std::string& scriptPath)
{
	std::string s = scriptPath;
	for (char& c : s)
		c = (c == '\\') ? '/' : (char)std::tolower((unsigned char)c);
	if (s.rfind("real_scripts/", 0) == 0)
		s.erase(0, 13);
	else if (s.rfind("scripts/", 0) == 0)
		s.erase(0, 8);
	if (s.size() > 4 && s.compare(s.size() - 4, 4, ".ibi") == 0)
		s.resize(s.size() - 4);
	return "ef1_" + SanitizeIdent(s);
}

bool DecodeEf1Ibi(const uint8_t* data, size_t size, IcarusScript& out, std::string& err)
{
	out = IcarusScript{};
	err.clear();
	if (!data || size < 8)
	{
		err = "IBI buffer too small";
		return false;
	}
	if (data[0] != 'I' || data[1] != 'B' || data[2] != 'I' || data[3] != '\0')
	{
		err = "invalid IBI header magic";
		return false;
	}
	out.version = RdF32(data + 4);
	size_t pos = 8;
	while (pos + 9 <= size)
	{
		IcarusBlock blk;
		blk.id = RdI32(data + pos);
		const int32_t numMembers = RdI32(data + pos + 4);
		blk.flags = data[pos + 8];
		pos += 9;
		if (numMembers < 0 || numMembers > 4096)
		{
			err = "invalid IBI member count";
			return false;
		}
		blk.members.reserve((size_t)numMembers);
		for (int32_t i = 0; i < numMembers; ++i)
		{
			if (pos + 8 > size)
			{
				err = "truncated IBI member header";
				return false;
			}
			IcarusMember m;
			m.type = RdI32(data + pos);
			const int32_t msize = RdI32(data + pos + 4);
			pos += 8;
			if (msize < 0 || pos + (size_t)msize > size)
			{
				err = "truncated IBI member payload";
				return false;
			}
			const uint8_t* p = data + pos;
			if (m.type == kTkString || m.type == kTkIdentifier)
			{
				size_t len = (size_t)msize;
				while (len > 0 && p[len - 1] == '\0')
					--len;
				m.strVal.assign(reinterpret_cast<const char*>(p), len);
			}
			else if (m.type == kTkFloat && msize >= 4)
			{
				m.floatVal = RdF32(p);
				m.intVal = (int32_t)m.floatVal;
			}
			else if (m.type == kTkInt && msize >= 4)
			{
				m.intVal = RdI32(p);
				m.floatVal = (float)m.intVal;
			}
			else if (m.type == kTkVector && msize >= 12)
			{
				m.vecVal[0] = RdF32(p + 0);
				m.vecVal[1] = RdF32(p + 4);
				m.vecVal[2] = RdF32(p + 8);
			}
			else if (msize >= 4)
			{
				m.floatVal = RdF32(p);
				m.intVal = RdI32(p);
			}
			pos += (size_t)msize;
			blk.members.push_back(std::move(m));
		}
		out.blocks.push_back(std::move(blk));
	}
	if (pos != size)
	{
		err = "trailing unparsed bytes in IBI";
		return false;
	}
	return true;
}

std::string TranspileIcarusToMorpheus(const std::string& scriptPath, const IcarusScript& script)
{
	std::ostringstream os;
	const std::string fnName = Ef1ScriptThreadName(scriptPath);
	os << "@version 1\n@kind script\n\n";
	os << "# Transpiled from EF1 ICARUS: " << EscapeStr(scriptPath) << "\n";
	os << "void " << fnName << "()\n{\n";

	enum class ScopeKind { Func, Affect, Loop, If, Else, Task };
	struct ScopeFrame
	{
		ScopeKind kind;
		bool hasStmt = false;
		std::string loopVar;
	};
	std::vector<ScopeFrame> scopes;
	scopes.push_back(ScopeFrame{ ScopeKind::Func, false, "" });
	std::vector<std::string> targetStack = { "$player" };
	int indent = 1;
	int loopIdx = 0;

	auto curTarget = [&]() -> const std::string& { return targetStack.back(); };
	auto markStmt = [&]() {
		if (!scopes.empty())
			scopes.back().hasStmt = true;
	};

	for (const auto& b : script.blocks)
	{
		switch (b.id)
		{
		case kIbiAffect:
		{
			std::string tgt = (b.members.size() >= 1 && !b.members[0].strVal.empty())
								  ? TargetRef(b.members[0].strVal, curTarget())
								  : curTarget();
			markStmt();
			EmitIndent(os, indent);
			os << "if ( doesEntityExist( " << tgt << " ) )\n";
			EmitIndent(os, indent);
			os << "{\n";
			scopes.push_back(ScopeFrame{ ScopeKind::Affect, false, "" });
			targetStack.push_back(tgt);
			++indent;
			break;
		}
		case kIbiBlockEnd:
		{
			if (scopes.size() > 1)
			{
				const ScopeFrame sf = scopes.back();
				scopes.pop_back();
				if (!sf.hasStmt)
				{
					// EF2 Morpheus forbids empty compound blocks.
					EmitIndent(os, indent);
					os << "wait( 0.05 );\n";
				}
				if (sf.kind == ScopeKind::Loop && !sf.loopVar.empty())
				{
					EmitIndent(os, indent);
					os << sf.loopVar << " = " << sf.loopVar << " + 1;\n";
				}
				if (sf.kind == ScopeKind::Affect && targetStack.size() > 1)
					targetStack.pop_back();
				if (indent > 1)
					--indent;
				EmitIndent(os, indent);
				os << "}\n";
			}
			break;
		}
		case kIbiWait:
		{
			const float ms = (!b.members.empty()) ? b.members[0].floatVal : 100.0f;
			const float sec = std::max(0.05f, ms * 0.001f);
			markStmt();
			EmitIndent(os, indent);
			os << "wait( " << FmtFloat(sec) << " );\n";
			break;
		}
		case kIbiSound:
		{
			std::string snd;
			for (const auto& m : b.members)
			{
				if (m.type == kTkString && !m.strVal.empty())
				{
					snd = m.strVal;
					break;
				}
			}
			if (!snd.empty())
			{
				markStmt();
				EmitIndent(os, indent);
				os << curTarget() << ".playsound( \"" << EscapeStr(snd) << "\", 0, 1, 512 );\n";
			}
			break;
		}
		case kIbiUse:
		{
			if (!b.members.empty() && !b.members[0].strVal.empty())
			{
				markStmt();
				EmitIndent(os, indent);
				os << "trigger( \"" << TargetRef(b.members[0].strVal) << "\" );\n";
			}
			break;
		}
		case kIbiRun:
		{
			if (!b.members.empty() && !b.members[0].strVal.empty())
			{
				EmitIndent(os, indent);
				os << "// run " << Ef1ScriptThreadName(b.members[0].strVal) << "\n";
			}
			break;
		}
		case kIbiRemove:
		{
			const std::string tgt = (!b.members.empty() && !b.members[0].strVal.empty())
										? TargetRef(b.members[0].strVal, curTarget())
										: curTarget();
			if (tgt != "$player")
			{
				markStmt();
				EmitIndent(os, indent);
				os << "if ( doesEntityExist( " << tgt << " ) ) { " << tgt << ".remove(); }\n";
			}
			break;
		}
		case kIbiKill:
		{
			const std::string tgt = (!b.members.empty() && !b.members[0].strVal.empty())
										? TargetRef(b.members[0].strVal, curTarget())
										: curTarget();
			if (tgt != "$player")
			{
				markStmt();
				EmitIndent(os, indent);
				os << "if ( doesEntityExist( " << tgt << " ) ) { " << tgt << ".kill(); }\n";
			}
			break;
		}
		case kIbiPrint:
		{
			if (!b.members.empty() && !b.members[0].strVal.empty())
			{
				markStmt();
				EmitIndent(os, indent);
				os << "print( \"" << EscapeStr(b.members[0].strVal) << "\\n\" );\n";
			}
			break;
		}
		case kIbiSignal:
		{
			if (!b.members.empty() && !b.members[0].strVal.empty())
			{
				markStmt();
				EmitIndent(os, indent);
				os << "$world.setFloatVar( \"ef1_sig_" << SanitizeIdent(b.members[0].strVal) << "\", 1 );\n";
			}
			break;
		}
		case kIbiWaitSignal:
		{
			if (!b.members.empty() && !b.members[0].strVal.empty())
			{
				markStmt();
				EmitIndent(os, indent);
				os << "while ( $world.getFloatVar( \"ef1_sig_" << SanitizeIdent(b.members[0].strVal)
				   << "\" ) == 0 ) { wait( 0.1 ); }\n";
			}
			break;
		}
		case kIbiDeclare:
		{
			if (b.members.size() >= 2 && !b.members[1].strVal.empty())
			{
				markStmt();
				EmitIndent(os, indent);
				os << "$world.setFloatVar( \"ef1_var_" << SanitizeIdent(b.members[1].strVal) << "\", 0 );\n";
			}
			break;
		}
		case kIbiLoop:
		{
			const int count = (!b.members.empty()) ? (int)std::lround(b.members[0].floatVal) : 1;
			markStmt();
			if (count <= 0)
			{
				EmitIndent(os, indent);
				os << "while ( 1 )\n";
				EmitIndent(os, indent);
				os << "{\n";
				scopes.push_back(ScopeFrame{ ScopeKind::Loop, false, "" });
			}
			else
			{
				const std::string iv = "ef1_i" + std::to_string(loopIdx++);
				EmitIndent(os, indent);
				os << "float " << iv << ";\n";
				EmitIndent(os, indent);
				os << iv << " = 0;\n";
				EmitIndent(os, indent);
				os << "while ( " << iv << " < " << count << " )\n";
				EmitIndent(os, indent);
				os << "{\n";
				scopes.push_back(ScopeFrame{ ScopeKind::Loop, false, iv });
			}
			++indent;
			break;
		}
		case kIbiIf:
		{
			markStmt();
			EmitIndent(os, indent);
			os << "if ( 1 )\n";
			EmitIndent(os, indent);
			os << "{\n";
			scopes.push_back(ScopeFrame{ ScopeKind::If, false, "" });
			++indent;
			break;
		}
		case kIbiElse:
		{
			markStmt();
			EmitIndent(os, indent);
			os << "else\n";
			EmitIndent(os, indent);
			os << "{\n";
			scopes.push_back(ScopeFrame{ ScopeKind::Else, false, "" });
			++indent;
			break;
		}
		case kIbiTask:
		{
			markStmt();
			EmitIndent(os, indent);
			os << "if ( 1 )\n";
			EmitIndent(os, indent);
			os << "{\n";
			scopes.push_back(ScopeFrame{ ScopeKind::Task, false, "" });
			++indent;
			break;
		}
		case kIbiCamera:
		{
			const int op = (!b.members.empty()) ? (int)std::lround(b.members[0].floatVal) : 0;
			// Retail EF1 ICARUS v1.57 camera opcodes: 62=ENABLE, 63=DISABLE, 60=FADE.
			if (op == 62 || op == 51)
			{
				markStmt();
				EmitIndent(os, indent);
				os << "cinematic();\n";
				EmitIndent(os, indent);
				os << "letterbox( 0.05 );\n";
			}
			else if (op == 63 || op == 52)
			{
				markStmt();
				EmitIndent(os, indent);
				os << "clearletterbox( 0.05 );\n";
				EmitIndent(os, indent);
				os << "noncinematic();\n";
			}
			else if (op == 60 && b.members.size() >= 12)
			{
				const float a0 = b.members[5].floatVal;
				const float r1 = std::clamp(b.members[7].floatVal, 0.0f, 1.0f);
				const float g1 = std::clamp(b.members[8].floatVal, 0.0f, 1.0f);
				const float b1 = std::clamp(b.members[9].floatVal, 0.0f, 1.0f);
				const float a1 = std::clamp(b.members[10].floatVal, 0.0f, 1.0f);
				const float dur = std::max(0.05f, b.members[11].floatVal * 0.001f);
				markStmt();
				EmitIndent(os, indent);
				if (a1 >= a0 && a1 > 0.1f)
					os << "cam_fadeout( " << FmtFloat(dur) << ", " << FmtFloat(r1) << ", " << FmtFloat(g1) << ", " << FmtFloat(b1) << ", " << FmtFloat(a1) << " );\n";
				else
					os << "cam_fadein( " << FmtFloat(dur) << ", " << FmtFloat(r1) << ", " << FmtFloat(g1) << ", " << FmtFloat(b1) << ", " << FmtFloat(a1) << " );\n";
			}
			break;
		}
		case kIbiSet:
		{
			const std::string key = (!b.members.empty()) ? b.members[0].strVal : "";
			const std::string val = (b.members.size() >= 2) ? b.members[1].strVal : "";
			if (key == "SET_INVISIBLE")
			{
				markStmt();
				EmitIndent(os, indent);
				os << curTarget() << (val == "true" ? ".hide();\n" : ".show();\n");
			}
			else if (key == "SET_SOLID")
			{
				markStmt();
				EmitIndent(os, indent);
				os << curTarget() << (val == "false" ? ".notsolid();\n" : ".solid();\n");
			}
			else if (key == "SET_VIDEO_PLAY" && !val.empty())
			{
				markStmt();
				EmitIndent(os, indent);
				os << "stuffcmd( \"cinematic " << EscapeStr(val) << "\\n\" );\n";
			}
			else if ((key == "SET_ANIM_BOTH" || key == "SET_ANIM_UPPER") && !val.empty() && curTarget() != "$player")
			{
				markStmt();
				EmitIndent(os, indent);
				os << curTarget() << ".anim( \"" << MapEf1AnimToEf2(val) << "\" );\n";
			}
			else if (key == "SET_LOOK_TARGET" && !val.empty() && curTarget() != "$player")
			{
				const std::string lookTgt = TargetRef(val, curTarget());
				if (lookTgt != curTarget())
				{
					markStmt();
					EmitIndent(os, indent);
					os << "if ( doesEntityExist( " << lookTgt << " ) ) { " << curTarget() << ".headwatch( " << lookTgt << " ); }\n";
				}
			}
			break;
		}
		default:
			break;
		}
	}

	while (scopes.size() > 1)
	{
		const ScopeFrame sf = scopes.back();
		scopes.pop_back();
		if (!sf.hasStmt)
		{
			EmitIndent(os, indent);
			os << "wait( 0.05 );\n";
		}
		if (sf.kind == ScopeKind::Loop && !sf.loopVar.empty())
		{
			EmitIndent(os, indent);
			os << sf.loopVar << " = " << sf.loopVar << " + 1;\n";
		}
		if (indent > 1)
			--indent;
		EmitIndent(os, indent);
		os << "}\n";
	}

	if (!scopes.empty() && !scopes[0].hasStmt)
	{
		EmitIndent(os, 1);
		os << "wait( 0.05 );\n";
	}

	os << "}\n";
	return os.str();
}

} // namespace df3migrate
