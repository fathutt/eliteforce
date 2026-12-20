/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "script/script_vm.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace df3
{
namespace script
{
namespace
{

constexpr char kSaveMagic[4] = {'D', 'F', 'S', 'V'};
constexpr uint32_t kSaveVersion = 1;

bool AsciiEqualsIgnoreCase(const std::string& a, const std::string& b)
{
	if (a.size() != b.size())
		return false;
	for (size_t i = 0; i < a.size(); ++i)
	{
		if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
			return false;
	}
	return true;
}

std::string UnescapeString(const std::string& raw)
{
	std::string out;
	out.reserve(raw.size());
	for (size_t i = 0; i < raw.size(); ++i)
	{
		if (raw[i] == '\\' && i + 1 < raw.size())
		{
			char next = raw[++i];
			switch (next)
			{
				case 'n': out.push_back('\n'); break;
				case 'r': out.push_back('\r'); break;
				case 't': out.push_back('\t'); break;
				case '"': out.push_back('"'); break;
				case '\\': out.push_back('\\'); break;
				default: out.push_back(next); break;
			}
		}
		else
		{
			out.push_back(raw[i]);
		}
	}
	return out;
}

bool ParseNumber(const std::string& s, double& out)
{
	if (s.empty())
		return false;
	char* pEnd = nullptr;
	out = std::strtod(s.c_str(), &pEnd);
	return pEnd != s.c_str() && *pEnd == '\0' && std::isfinite(out);
}

bool ParseVectorText(const std::string& s, float out[3])
{
	const char* p = s.c_str();
	for (int i = 0; i < 3; ++i)
	{
		while (*p == ' ' || *p == '\t' || *p == ',')
			++p;
		if (!*p)
			return false;
		char* pEnd = nullptr;
		double v = std::strtod(p, &pEnd);
		if (pEnd == p || !std::isfinite(v))
			return false;
		out[i] = static_cast<float>(v);
		p = pEnd;
	}
	return true;
}

std::string FormatLocation(const std::string& path, uint32_t line)
{
	return path + ":" + std::to_string(line) + ": ";
}

int DeclareTypeTokenId(const std::string& typeName)
{
	if (AsciiEqualsIgnoreCase(typeName, "string") || AsciiEqualsIgnoreCase(typeName, "tk_string"))
		return 4;
	if (AsciiEqualsIgnoreCase(typeName, "float") || AsciiEqualsIgnoreCase(typeName, "tk_float") ||
	    AsciiEqualsIgnoreCase(typeName, "int"))
		return 6;
	if (AsciiEqualsIgnoreCase(typeName, "vector") || AsciiEqualsIgnoreCase(typeName, "tk_vector"))
		return 14;
	return 0;
}

struct BuiltinSpec
{
	const char* name;
	BuiltinId id;
	uint8_t minArgs;
	uint8_t maxArgs;
	uint8_t nameArgMask; // bit i: allow bare identifier as string literal if not a declared var
};

constexpr BuiltinSpec kBuiltins[] = {
	{"wait", BuiltinId::Wait, 1, 1, 0},
	{"wait_task", BuiltinId::WaitTask, 1, 1, 1},
	{"start", BuiltinId::StartTask, 1, 1, 1},
	{"start_and_wait", BuiltinId::StartAndWaitTask, 1, 1, 1},
	{"dowait", BuiltinId::StartAndWaitTask, 1, 1, 1},
	{"cancel", BuiltinId::CancelTask, 1, 1, 1},
	{"flush", BuiltinId::Flush, 0, 0, 0},
	{"signal", BuiltinId::Signal, 1, 1, 1},
	{"wait_signal", BuiltinId::WaitSignal, 1, 1, 1},
	{"run", BuiltinId::Run, 1, 1, 1},
	{"print", BuiltinId::Print, 1, 1, 0},
	{"set", BuiltinId::Set, 2, 2, 1},
	{"use", BuiltinId::Use, 1, 1, 1},
	{"kill", BuiltinId::Kill, 1, 1, 1},
	{"remove", BuiltinId::Remove, 1, 1, 1},
	{"sound", BuiltinId::Sound, 2, 2, 1},
	{"play", BuiltinId::Play, 2, 2, 1},
	{"move", BuiltinId::Move, 2, 3, 0},
	{"rotate", BuiltinId::Rotate, 2, 2, 0},
	{"declare", BuiltinId::Declare, 2, 2, 3},
	{"free", BuiltinId::Free, 1, 1, 1},
	{"get_float", BuiltinId::GetFloat, 1, 1, 1},
	{"get_string", BuiltinId::GetString, 1, 1, 1},
	{"get_vector", BuiltinId::GetVector, 1, 1, 1},
	{"random", BuiltinId::Random, 2, 2, 0},
	{"tag_origin", BuiltinId::TagOrigin, 1, 1, 1},
	{"tag_angles", BuiltinId::TagAngles, 1, 1, 1},
	{"camera_enable", BuiltinId::CameraEnable, 0, 0, 0},
	{"camera_disable", BuiltinId::CameraDisable, 0, 0, 0},
	{"camera_pan", BuiltinId::CameraPan, 3, 3, 0},
	{"camera_move", BuiltinId::CameraMove, 2, 2, 0},
	{"camera_zoom", BuiltinId::CameraZoom, 2, 2, 0},
	{"camera_roll", BuiltinId::CameraRoll, 2, 2, 0},
	{"camera_follow", BuiltinId::CameraFollow, 3, 3, 1},
	{"camera_track", BuiltinId::CameraTrack, 3, 3, 1},
	{"camera_distance", BuiltinId::CameraDistance, 2, 2, 0},
	{"camera_fade", BuiltinId::CameraFade, 5, 5, 0},
	{"camera_path", BuiltinId::CameraPath, 1, 1, 1},
	{"camera_shake", BuiltinId::CameraShake, 2, 2, 0},
	{"camera_dof", BuiltinId::CameraDof, 0, 5, 0},
	{"camera_focus_ent", BuiltinId::CameraFocusEnt, 1, 6, 3},
	{"dev_screenshot", BuiltinId::DevScreenshot, 1, 1, 0},
};

const BuiltinSpec* FindBuiltin(const std::string& name)
{
	for (const BuiltinSpec& spec : kBuiltins)
	{
		if (name == spec.name)
			return &spec;
	}
	return nullptr;
}

bool ExprToStaticString(const dfscript::Expr& e, std::string& out)
{
	if (e.kind == dfscript::Expr::Kind::String)
	{
		out = UnescapeString(e.text);
		return true;
	}
	if (e.kind == dfscript::Expr::Kind::Name)
	{
		out = e.text;
		return true;
	}
	return false;
}

class Compiler
{
public:
	Compiler(const std::string& path, Program& prog, std::string& err)
		: m_path(path), m_prog(prog), m_err(err)
	{
	}

	bool CompileCog(const dfscript::Cog& cog)
	{
		for (const dfscript::Decl& d : cog.decls)
		{
			if (d.kind == dfscript::Decl::Kind::Message)
				continue;
			Value val = Value::MakeNone();
			if (d.bValue)
			{
				if (!CompileDeclValue(d, val))
					return false;
			}
			else if (d.type == "float" || d.type == "int")
			{
				val = Value::MakeFloat(0.0);
			}
			else if (d.type == "vector")
			{
				val = Value::MakeVector(0.0f, 0.0f, 0.0f);
			}
			else
			{
				val = Value::MakeString("");
			}

			if (d.kind == dfscript::Decl::Kind::Const)
				m_prog.consts[d.name] = val;
			else
				m_prog.defaultState[d.name] = val;
			m_knownVars.insert(d.name);
		}

		// Register function names first so calls can resolve forward references.
		for (const dfscript::Block& b : cog.blocks)
		{
			if (b.bFn)
			{
				FnDef def;
				def.name = b.name;
				for (const dfscript::Param& p : b.params)
					def.params.push_back(p.name);
				m_prog.functions[b.name] = def;
			}
		}

		for (const dfscript::Block& b : cog.blocks)
		{
			if (b.bFn)
			{
				if (!CompileFunction(b))
					return false;
			}
			else if (b.bSignal)
			{
				if (!CompileSignalHandler(b))
					return false;
			}
			else if (b.name == "start")
			{
				if (m_prog.hasStart)
					return Fail(b.line, "duplicate 'on start' handler");
				m_prog.hasStart = true;
				m_prog.startPc = static_cast<uint32_t>(m_prog.ops.size());
				std::set<std::string> locals;
				if (!CompileBlock(b.body, locals))
					return false;
				m_prog.startEndPc = static_cast<uint32_t>(m_prog.ops.size());
			}
			else
			{
				return Fail(b.line, "unsupported handler 'on " + b.name + "' in DF3 script profile");
			}
		}
		return true;
	}

private:
	bool Fail(int line, const std::string& reason)
	{
		m_err = FormatLocation(m_path, static_cast<uint32_t>(line > 0 ? line : 1)) + reason;
		return false;
	}

	uint32_t Emit(const Op& op)
	{
		uint32_t idx = static_cast<uint32_t>(m_prog.ops.size());
		m_prog.ops.push_back(op);
		return idx;
	}

	bool CompileDeclValue(const dfscript::Decl& d, Value& out)
	{
		if (!d.vec.empty())
		{
			if (d.vec.size() != 3)
				return Fail(d.line, "vector initializer needs 3 numbers");
			double v[3] = {0.0, 0.0, 0.0};
			for (int i = 0; i < 3; ++i)
			{
				if (!ParseNumber(d.vec[i], v[i]))
					return Fail(d.line, "invalid vector component '" + d.vec[i] + "'");
			}
			out = Value::MakeVector(static_cast<float>(v[0]), static_cast<float>(v[1]), static_cast<float>(v[2]));
			return true;
		}
		if (d.bString)
		{
			out = Value::MakeString(UnescapeString(d.value));
			return true;
		}
		double num = 0.0;
		if (ParseNumber(d.value, num))
		{
			out = Value::MakeFloat(num);
			return true;
		}
		if (d.value == "yes" || d.value == "true")
		{
			out = Value::MakeFloat(1.0);
			return true;
		}
		if (d.value == "no" || d.value == "false")
		{
			out = Value::MakeFloat(0.0);
			return true;
		}
		out = Value::MakeString(d.value);
		return true;
	}

	bool CompileFunction(const dfscript::Block& b)
	{
		FnDef& def = m_prog.functions[b.name];
		def.startPc = static_cast<uint32_t>(m_prog.ops.size());
		std::set<std::string> locals;
		for (const dfscript::Param& p : b.params)
			locals.insert(p.name);
		if (!CompileBlock(b.body, locals))
			return false;
		Op ret;
		ret.code = OpCode::Return;
		ret.line = static_cast<uint32_t>(b.line);
		ret.b = 0;
		Emit(ret);
		def.endPc = static_cast<uint32_t>(m_prog.ops.size());
		return true;
	}

	bool CompileSignalHandler(const dfscript::Block& b)
	{
		SignalHandlerDef def;
		def.signalName = b.name;
		def.once = b.bOnce;
		def.startPc = static_cast<uint32_t>(m_prog.ops.size());
		std::set<std::string> locals;
		if (!CompileBlock(b.body, locals))
			return false;
		def.endPc = static_cast<uint32_t>(m_prog.ops.size());
		m_prog.signalHandlers.push_back(std::move(def));
		return true;
	}

	bool CompileBlock(const std::vector<dfscript::Stmt>& stmts, std::set<std::string> locals)
	{
		for (const dfscript::Stmt& s : stmts)
		{
			if (!CompileStmt(s, locals))
				return false;
		}
		return true;
	}

	bool IsKnownVar(const std::string& name, const std::set<std::string>& locals) const
	{
		return locals.count(name) > 0 || m_knownVars.count(name) > 0;
	}

	bool CompileStmt(const dfscript::Stmt& s, std::set<std::string>& locals)
	{
		switch (s.kind)
		{
			case dfscript::Stmt::Kind::Expr:
			{
				if (s.exprs.empty())
					return true;
				if (!CompileExpr(s.exprs[0], locals))
					return false;
				Op pop;
				pop.code = OpCode::Pop;
				pop.line = static_cast<uint32_t>(s.line);
				Emit(pop);
				return true;
			}
			case dfscript::Stmt::Kind::Block:
				return CompileBlock(s.body, locals);

			case dfscript::Stmt::Kind::Local:
			{
				if (s.exprs.empty())
					return Fail(s.line, "local variable requires an initializer");
				if (!CompileExpr(s.exprs[0], locals))
					return false;
				Op decl;
				decl.code = OpCode::DeclareLocal;
				decl.line = static_cast<uint32_t>(s.line);
				decl.text = s.name;
				Emit(decl);
				locals.insert(s.name);
				return true;
			}
			case dfscript::Stmt::Kind::Return:
			{
				Op ret;
				ret.code = OpCode::Return;
				ret.line = static_cast<uint32_t>(s.line);
				if (!s.exprs.empty())
				{
					if (!CompileExpr(s.exprs[0], locals))
						return false;
					ret.b = 1;
				}
				Emit(ret);
				return true;
			}
			case dfscript::Stmt::Kind::If:
			{
				if (s.exprs.empty())
					return Fail(s.line, "if requires a condition");
				if (!CompileExpr(s.exprs[0], locals))
					return false;
				Op jf;
				jf.code = OpCode::JumpIfFalse;
				jf.line = static_cast<uint32_t>(s.line);
				uint32_t jfIdx = Emit(jf);
				if (!CompileBlock(s.body, locals))
					return false;
				if (s.bElse)
				{
					Op jmp;
					jmp.code = OpCode::Jump;
					jmp.line = static_cast<uint32_t>(s.line);
					uint32_t jmpIdx = Emit(jmp);
					m_prog.ops[jfIdx].a = static_cast<uint32_t>(m_prog.ops.size());
					if (!CompileBlock(s.elseBody, locals))
						return false;
					m_prog.ops[jmpIdx].a = static_cast<uint32_t>(m_prog.ops.size());
				}
				else
				{
					m_prog.ops[jfIdx].a = static_cast<uint32_t>(m_prog.ops.size());
				}
				return true;
			}
			case dfscript::Stmt::Kind::While:
			{
				if (s.exprs.empty())
					return Fail(s.line, "while requires a condition");
				uint32_t condPc = static_cast<uint32_t>(m_prog.ops.size());
				if (!CompileExpr(s.exprs[0], locals))
					return false;
				Op jf;
				jf.code = OpCode::JumpIfFalse;
				jf.line = static_cast<uint32_t>(s.line);
				uint32_t jfIdx = Emit(jf);
				if (!CompileBlock(s.body, locals))
					return false;
				Op back;
				back.code = OpCode::Jump;
				back.line = static_cast<uint32_t>(s.line);
				back.a = condPc;
				Emit(back);
				m_prog.ops[jfIdx].a = static_cast<uint32_t>(m_prog.ops.size());
				return true;
			}
			case dfscript::Stmt::Kind::Loop:
			{
				bool hasCount = !s.exprs.empty();
				if (hasCount)
				{
					if (!CompileExpr(s.exprs[0], locals))
						return false;
				}
				Op lb;
				lb.code = OpCode::LoopBegin;
				lb.line = static_cast<uint32_t>(s.line);
				lb.b = hasCount ? 1u : 0u;
				uint32_t lbIdx = Emit(lb);
				if (!CompileBlock(s.body, locals))
					return false;
				m_prog.ops[lbIdx].a = static_cast<uint32_t>(m_prog.ops.size());
				return true;
			}
			case dfscript::Stmt::Kind::Task:
			{
				Op dt;
				dt.code = OpCode::DefineTask;
				dt.line = static_cast<uint32_t>(s.line);
				dt.text = s.name;
				uint32_t dtIdx = Emit(dt);
				uint32_t bodyStart = static_cast<uint32_t>(m_prog.ops.size());
				if (!CompileBlock(s.body, locals))
					return false;
				uint32_t bodyEnd = static_cast<uint32_t>(m_prog.ops.size());
				m_prog.ops[dtIdx].a = bodyStart;
				m_prog.ops[dtIdx].b = bodyEnd;
				return true;
			}
			case dfscript::Stmt::Kind::Affect:
			{
				if (s.exprs.empty())
					return Fail(s.line, "affect requires a target");
				if (!CompileNameOrExpr(s.exprs[0], locals))
					return false;
				Op ab;
				ab.code = OpCode::AffectBegin;
				ab.line = static_cast<uint32_t>(s.line);
				ab.text = (s.affectMode == dfscript::Stmt::AffectMode::Flush) ? "flush" : "insert";
				uint32_t abIdx = Emit(ab);
				uint32_t bodyStart = static_cast<uint32_t>(m_prog.ops.size());
				if (!CompileBlock(s.body, locals))
					return false;
				uint32_t bodyEnd = static_cast<uint32_t>(m_prog.ops.size());
				m_prog.ops[abIdx].a = bodyStart;
				m_prog.ops[abIdx].b = bodyEnd;
				return true;
			}
		}
		return Fail(s.line, "unsupported statement kind");
	}

	bool CompileNameOrExpr(const dfscript::Expr& e, const std::set<std::string>& locals)
	{
		if (e.kind == dfscript::Expr::Kind::Name && !IsKnownVar(e.text, locals))
		{
			Op op;
			op.code = OpCode::PushString;
			op.line = static_cast<uint32_t>(e.line);
			op.text = e.text;
			Emit(op);
			return true;
		}
		return CompileExpr(e, locals);
	}

	bool CompileExpr(const dfscript::Expr& e, const std::set<std::string>& locals)
	{
		switch (e.kind)
		{
			case dfscript::Expr::Kind::Int:
			case dfscript::Expr::Kind::Float:
			{
				double v = 0.0;
				if (!ParseNumber(e.text, v))
					return Fail(e.line, "invalid numeric literal '" + e.text + "'");
				Op op;
				op.code = OpCode::PushFloat;
				op.line = static_cast<uint32_t>(e.line);
				op.num = v;
				Emit(op);
				return true;
			}
			case dfscript::Expr::Kind::String:
			{
				Op op;
				op.code = OpCode::PushString;
				op.line = static_cast<uint32_t>(e.line);
				op.text = UnescapeString(e.text);
				Emit(op);
				return true;
			}
			case dfscript::Expr::Kind::Vector:
			{
				if (e.vec.size() != 3)
					return Fail(e.line, "vector literal needs 3 components");
				double v[3] = {0.0, 0.0, 0.0};
				for (int i = 0; i < 3; ++i)
				{
					if (!ParseNumber(e.vec[i], v[i]))
						return Fail(e.line, "invalid vector component '" + e.vec[i] + "'");
				}
				Op op;
				op.code = OpCode::PushVector;
				op.line = static_cast<uint32_t>(e.line);
				op.vec[0] = static_cast<float>(v[0]);
				op.vec[1] = static_cast<float>(v[1]);
				op.vec[2] = static_cast<float>(v[2]);
				Emit(op);
				return true;
			}
			case dfscript::Expr::Kind::Comma:
			{
				// Dynamic 3-component vector expression `(x, y, z)`.
				std::vector<const dfscript::Expr*> parts;
				const dfscript::Expr* cur = &e;
				while (cur->kind == dfscript::Expr::Kind::Comma && cur->kids.size() == 2)
				{
					parts.push_back(&cur->kids[1]);
					cur = &cur->kids[0];
				}
				parts.push_back(cur);
				std::reverse(parts.begin(), parts.end());
				if (parts.size() != 3)
					return Fail(e.line, "comma expression only supported for 3-component vectors");
				for (const dfscript::Expr* p : parts)
				{
					if (!CompileExpr(*p, locals))
						return false;
				}
				Op op;
				op.code = OpCode::MakeVector;
				op.line = static_cast<uint32_t>(e.line);
				Emit(op);
				return true;
			}
			case dfscript::Expr::Kind::Name:
			{
				if (e.text == "yes" || e.text == "true")
				{
					Op op;
					op.code = OpCode::PushFloat;
					op.line = static_cast<uint32_t>(e.line);
					op.num = 1.0;
					Emit(op);
					return true;
				}
				if (e.text == "no" || e.text == "false")
				{
					Op op;
					op.code = OpCode::PushFloat;
					op.line = static_cast<uint32_t>(e.line);
					op.num = 0.0;
					Emit(op);
					return true;
				}
				Op op;
				op.code = OpCode::LoadVar;
				op.line = static_cast<uint32_t>(e.line);
				op.text = e.text;
				Emit(op);
				return true;
			}
			case dfscript::Expr::Kind::Unary:
			{
				if (e.kids.size() != 1)
					return Fail(e.line, "unary expression missing operand");
				if (!CompileExpr(e.kids[0], locals))
					return false;
				Op op;
				op.line = static_cast<uint32_t>(e.line);
				if (e.text == "-")
					op.code = OpCode::UnaryNeg;
				else if (e.text == "!")
					op.code = OpCode::UnaryNot;
				else
					return Fail(e.line, "unknown unary operator '" + e.text + "'");
				Emit(op);
				return true;
			}
			case dfscript::Expr::Kind::Binary:
			{
				if (e.kids.size() != 2)
					return Fail(e.line, "binary expression missing operands");
				if (e.text == "&&")
				{
					if (!CompileExpr(e.kids[0], locals))
						return false;
					Op jf;
					jf.code = OpCode::JumpIfFalse;
					jf.line = static_cast<uint32_t>(e.line);
					uint32_t jfIdx = Emit(jf);
					if (!CompileExpr(e.kids[1], locals))
						return false;
					Op jmp;
					jmp.code = OpCode::Jump;
					jmp.line = static_cast<uint32_t>(e.line);
					uint32_t jmpIdx = Emit(jmp);
					m_prog.ops[jfIdx].a = static_cast<uint32_t>(m_prog.ops.size());
					Op pf;
					pf.code = OpCode::PushFloat;
					pf.line = static_cast<uint32_t>(e.line);
					pf.num = 0.0;
					Emit(pf);
					m_prog.ops[jmpIdx].a = static_cast<uint32_t>(m_prog.ops.size());
					return true;
				}
				if (e.text == "||")
				{
					if (!CompileExpr(e.kids[0], locals))
						return false;
					Op jt;
					jt.code = OpCode::JumpIfTrue;
					jt.line = static_cast<uint32_t>(e.line);
					uint32_t jtIdx = Emit(jt);
					if (!CompileExpr(e.kids[1], locals))
						return false;
					Op jmp;
					jmp.code = OpCode::Jump;
					jmp.line = static_cast<uint32_t>(e.line);
					uint32_t jmpIdx = Emit(jmp);
					m_prog.ops[jtIdx].a = static_cast<uint32_t>(m_prog.ops.size());
					Op pt;
					pt.code = OpCode::PushFloat;
					pt.line = static_cast<uint32_t>(e.line);
					pt.num = 1.0;
					Emit(pt);
					m_prog.ops[jmpIdx].a = static_cast<uint32_t>(m_prog.ops.size());
					return true;
				}
				if (!CompileExpr(e.kids[0], locals))
					return false;
				if (!CompileExpr(e.kids[1], locals))
					return false;
				Op op;
				op.line = static_cast<uint32_t>(e.line);
				if (e.text == "+") op.code = OpCode::Add;
				else if (e.text == "-") op.code = OpCode::Sub;
				else if (e.text == "*") op.code = OpCode::Mul;
				else if (e.text == "/") op.code = OpCode::Div;
				else if (e.text == "%") op.code = OpCode::Mod;
				else if (e.text == "==") op.code = OpCode::CmpEq;
				else if (e.text == "!=") op.code = OpCode::CmpNe;
				else if (e.text == "<") op.code = OpCode::CmpLt;
				else if (e.text == ">") op.code = OpCode::CmpGt;
				else if (e.text == "<=") op.code = OpCode::CmpLe;
				else if (e.text == ">=") op.code = OpCode::CmpGe;
				else return Fail(e.line, "unknown binary operator '" + e.text + "'");
				Emit(op);
				return true;
			}
			case dfscript::Expr::Kind::Assign:
			{
				if (e.kids.size() != 2 || e.kids[0].kind != dfscript::Expr::Kind::Name)
					return Fail(e.line, "assignment target must be a variable name");
				if (!CompileExpr(e.kids[1], locals))
					return false;
				Op op;
				op.code = OpCode::StoreVar;
				op.line = static_cast<uint32_t>(e.line);
				op.text = e.kids[0].text;
				Emit(op);
				return true;
			}
			case dfscript::Expr::Kind::Call:
				return CompileCall(e, locals);

			default:
				return Fail(e.line, "unsupported expression kind in DF3 script profile");
		}
	}

	bool CompileCall(const dfscript::Expr& e, const std::set<std::string>& locals)
	{
		if (const BuiltinSpec* spec = FindBuiltin(e.text))
		{
			if (e.kids.size() < spec->minArgs || e.kids.size() > spec->maxArgs)
			{
				return Fail(e.line, "verb '" + e.text + "' expects " + std::to_string(spec->minArgs) +
				                        (spec->minArgs == spec->maxArgs ? "" : ".." + std::to_string(spec->maxArgs)) +
				                        " argument(s), got " + std::to_string(e.kids.size()));
			}
			for (size_t i = 0; i < e.kids.size(); ++i)
			{
				bool allowName = (i < 8) && ((spec->nameArgMask & (1u << i)) != 0);
				if (allowName)
				{
					if (!CompileNameOrExpr(e.kids[i], locals))
						return false;
				}
				else
				{
					if (!CompileExpr(e.kids[i], locals))
						return false;
				}
			}

			// Collect static precache metadata for engine load-time precaching.
			RecordPrecache(spec->id, e.kids);

			Op op;
			op.code = OpCode::CallBuiltin;
			op.line = static_cast<uint32_t>(e.line);
			op.a = static_cast<uint32_t>(spec->id);
			op.b = static_cast<uint32_t>(e.kids.size());
			Emit(op);
			return true;
		}

		auto fnIt = m_prog.functions.find(e.text);
		if (fnIt != m_prog.functions.end())
		{
			if (e.kids.size() != fnIt->second.params.size())
			{
				return Fail(e.line, "function '" + e.text + "' expects " +
				                        std::to_string(fnIt->second.params.size()) + " argument(s), got " +
				                        std::to_string(e.kids.size()));
			}
			for (const dfscript::Expr& arg : e.kids)
			{
				if (!CompileExpr(arg, locals))
					return false;
			}
			Op op;
			op.code = OpCode::CallFn;
			op.line = static_cast<uint32_t>(e.line);
			op.text = e.text;
			op.a = static_cast<uint32_t>(e.kids.size());
			Emit(op);
			return true;
		}

		return Fail(e.line, "unknown verb or function '" + e.text + "'");
	}

	void RecordPrecache(BuiltinId id, const std::vector<dfscript::Expr>& args)
	{
		std::string s1;
		std::string s2;
		switch (id)
		{
			case BuiltinId::CameraPath:
				if (args.size() == 1 && ExprToStaticString(args[0], s1))
					m_prog.precache.push_back({PrecacheItem::Kind::Roff, s1, ""});
				break;
			case BuiltinId::Play:
				if (args.size() == 2 && ExprToStaticString(args[0], s1) && ExprToStaticString(args[1], s2) &&
				    AsciiEqualsIgnoreCase(s1, "PLAY_ROFF"))
					m_prog.precache.push_back({PrecacheItem::Kind::Roff, s2, ""});
				break;
			case BuiltinId::Run:
				if (args.size() == 1 && ExprToStaticString(args[0], s1))
					m_prog.precache.push_back({PrecacheItem::Kind::Script, s1, ""});
				break;
			case BuiltinId::Sound:
				if (args.size() == 2 && ExprToStaticString(args[1], s2))
					m_prog.precache.push_back({PrecacheItem::Kind::Sound, s2, ""});
				break;
			case BuiltinId::Set:
				if (args.size() == 2 && ExprToStaticString(args[0], s1) && ExprToStaticString(args[1], s2))
					m_prog.precache.push_back({PrecacheItem::Kind::Set, s1, s2});
				break;
			default:
				break;
		}
	}

	std::string m_path;
	Program& m_prog;
	std::string& m_err;
	std::set<std::string> m_knownVars;
};

// Little-endian binary serialization helpers.
class Writer
{
public:
	explicit Writer(std::vector<uint8_t>& buf) : m_buf(buf) {}

	void U8(uint8_t v) { m_buf.push_back(v); }
	void U32(uint32_t v)
	{
		for (int i = 0; i < 4; ++i)
			m_buf.push_back(static_cast<uint8_t>((v >> (i * 8)) & 0xFFu));
	}
	void I32(int32_t v) { U32(static_cast<uint32_t>(v)); }
	void I64(int64_t v)
	{
		uint64_t u = static_cast<uint64_t>(v);
		for (int i = 0; i < 8; ++i)
			m_buf.push_back(static_cast<uint8_t>((u >> (i * 8)) & 0xFFu));
	}
	void F32(float v)
	{
		uint32_t u = 0;
		std::memcpy(&u, &v, sizeof(u));
		U32(u);
	}
	void F64(double v)
	{
		uint64_t u = 0;
		std::memcpy(&u, &v, sizeof(u));
		I64(static_cast<int64_t>(u));
	}
	void Str(const std::string& s)
	{
		U32(static_cast<uint32_t>(s.size()));
		m_buf.insert(m_buf.end(), s.begin(), s.end());
	}
	void Val(const Value& v)
	{
		U8(static_cast<uint8_t>(v.kind));
		switch (v.kind)
		{
			case ValueKind::None: break;
			case ValueKind::Float: F64(v.num); break;
			case ValueKind::String: Str(v.str); break;
			case ValueKind::Vector:
				F32(v.vec[0]);
				F32(v.vec[1]);
				F32(v.vec[2]);
				break;
		}
	}

private:
	std::vector<uint8_t>& m_buf;
};

class Reader
{
public:
	Reader(const uint8_t* pData, size_t size) : m_data(pData), m_size(size) {}

	bool Remaining(size_t n) const { return m_pos <= m_size && n <= m_size - m_pos; }
	size_t Pos() const { return m_pos; }
	size_t Size() const { return m_size; }

	bool U8(uint8_t& out)
	{
		if (!Remaining(1))
			return false;
		out = m_data[m_pos++];
		return true;
	}
	bool U32(uint32_t& out)
	{
		if (!Remaining(4))
			return false;
		out = static_cast<uint32_t>(m_data[m_pos]) | (static_cast<uint32_t>(m_data[m_pos + 1]) << 8) |
		      (static_cast<uint32_t>(m_data[m_pos + 2]) << 16) | (static_cast<uint32_t>(m_data[m_pos + 3]) << 24);
		m_pos += 4;
		return true;
	}
	bool I32(int32_t& out)
	{
		uint32_t u = 0;
		if (!U32(u))
			return false;
		out = static_cast<int32_t>(u);
		return true;
	}
	bool I64(int64_t& out)
	{
		if (!Remaining(8))
			return false;
		uint64_t u = 0;
		for (int i = 0; i < 8; ++i)
			u |= static_cast<uint64_t>(m_data[m_pos + i]) << (i * 8);
		m_pos += 8;
		out = static_cast<int64_t>(u);
		return true;
	}
	bool F32(float& out)
	{
		uint32_t u = 0;
		if (!U32(u))
			return false;
		std::memcpy(&out, &u, sizeof(out));
		return std::isfinite(out);
	}
	bool F64(double& out)
	{
		int64_t i = 0;
		if (!I64(i))
			return false;
		uint64_t u = static_cast<uint64_t>(i);
		std::memcpy(&out, &u, sizeof(out));
		return std::isfinite(out);
	}
	bool Str(std::string& out, size_t maxLen = 65536)
	{
		uint32_t len = 0;
		if (!U32(len) || len > maxLen || !Remaining(len))
			return false;
		out.assign(reinterpret_cast<const char*>(m_data + m_pos), len);
		m_pos += len;
		return true;
	}
	bool Val(Value& out)
	{
		uint8_t k = 0;
		if (!U8(k) || k > static_cast<uint8_t>(ValueKind::Vector))
			return false;
		out = Value::MakeNone();
		out.kind = static_cast<ValueKind>(k);
		switch (out.kind)
		{
			case ValueKind::None: return true;
			case ValueKind::Float: return F64(out.num);
			case ValueKind::String: return Str(out.str);
			case ValueKind::Vector:
				return F32(out.vec[0]) && F32(out.vec[1]) && F32(out.vec[2]);
		}
		return false;
	}

private:
	const uint8_t* m_data = nullptr;
	size_t m_size = 0;
	size_t m_pos = 0;
};

} // namespace

// ---------------------------------------------------------------------------
// Value
// ---------------------------------------------------------------------------

Value Value::MakeNone()
{
	return Value{};
}

Value Value::MakeFloat(double v)
{
	Value out;
	out.kind = ValueKind::Float;
	out.num = std::isfinite(v) ? v : 0.0;
	return out;
}

Value Value::MakeString(std::string s)
{
	Value out;
	out.kind = ValueKind::String;
	out.str = std::move(s);
	return out;
}

Value Value::MakeVector(float x, float y, float z)
{
	Value out;
	out.kind = ValueKind::Vector;
	out.vec[0] = std::isfinite(x) ? x : 0.0f;
	out.vec[1] = std::isfinite(y) ? y : 0.0f;
	out.vec[2] = std::isfinite(z) ? z : 0.0f;
	return out;
}

double Value::AsFloat() const
{
	switch (kind)
	{
		case ValueKind::Float: return num;
		case ValueKind::String:
		{
			double v = 0.0;
			if (ParseNumber(str, v))
				return v;
			if (AsciiEqualsIgnoreCase(str, "true") || AsciiEqualsIgnoreCase(str, "yes"))
				return 1.0;
			return 0.0;
		}
		case ValueKind::Vector: return static_cast<double>(vec[0]);
		case ValueKind::None: return 0.0;
	}
	return 0.0;
}

std::string Value::AsString() const
{
	char buf[128];
	switch (kind)
	{
		case ValueKind::String: return str;
		case ValueKind::Float:
			std::snprintf(buf, sizeof(buf), "%.6f", num);
			return std::string(buf);
		case ValueKind::Vector:
			std::snprintf(buf, sizeof(buf), "%.6f %.6f %.6f", vec[0], vec[1], vec[2]);
			return std::string(buf);
		case ValueKind::None: return "";
	}
	return "";
}

void Value::AsVector(float out[3]) const
{
	switch (kind)
	{
		case ValueKind::Vector:
			out[0] = vec[0];
			out[1] = vec[1];
			out[2] = vec[2];
			return;
		case ValueKind::String:
			if (ParseVectorText(str, out))
				return;
			break;
		case ValueKind::Float:
			out[0] = static_cast<float>(num);
			out[1] = 0.0f;
			out[2] = 0.0f;
			return;
		case ValueKind::None:
			break;
	}
	out[0] = out[1] = out[2] = 0.0f;
}

bool Value::IsTruthy() const
{
	switch (kind)
	{
		case ValueKind::None: return false;
		case ValueKind::Float: return num != 0.0;
		case ValueKind::String:
			return !str.empty() && str != "0" && !AsciiEqualsIgnoreCase(str, "false") &&
			       !AsciiEqualsIgnoreCase(str, "no");
		case ValueKind::Vector:
			return vec[0] != 0.0f || vec[1] != 0.0f || vec[2] != 0.0f;
	}
	return false;
}

// ---------------------------------------------------------------------------
// Compilation
// ---------------------------------------------------------------------------

bool CompileProgram(const dfscript::Script& script, const std::string& canonicalName, Program& out, std::string& err)
{
	out = Program{};
	out.name = canonicalName;
	out.sourcePath = script.path.empty() ? canonicalName : script.path;

	if (script.cogs.empty())
	{
		err = FormatLocation(out.sourcePath, 1) + "script has no cog block";
		return false;
	}

	Compiler comp(out.sourcePath, out, err);
	for (const dfscript::Cog& cog : script.cogs)
	{
		if (cog.IsBase())
			continue;
		if (!comp.CompileCog(cog))
			return false;
	}
	return true;
}

bool CompileProgramFromText(const char* pText, size_t len, const std::string& path, const std::string& canonicalName,
                            Program& out, std::string& err)
{
	dfscript::Script parsed;
	if (!dfscript::ParseScript(pText, len, path, parsed, err))
		return false;
	return CompileProgram(parsed, canonicalName, out, err);
}

// ---------------------------------------------------------------------------
// Vm
// ---------------------------------------------------------------------------

Vm::Vm(ScriptHost* host) : m_host(host)
{
}

void Vm::Reset()
{
	m_entities.clear();
	m_signals.clear();
	m_programs.clear();
	m_precachedScripts.clear();
	m_nextVmId = 1;
	m_nextTaskId = 1;
}

void Vm::ClearProgramCache()
{
	m_programs.clear();
	m_precachedScripts.clear();
}

VmId Vm::CreateEntity(int entityId)
{
	if (m_entities.size() >= kMaxEntities)
	{
		if (m_host)
			m_host->Log(LogLevel::Error, entityId, "dfscript VM entity limit reached");
		return kInvalidVmId;
	}
	VmId id = m_nextVmId++;
	if (m_nextVmId <= 0)
		m_nextVmId = 1;
	EntityState st;
	st.id = id;
	st.entityId = entityId;
	m_entities[id] = std::move(st);
	return id;
}

void Vm::DestroyEntity(VmId& id)
{
	if (id == kInvalidVmId)
		return;
	auto it = m_entities.find(id);
	id = kInvalidVmId;
	if (it == m_entities.end())
		return;
	if (it->second.resident > 0)
	{
		it->second.doomed = true;
		return;
	}
	m_entities.erase(it);
}

bool Vm::HasEntity(VmId id) const
{
	auto it = m_entities.find(id);
	return it != m_entities.end() && !it->second.doomed;
}

std::shared_ptr<const Program> Vm::LoadProgram(const std::string& scriptName)
{
	auto it = m_programs.find(scriptName);
	if (it != m_programs.end())
		return it->second;
	if (!m_host)
		return nullptr;

	std::string path;
	std::string text;
	if (!m_host->LoadScriptText(scriptName, path, text))
		return nullptr;

	auto prog = std::make_shared<Program>();
	std::string err;
	if (!CompileProgramFromText(text.data(), text.size(), path, scriptName, *prog, err))
	{
		m_host->Log(LogLevel::Error, -1, "dfscript compile failed: " + err);
		return nullptr;
	}
	m_programs[scriptName] = prog;
	return prog;
}

bool Vm::PrecacheScript(const std::string& scriptName)
{
	if (scriptName.empty())
		return false;
	PrecacheRecursive(scriptName);
	return m_precachedScripts.count(scriptName) > 0;
}

void Vm::PrecacheRecursive(const std::string& scriptName)
{
	if (scriptName.empty() || !m_precachedScripts.insert(scriptName).second)
		return;
	std::shared_ptr<const Program> prog = LoadProgram(scriptName);
	if (!prog || !m_host)
		return;
	for (const PrecacheItem& item : prog->precache)
	{
		switch (item.kind)
		{
			case PrecacheItem::Kind::Roff:
				m_host->PrecacheRoff(item.arg1);
				break;
			case PrecacheItem::Kind::Sound:
				m_host->PrecacheSound(item.arg1);
				break;
			case PrecacheItem::Kind::Set:
				m_host->PrecacheFromSet(item.arg1, item.arg2);
				break;
			case PrecacheItem::Kind::Script:
				PrecacheRecursive(item.arg1);
				break;
		}
	}
}

bool Vm::RunScript(VmId id, const std::string& scriptName)
{
	auto it = m_entities.find(id);
	if (it == m_entities.end() || it->second.doomed)
		return false;

	std::shared_ptr<const Program> prog = LoadProgram(scriptName);
	if (!prog)
		return false;

	EntityState& ent = it->second;
	if (ent.frames.size() >= kMaxFrameDepth)
	{
		if (m_host)
			m_host->Log(LogLevel::Error, ent.entityId, prog->sourcePath + ":1: call stack depth limit exceeded");
		return false;
	}

	ent.rootScript = scriptName;
	for (const auto& kv : prog->defaultState)
	{
		if (ent.stateVars.find(kv.first) == ent.stateVars.end())
			ent.stateVars[kv.first] = kv.second;
	}

	if (prog->hasStart && prog->startPc < prog->startEndPc)
	{
		Frame f;
		f.kind = FrameKind::Root;
		f.scriptName = scriptName;
		f.pc = prog->startPc;
		f.endPc = prog->startEndPc;
		ent.frames.push_back(std::move(f));
	}
	return true;
}

void Vm::UpdateEntity(VmId id)
{
	if (!m_host)
		return;
	auto it = m_entities.find(id);
	if (it == m_entities.end() || it->second.doomed)
		return;
	EntityState& ent = it->second;
	if (ent.frames.empty())
		return;
	if (m_host->IsFrozen(ent.entityId))
		return;

	++ent.resident;
	StepEntity(ent, m_host->GetTimeUs());
	--ent.resident;

	ReapDoomed();
}

bool Vm::IsRunning(VmId id) const
{
	auto it = m_entities.find(id);
	return it != m_entities.end() && !it->second.doomed && !it->second.frames.empty();
}

void Vm::CompleteTask(VmId id, int32_t taskId)
{
	auto it = m_entities.find(id);
	if (it == m_entities.end())
		return;
	for (auto& kv : it->second.taskGroups)
		kv.second.pendingTasks.erase(taskId);
}

void Vm::EmitSignal(const std::string& name)
{
	if (m_signals.size() < kMaxSignals)
		m_signals.insert(name);
	TriggerSignalHandlers(name);
}

bool Vm::HasSignal(const std::string& name) const
{
	return m_signals.count(name) > 0;
}

void Vm::TriggerSignalHandlers(const std::string& sigName)
{
	for (auto& kv : m_entities)
	{
		EntityState& ent = kv.second;
		if (ent.doomed || ent.rootScript.empty())
			continue;
		std::shared_ptr<const Program> prog = LoadProgram(ent.rootScript);
		if (!prog)
			continue;
		for (const SignalHandlerDef& h : prog->signalHandlers)
		{
			if (h.signalName != sigName)
				continue;
			std::string onceKey = ent.rootScript + ":" + sigName;
			if (h.once && ent.onceFired.count(onceKey) > 0)
				continue;
			if (ent.frames.size() >= kMaxFrameDepth)
				continue;
			if (h.once)
				ent.onceFired.insert(onceKey);
			Frame f;
			f.kind = FrameKind::SignalHandler;
			f.scriptName = ent.rootScript;
			f.pc = h.startPc;
			f.endPc = h.endPc;
			ent.frames.push_back(std::move(f));
		}
	}
}

void Vm::ReapDoomed()
{
	for (auto it = m_entities.begin(); it != m_entities.end();)
	{
		if (it->second.doomed && it->second.resident == 0)
			it = m_entities.erase(it);
		else
			++it;
	}
}

std::string Vm::ActiveTaskGroup(const EntityState& ent) const
{
	for (auto it = ent.frames.rbegin(); it != ent.frames.rend(); ++it)
	{
		if (it->kind == FrameKind::Task && !it->taskGroup.empty())
			return it->taskGroup;
	}
	return {};
}

int32_t Vm::BeginEngineTask(EntityState& ent)
{
	int32_t tid = m_nextTaskId++;
	if (m_nextTaskId <= 0)
		m_nextTaskId = 1;
	std::string grp = ActiveTaskGroup(ent);
	if (!grp.empty())
		ent.taskGroups[grp].pendingTasks.insert(tid);
	return tid;
}

void Vm::LogAt(LogLevel level, int entityId, const Program& prog, uint32_t line, const std::string& msg) const
{
	if (m_host)
		m_host->Log(level, entityId, FormatLocation(prog.sourcePath, line) + msg);
}

bool Vm::CancelTaskOnEntity(EntityState& ent, const std::string& taskName)
{
	// Remove the active Task frame for taskName and every nested child frame
	// above it, leaving parent frames below it alive and intact (BEN-82).
	for (size_t i = ent.frames.size(); i > 0; --i)
	{
		const Frame& f = ent.frames[i - 1];
		if (f.kind == FrameKind::Task && f.taskGroup == taskName)
		{
			ent.frames.erase(ent.frames.begin() + static_cast<std::ptrdiff_t>(i - 1), ent.frames.end());
			break;
		}
	}
	auto git = ent.taskGroups.find(taskName);
	if (git == ent.taskGroups.end())
		return false;
	git->second.running = false;
	git->second.pendingTasks.clear();
	return true;
}

void Vm::StepEntity(EntityState& ent, int64_t nowUs)
{
	uint32_t steps = 0;

	while (!ent.doomed && !ent.frames.empty())
	{
		if (steps++ >= kMaxStepsPerTick)
		{
			const Frame& top = ent.frames.back();
			std::shared_ptr<const Program> prog = LoadProgram(top.scriptName);
			if (prog && m_host)
			{
				uint32_t line = top.pc < prog->ops.size() ? prog->ops[top.pc].line : 1;
				LogAt(LogLevel::Error, ent.entityId, *prog, line, "runaway script step limit exceeded");
			}
			return;
		}

		Frame& frame = ent.frames.back();

		// 1. Check active suspension on top frame.
		if (frame.waitKind == WaitKind::Time)
		{
			if (nowUs < frame.wakeTimeUs)
				return;
			frame.waitKind = WaitKind::None;
			frame.hasCarriedWake = true;
			frame.carriedWakeUs = frame.wakeTimeUs;
		}
		else if (frame.waitKind == WaitKind::Signal)
		{
			auto sit = m_signals.find(frame.waitName);
			if (sit == m_signals.end())
				return;
			m_signals.erase(sit);
			frame.waitKind = WaitKind::None;
			frame.waitName.clear();
			frame.hasCarriedWake = false;
		}
		else if (frame.waitKind == WaitKind::TaskGroup)
		{
			auto git = ent.taskGroups.find(frame.waitName);
			if (git != ent.taskGroups.end() && (git->second.running || !git->second.pendingTasks.empty()))
				return;
			frame.waitKind = WaitKind::None;
			frame.waitName.clear();
			frame.hasCarriedWake = false;
		}

		// 2. Check frame completion / loop repetition.
		if (frame.pc >= frame.endPc)
		{
			if (frame.kind == FrameKind::Loop)
			{
				if (frame.loopRemaining < 0)
				{
					frame.pc = frame.loopStartPc;
					continue;
				}
				if (frame.loopRemaining > 1)
				{
					--frame.loopRemaining;
					frame.pc = frame.loopStartPc;
					continue;
				}
			}
			else if (frame.kind == FrameKind::Task)
			{
				auto git = ent.taskGroups.find(frame.taskGroup);
				if (git != ent.taskGroups.end())
					git->second.running = false;
			}
			bool pushRet = frame.pushReturnValue;
			ent.frames.pop_back();
			if (pushRet && !ent.frames.empty())
				ent.frames.back().evalStack.push_back(Value::MakeNone());
			continue;
		}

		std::shared_ptr<const Program> prog = LoadProgram(frame.scriptName);
		if (!prog || frame.pc >= prog->ops.size())
		{
			ent.frames.pop_back();
			continue;
		}

		const Op& op = prog->ops[frame.pc++];
		auto popVal = [&frame]() -> Value {
			if (frame.evalStack.empty())
				return Value::MakeNone();
			Value v = std::move(frame.evalStack.back());
			frame.evalStack.pop_back();
			return v;
		};

		switch (op.code)
		{
			case OpCode::PushFloat:
				frame.evalStack.push_back(Value::MakeFloat(op.num));
				break;

			case OpCode::PushString:
				frame.evalStack.push_back(Value::MakeString(op.text));
				break;

			case OpCode::PushVector:
				frame.evalStack.push_back(Value::MakeVector(op.vec[0], op.vec[1], op.vec[2]));
				break;

			case OpCode::MakeVector:
			{
				Value z = popVal();
				Value y = popVal();
				Value x = popVal();
				frame.evalStack.push_back(Value::MakeVector(static_cast<float>(x.AsFloat()),
				                                            static_cast<float>(y.AsFloat()),
				                                            static_cast<float>(z.AsFloat())));
				break;
			}

			case OpCode::LoadVar:
			{
				bool found = false;
				for (auto it = frame.locals.rbegin(); it != frame.locals.rend(); ++it)
				{
					if (it->first == op.text)
					{
						frame.evalStack.push_back(it->second);
						found = true;
						break;
					}
				}
				if (!found)
				{
					auto sit = ent.stateVars.find(op.text);
					if (sit != ent.stateVars.end())
					{
						frame.evalStack.push_back(sit->second);
						found = true;
					}
				}
				if (!found)
				{
					auto cit = prog->consts.find(op.text);
					if (cit != prog->consts.end())
					{
						frame.evalStack.push_back(cit->second);
						found = true;
					}
				}
				if (!found && m_host)
				{
					float fv = 0.0f;
					std::string sv;
					if (m_host->GetFloat(ent.entityId, op.text, fv))
					{
						frame.evalStack.push_back(Value::MakeFloat(fv));
						found = true;
					}
					else if (m_host->GetString(ent.entityId, op.text, sv))
					{
						frame.evalStack.push_back(Value::MakeString(sv));
						found = true;
					}
				}
				if (!found)
					frame.evalStack.push_back(Value::MakeFloat(0.0));
				break;
			}

			case OpCode::StoreVar:
			{
				Value v = popVal();
				bool stored = false;
				for (auto it = frame.locals.rbegin(); it != frame.locals.rend(); ++it)
				{
					if (it->first == op.text)
					{
						it->second = v;
						stored = true;
						break;
					}
				}
				if (!stored)
					ent.stateVars[op.text] = v;
				frame.evalStack.push_back(std::move(v));
				break;
			}

			case OpCode::DeclareLocal:
			{
				Value v = popVal();
				bool updated = false;
				for (auto& kv : frame.locals)
				{
					if (kv.first == op.text)
					{
						kv.second = v;
						updated = true;
						break;
					}
				}
				if (!updated)
					frame.locals.emplace_back(op.text, std::move(v));
				break;
			}

			case OpCode::UnaryNeg:
			{
				Value v = popVal();
				if (v.kind == ValueKind::Vector)
					frame.evalStack.push_back(Value::MakeVector(-v.vec[0], -v.vec[1], -v.vec[2]));
				else
					frame.evalStack.push_back(Value::MakeFloat(-v.AsFloat()));
				break;
			}

			case OpCode::UnaryNot:
			{
				Value v = popVal();
				frame.evalStack.push_back(Value::MakeFloat(v.IsTruthy() ? 0.0 : 1.0));
				break;
			}

			case OpCode::Add:
			case OpCode::Sub:
			case OpCode::Mul:
			case OpCode::Div:
			case OpCode::Mod:
			{
				Value rhs = popVal();
				Value lhs = popVal();
				if (lhs.kind == ValueKind::Vector || rhs.kind == ValueKind::Vector)
				{
					float a[3], b[3];
					lhs.AsVector(a);
					rhs.AsVector(b);
					if (op.code == OpCode::Add)
						frame.evalStack.push_back(Value::MakeVector(a[0] + b[0], a[1] + b[1], a[2] + b[2]));
					else if (op.code == OpCode::Sub)
						frame.evalStack.push_back(Value::MakeVector(a[0] - b[0], a[1] - b[1], a[2] - b[2]));
					else if (op.code == OpCode::Mul)
					{
						float s = (lhs.kind == ValueKind::Vector) ? static_cast<float>(rhs.AsFloat())
						                                          : static_cast<float>(lhs.AsFloat());
						const float* v = (lhs.kind == ValueKind::Vector) ? a : b;
						frame.evalStack.push_back(Value::MakeVector(v[0] * s, v[1] * s, v[2] * s));
					}
					else
					{
						frame.evalStack.push_back(Value::MakeVector(0.0f, 0.0f, 0.0f));
					}
					break;
				}
				double a = lhs.AsFloat();
				double b = rhs.AsFloat();
				double r = 0.0;
				if (op.code == OpCode::Add) r = a + b;
				else if (op.code == OpCode::Sub) r = a - b;
				else if (op.code == OpCode::Mul) r = a * b;
				else if (op.code == OpCode::Div) r = (b != 0.0) ? (a / b) : 0.0;
				else if (op.code == OpCode::Mod) r = (b != 0.0) ? std::fmod(a, b) : 0.0;
				frame.evalStack.push_back(Value::MakeFloat(r));
				break;
			}

			case OpCode::CmpEq:
			case OpCode::CmpNe:
			case OpCode::CmpLt:
			case OpCode::CmpGt:
			case OpCode::CmpLe:
			case OpCode::CmpGe:
			{
				Value rhs = popVal();
				Value lhs = popVal();
				bool res = false;
				if ((op.code == OpCode::CmpEq || op.code == OpCode::CmpNe) &&
				    lhs.kind == ValueKind::String && rhs.kind == ValueKind::String)
				{
					bool eq = AsciiEqualsIgnoreCase(lhs.str, rhs.str);
					res = (op.code == OpCode::CmpEq) ? eq : !eq;
				}
				else if ((op.code == OpCode::CmpEq || op.code == OpCode::CmpNe) &&
				         lhs.kind == ValueKind::Vector && rhs.kind == ValueKind::Vector)
				{
					bool eq = lhs.vec[0] == rhs.vec[0] && lhs.vec[1] == rhs.vec[1] && lhs.vec[2] == rhs.vec[2];
					res = (op.code == OpCode::CmpEq) ? eq : !eq;
				}
				else
				{
					double a = lhs.AsFloat();
					double b = rhs.AsFloat();
					if (op.code == OpCode::CmpEq) res = (a == b);
					else if (op.code == OpCode::CmpNe) res = (a != b);
					else if (op.code == OpCode::CmpLt) res = (a < b);
					else if (op.code == OpCode::CmpGt) res = (a > b);
					else if (op.code == OpCode::CmpLe) res = (a <= b);
					else if (op.code == OpCode::CmpGe) res = (a >= b);
				}
				frame.evalStack.push_back(Value::MakeFloat(res ? 1.0 : 0.0));
				break;
			}

			case OpCode::Pop:
				if (!frame.evalStack.empty())
					frame.evalStack.pop_back();
				break;

			case OpCode::Jump:
				frame.pc = op.a;
				break;

			case OpCode::JumpIfFalse:
			{
				Value v = popVal();
				if (!v.IsTruthy())
					frame.pc = op.a;
				break;
			}

			case OpCode::JumpIfTrue:
			{
				Value v = popVal();
				if (v.IsTruthy())
					frame.pc = op.a;
				break;
			}

			case OpCode::LoopBegin:
			{
				int32_t count = -1;
				if (op.b != 0)
				{
					double raw = popVal().AsFloat();
					count = static_cast<int32_t>(raw);
					if (count == 0)
					{
						frame.pc = op.a;
						break;
					}
					if (count < 0)
						count = -1;
				}
				uint32_t bodyStart = frame.pc;
				uint32_t bodyEnd = op.a;
				frame.pc = bodyEnd;
				if (ent.frames.size() >= kMaxFrameDepth)
				{
					LogAt(LogLevel::Error, ent.entityId, *prog, op.line, "call stack depth limit exceeded");
					return;
				}
				Frame lf;
				lf.kind = FrameKind::Loop;
				lf.scriptName = frame.scriptName;
				lf.pc = bodyStart;
				lf.endPc = bodyEnd;
				lf.loopStartPc = bodyStart;
				lf.loopRemaining = count;
				lf.locals = frame.locals;
				ent.frames.push_back(std::move(lf));
				break;
			}

			case OpCode::DefineTask:
			{
				if (ent.taskGroups.size() >= kMaxTaskGroups && ent.taskGroups.find(op.text) == ent.taskGroups.end())
				{
					LogAt(LogLevel::Error, ent.entityId, *prog, op.line, "task group limit exceeded");
					frame.pc = op.b;
					break;
				}
				TaskDef td;
				td.scriptName = frame.scriptName;
				td.startPc = op.a;
				td.endPc = op.b;
				ent.taskDefs[op.text] = td;
				TaskGroupState& gs = ent.taskGroups[op.text];
				gs.declared = true;
				frame.pc = op.b;
				break;
			}

			case OpCode::AffectBegin:
			{
				std::string targetName = popVal().AsString();
				uint32_t bodyStart = op.a;
				uint32_t bodyEnd = op.b;
				bool isFlush = (op.text == "flush");
				std::string srcScript = frame.scriptName;
				frame.pc = bodyEnd;

				int targetEntId = m_host->FindEntityByName(targetName);
				if (targetEntId < 0)
				{
					LogAt(LogLevel::Warning, ent.entityId, *prog, op.line,
					      "invalid affect() target \"" + targetName + "\"");
					break;
				}
				VmId targetVmId = m_host->EnsureEntityVm(targetEntId);
				auto tit = m_entities.find(targetVmId);
				if (tit == m_entities.end() || tit->second.doomed)
				{
					LogAt(LogLevel::Warning, ent.entityId, *prog, op.line,
					      "invalid affect() target \"" + targetName + "\"");
					break;
				}
				EntityState& target = tit->second;
				if (isFlush)
				{
					target.frames.clear();
				}
				if (target.frames.size() >= kMaxFrameDepth)
				{
					LogAt(LogLevel::Error, target.entityId, *prog, op.line, "affect frame depth limit exceeded");
					break;
				}
				Frame af;
				af.kind = FrameKind::Affect;
				af.scriptName = srcScript;
				af.pc = bodyStart;
				af.endPc = bodyEnd;
				target.frames.push_back(std::move(af));
				break;
			}

			case OpCode::CallBuiltin:
			{
				bool yield = false;
				bool stackMutated = false;
				ExecuteBuiltin(ent, frame, *prog, op, nowUs, yield, stackMutated);
				if (yield)
					return;
				break;
			}

			case OpCode::CallFn:
			{
				auto fit = prog->functions.find(op.text);
				if (fit == prog->functions.end())
				{
					LogAt(LogLevel::Error, ent.entityId, *prog, op.line, "unknown function '" + op.text + "'");
					frame.evalStack.push_back(Value::MakeNone());
					break;
				}
				std::vector<Value> args(op.a);
				for (uint32_t i = op.a; i > 0; --i)
					args[i - 1] = popVal();
				if (ent.frames.size() >= kMaxFrameDepth)
				{
					LogAt(LogLevel::Error, ent.entityId, *prog, op.line, "call stack depth limit exceeded");
					return;
				}
				Frame ff;
				ff.kind = FrameKind::Fn;
				ff.scriptName = frame.scriptName;
				ff.pc = fit->second.startPc;
				ff.endPc = fit->second.endPc;
				ff.pushReturnValue = true;
				for (size_t i = 0; i < fit->second.params.size() && i < args.size(); ++i)
					ff.locals.emplace_back(fit->second.params[i], std::move(args[i]));
				ent.frames.push_back(std::move(ff));
				break;
			}

			case OpCode::Return:
			{
				Value rv = (op.b != 0) ? popVal() : Value::MakeNone();
				// Unwind loop frames if returning from inside a loop inside a function/handler.
				while (!ent.frames.empty() && ent.frames.back().kind == FrameKind::Loop)
					ent.frames.pop_back();
				if (!ent.frames.empty())
				{
					bool pushRet = ent.frames.back().pushReturnValue;
					ent.frames.pop_back();
					if (pushRet && !ent.frames.empty())
						ent.frames.back().evalStack.push_back(std::move(rv));
				}
				break;
			}
		}
	}
}

bool Vm::ExecuteBuiltin(EntityState& ent, Frame& frame, const Program& prog, const Op& op, int64_t nowUs,
                        bool& outYield, bool& outStackMutated)
{
	outYield = false;
	outStackMutated = false;

	const BuiltinId id = static_cast<BuiltinId>(op.a);
	const uint32_t argc = op.b;
	std::vector<Value> args(argc);
	for (uint32_t i = argc; i > 0; --i)
	{
		if (!frame.evalStack.empty())
		{
			args[i - 1] = std::move(frame.evalStack.back());
			frame.evalStack.pop_back();
		}
	}

	auto pushRet = [&frame](Value v) { frame.evalStack.push_back(std::move(v)); };

	char dbg[512];
	switch (id)
	{
		case BuiltinId::Wait:
		{
			double sec = args[0].AsFloat();
			if (sec < 0.0)
				sec = 0.0;
			int64_t durUs = static_cast<int64_t>(std::llround(sec * 1000000.0));
			int64_t anchorUs = frame.hasCarriedWake ? frame.carriedWakeUs : nowUs;
			int64_t wakeUs = anchorUs + durUs;
			int64_t ms = static_cast<int64_t>(std::llround(sec * 1000.0));
			std::snprintf(dbg, sizeof(dbg), "wait( %lld ); [%lld]", static_cast<long long>(ms),
			              static_cast<long long>(nowUs / 1000));
			m_host->Log(LogLevel::Debug, ent.entityId, dbg);
			pushRet(Value::MakeNone());
			if (nowUs < wakeUs)
			{
				frame.waitKind = WaitKind::Time;
				frame.wakeTimeUs = wakeUs;
				frame.hasCarriedWake = false;
				outYield = true;
			}
			else
			{
				frame.hasCarriedWake = true;
				frame.carriedWakeUs = wakeUs;
			}
			return true;
		}

		case BuiltinId::WaitTask:
		{
			std::string name = args[0].AsString();
			auto git = ent.taskGroups.find(name);
			if (git == ent.taskGroups.end() || !git->second.declared)
			{
				LogAt(LogLevel::Error, ent.entityId, prog, op.line,
				      "waited on task group \"" + name + "\", which was never declared");
				pushRet(Value::MakeNone());
				return true;
			}
			pushRet(Value::MakeNone());
			if (git->second.running || !git->second.pendingTasks.empty())
			{
				frame.waitKind = WaitKind::TaskGroup;
				frame.waitName = name;
				frame.hasCarriedWake = false;
				outYield = true;
			}
			return true;
		}

		case BuiltinId::StartTask:
		case BuiltinId::StartAndWaitTask:
		{
			std::string name = args[0].AsString();
			auto dit = ent.taskDefs.find(name);
			if (dit == ent.taskDefs.end())
			{
				LogAt(LogLevel::Error, ent.entityId, prog, op.line, "cannot find task group \"" + name + "\"");
				pushRet(Value::MakeNone());
				return true;
			}
			pushRet(Value::MakeNone());
			if (ent.frames.size() >= kMaxFrameDepth)
			{
				LogAt(LogLevel::Error, ent.entityId, prog, op.line, "call stack depth limit exceeded");
				return true;
			}
			TaskGroupState& gs = ent.taskGroups[name];
			gs.declared = true;
			gs.running = true;
			gs.pendingTasks.clear();
			if (id == BuiltinId::StartAndWaitTask)
			{
				frame.waitKind = WaitKind::TaskGroup;
				frame.waitName = name;
				frame.hasCarriedWake = false;
			}
			Frame tf;
			tf.kind = FrameKind::Task;
			tf.scriptName = dit->second.scriptName;
			tf.pc = dit->second.startPc;
			tf.endPc = dit->second.endPc;
			tf.taskGroup = name;
			ent.frames.push_back(std::move(tf));
			outStackMutated = true;
			return true;
		}

		case BuiltinId::CancelTask:
		{
			std::string name = args[0].AsString();
			const size_t depthBefore = ent.frames.size();
			bool ok = CancelTaskOnEntity(ent, name);
			// Only push return value if the calling frame itself was not cancelled/unwound.
			if (ent.frames.size() == depthBefore && !ent.frames.empty())
				ent.frames.back().evalStack.push_back(Value::MakeFloat(ok ? 1.0 : 0.0));
			outStackMutated = true;
			return true;
		}

		case BuiltinId::Flush:
		{
			m_host->Log(LogLevel::Debug, ent.entityId, "flush();");
			if (ent.frames.size() > 1)
			{
				Frame cur = std::move(ent.frames.back());
				ent.frames.clear();
				if (cur.kind == FrameKind::Loop)
					cur.loopRemaining = 1;
				ent.frames.push_back(std::move(cur));
				ent.frames.back().evalStack.push_back(Value::MakeNone());
				outStackMutated = true;
			}
			else
			{
				if (frame.kind == FrameKind::Loop)
					frame.loopRemaining = 1;
				pushRet(Value::MakeNone());
			}
			return true;
		}

		case BuiltinId::Signal:
		{
			std::string name = args[0].AsString();
			m_host->Log(LogLevel::Debug, ent.entityId, "signal( \"" + name + "\" );");
			pushRet(Value::MakeNone());
			EmitSignal(name);
			outStackMutated = true;
			return true;
		}

		case BuiltinId::WaitSignal:
		{
			std::string name = args[0].AsString();
			pushRet(Value::MakeNone());
			auto sit = m_signals.find(name);
			if (sit != m_signals.end())
			{
				m_signals.erase(sit);
			}
			else
			{
				frame.waitKind = WaitKind::Signal;
				frame.waitName = name;
				frame.hasCarriedWake = false;
				outYield = true;
			}
			return true;
		}

		case BuiltinId::Run:
		{
			std::string scriptName = args[0].AsString();
			m_host->Log(LogLevel::Debug, ent.entityId, "run( \"" + scriptName + "\" );");
			pushRet(Value::MakeNone());
			if (ent.frames.size() >= kMaxFrameDepth)
			{
				LogAt(LogLevel::Error, ent.entityId, prog, op.line, "call stack depth limit exceeded");
				return true;
			}
			std::shared_ptr<const Program> sub = LoadProgram(scriptName);
			if (!sub)
			{
				LogAt(LogLevel::Error, ent.entityId, prog, op.line,
				      "could not open file \"" + scriptName + "\"");
				return true;
			}
			if (sub->hasStart && sub->startPc < sub->startEndPc)
			{
				Frame rf;
				rf.kind = FrameKind::Run;
				rf.scriptName = scriptName;
				rf.pc = sub->startPc;
				rf.endPc = sub->startEndPc;
				ent.frames.push_back(std::move(rf));
				outStackMutated = true;
			}
			return true;
		}

		case BuiltinId::Print:
		{
			std::string text = args[0].AsString();
			m_host->Log(LogLevel::Debug, ent.entityId, "print(\"" + text + "\")");
			m_host->CenterPrint(text);
			pushRet(Value::MakeNone());
			return true;
		}

		case BuiltinId::Set:
		{
			std::string key = args[0].AsString();
			std::string val = args[1].AsString();
			m_host->Log(LogLevel::Debug, ent.entityId, "set( \"" + key + "\", \"" + val + "\" );");
			int32_t tid = BeginEngineTask(ent);
			bool done = m_host->Set(tid, ent.entityId, key, val);
			if (done)
				CompleteTask(ent.id, tid);
			pushRet(Value::MakeNone());
			return true;
		}

		case BuiltinId::Use:
		{
			std::string name = args[0].AsString();
			m_host->Log(LogLevel::Debug, ent.entityId, "use( \"" + name + "\" );");
			m_host->Use(ent.entityId, name);
			pushRet(Value::MakeNone());
			return true;
		}

		case BuiltinId::Kill:
		{
			std::string name = args[0].AsString();
			m_host->Log(LogLevel::Debug, ent.entityId, "kill( \"" + name + "\" );");
			m_host->Kill(ent.entityId, name);
			pushRet(Value::MakeNone());
			return true;
		}

		case BuiltinId::Remove:
		{
			std::string name = args[0].AsString();
			m_host->Log(LogLevel::Debug, ent.entityId, "remove(\"" + name + "\");");
			m_host->Remove(ent.entityId, name);
			pushRet(Value::MakeNone());
			return true;
		}

		case BuiltinId::Sound:
		{
			std::string chan = args[0].AsString();
			std::string path = args[1].AsString();
			m_host->Log(LogLevel::Debug, ent.entityId, "sound(\"" + chan + "\", \"" + path + "\");");
			int32_t tid = BeginEngineTask(ent);
			bool done = m_host->PlaySound(tid, ent.entityId, chan, path);
			if (done)
				CompleteTask(ent.id, tid);
			pushRet(Value::MakeNone());
			return true;
		}

		case BuiltinId::Play:
		{
			std::string type = args[0].AsString();
			std::string name = args[1].AsString();
			m_host->Log(LogLevel::Debug, ent.entityId, "play( \"" + type + "\", \"" + name + "\" );");
			int32_t tid = BeginEngineTask(ent);
			bool done = m_host->Play(tid, ent.entityId, type, name);
			if (done)
				CompleteTask(ent.id, tid);
			pushRet(Value::MakeNone());
			return true;
		}

		case BuiltinId::Move:
		{
			float origin[3];
			float angles[3] = {0.0f, 0.0f, 0.0f};
			args[0].AsVector(origin);
			bool hasAngles = (argc == 3);
			float durMs = static_cast<float>((hasAngles ? args[2].AsFloat() : args[1].AsFloat()) * 1000.0);
			if (hasAngles)
				args[1].AsVector(angles);
			std::snprintf(dbg, sizeof(dbg), "move( <%.6f %.6f %.6f>, %.6f );", origin[0], origin[1], origin[2], durMs);
			m_host->Log(LogLevel::Debug, ent.entityId, dbg);
			int32_t tid = BeginEngineTask(ent);
			bool done = m_host->Move(tid, ent.entityId, origin, hasAngles, angles, durMs);
			if (done)
				CompleteTask(ent.id, tid);
			pushRet(Value::MakeNone());
			return true;
		}

		case BuiltinId::Rotate:
		{
			float angles[3];
			args[0].AsVector(angles);
			float durMs = static_cast<float>(args[1].AsFloat() * 1000.0);
			std::snprintf(dbg, sizeof(dbg), "rotate( <%.6f,%.6f,%.6f>, %d);", angles[0], angles[1], angles[2],
			              static_cast<int>(std::llround(durMs)));
			m_host->Log(LogLevel::Debug, ent.entityId, dbg);
			int32_t tid = BeginEngineTask(ent);
			bool done = m_host->Rotate(tid, ent.entityId, angles, durMs);
			if (done)
				CompleteTask(ent.id, tid);
			pushRet(Value::MakeNone());
			return true;
		}

		case BuiltinId::Declare:
		{
			std::string typeName = args[0].AsString();
			std::string name = args[1].AsString();
			std::snprintf(dbg, sizeof(dbg), "declare( %d, \"%s\" );", DeclareTypeTokenId(typeName), name.c_str());
			m_host->Log(LogLevel::Debug, ent.entityId, dbg);
			m_host->DeclareVar(typeName, name);
			pushRet(Value::MakeNone());
			return true;
		}

		case BuiltinId::Free:
		{
			std::string name = args[0].AsString();
			m_host->Log(LogLevel::Debug, ent.entityId, "free( \"" + name + "\" );");
			m_host->FreeVar(name);
			pushRet(Value::MakeNone());
			return true;
		}

		case BuiltinId::GetFloat:
		{
			float v = 0.0f;
			m_host->GetFloat(ent.entityId, args[0].AsString(), v);
			pushRet(Value::MakeFloat(v));
			return true;
		}

		case BuiltinId::GetString:
		{
			std::string v;
			m_host->GetString(ent.entityId, args[0].AsString(), v);
			pushRet(Value::MakeString(std::move(v)));
			return true;
		}

		case BuiltinId::GetVector:
		{
			float v[3] = {0.0f, 0.0f, 0.0f};
			m_host->GetVector(ent.entityId, args[0].AsString(), v);
			pushRet(Value::MakeVector(v[0], v[1], v[2]));
			return true;
		}

		case BuiltinId::Random:
		{
			float r = m_host->Random(static_cast<float>(args[0].AsFloat()), static_cast<float>(args[1].AsFloat()));
			pushRet(Value::MakeFloat(r));
			return true;
		}

		case BuiltinId::TagOrigin:
		case BuiltinId::TagAngles:
		{
			float v[3] = {0.0f, 0.0f, 0.0f};
			m_host->GetTag(ent.entityId, args[0].AsString(), id == BuiltinId::TagAngles, v);
			pushRet(Value::MakeVector(v[0], v[1], v[2]));
			return true;
		}

		case BuiltinId::CameraEnable:
			m_host->Log(LogLevel::Debug, ent.entityId, "camera( ENABLE );");
			m_host->CameraEnable();
			pushRet(Value::MakeNone());
			return true;

		case BuiltinId::CameraDisable:
			m_host->Log(LogLevel::Debug, ent.entityId, "camera( DISABLE );");
			m_host->CameraDisable();
			pushRet(Value::MakeNone());
			return true;

		case BuiltinId::CameraPan:
		{
			float ang[3], dir[3];
			args[0].AsVector(ang);
			args[1].AsVector(dir);
			m_host->CameraPan(ang, dir, static_cast<float>(args[2].AsFloat() * 1000.0));
			pushRet(Value::MakeNone());
			return true;
		}

		case BuiltinId::CameraMove:
		{
			float org[3];
			args[0].AsVector(org);
			m_host->CameraMove(org, static_cast<float>(args[1].AsFloat() * 1000.0));
			pushRet(Value::MakeNone());
			return true;
		}

		case BuiltinId::CameraZoom:
			m_host->CameraZoom(static_cast<float>(args[0].AsFloat()), static_cast<float>(args[1].AsFloat() * 1000.0));
			pushRet(Value::MakeNone());
			return true;

		case BuiltinId::CameraRoll:
			m_host->CameraRoll(static_cast<float>(args[0].AsFloat()), static_cast<float>(args[1].AsFloat() * 1000.0));
			pushRet(Value::MakeNone());
			return true;

		case BuiltinId::CameraFollow:
			m_host->CameraFollow(args[0].AsString(), static_cast<float>(args[1].AsFloat()),
			                     static_cast<float>(args[2].AsFloat()));
			pushRet(Value::MakeNone());
			return true;

		case BuiltinId::CameraTrack:
			m_host->CameraTrack(args[0].AsString(), static_cast<float>(args[1].AsFloat()),
			                    static_cast<float>(args[2].AsFloat()));
			pushRet(Value::MakeNone());
			return true;

		case BuiltinId::CameraDistance:
			m_host->CameraDistance(static_cast<float>(args[0].AsFloat()), static_cast<float>(args[1].AsFloat()));
			pushRet(Value::MakeNone());
			return true;

		case BuiltinId::CameraFade:
		{
			float src[3], dst[3];
			args[0].AsVector(src);
			args[2].AsVector(dst);
			m_host->CameraFade(src, static_cast<float>(args[1].AsFloat()), dst, static_cast<float>(args[3].AsFloat()),
			                   static_cast<float>(args[4].AsFloat() * 1000.0));
			pushRet(Value::MakeNone());
			return true;
		}

		case BuiltinId::CameraPath:
			m_host->CameraPath(args[0].AsString());
			pushRet(Value::MakeNone());
			return true;

		case BuiltinId::CameraShake:
			m_host->CameraShake(static_cast<float>(args[0].AsFloat()),
			                    static_cast<int>(std::llround(args[1].AsFloat() * 1000.0)));
			pushRet(Value::MakeNone());
			return true;

		case BuiltinId::CameraDof:
		{
			if (args.size() < 4)
			{
				m_host->CameraDof(0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
			}
			else
			{
				const float durMs = (args.size() >= 5) ? static_cast<float>(args[4].AsFloat() * 1000.0) : 0.0f;
				m_host->CameraDof(static_cast<float>(args[0].AsFloat()),
				                  static_cast<float>(args[1].AsFloat()),
				                  static_cast<float>(args[2].AsFloat()),
				                  static_cast<float>(args[3].AsFloat()),
				                  durMs);
			}
			pushRet(Value::MakeNone());
			return true;
		}

		case BuiltinId::CameraFocusEnt:
		{
			const std::string targetName = args[0].AsString();
			const std::string boneName = (args.size() >= 2) ? args[1].AsString() : std::string();
			const float focusRange = (args.size() >= 3) ? static_cast<float>(args[2].AsFloat()) : 24.0f;
			const float aperture   = (args.size() >= 4) ? static_cast<float>(args[3].AsFloat()) : 2.8f;
			const float maxBlur    = (args.size() >= 5) ? static_cast<float>(args[4].AsFloat()) : 6.0f;
			const float lerpMs     = (args.size() >= 6) ? static_cast<float>(args[5].AsFloat() * 1000.0) : 350.0f;
			m_host->CameraFocusEnt(targetName, boneName, focusRange, aperture, maxBlur, lerpMs);
			pushRet(Value::MakeNone());
			return true;
		}

		case BuiltinId::DevScreenshot:
			m_host->DevScreenshot(args[0].AsString());
			pushRet(Value::MakeNone());
			return true;
	}
	return false;
}

// ---------------------------------------------------------------------------
// Deterministic Binary Serialization
// ---------------------------------------------------------------------------

bool Vm::Serialize(std::vector<uint8_t>& out) const
{
	out.clear();
	Writer w(out);

	for (int i = 0; i < 4; ++i)
		w.U8(static_cast<uint8_t>(kSaveMagic[i]));
	w.U32(kSaveVersion);
	w.I32(m_nextVmId);
	w.I32(m_nextTaskId);

	w.U32(static_cast<uint32_t>(m_signals.size()));
	for (const std::string& sig : m_signals)
		w.Str(sig);

	uint32_t liveCount = 0;
	for (const auto& kv : m_entities)
	{
		if (!kv.second.doomed)
			++liveCount;
	}
	w.U32(liveCount);

	for (const auto& kv : m_entities)
	{
		const EntityState& e = kv.second;
		if (e.doomed)
			continue;
		w.I32(e.id);
		w.I32(e.entityId);
		w.Str(e.rootScript);

		w.U32(static_cast<uint32_t>(e.frames.size()));
		for (const Frame& f : e.frames)
		{
			w.U8(static_cast<uint8_t>(f.kind));
			w.Str(f.scriptName);
			w.U32(f.pc);
			w.U32(f.endPc);
			w.U32(f.loopStartPc);
			w.I32(f.loopRemaining);
			w.Str(f.taskGroup);
			w.U8(static_cast<uint8_t>(f.waitKind));
			w.I64(f.wakeTimeUs);
			w.U8(f.hasCarriedWake ? 1u : 0u);
			w.I64(f.carriedWakeUs);
			w.Str(f.waitName);
			w.U8(f.pushReturnValue ? 1u : 0u);

			w.U32(static_cast<uint32_t>(f.locals.size()));
			for (const auto& lv : f.locals)
			{
				w.Str(lv.first);
				w.Val(lv.second);
			}
			w.U32(static_cast<uint32_t>(f.evalStack.size()));
			for (const Value& ev : f.evalStack)
				w.Val(ev);
		}

		w.U32(static_cast<uint32_t>(e.taskDefs.size()));
		for (const auto& td : e.taskDefs)
		{
			w.Str(td.first);
			w.Str(td.second.scriptName);
			w.U32(td.second.startPc);
			w.U32(td.second.endPc);
		}

		w.U32(static_cast<uint32_t>(e.taskGroups.size()));
		for (const auto& tg : e.taskGroups)
		{
			w.Str(tg.first);
			w.U8(tg.second.declared ? 1u : 0u);
			w.U8(tg.second.running ? 1u : 0u);
			w.U32(static_cast<uint32_t>(tg.second.pendingTasks.size()));
			for (int32_t tid : tg.second.pendingTasks)
				w.I32(tid);
		}

		w.U32(static_cast<uint32_t>(e.stateVars.size()));
		for (const auto& sv : e.stateVars)
		{
			w.Str(sv.first);
			w.Val(sv.second);
		}

		w.U32(static_cast<uint32_t>(e.onceFired.size()));
		for (const std::string& ok : e.onceFired)
			w.Str(ok);
	}

	return out.size() <= kMaxSaveBytes;
}

bool Vm::Deserialize(const uint8_t* pData, size_t size, std::string& err)
{
	if (!pData || size < 16 || size > kMaxSaveBytes)
	{
		err = "invalid dfscript VM save buffer size";
		return false;
	}

	Reader r(pData, size);
	for (int i = 0; i < 4; ++i)
	{
		uint8_t c = 0;
		if (!r.U8(c) || c != static_cast<uint8_t>(kSaveMagic[i]))
		{
			err = "bad dfscript VM save magic";
			return false;
		}
	}
	uint32_t ver = 0;
	if (!r.U32(ver) || ver != kSaveVersion)
	{
		err = "unsupported dfscript VM save version";
		return false;
	}

	VmId nextVmId = 1;
	int32_t nextTaskId = 1;
	if (!r.I32(nextVmId) || !r.I32(nextTaskId) || nextVmId < 1 || nextTaskId < 1)
	{
		err = "corrupt dfscript VM id counters";
		return false;
	}

	uint32_t sigCount = 0;
	if (!r.U32(sigCount) || sigCount > kMaxSignals)
	{
		err = "corrupt dfscript VM signal count";
		return false;
	}
	std::set<std::string> signals;
	for (uint32_t i = 0; i < sigCount; ++i)
	{
		std::string s;
		if (!r.Str(s))
		{
			err = "truncated dfscript VM signal";
			return false;
		}
		signals.insert(std::move(s));
	}

	uint32_t entCount = 0;
	if (!r.U32(entCount) || entCount > kMaxEntities)
	{
		err = "corrupt dfscript VM entity count";
		return false;
	}

	std::map<VmId, EntityState> entities;
	for (uint32_t i = 0; i < entCount; ++i)
	{
		EntityState e;
		if (!r.I32(e.id) || !r.I32(e.entityId) || !r.Str(e.rootScript) || e.id <= 0)
		{
			err = "corrupt dfscript VM entity header";
			return false;
		}
		if (!e.rootScript.empty() && !LoadProgram(e.rootScript))
		{
			err = "failed to reload root script '" + e.rootScript + "'";
			return false;
		}

		uint32_t frameCount = 0;
		if (!r.U32(frameCount) || frameCount > kMaxFrameDepth)
		{
			err = "corrupt dfscript VM frame count";
			return false;
		}
		e.frames.resize(frameCount);
		for (uint32_t fi = 0; fi < frameCount; ++fi)
		{
			Frame& f = e.frames[fi];
			uint8_t fk = 0, wk = 0, hcw = 0, prv = 0;
			if (!r.U8(fk) || fk > static_cast<uint8_t>(FrameKind::SignalHandler) || !r.Str(f.scriptName) ||
			    !r.U32(f.pc) || !r.U32(f.endPc) || !r.U32(f.loopStartPc) || !r.I32(f.loopRemaining) ||
			    !r.Str(f.taskGroup) || !r.U8(wk) || wk > static_cast<uint8_t>(WaitKind::Signal) ||
			    !r.I64(f.wakeTimeUs) || !r.U8(hcw) || !r.I64(f.carriedWakeUs) || !r.Str(f.waitName) || !r.U8(prv))
			{
				err = "corrupt dfscript VM frame";
				return false;
			}
			f.kind = static_cast<FrameKind>(fk);
			f.waitKind = static_cast<WaitKind>(wk);
			f.hasCarriedWake = (hcw != 0);
			f.pushReturnValue = (prv != 0);

			std::shared_ptr<const Program> prog = LoadProgram(f.scriptName);
			if (!prog || f.pc > prog->ops.size() || f.endPc > prog->ops.size() || f.loopStartPc > prog->ops.size())
			{
				err = "saved frame PC out of range for script '" + f.scriptName + "'";
				return false;
			}

			uint32_t locCount = 0;
			if (!r.U32(locCount) || locCount > 256)
			{
				err = "corrupt dfscript VM locals count";
				return false;
			}
			f.locals.resize(locCount);
			for (uint32_t li = 0; li < locCount; ++li)
			{
				if (!r.Str(f.locals[li].first) || !r.Val(f.locals[li].second))
				{
					err = "corrupt dfscript VM local value";
					return false;
				}
			}

			uint32_t stCount = 0;
			if (!r.U32(stCount) || stCount > 256)
			{
				err = "corrupt dfscript VM eval stack count";
				return false;
			}
			f.evalStack.resize(stCount);
			for (uint32_t si = 0; si < stCount; ++si)
			{
				if (!r.Val(f.evalStack[si]))
				{
					err = "corrupt dfscript VM eval stack value";
					return false;
				}
			}
		}

		uint32_t tdCount = 0;
		if (!r.U32(tdCount) || tdCount > kMaxTaskGroups)
		{
			err = "corrupt dfscript VM task defs count";
			return false;
		}
		for (uint32_t ti = 0; ti < tdCount; ++ti)
		{
			std::string name;
			TaskDef td;
			if (!r.Str(name) || !r.Str(td.scriptName) || !r.U32(td.startPc) || !r.U32(td.endPc))
			{
				err = "corrupt dfscript VM task def";
				return false;
			}
			std::shared_ptr<const Program> prog = LoadProgram(td.scriptName);
			if (!prog || td.startPc > prog->ops.size() || td.endPc > prog->ops.size())
			{
				err = "saved task def out of range for script '" + td.scriptName + "'";
				return false;
			}
			e.taskDefs[std::move(name)] = std::move(td);
		}

		uint32_t tgCount = 0;
		if (!r.U32(tgCount) || tgCount > kMaxTaskGroups)
		{
			err = "corrupt dfscript VM task groups count";
			return false;
		}
		for (uint32_t gi = 0; gi < tgCount; ++gi)
		{
			std::string name;
			uint8_t dec = 0, run = 0;
			uint32_t pendCount = 0;
			if (!r.Str(name) || !r.U8(dec) || !r.U8(run) || !r.U32(pendCount) || pendCount > 256)
			{
				err = "corrupt dfscript VM task group";
				return false;
			}
			TaskGroupState gs;
			gs.declared = (dec != 0);
			gs.running = (run != 0);
			for (uint32_t pi = 0; pi < pendCount; ++pi)
			{
				int32_t tid = 0;
				if (!r.I32(tid))
				{
					err = "corrupt dfscript VM pending task id";
					return false;
				}
				gs.pendingTasks.insert(tid);
			}
			e.taskGroups[std::move(name)] = std::move(gs);
		}

		uint32_t svCount = 0;
		if (!r.U32(svCount) || svCount > 1024)
		{
			err = "corrupt dfscript VM state vars count";
			return false;
		}
		for (uint32_t si = 0; si < svCount; ++si)
		{
			std::string name;
			Value v;
			if (!r.Str(name) || !r.Val(v))
			{
				err = "corrupt dfscript VM state var";
				return false;
			}
			e.stateVars[std::move(name)] = std::move(v);
		}

		uint32_t onceCount = 0;
		if (!r.U32(onceCount) || onceCount > 1024)
		{
			err = "corrupt dfscript VM once set count";
			return false;
		}
		for (uint32_t oi = 0; oi < onceCount; ++oi)
		{
			std::string key;
			if (!r.Str(key))
			{
				err = "corrupt dfscript VM once key";
				return false;
			}
			e.onceFired.insert(std::move(key));
		}

		entities[e.id] = std::move(e);
	}

	if (r.Pos() != r.Size())
	{
		err = "trailing bytes in dfscript VM save payload";
		return false;
	}

	m_nextVmId = nextVmId;
	m_nextTaskId = nextTaskId;
	m_signals = std::move(signals);
	m_entities = std::move(entities);

	if (m_host)
	{
		for (const auto& kv : m_entities)
			m_host->LinkEntity(kv.second.entityId, kv.second.id);
	}
	return true;
}

size_t Vm::ActiveEntityCount() const
{
	size_t n = 0;
	for (const auto& kv : m_entities)
	{
		if (!kv.second.doomed)
			++n;
	}
	return n;
}

size_t Vm::FrameDepth(VmId id) const
{
	auto it = m_entities.find(id);
	if (it == m_entities.end() || it->second.doomed)
		return 0;
	return it->second.frames.size();
}

} // namespace script
} // namespace df3
