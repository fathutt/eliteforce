/*
===========================================================================
Copyright (C) 2026 DF2 Engine contributors
Copyright (C) 2026 DF3 Engine contributors

Ported from DF2 Engine's src/core/dfscript_code.cpp (COG-37) to DF3 Engine
and extended with DF-Shared-Script.md s3/s8 sequence grammar (ICA-10).
DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "dfscript_code.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace dfscript
{
namespace
{
// Statements and expressions recurse; a bound keeps a hostile file from
// running them off the stack.
constexpr int kMaxDepth = 256;
// `a + a + a ...` is read in a loop and makes a tree as deep as it is long,
// which downstream passes walk recursively.
constexpr int kMaxChain = 1024;

enum class Tok
{
	End,
	Word, // a name, or a word that starts with a digit (`00_door`)
	Int,
	Float,
	String,
	Punct, // text: one or two characters
	Base,  // `%name`
	Direct // `@name`
};

class Parser
{
public:
	Parser(const char* pText, size_t len, int line, const std::string& path, std::string& err)
		: m_p(pText), m_pEnd(pText + len), m_line(line), m_path(path), m_err(err)
	{
	}
	bool Run(Script& out);

private:
	const char* m_p;
	const char* m_pEnd;
	int m_line;
	const std::string& m_path;
	std::string& m_err;
	Tok m_tok = Tok::End;
	std::string m_text;
	int m_tokLine = 0;
	int m_depth = 0;
	int m_body = 0;

	bool Fail(int line, const char* pFormat, ...)
	{
		char aMsg[512];
		va_list args;
		va_start(args, pFormat);
		vsnprintf(aMsg, sizeof(aMsg), pFormat, args);
		va_end(args);
		m_err = m_path + ":" + std::to_string(line) + ": " + aMsg;
		return false;
	}
	bool Next();
	bool Is(const char* pText) const
	{
		return m_tok == Tok::Punct && m_text == pText;
	}
	bool IsWord(const char* pText) const
	{
		return m_tok == Tok::Word && m_text == pText;
	}
	char PeekChar() const
	{
		const char* p = m_p;
		for (;;)
		{
			while (p < m_pEnd && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n'))
				p++;
			if (p < m_pEnd && *p == '#')
			{
				while (p < m_pEnd && *p != '\n')
					p++;
				continue;
			}
			break;
		}
		return p < m_pEnd ? *p : '\0';
	}
	bool Accept(const char* pText, bool& bGot)
	{
		bGot = Is(pText);
		return !bGot || Next();
	}
	bool Expect(const char* pText, const char* pWhere)
	{
		if (!Is(pText))
			return Fail(m_tokLine, "`%s` expected %s, got `%s`", pText, pWhere, Shown());
		return Next();
	}
	const char* Shown() const
	{
		return m_tok == Tok::End ? "the end of the file" : m_text.c_str();
	}
	bool ReadName(std::string& out, const char* pWhat);
	bool Number(const char* pStart);
	bool Cogs(Script& out);
	bool CogBody(Cog& cog);
	bool Declaration(Cog& cog);
	bool Attrs(Decl& d);
	bool DeclValue(Decl& d);
	bool MessageDecl(Cog& cog);
	bool Params(std::vector<Param>& out);
	bool On(Cog& cog);
	bool Fn(Cog& cog);
	bool Body(std::vector<Stmt>& out);
	bool Statement(std::vector<Stmt>& out);
	bool Sub(std::vector<Stmt>& out);
	bool AffectTarget(Expr& out);
	bool Expression(Expr& out); // with the comma
	bool AssignExpr(Expr& out);
	bool OrExpr(Expr& out);
	bool AndExpr(Expr& out);
	bool EqExpr(Expr& out);
	bool RelExpr(Expr& out);
	bool AddExpr(Expr& out);
	bool MulExpr(Expr& out);
	bool UnaryExpr(Expr& out);
	bool Postfix(Expr& out);
	bool Primary(Expr& out);
	bool VectorOrParen(Expr& out);
};

bool IsWordChar(char c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

bool IsDigit(char c)
{
	return c >= '0' && c <= '9';
}

// A number, or a word that starts with digits, which only a cog's name and
// a value are.
bool Parser::Number(const char* pStart)
{
	const char* p = pStart;
	if (p + 1 < m_pEnd && p[0] == '0' && (p[1] == 'x' || p[1] == 'X'))
	{
		p += 2;
		while (p < m_pEnd && IsWordChar(*p))
			p++;
		m_tok = Tok::Int;
		m_text.assign(pStart, p);
		m_p = p;
		return true;
	}
	bool bFloat = false;
	while (p < m_pEnd && IsDigit(*p))
		p++;
	if (p < m_pEnd && *p == '.')
	{
		bFloat = true;
		p++;
		while (p < m_pEnd && IsDigit(*p))
			p++;
	}
	if (p < m_pEnd && (*p == 'e' || *p == 'E'))
	{
		const char* q = p + 1;
		if (q < m_pEnd && (*q == '+' || *q == '-'))
			q++;
		if (q < m_pEnd && IsDigit(*q))
		{
			bFloat = true;
			p = q;
			while (p < m_pEnd && IsDigit(*p))
				p++;
		}
	}
	if (!bFloat && p < m_pEnd && IsWordChar(*p))
	{
		while (p < m_pEnd && IsWordChar(*p))
			p++;
		m_tok = Tok::Word;
	}
	else
		m_tok = bFloat ? Tok::Float : Tok::Int;
	m_text.assign(pStart, p);
	m_p = p;
	return true;
}

bool Parser::Next()
{
	for (;;)
	{
		while (m_p < m_pEnd && (*m_p == ' ' || *m_p == '\t' || *m_p == '\r' || *m_p == '\n'))
			if (*m_p++ == '\n')
				m_line++;
		if (m_p < m_pEnd && *m_p == '#')
		{
			while (m_p < m_pEnd && *m_p != '\n')
				m_p++;
			continue;
		}
		break;
	}
	m_tokLine = m_line;
	m_text.clear();
	if (m_p >= m_pEnd)
	{
		m_tok = Tok::End;
		return true;
	}
	const char c = *m_p;
	if (IsDigit(c) || (c == '.' && m_p + 1 < m_pEnd && IsDigit(m_p[1])))
		return Number(m_p);
	if (IsWordChar(c))
	{
		const char* pStart = m_p;
		while (m_p < m_pEnd && IsWordChar(*m_p))
			m_p++;
		m_tok = Tok::Word;
		m_text.assign(pStart, m_p);
		return true;
	}
	// Inside a body `%` is the remainder, whatever follows it.
	if ((c == '%' && !m_body) || c == '@')
	{
		if (m_p + 1 < m_pEnd && IsWordChar(m_p[1]))
		{
			const char* pStart = ++m_p;
			while (m_p < m_pEnd && IsWordChar(*m_p))
				m_p++;
			m_tok = c == '%' ? Tok::Base : Tok::Direct;
			m_text.assign(pStart - (c == '%' ? 1 : 0), m_p);
			return true;
		}
	}
	if (c == '"')
	{
		const char* pStart = ++m_p;
		while (m_p < m_pEnd && *m_p != '"')
		{
			if (*m_p == '\n')
				m_line++;
			if (*m_p == '\\' && m_p + 1 < m_pEnd)
				m_p++;
			m_p++;
		}
		if (m_p >= m_pEnd)
			return Fail(m_tokLine, "a string not closed");
		m_tok = Tok::String;
		m_text.assign(pStart, m_p);
		m_p++;
		return true;
	}
	static const char* const apTwo[] = {"&&", "||", "<=", ">=", "==", "!=", "->"};
	for (const char* pTwo : apTwo)
		if (m_p + 1 < m_pEnd && c == pTwo[0] && m_p[1] == pTwo[1])
		{
			m_tok = Tok::Punct;
			m_text = pTwo;
			m_p += 2;
			return true;
		}
	if (c == '|' || c == '&' || c == '^')
		return Fail(m_line, "`%c`: the language has no bit operators; has(), flags_add(), flags_remove(), [a, b]", c);
	if (!strchr(";{}(),:=[].!-+*/%<>", c))
	{
		// An unsigned value in the message: a bad byte may be anything.
		return Fail(m_line, "a character the language has no use for (0x%02x)", (unsigned)(unsigned char)c);
	}
	m_tok = Tok::Punct;
	m_text.assign(1, c);
	m_p++;
	return true;
}

bool Parser::ReadName(std::string& out, const char* pWhat)
{
	if (m_tok != Tok::Word)
		return Fail(m_tokLine, "%s expected, got `%s`", pWhat, Shown());
	out = m_text;
	return Next();
}

bool Parser::Run(Script& out)
{
	if (!Next())
		return false;
	while (m_tok == Tok::Direct)
	{
		const std::string word = m_text;
		const int line = m_tokLine;
		if (word != "include")
			return Fail(line, "`@%s` is not a directive of a script's top level", word.c_str());
		if (!out.cogs.empty())
			return Fail(line, "`@%s` stands before the first cog", word.c_str());
		// The path is the rest of the line: it is no token of the language.
		const char* p = m_p;
		while (p < m_pEnd && (*p == ' ' || *p == '\t'))
			p++;
		const char* pStart = p;
		while (p < m_pEnd && *p != '\n' && *p != '#' && *p != '\r' && *p != ' ' && *p != '\t' && *p != ';')
			p++;
		if (p == pStart)
			return Fail(line, "@include names a file");
		out.includes.emplace_back(pStart, p);
		out.includeLines.push_back(line);
		m_p = p;
		if (!Next())
			return false;
	}
	return Cogs(out);
}

bool Parser::Cogs(Script& out)
{
	while (m_tok != Tok::End)
	{
		Cog cog;
		cog.file = m_path;
		cog.line = m_tokLine;
		if (m_tok != Tok::Word && m_tok != Tok::Base)
			return Fail(m_tokLine, "a cog `name { }` expected, got `%s`", Shown());
		cog.name = m_text;
		if (!Next())
			return false;
		if (Is(":"))
			return Fail(m_tokLine, "`key: value` stands only in a block of attributes");
		if (!Expect("{", "after a cog's name"))
			return false;
		for (const Cog& c : out.cogs)
			if (c.name == cog.name)
				return Fail(cog.line, "cog `%s` is here twice", cog.name.c_str());
		if (!CogBody(cog))
			return false;
		out.cogs.push_back(std::move(cog));
	}
	return true;
}

bool Parser::CogBody(Cog& cog)
{
	bool bFirst = true;
	for (;;)
	{
		if (m_tok == Tok::End)
			return Fail(cog.line, "cog `%s`: its `{` is not closed", cog.name.c_str());
		if (Is("}"))
			return Next();
		if (m_tok == Tok::Direct)
		{
			const std::string word = m_text;
			const int line = m_tokLine;
			if (word == "extend")
			{
				if (!bFirst)
					return Fail(line, "@extend is a cog's first line");
				if (!Next())
					return false;
				if (m_tok != Tok::Base && m_tok != Tok::Word)
					return Fail(line, "@extend names a cog");
				cog.extends = m_text;
				cog.extendsLine = line;
			}
			else if (word == "flags")
			{
				if (!Next())
					return false;
				if (!Is("["))
					return Fail(line, "@flags takes a list of names");
				cog.bFlags = true;
				if (!Next())
					return false;
				while (!Is("]"))
				{
					if (m_tok != Tok::Word)
						return Fail(m_tokLine, "@flags takes a list of names");
					cog.flags.push_back(m_text);
					if (!Next())
						return false;
					bool bComma;
					if (!Accept(",", bComma))
						return false;
					if (!bComma && !Is("]"))
						return Fail(m_tokLine, "`,` or `]` expected, got `%s`", Shown());
				}
			}
			else
				return Fail(line, "`@%s` is not a directive of a cog", word.c_str());
			if (!Next())
				return false;
			bool bSemi;
			if (!Accept(";", bSemi))
				return false;
			bFirst = false;
			continue;
		}
		bFirst = false;
		if (IsWord("param") || IsWord("state") || IsWord("const"))
		{
			if (!Declaration(cog))
				return false;
		}
		else if (IsWord("message"))
		{
			if (!MessageDecl(cog))
				return false;
		}
		else if (IsWord("on"))
		{
			if (!On(cog))
				return false;
		}
		else if (IsWord("fn"))
		{
			if (!Fn(cog))
				return false;
		}
		else
		{
			const std::string word = m_text;
			const int line = m_tokLine;
			if (IsWord("local"))
				return Fail(line, "`local` stands inside `on` or `fn`");
			if (!Next())
				return false;
			if (Is(":"))
				return Fail(line, "`%s: ...`: `key: value` stands only in a block of attributes", word.c_str());
			return Fail(line, "`%s`: code stands only inside `on` or `fn`", word.c_str());
		}
	}
}

// `{ link: panel; mask: actor, player; desc: "the switch" }`
bool Parser::Attrs(Decl& d)
{
	for (;;)
	{
		if (Is("}"))
			return Next();
		Attr a;
		a.line = m_tokLine;
		if (!ReadName(a.key, "an attribute"))
			return false;
		for (const Attr& have : d.attrs)
			if (have.key == a.key)
				return Fail(a.line, "attribute `%s` twice", a.key.c_str());
		if (!Expect(":", "after an attribute"))
			return false;
		for (;;)
		{
			if (m_tok != Tok::Word && m_tok != Tok::Int && m_tok != Tok::String)
				return Fail(m_tokLine, "attribute `%s`: a value expected, got `%s`", a.key.c_str(), Shown());
			a.values.push_back(m_text);
			if (!Next())
				return false;
			bool bComma;
			if (!Accept(",", bComma))
				return false;
			if (!bComma)
				break;
		}
		d.attrs.push_back(std::move(a));
		bool bSemi;
		if (!Accept(";", bSemi))
			return false;
		if (!bSemi && !Is("}"))
			return Fail(m_tokLine, "`;` or `}` expected in attributes, got `%s`", Shown());
	}
}

// After `=`: a number, a word, a string, a vector, or a block by difficulty.
bool Parser::DeclValue(Decl& d)
{
	d.bValue = true;
	if (Is("{"))
	{
		if (!Next())
			return false;
		while (!Is("}"))
		{
			std::string key;
			if (!ReadName(key, "a difficulty"))
				return false;
			if (!Expect(":", "after a difficulty"))
				return false;
			bool bMinus;
			if (!Accept("-", bMinus))
				return false;
			if (m_tok != Tok::Int && m_tok != Tok::Float)
				return Fail(m_tokLine, "a number expected for difficulty `%s`", key.c_str());
			d.perDiff.emplace_back(key, (bMinus ? "-" : "") + m_text);
			if (!Next())
				return false;
			bool bSemi;
			if (!Accept(";", bSemi))
				return false;
			if (!bSemi && !Is("}"))
				return Fail(m_tokLine, "`;` or `}` expected, got `%s`", Shown());
		}
		return Next();
	}
	if (Is("("))
	{
		Expr e;
		if (!VectorOrParen(e))
			return false;
		if (e.kind != Expr::Kind::Vector)
			return Fail(d.line, "`%s`: a value is a literal", d.name.c_str());
		d.vec = e.vec;
		return true;
	}
	bool bMinus;
	if (!Accept("-", bMinus))
		return false;
	if (m_tok != Tok::Int && m_tok != Tok::Float && m_tok != Tok::Word && m_tok != Tok::String)
		return Fail(m_tokLine, "`%s`: a value expected, got `%s`", d.name.c_str(), Shown());
	d.bString = m_tok == Tok::String;
	d.value = (bMinus ? "-" : "") + m_text;
	return Next();
}

// `param name: type[n] { attributes } = value;`
bool Parser::Declaration(Cog& cog)
{
	Decl d;
	d.line = m_tokLine;
	d.kind = IsWord("param") ? Decl::Kind::Param : IsWord("state") ? Decl::Kind::State : Decl::Kind::Const;
	if (!Next() || !ReadName(d.name, "a name"))
		return false;
	if (!Expect(":", "after the name: a declaration has a type") || !ReadName(d.type, "a type"))
		return false;
	bool bGot;
	if (!Accept("[", bGot))
		return false;
	if (bGot)
	{
		if (m_tok != Tok::Int)
			return Fail(m_tokLine, "`%s`: an array has a size", d.name.c_str());
		d.count = static_cast<int>(std::strtol(m_text.c_str(), nullptr, 0));
		if (d.count < 1)
			return Fail(m_tokLine, "`%s`: an array of %d", d.name.c_str(), d.count);
		if (!Next() || !Expect("]", "after the size"))
			return false;
	}
	if (!Accept("{", bGot))
		return false;
	if (bGot && !Attrs(d))
		return false;
	if (!Accept("=", bGot))
		return false;
	if (bGot && !DeclValue(d))
		return false;
	if (!Expect(";", "after a declaration"))
		return false;
	cog.decls.push_back(std::move(d));
	return true;
}

bool Parser::Params(std::vector<Param>& out)
{
	if (!Expect("(", "before the parameters"))
		return false;
	while (!Is(")"))
	{
		Param p;
		if (!ReadName(p.name, "a parameter"))
			return false;
		if (!Expect(":", "after a parameter: it has a type") || !ReadName(p.type, "a type"))
			return false;
		out.push_back(std::move(p));
		bool bComma;
		if (!Accept(",", bComma))
			return false;
		if (!bComma && !Is(")"))
			return Fail(m_tokLine, "`,` or `)` expected, got `%s`", Shown());
	}
	return Next();
}

// `message name;`, `message name(a: int) -> float;`, `message name = user2;`
bool Parser::MessageDecl(Cog& cog)
{
	Decl d;
	d.kind = Decl::Kind::Message;
	d.line = m_tokLine;
	if (!Next() || !ReadName(d.name, "a message"))
		return false;
	if (Is("(") && !Params(d.params))
		return false;
	bool bGot;
	if (!Accept("->", bGot))
		return false;
	if (bGot && !ReadName(d.type, "the type of the answer"))
		return false;
	if (!Accept("=", bGot))
		return false;
	if (bGot && !ReadName(d.alias, "a message"))
		return false;
	if (!Expect(";", "after a message"))
		return false;
	cog.decls.push_back(std::move(d));
	return true;
}

bool Parser::On(Cog& cog)
{
	Block b;
	b.line = m_tokLine;
	if (!Next())
		return false;
	if (IsWord("signal"))
	{
		b.bSignal = true;
		if (!Next())
			return false;
		if (IsWord("once"))
			return Fail(m_tokLine, "a signal name expected after `on signal`, got `once`");
		if (!ReadName(b.name, "a signal name"))
			return false;
	}
	else
	{
		if (!ReadName(b.name, "an event"))
			return false;
	}
	if (IsWord("once"))
	{
		b.bOnce = true;
		if (!Next())
			return false;
	}
	if (!b.bSignal)
	{
		if (Is("(") && !Params(b.params))
			return false;
		bool bGot;
		if (!Accept("->", bGot))
			return false;
		if (bGot && !ReadName(b.returnType, "the type of the answer"))
			return false;
	}
	if (!Body(b.body))
		return false;
	cog.blocks.push_back(std::move(b));
	cog.blocks.back().endLine = m_tokLine;
	return true;
}

bool Parser::Fn(Cog& cog)
{
	Block b;
	b.bFn = true;
	b.line = m_tokLine;
	if (!Next() || !ReadName(b.name, "a function"))
		return false;
	if (!Params(b.params))
		return false;
	bool bGot;
	if (!Accept("->", bGot))
		return false;
	if (bGot && !ReadName(b.returnType, "the type of the answer"))
		return false;
	if (!Body(b.body))
		return false;
	cog.blocks.push_back(std::move(b));
	return true;
}

bool Parser::Body(std::vector<Stmt>& out)
{
	m_body++;
	if (!Expect("{", "before a body"))
		return false;
	while (!Is("}"))
	{
		if (m_tok == Tok::End)
			return Fail(m_tokLine, "a `{` is not closed");
		if (!Statement(out))
			return false;
	}
	m_body--;
	return Next();
}

// A branch: one statement, a block being one. An empty one (`;`) stays empty.
bool Parser::Sub(std::vector<Stmt>& out)
{
	return Statement(out);
}

// Target of `affect`: a name with optional `[index]` / `.member`, a string
// literal, or a parenthesised expression `(expr)`. Deliberately does not parse
// a bare call `name(...)` so `affect kyle (insert) { }` reads `(insert)` as
// the affect mode rather than a call argument.
bool Parser::AffectTarget(Expr& out)
{
	out = Expr();
	out.line = m_tokLine;
	if (Is("("))
	{
		if (!Next())
			return false;
		if (++m_depth > kMaxDepth)
			return Fail(out.line, "expressions nested deeper than %d", kMaxDepth);
		if (!Expression(out) || !Expect(")", "after an affect target"))
			return false;
		m_depth--;
		return true;
	}
	if (m_tok == Tok::String)
	{
		out.kind = Expr::Kind::String;
		out.text = m_text;
		return Next();
	}
	if (m_tok != Tok::Word)
		return Fail(m_tokLine, "an affect target expected, got `%s`", Shown());
	out.kind = Expr::Kind::Name;
	out.text = m_text;
	if (!Next())
		return false;
	for (int chain = 0;; chain++)
	{
		if (chain >= kMaxChain)
			return Fail(m_tokLine, "an expression of more than %d terms", kMaxChain);
		if (Is("["))
		{
			Expr e;
			e.kind = Expr::Kind::Index;
			e.line = m_tokLine;
			Expr index;
			if (!Next() || !Expression(index) || !Expect("]", "after an index"))
				return false;
			e.kids.push_back(std::move(out));
			e.kids.push_back(std::move(index));
			out = std::move(e);
		}
		else if (Is("."))
		{
			if (out.kind != Expr::Kind::Name)
				return Fail(m_tokLine, "`.` follows a name");
			if (!Next() || m_tok != Tok::Word)
				return m_err.empty() ? Fail(m_tokLine, "a name follows `.`") : false;
			out.kind = Expr::Kind::Member;
			out.text += "." + m_text;
			if (!Next())
				return false;
		}
		else
			return true;
	}
}

bool Parser::Statement(std::vector<Stmt>& out)
{
	struct Guard
	{
		int& d;
		explicit Guard(int& depth) : d(depth)
		{
			d++;
		}
		~Guard()
		{
			d--;
		}
	} guard(m_depth);
	if (m_depth > kMaxDepth)
		return Fail(m_tokLine, "statements nested deeper than %d", kMaxDepth);

	Stmt s;
	s.line = m_tokLine;
	if (Is(";"))
		return Next(); // an empty statement: nothing
	if (Is("{"))
	{
		s.kind = Stmt::Kind::Block;
		if (!Body(s.body))
			return false;
		out.push_back(std::move(s));
		return true;
	}
	if (IsWord("if"))
	{
		Expr cond;
		s.kind = Stmt::Kind::If;
		if (!Next() || !Expect("(", "after `if`") || !Expression(cond) || !Expect(")", "after the condition"))
			return false;
		s.exprs.push_back(std::move(cond));
		if (!Sub(s.body))
			return false;
		if (IsWord("else"))
		{
			s.bElse = true;
			if (!Next() || !Sub(s.elseBody))
				return false;
		}
		out.push_back(std::move(s));
		return true;
	}
	if (IsWord("while"))
	{
		Expr cond;
		s.kind = Stmt::Kind::While;
		if (!Next() || !Expect("(", "after `while`") || !Expression(cond) || !Expect(")", "after the condition"))
			return false;
		s.exprs.push_back(std::move(cond));
		if (!Sub(s.body))
			return false;
		out.push_back(std::move(s));
		return true;
	}
	if (IsWord("loop") && (PeekChar() == '{' || PeekChar() == '('))
	{
		s.kind = Stmt::Kind::Loop;
		if (!Next())
			return false;
		if (Is("("))
		{
			Expr count;
			if (!Next() || !Expression(count) || !Expect(")", "after a loop count"))
				return false;
			s.exprs.push_back(std::move(count));
		}
		if (!Body(s.body))
			return false;
		out.push_back(std::move(s));
		return true;
	}
	if (IsWord("task"))
	{
		s.kind = Stmt::Kind::Task;
		if (!Next() || !ReadName(s.name, "a task name"))
			return false;
		if (!Body(s.body))
			return false;
		out.push_back(std::move(s));
		return true;
	}
	if (IsWord("affect"))
	{
		Expr target;
		s.kind = Stmt::Kind::Affect;
		if (!Next() || !AffectTarget(target))
			return false;
		s.exprs.push_back(std::move(target));
		if (Is("("))
		{
			if (!Next())
				return false;
			if (IsWord("insert"))
				s.affectMode = Stmt::AffectMode::Insert;
			else if (IsWord("flush"))
				s.affectMode = Stmt::AffectMode::Flush;
			else
				return Fail(m_tokLine, "affect mode must be `insert` or `flush`, got `%s`", Shown());
			if (!Next() || !Expect(")", "after an affect mode"))
				return false;
		}
		if (!Body(s.body))
			return false;
		out.push_back(std::move(s));
		return true;
	}
	if (IsWord("return"))
	{
		s.kind = Stmt::Kind::Return;
		if (!Next())
			return false;
		if (!Is(";"))
		{
			Expr value;
			if (!Expression(value))
				return false;
			s.exprs.push_back(std::move(value));
		}
		if (!Expect(";", "after `return`"))
			return false;
		out.push_back(std::move(s));
		return true;
	}
	if (IsWord("local"))
	{
		Expr value;
		s.kind = Stmt::Kind::Local;
		if (!Next() || !ReadName(s.name, "a name") || !Expect("=", "after a local: it has a value") ||
			!Expression(value) || !Expect(";", "after a local"))
			return false;
		s.exprs.push_back(std::move(value));
		out.push_back(std::move(s));
		return true;
	}
	if (IsWord("param") || IsWord("state") || IsWord("const") || IsWord("message"))
		return Fail(m_tokLine, "`%s` stands at the top of a cog, not inside `on` or `fn`", m_text.c_str());
	for (const char* pWord : {"for", "goto", "stop", "do", "call", "break", "continue", "else"})
		if (IsWord(pWord))
			return Fail(m_tokLine, "`%s` is not in the language", pWord);
	if (m_tok == Tok::Word)
	{
		// `key: value` is the one mistake the expression below would call
		// something else.
		const char* p = m_p;
		while (p < m_pEnd && (*p == ' ' || *p == '\t'))
			p++;
		if (p < m_pEnd && *p == ':')
			return Fail(m_tokLine, "`%s: ...`: `key: value` stands only in a block of attributes", m_text.c_str());
	}
	Expr e;
	if (!Expression(e))
		return false;
	if (!Expect(";", "after a statement"))
		return false;
	s.exprs.push_back(std::move(e));
	out.push_back(std::move(s));
	return true;
}

bool Parser::Expression(Expr& out)
{
	if (!AssignExpr(out))
		return false;
	for (int chain = 0; Is(","); chain++)
	{
		if (chain >= kMaxChain)
			return Fail(m_tokLine, "an expression of more than %d terms", kMaxChain);
		Expr e;
		e.kind = Expr::Kind::Comma;
		e.line = m_tokLine;
		Expr right;
		if (!Next() || !AssignExpr(right))
			return false;
		e.kids.push_back(std::move(out));
		e.kids.push_back(std::move(right));
		out = std::move(e);
	}
	return true;
}

bool Parser::AssignExpr(Expr& out)
{
	if (!OrExpr(out))
		return false;
	if (!Is("="))
		return true;
	if (out.kind != Expr::Kind::Name && out.kind != Expr::Kind::Index)
		return Fail(m_tokLine, "only a name or an element is assigned to");
	if (++m_depth > kMaxDepth)
		return Fail(m_tokLine, "expressions nested deeper than %d", kMaxDepth);
	Expr e;
	e.kind = Expr::Kind::Assign;
	e.line = m_tokLine;
	Expr right;
	if (!Next() || !AssignExpr(right))
		return false;
	m_depth--;
	e.kids.push_back(std::move(out));
	e.kids.push_back(std::move(right));
	out = std::move(e);
	return true;
}

namespace
{
Expr MakeBinary(const std::string& op, int line, Expr&& left, Expr&& right)
{
	Expr e;
	e.kind = Expr::Kind::Binary;
	e.text = op;
	e.line = line;
	e.kids.push_back(std::move(left));
	e.kids.push_back(std::move(right));
	return e;
}
} // namespace

#define DF3_BINARY_LEVEL(NAME, LOWER, TEST)                                                                            \
	bool Parser::NAME(Expr& out)                                                                                       \
	{                                                                                                                  \
		if (!LOWER(out))                                                                                               \
			return false;                                                                                              \
		for (int chain = 0; TEST; chain++)                                                                             \
		{                                                                                                              \
			if (chain >= kMaxChain)                                                                                    \
				return Fail(m_tokLine, "an expression of more than %d terms", kMaxChain);                              \
			const std::string op = m_text;                                                                             \
			const int line = m_tokLine;                                                                                \
			Expr right;                                                                                                \
			if (!Next() || !LOWER(right))                                                                              \
				return false;                                                                                          \
			out = MakeBinary(op, line, std::move(out), std::move(right));                                              \
		}                                                                                                              \
		return true;                                                                                                   \
	}

DF3_BINARY_LEVEL(OrExpr, AndExpr, Is("||"))
DF3_BINARY_LEVEL(AndExpr, EqExpr, Is("&&"))
DF3_BINARY_LEVEL(EqExpr, RelExpr, Is("==") || Is("!="))
DF3_BINARY_LEVEL(RelExpr, AddExpr, Is("<") || Is(">") || Is("<=") || Is(">="))
DF3_BINARY_LEVEL(AddExpr, MulExpr, Is("+") || Is("-"))
DF3_BINARY_LEVEL(MulExpr, UnaryExpr, Is("*") || Is("/") || Is("%"))
#undef DF3_BINARY_LEVEL

bool Parser::UnaryExpr(Expr& out)
{
	if (!Is("-") && !Is("!"))
		return Postfix(out);
	if (++m_depth > kMaxDepth)
		return Fail(m_tokLine, "expressions nested deeper than %d", kMaxDepth);
	Expr e;
	e.kind = Expr::Kind::Unary;
	e.text = m_text;
	e.line = m_tokLine;
	Expr operand;
	if (!Next() || !UnaryExpr(operand))
		return false;
	m_depth--;
	e.kids.push_back(std::move(operand));
	out = std::move(e);
	return true;
}

bool Parser::Postfix(Expr& out)
{
	if (!Primary(out))
		return false;
	for (int chain = 0;; chain++)
	{
		if (chain >= kMaxChain)
			return Fail(m_tokLine, "an expression of more than %d terms", kMaxChain);
		if (Is("["))
		{
			Expr e;
			e.kind = Expr::Kind::Index;
			e.line = m_tokLine;
			Expr index;
			if (!Next() || !Expression(index) || !Expect("]", "after an index"))
				return false;
			e.kids.push_back(std::move(out));
			e.kids.push_back(std::move(index));
			out = std::move(e);
		}
		else if (Is("."))
		{
			if (out.kind != Expr::Kind::Name)
				return Fail(m_tokLine, "`.` follows a name");
			if (!Next() || m_tok != Tok::Word)
				return m_err.empty() ? Fail(m_tokLine, "a name follows `.`") : false;
			out.kind = Expr::Kind::Member;
			out.text += "." + m_text;
			if (!Next())
				return false;
		}
		else
			return true;
	}
}

// `(1, 2, 3)` of three number literals is a vector, any other `( )` a group.
bool Parser::VectorOrParen(Expr& out)
{
	const int line = m_tokLine;
	if (!Next())
		return false;
	if (++m_depth > kMaxDepth)
		return Fail(line, "expressions nested deeper than %d", kMaxDepth);
	Expr e;
	if (!Expression(e) || !Expect(")", "to close a `(`"))
		return false;
	m_depth--;
	// `,` is left associative: ((a, b), c).
	const auto number = [](const Expr& n, std::string& text)
	{
		const Expr* p = &n;
		bool bMinus = false;
		if (p->kind == Expr::Kind::Unary && p->text == "-")
		{
			bMinus = true;
			p = &p->kids[0];
		}
		if (p->kind != Expr::Kind::Int && p->kind != Expr::Kind::Float)
			return false;
		text = (bMinus ? "-" : "") + p->text;
		return true;
	};
	if (e.kind == Expr::Kind::Comma && e.kids[0].kind == Expr::Kind::Comma)
	{
		std::string a, b, c;
		if (number(e.kids[0].kids[0], a) && number(e.kids[0].kids[1], b) && number(e.kids[1], c))
		{
			out = Expr();
			out.kind = Expr::Kind::Vector;
			out.line = line;
			out.vec = {a, b, c};
			return true;
		}
	}
	out = std::move(e);
	return true;
}

bool Parser::Primary(Expr& out)
{
	out = Expr();
	out.line = m_tokLine;
	if (Is("("))
		return VectorOrParen(out);
	if (Is("["))
	{
		out.kind = Expr::Kind::List;
		if (!Next())
			return false;
		if (++m_depth > kMaxDepth)
			return Fail(out.line, "expressions nested deeper than %d", kMaxDepth);
		while (!Is("]"))
		{
			Expr item;
			if (!AssignExpr(item))
				return false;
			out.kids.push_back(std::move(item));
			bool bComma;
			if (!Accept(",", bComma))
				return false;
			if (!bComma && !Is("]"))
				return Fail(m_tokLine, "`,` or `]` expected, got `%s`", Shown());
		}
		m_depth--;
		return Next();
	}
	if (m_tok == Tok::Int || m_tok == Tok::Float || m_tok == Tok::String)
	{
		out.kind = m_tok == Tok::Int ? Expr::Kind::Int : m_tok == Tok::Float ? Expr::Kind::Float : Expr::Kind::String;
		out.text = m_text;
		return Next();
	}
	if (m_tok != Tok::Word)
		return Fail(m_tokLine, "an expression expected, got `%s`", Shown());
	out.kind = Expr::Kind::Name;
	out.text = m_text;
	if (!Next())
		return false;
	if (!Is("("))
		return true;
	out.kind = Expr::Kind::Call;
	if (!Next())
		return false;
	if (++m_depth > kMaxDepth)
		return Fail(out.line, "expressions nested deeper than %d", kMaxDepth);
	while (!Is(")"))
	{
		Expr arg;
		if (!AssignExpr(arg))
			return false;
		out.kids.push_back(std::move(arg));
		bool bComma;
		if (!Accept(",", bComma))
			return false;
		if (!bComma && !Is(")"))
			return Fail(m_tokLine, "`,` or `)` expected, got `%s`", Shown());
	}
	m_depth--;
	return Next();
}

bool CallsSuper(const std::vector<Stmt>& body);

bool ExprCallsSuper(const Expr& e)
{
	if (e.kind == Expr::Kind::Call && e.text == "super")
		return true;
	for (const Expr& k : e.kids)
		if (ExprCallsSuper(k))
			return true;
	return false;
}

bool CallsSuper(const std::vector<Stmt>& body)
{
	for (const Stmt& s : body)
	{
		for (const Expr& e : s.exprs)
			if (ExprCallsSuper(e))
				return true;
		if (CallsSuper(s.body) || CallsSuper(s.elseBody))
			return true;
	}
	return false;
}

// A cog with its parent's parts first: an own param replaces the default in
// its place, an own handler the parent's, which stays for super() if asked.
bool ResolveCog(std::vector<Cog>& cogs, size_t i, std::vector<int>& state, std::string& err)
{
	if (state[i] == 2)
		return true;
	Cog& cog = cogs[i];
	if (state[i] == 1)
	{
		err = cog.file + ":" + std::to_string(cog.extendsLine) + ": @extend cycle through `" + cog.name + "`";
		return false;
	}
	state[i] = 1;
	if (!cog.extends.empty())
	{
		size_t base = cogs.size();
		for (size_t j = 0; j < cogs.size(); j++)
			if (cogs[j].name == cog.extends)
				base = j;
		if (base == cogs.size())
		{
			err = cog.file + ":" + std::to_string(cog.extendsLine) + ": @extend of `" + cog.extends +
				  "`: no such cog here";
			return false;
		}
		if (!ResolveCog(cogs, base, state, err))
			return false;
		const Cog& parent = cogs[base];
		std::vector<Decl> decls = parent.decls;
		for (Decl& d : cog.decls)
		{
			bool bHave = false;
			for (Decl& have : decls)
				if (have.name == d.name && have.kind == d.kind)
				{
					if (d.kind != Decl::Kind::Param)
					{
						err = cog.file + ":" + std::to_string(d.line) + ": `" + d.name +
							  "`: @extend overrides params and handlers";
						return false;
					}
					const std::vector<Attr> attrs = have.attrs;
					have = d;
					if (have.attrs.empty())
						have.attrs = attrs;
					have.bExtended = true;
					bHave = true;
				}
			if (!bHave)
				decls.push_back(d);
		}
		std::vector<Block> blocks;
		for (const Block& b : parent.blocks)
		{
			const Block* pOwn = nullptr;
			for (const Block& own : cog.blocks)
				if (own.bFn == b.bFn && own.bSignal == b.bSignal && own.name == b.name)
					pOwn = &own;
			if (!pOwn)
				blocks.push_back(b);
			else if (CallsSuper(pOwn->body))
			{
				blocks.push_back(b);
				blocks.back().bSuper = true;
			}
		}
		for (const Block& own : cog.blocks)
			blocks.push_back(own);
		if (!cog.bFlags)
		{
			cog.flags = parent.flags;
			cog.bFlags = parent.bFlags;
		}
		cog.decls = std::move(decls);
		cog.blocks = std::move(blocks);
	}
	state[i] = 2;
	return true;
}

bool LoadInto(const std::string& path, const std::string& from, const ReadFn& read, Script& out,
			  std::vector<std::string>& seen, std::string& err)
{
	for (const std::string& p : seen)
		if (p == path)
			return true;
	seen.push_back(path);
	if (seen.size() > 64)
	{
		err = from + ": more than 64 files of @include";
		return false;
	}
	std::string text;
	if (!read(path, text, err))
	{
		if (err.empty())
			err = from + ": cannot read `" + path + "`";
		return false;
	}
	Script one;
	if (!ParseScript(text.data(), text.size(), path, one, err))
		return false;
	for (size_t i = 0; i < one.includes.size(); i++)
		if (!LoadInto(one.includes[i], path + ":" + std::to_string(one.includeLines[i]), read, out, seen, err))
			return false;
	for (Cog& cog : one.cogs)
	{
		for (const Cog& have : out.cogs)
			if (have.name == cog.name)
			{
				err = path + ":" + std::to_string(cog.line) + ": cog `" + cog.name + "` is also in " + have.file;
				return false;
			}
		out.cogs.push_back(std::move(cog));
	}
	return true;
}
} // namespace

bool ParseScript(const char* pText, size_t len, const std::string& path, Script& out, std::string& err)
{
	File file;
	if (!Parse(pText, len, path, file, err))
		return false;
	if (file.kind != Kind::Script)
	{
		err = path + ":2: a script is `@kind script`";
		return false;
	}
	out = Script();
	out.path = path;
	Parser parser(pText + file.bodyOffset, len - file.bodyOffset, file.bodyLine, path, err);
	return parser.Run(out);
}

bool LoadScript(const std::string& path, const ReadFn& read, Script& out, std::string& err)
{
	out = Script();
	out.path = path;
	std::vector<std::string> seen;
	if (!LoadInto(path, path, read, out, seen, err))
		return false;
	std::vector<int> state(out.cogs.size(), 0);
	for (size_t i = 0; i < out.cogs.size(); i++)
		if (!ResolveCog(out.cogs, i, state, err))
			return false;
	return true;
}
} // namespace dfscript
