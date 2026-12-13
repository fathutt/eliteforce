/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "tools/migrate/ibi.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <vector>

#include "src/game/common/script/script_vm.h"

namespace df3migrate
{
namespace
{

// ICARUS binary format token / block / type IDs (identical across JO & JA).
enum IbiId : int32_t
{
	TK_STRING = 4,
	TK_INT = 5,
	TK_FLOAT = 6,
	TK_IDENTIFIER = 7,
	TK_VECTOR = 14,
	TK_GREATER_THAN = 15,
	TK_LESS_THAN = 16,
	TK_EQUALS = 17,
	TK_NOT = 18,

	ID_AFFECT = 19,
	ID_SOUND = 20,
	ID_MOVE = 21,
	ID_ROTATE = 22,
	ID_WAIT = 23,
	ID_BLOCK_END = 25,
	ID_SET = 26,
	ID_LOOP = 27,
	ID_PRINT = 29,
	ID_USE = 30,
	ID_FLUSH = 31,
	ID_RUN = 32,
	ID_KILL = 33,
	ID_REMOVE = 34,
	ID_CAMERA = 35,
	ID_GET = 36,
	ID_RANDOM = 37,
	ID_IF = 38,
	ID_ELSE = 39,
	ID_TASK = 41,
	ID_DO = 42,
	ID_DECLARE = 43,
	ID_FREE = 44,
	ID_SIGNAL = 46,
	ID_WAITSIGNAL = 47,
	ID_PLAY = 48,
	ID_TAG = 49,

	TYPE_ANGLES = 53,
	TYPE_ORIGIN = 54,
	TYPE_INSERT = 55,
	TYPE_FLUSH = 56,
	TYPE_PAN = 57,
	TYPE_ZOOM = 58,
	TYPE_MOVE = 59,
	TYPE_FADE = 60,
	TYPE_PATH = 61,
	TYPE_ENABLE = 62,
	TYPE_DISABLE = 63,
	TYPE_SHAKE = 64,
	TYPE_ROLL = 65,
	TYPE_TRACK = 66,
	TYPE_DISTANCE = 67,
	TYPE_FOLLOW = 68
};

struct IbiMember
{
	int32_t id = 0;
	std::vector<uint8_t> data;
};

struct IbiBlock
{
	int32_t id = 0;
	uint8_t flags = 0;
	std::vector<IbiMember> members;
};

bool ReadI32(const uint8_t* p, size_t n, size_t& pos, int32_t& out)
{
	if (pos + 4 > n)
		return false;
	uint32_t u = static_cast<uint32_t>(p[pos]) | (static_cast<uint32_t>(p[pos + 1]) << 8) |
	             (static_cast<uint32_t>(p[pos + 2]) << 16) | (static_cast<uint32_t>(p[pos + 3]) << 24);
	pos += 4;
	out = static_cast<int32_t>(u);
	return true;
}

bool ReadF32(const uint8_t* p, size_t n, size_t& pos, float& out)
{
	int32_t raw = 0;
	if (!ReadI32(p, n, pos, raw))
		return false;
	std::memcpy(&out, &raw, sizeof(out));
	return std::isfinite(out);
}

bool MemberFloat(const IbiMember& m, float& out)
{
	if (m.data.size() < 4)
		return false;
	size_t pos = 0;
	return ReadF32(m.data.data(), m.data.size(), pos, out);
}

int32_t MemberInt(const IbiMember& m)
{
	if (m.id == TK_INT && m.data.size() >= 4)
	{
		size_t pos = 0;
		int32_t v = 0;
		if (ReadI32(m.data.data(), m.data.size(), pos, v))
			return v;
	}
	float f = 0.0f;
	if (MemberFloat(m, f))
		return static_cast<int32_t>(std::lround(f));
	return 0;
}

std::string MemberRawString(const IbiMember& m)
{
	size_t len = 0;
	while (len < m.data.size() && m.data[len] != 0)
		++len;
	return std::string(reinterpret_cast<const char*>(m.data.data()), len);
}

std::string EscapeAndTranscodeString(const std::string& raw)
{
	std::string out;
	out.reserve(raw.size() + 4);
	out.push_back('"');
	for (unsigned char c : raw)
	{
		if (c == '\\')
			out += "\\\\";
		else if (c == '"')
			out += "\\\"";
		else if (c == '\n')
			out += "\\n";
		else if (c == '\r')
			out += "\\r";
		else if (c == '\t')
			out += "\\t";
		else if (c == 0x85) // Windows-1252 ellipsis in 5 JA dev prints
			out += "...";
		else if (c == 0x91 || c == 0x92) // Windows-1252 curly apostrophe in 2 JA dev prints
			out.push_back('\'');
		else if (c == 0x93 || c == 0x94)
			out += "\\\"";
		else if (c == 0x96 || c == 0x97)
			out.push_back('-');
		else if (c >= 0x20 && c < 0x7F)
			out.push_back(static_cast<char>(c));
		else
		{
			char hex[8];
			std::snprintf(hex, sizeof(hex), "\\x%02x", c);
			out += hex;
		}
	}
	out.push_back('"');
	return out;
}

std::string FormatFloat(double v)
{
	if (!std::isfinite(v) || std::fabs(v) < 1e-12)
		return "0";
	double r = std::round(v);
	if (std::fabs(v - r) < 1e-6 && std::fabs(r) < 1e12)
	{
		char buf[64];
		std::snprintf(buf, sizeof(buf), "%lld", static_cast<long long>(r));
		return std::string(buf);
	}
	char buf[64];
	std::snprintf(buf, sizeof(buf), "%.6g", v);
	std::string s(buf);
	if (s == "-0")
		s = "0";
	return s;
}

std::string FormatSecondsLiteral(double ms)
{
	double sec = ms / 1000.0;
	if (!std::isfinite(sec) || std::fabs(sec) < 1e-12)
		return "0.0";
	char buf[64];
	std::snprintf(buf, sizeof(buf), "%.6f", sec);
	std::string s(buf);
	// Trim trailing zeros while preserving at least one decimal digit (e.g. 2.0).
	size_t dot = s.find('.');
	if (dot != std::string::npos)
	{
		while (s.size() > dot + 2 && s.back() == '0')
			s.pop_back();
	}
	if (s == "-0.0")
		s = "0.0";
	return s;
}

bool IsReservedIdent(const std::string& s)
{
	static const std::set<std::string> kKeywords = {
		"if", "else", "while", "loop", "task", "affect", "return", "local",
		"param", "state", "const", "message", "on", "fn", "signal", "once",
		"for", "goto", "stop", "do", "call", "break", "continue",
		"yes", "no", "true", "false"
	};
	return kKeywords.count(s) > 0;
}

std::string SanitizeIdentifier(const std::string& raw, const char* fallbackPrefix)
{
	std::string out;
	bool lastUnderscore = false;
	for (unsigned char c : raw)
	{
		if (std::isalnum(c))
		{
			out.push_back(static_cast<char>(std::tolower(c)));
			lastUnderscore = false;
		}
		else if (!lastUnderscore && !out.empty())
		{
			out.push_back('_');
			lastUnderscore = true;
		}
	}
	while (!out.empty() && out.back() == '_')
		out.pop_back();
	if (out.empty() || std::isdigit(static_cast<unsigned char>(out[0])) || IsReservedIdent(out))
		out = std::string(fallbackPrefix) + (out.empty() ? "main" : out);
	return out;
}

std::string DeriveCogName(const std::string& scriptPath)
{
	std::string s = scriptPath;
	for (char& c : s)
	{
		if (c == '\\')
			c = '/';
	}
	if (s.size() > 4 && s.substr(s.size() - 4) == ".ibi")
		s.resize(s.size() - 4);
	if (s.rfind("scripts/", 0) == 0)
		s.erase(0, 8);
	else if (s.rfind("script/", 0) == 0)
		s.erase(0, 7);
	return SanitizeIdentifier(s, "s_");
}

bool ParseIbiBytes(const uint8_t* pData, size_t size, std::vector<IbiBlock>& outBlocks, std::string& err)
{
	if (!pData || size < 8 || std::memcmp(pData, "IBI\0", 4) != 0)
	{
		err = "not a valid IBI file (bad magic or truncated header)";
		return false;
	}
	size_t pos = 4;
	float version = 0.0f;
	if (!ReadF32(pData, size, pos, version) || std::fabs(version - 1.57f) > 1e-3f)
	{
		err = "unsupported IBI version";
		return false;
	}

	outBlocks.clear();
	while (pos < size)
	{
		IbiBlock blk;
		int32_t numMembers = 0;
		if (!ReadI32(pData, size, pos, blk.id) || !ReadI32(pData, size, pos, numMembers) || pos >= size)
		{
			err = "truncated IBI block header";
			return false;
		}
		blk.flags = pData[pos++];
		if (numMembers < 0 || numMembers > 256)
		{
			err = "invalid IBI block member count";
			return false;
		}
		blk.members.reserve(static_cast<size_t>(numMembers));
		for (int32_t i = 0; i < numMembers; ++i)
		{
			IbiMember m;
			int32_t mSize = 0;
			if (!ReadI32(pData, size, pos, m.id) || !ReadI32(pData, size, pos, mSize))
			{
				err = "truncated IBI member header";
				return false;
			}
			// Mirror CBlockMember::ReadMember: ID_RANDOM always carries 4 bytes on disk.
			if (m.id == ID_RANDOM)
				mSize = 4;
			if (mSize < 0 || pos + static_cast<size_t>(mSize) > size)
			{
				err = "truncated IBI member payload";
				return false;
			}
			m.data.assign(pData + pos, pData + pos + mSize);
			pos += static_cast<size_t>(mSize);
			blk.members.push_back(std::move(m));
		}
		outBlocks.push_back(std::move(blk));
	}
	return true;
}

struct DecodedExpr
{
	enum class Kind
	{
		FloatLit,
		StringLit,
		Random,
		Vector,
		Other
	};
	Kind kind = Kind::Other;
	double num = 0.0;
	double randMin = 0.0;
	double randMax = 0.0;
	std::string text;
	bool isCall = false;
};

bool DecodeExpr(const std::vector<IbiMember>& members, size_t& idx, DecodedExpr& out, std::string& err)
{
	if (idx >= members.size())
	{
		err = "unexpected end of IBI block members";
		return false;
	}
	const IbiMember& m = members[idx++];
	out = DecodedExpr{};

	switch (m.id)
	{
		case TK_STRING:
		case TK_IDENTIFIER:
		{
			out.kind = DecodedExpr::Kind::StringLit;
			out.text = EscapeAndTranscodeString(MemberRawString(m));
			return true;
		}
		case TK_FLOAT:
		{
			float f = 0.0f;
			if (!MemberFloat(m, f))
			{
				err = "bad TK_FLOAT payload";
				return false;
			}
			out.kind = DecodedExpr::Kind::FloatLit;
			out.num = static_cast<double>(f);
			out.text = FormatFloat(out.num);
			return true;
		}
		case TK_INT:
		{
			int32_t v = MemberInt(m);
			out.kind = DecodedExpr::Kind::FloatLit;
			out.num = static_cast<double>(v);
			out.text = FormatFloat(out.num);
			return true;
		}
		case TK_VECTOR:
		{
			DecodedExpr x, y, z;
			if (!DecodeExpr(members, idx, x, err) || !DecodeExpr(members, idx, y, err) ||
			    !DecodeExpr(members, idx, z, err))
				return false;
			out.kind = DecodedExpr::Kind::Vector;
			out.text = "(" + x.text + ", " + y.text + ", " + z.text + ")";
			return true;
		}
		case ID_GET:
		{
			if (idx + 2 > members.size())
			{
				err = "truncated ID_GET expression";
				return false;
			}
			int32_t typeId = MemberInt(members[idx++]);
			DecodedExpr nameExpr;
			if (!DecodeExpr(members, idx, nameExpr, err))
				return false;
			std::string fn = "get_string";
			if (typeId == TK_FLOAT || typeId == TK_INT)
				fn = "get_float";
			else if (typeId == TK_VECTOR)
				fn = "get_vector";
			out.kind = DecodedExpr::Kind::Other;
			out.isCall = true;
			out.text = fn + "(" + nameExpr.text + ")";
			return true;
		}
		case ID_RANDOM:
		{
			DecodedExpr lo, hi;
			if (!DecodeExpr(members, idx, lo, err) || !DecodeExpr(members, idx, hi, err))
				return false;
			out.kind = DecodedExpr::Kind::Random;
			out.randMin = lo.num;
			out.randMax = hi.num;
			out.isCall = true;
			out.text = "random(" + lo.text + ", " + hi.text + ")";
			return true;
		}
		case ID_TAG:
		{
			DecodedExpr nameExpr;
			if (!DecodeExpr(members, idx, nameExpr, err))
				return false;
			if (idx >= members.size())
			{
				err = "truncated ID_TAG lookup";
				return false;
			}
			int32_t lookup = MemberInt(members[idx++]);
			std::string fn = (lookup == TYPE_ANGLES) ? "tag_angles" : "tag_origin";
			out.kind = DecodedExpr::Kind::Other;
			out.isCall = true;
			out.text = fn + "(" + nameExpr.text + ")";
			return true;
		}
		default:
			err = "unexpected IBI member id " + std::to_string(m.id);
			return false;
	}
}

std::string FormatDurationSeconds(const DecodedExpr& dur)
{
	if (dur.kind == DecodedExpr::Kind::FloatLit)
		return FormatSecondsLiteral(dur.num);
	if (dur.kind == DecodedExpr::Kind::Random)
		return "random(" + FormatSecondsLiteral(dur.randMin) + ", " + FormatSecondsLiteral(dur.randMax) + ")";
	return "(" + dur.text + " / 1000.0)";
}

std::string Indent(int depth)
{
	return std::string(static_cast<size_t>(depth) * 4, ' ');
}

} // namespace

bool ConvertIbiToDfscript(const uint8_t* pData, size_t size, const std::string& scriptPath,
                          std::string& outText, std::string& err)
{
	std::vector<IbiBlock> blocks;
	if (!ParseIbiBytes(pData, size, blocks, err))
		return false;

	// Build a deterministic per-file sanitized identifier map for task groups
	// (retail .ibi uses spaces/punctuation in 194 task names, zero cross-file refs).
	std::map<std::string, std::string> taskMap;
	std::set<std::string> usedTaskIdents;
	auto mapTaskName = [&](const std::string& raw) -> std::string {
		auto it = taskMap.find(raw);
		if (it != taskMap.end())
			return it->second;
		std::string base = SanitizeIdentifier(raw, "t_");
		std::string cand = base;
		int suffix = 2;
		while (usedTaskIdents.count(cand) > 0)
			cand = base + "_" + std::to_string(suffix++);
		usedTaskIdents.insert(cand);
		taskMap[raw] = cand;
		return cand;
	};

	const std::string cogName = DeriveCogName(scriptPath);
	std::string out;
	out.reserve(blocks.size() * 48 + 128);
	out += "@version 1\n";
	out += "@kind script\n\n";
	out += cogName + " {\n";
	out += "    on start {\n";

	int depth = 2;
	std::vector<int32_t> blockStack;

	for (size_t bi = 0; bi < blocks.size(); ++bi)
	{
		const IbiBlock& blk = blocks[bi];
		size_t idx = 0;

		auto emitLine = [&](const std::string& line) {
			out += Indent(depth);
			out += line;
			out.push_back('\n');
		};

		switch (blk.id)
		{
			case ID_BLOCK_END:
			{
				if (blockStack.empty())
				{
					err = "unbalanced ID_BLOCK_END at block " + std::to_string(bi);
					return false;
				}
				blockStack.pop_back();
				--depth;
				// If immediately followed by ID_ELSE, leave closing brace on same line (`} else {`).
				if (bi + 1 < blocks.size() && blocks[bi + 1].id == ID_ELSE)
					out += Indent(depth) + "} ";
				else
					emitLine("}");
				break;
			}

			case ID_ELSE:
			{
				if (out.size() >= 2 && out.substr(out.size() - 2) == "} ")
					out += "else {\n";
				else
					emitLine("else {");
				blockStack.push_back(ID_ELSE);
				++depth;
				break;
			}

			case ID_IF:
			{
				DecodedExpr lhs, rhs;
				if (!DecodeExpr(blk.members, idx, lhs, err))
					return false;
				if (idx >= blk.members.size())
				{
					err = "ID_IF missing comparison operator at block " + std::to_string(bi);
					return false;
				}
				int32_t opId = blk.members[idx++].id;
				if (!DecodeExpr(blk.members, idx, rhs, err))
					return false;
				const char* opStr = "==";
				switch (opId)
				{
					case TK_EQUALS: opStr = "=="; break;
					case TK_NOT: opStr = "!="; break;
					case TK_GREATER_THAN: opStr = ">"; break;
					case TK_LESS_THAN: opStr = "<"; break;
					default:
						err = "unknown ID_IF operator " + std::to_string(opId);
						return false;
				}
				emitLine("if (" + lhs.text + " " + opStr + " " + rhs.text + ") {");
				blockStack.push_back(ID_IF);
				++depth;
				break;
			}

			case ID_LOOP:
			{
				DecodedExpr count;
				if (!DecodeExpr(blk.members, idx, count, err))
					return false;
				if (count.kind == DecodedExpr::Kind::FloatLit && std::fabs(count.num + 1.0) < 1e-6)
					emitLine("loop {");
				else
					emitLine("loop (" + count.text + ") {");
				blockStack.push_back(ID_LOOP);
				++depth;
				break;
			}

			case ID_TASK:
			{
				if (blk.members.empty())
				{
					err = "ID_TASK missing name";
					return false;
				}
				std::string taskIdent = mapTaskName(MemberRawString(blk.members[0]));
				emitLine("task " + taskIdent + " {");
				blockStack.push_back(ID_TASK);
				++depth;
				break;
			}

			case ID_AFFECT:
			{
				DecodedExpr target;
				if (!DecodeExpr(blk.members, idx, target, err))
					return false;
				int32_t mode = (idx < blk.members.size()) ? MemberInt(blk.members[idx++]) : TYPE_INSERT;
				const char* modeStr = (mode == TYPE_FLUSH) ? "flush" : "insert";
				// Parenthesize call expressions so dfscript_code parses AffectTarget cleanly.
				std::string tgtText = target.isCall ? ("(" + target.text + ")") : target.text;
				emitLine("affect " + tgtText + " (" + modeStr + ") {");
				blockStack.push_back(ID_AFFECT);
				++depth;
				break;
			}

			case ID_WAIT:
			{
				if (blk.members.empty())
				{
					err = "ID_WAIT missing argument";
					return false;
				}
				if (blk.members[0].id == TK_STRING)
				{
					std::string taskIdent = mapTaskName(MemberRawString(blk.members[0]));
					emitLine("wait_task(" + taskIdent + ");");
				}
				else
				{
					DecodedExpr dur;
					if (!DecodeExpr(blk.members, idx, dur, err))
						return false;
					emitLine("wait(" + FormatDurationSeconds(dur) + ");");
				}
				break;
			}

			case ID_DO:
			{
				if (blk.members.empty())
				{
					err = "ID_DO missing task name";
					return false;
				}
				std::string taskIdent = mapTaskName(MemberRawString(blk.members[0]));
				emitLine("start(" + taskIdent + ");");
				break;
			}

			case ID_SET:
			{
				DecodedExpr key, val;
				if (!DecodeExpr(blk.members, idx, key, err) || !DecodeExpr(blk.members, idx, val, err))
					return false;
				emitLine("set(" + key.text + ", " + val.text + ");");
				break;
			}

			case ID_USE:
			{
				DecodedExpr target;
				if (!DecodeExpr(blk.members, idx, target, err))
					return false;
				emitLine("use(" + target.text + ");");
				break;
			}

			case ID_KILL:
			{
				DecodedExpr target;
				if (!DecodeExpr(blk.members, idx, target, err))
					return false;
				emitLine("kill(" + target.text + ");");
				break;
			}

			case ID_REMOVE:
			{
				DecodedExpr target;
				if (!DecodeExpr(blk.members, idx, target, err))
					return false;
				emitLine("remove(" + target.text + ");");
				break;
			}

			case ID_PRINT:
			{
				DecodedExpr msg;
				if (!DecodeExpr(blk.members, idx, msg, err))
					return false;
				emitLine("print(" + msg.text + ");");
				break;
			}

			case ID_SIGNAL:
			{
				DecodedExpr name;
				if (!DecodeExpr(blk.members, idx, name, err))
					return false;
				emitLine("signal(" + name.text + ");");
				break;
			}

			case ID_WAITSIGNAL:
			{
				DecodedExpr name;
				if (!DecodeExpr(blk.members, idx, name, err))
					return false;
				emitLine("wait_signal(" + name.text + ");");
				break;
			}

			case ID_SOUND:
			{
				DecodedExpr chan, path;
				if (!DecodeExpr(blk.members, idx, chan, err) || !DecodeExpr(blk.members, idx, path, err))
					return false;
				emitLine("sound(" + chan.text + ", " + path.text + ");");
				break;
			}

			case ID_PLAY:
			{
				DecodedExpr type, name;
				if (!DecodeExpr(blk.members, idx, type, err) || !DecodeExpr(blk.members, idx, name, err))
					return false;
				emitLine("play(" + type.text + ", " + name.text + ");");
				break;
			}

			case ID_MOVE:
			{
				DecodedExpr a, b, c;
				if (!DecodeExpr(blk.members, idx, a, err) || !DecodeExpr(blk.members, idx, b, err))
					return false;
				if (idx < blk.members.size())
				{
					if (!DecodeExpr(blk.members, idx, c, err))
						return false;
					emitLine("move(" + a.text + ", " + b.text + ", " + FormatDurationSeconds(c) + ");");
				}
				else
				{
					emitLine("move(" + a.text + ", " + FormatDurationSeconds(b) + ");");
				}
				break;
			}

			case ID_ROTATE:
			{
				DecodedExpr ang, dur;
				if (!DecodeExpr(blk.members, idx, ang, err) || !DecodeExpr(blk.members, idx, dur, err))
					return false;
				emitLine("rotate(" + ang.text + ", " + FormatDurationSeconds(dur) + ");");
				break;
			}

			case ID_FLUSH:
				emitLine("flush();");
				break;

			case ID_RUN:
			{
				DecodedExpr name;
				if (!DecodeExpr(blk.members, idx, name, err))
					return false;
				emitLine("run(" + name.text + ");");
				break;
			}

			case ID_DECLARE:
			{
				if (idx >= blk.members.size())
				{
					err = "ID_DECLARE missing type";
					return false;
				}
				int32_t typeId = MemberInt(blk.members[idx++]);
				DecodedExpr name;
				if (!DecodeExpr(blk.members, idx, name, err))
					return false;
				const char* typeStr = "float";
				if (typeId == TK_STRING)
					typeStr = "string";
				else if (typeId == TK_VECTOR)
					typeStr = "vector";
				emitLine(std::string("declare(\"") + typeStr + "\", " + name.text + ");");
				break;
			}

			case ID_FREE:
			{
				DecodedExpr name;
				if (!DecodeExpr(blk.members, idx, name, err))
					return false;
				emitLine("free(" + name.text + ");");
				break;
			}

			case ID_CAMERA:
			{
				if (blk.members.empty())
				{
					err = "ID_CAMERA missing subcommand";
					return false;
				}
				int32_t camOp = MemberInt(blk.members[idx++]);
				switch (camOp)
				{
					case TYPE_ENABLE:
						emitLine("camera_enable();");
						break;
					case TYPE_DISABLE:
						emitLine("camera_disable();");
						break;
					case TYPE_PATH:
					{
						DecodedExpr p;
						if (!DecodeExpr(blk.members, idx, p, err))
							return false;
						emitLine("camera_path(" + p.text + ");");
						break;
					}
					case TYPE_MOVE:
					{
						DecodedExpr org, dur;
						if (!DecodeExpr(blk.members, idx, org, err) || !DecodeExpr(blk.members, idx, dur, err))
							return false;
						emitLine("camera_move(" + org.text + ", " + FormatDurationSeconds(dur) + ");");
						break;
					}
					case TYPE_PAN:
					{
						DecodedExpr ang, dir, dur;
						if (!DecodeExpr(blk.members, idx, ang, err) || !DecodeExpr(blk.members, idx, dir, err) ||
						    !DecodeExpr(blk.members, idx, dur, err))
							return false;
						emitLine("camera_pan(" + ang.text + ", " + dir.text + ", " + FormatDurationSeconds(dur) + ");");
						break;
					}
					case TYPE_ZOOM:
					{
						DecodedExpr fov, dur;
						if (!DecodeExpr(blk.members, idx, fov, err) || !DecodeExpr(blk.members, idx, dur, err))
							return false;
						emitLine("camera_zoom(" + fov.text + ", " + FormatDurationSeconds(dur) + ");");
						break;
					}
					case TYPE_ROLL:
					{
						DecodedExpr ang, dur;
						if (!DecodeExpr(blk.members, idx, ang, err) || !DecodeExpr(blk.members, idx, dur, err))
							return false;
						emitLine("camera_roll(" + ang.text + ", " + FormatDurationSeconds(dur) + ");");
						break;
					}
					case TYPE_FOLLOW:
					{
						DecodedExpr name, spd, lerp;
						if (!DecodeExpr(blk.members, idx, name, err) || !DecodeExpr(blk.members, idx, spd, err) ||
						    !DecodeExpr(blk.members, idx, lerp, err))
							return false;
						emitLine("camera_follow(" + name.text + ", " + spd.text + ", " + lerp.text + ");");
						break;
					}
					case TYPE_TRACK:
					{
						DecodedExpr name, spd, lerp;
						if (!DecodeExpr(blk.members, idx, name, err) || !DecodeExpr(blk.members, idx, spd, err) ||
						    !DecodeExpr(blk.members, idx, lerp, err))
							return false;
						emitLine("camera_track(" + name.text + ", " + spd.text + ", " + lerp.text + ");");
						break;
					}
					case TYPE_DISTANCE:
					{
						DecodedExpr dist, lerp;
						if (!DecodeExpr(blk.members, idx, dist, err) || !DecodeExpr(blk.members, idx, lerp, err))
							return false;
						emitLine("camera_distance(" + dist.text + ", " + lerp.text + ");");
						break;
					}
					case TYPE_FADE:
					{
						DecodedExpr sRgb, sA, dRgb, dA, dur;
						if (!DecodeExpr(blk.members, idx, sRgb, err) || !DecodeExpr(blk.members, idx, sA, err) ||
						    !DecodeExpr(blk.members, idx, dRgb, err) || !DecodeExpr(blk.members, idx, dA, err) ||
						    !DecodeExpr(blk.members, idx, dur, err))
							return false;
						emitLine("camera_fade(" + sRgb.text + ", " + sA.text + ", " + dRgb.text + ", " + dA.text +
						         ", " + FormatDurationSeconds(dur) + ");");
						break;
					}
					case TYPE_SHAKE:
					{
						DecodedExpr inten, dur;
						if (!DecodeExpr(blk.members, idx, inten, err) || !DecodeExpr(blk.members, idx, dur, err))
							return false;
						emitLine("camera_shake(" + inten.text + ", " + FormatDurationSeconds(dur) + ");");
						break;
					}
					default:
						err = "unknown ID_CAMERA subcommand " + std::to_string(camOp);
						return false;
				}
				break;
			}

			default:
				err = "unknown IBI block id " + std::to_string(blk.id) + " at block " + std::to_string(bi);
				return false;
		}
	}

	if (!blockStack.empty())
	{
		err = "unclosed IBI compound block(s): " + std::to_string(blockStack.size());
		return false;
	}

	out += "    }\n";
	out += "}\n";

	// Self-validate with the real engine dfscript_code parser + script_vm compiler.
	df3::script::Program validated;
	if (!df3::script::CompileProgramFromText(out.data(), out.size(), scriptPath, cogName, validated, err))
	{
		err = "generated dfscript failed validation: " + err;
		return false;
	}

	outText = std::move(out);
	return true;
}

} // namespace df3migrate
