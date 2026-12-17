/*
===========================================================================
Copyright (C) 2026 DF2 Engine contributors
Copyright (C) 2026 DF3 Engine contributors

Ported from DF2 Engine's src/core/dfscript.cpp (FMT-141) to DF3 Engine (FMT-14).
DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "dfscript.h"

#include <cerrno>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace dfscript
{
namespace
{
// Nesting deeper than this is not a description; a bound keeps a hostile
// file from running the recursion off the stack.
constexpr int kMaxDepth = 32;

std::string Format(const char* pFormat, va_list args)
{
	char aMsg[512];
	vsnprintf(aMsg, sizeof(aMsg), pFormat, args);
	return aMsg;
}

bool FailAt(std::string& err, const std::string& file, int line, const char* pFormat, ...)
{
	va_list args;
	va_start(args, pFormat);
	err = file + ":" + std::to_string(line) + ": " + Format(pFormat, args);
	va_end(args);
	return false;
}

bool IsNameChar(char c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '.' ||
		   c == '-';
}

Node* FindKid(std::vector<Node>& kids, const std::string& name)
{
	for (Node& n : kids)
		if (n.name == name)
			return &n;
	return nullptr;
}

class Parser
{
public:
	Parser(const char* pText, size_t len, const std::string& path, std::string& err)
		: m_p(pText), m_pEnd(pText + len), m_path(path), m_err(err)
	{
	}

	bool Run(File& out);

private:
	const char* m_p;
	const char* m_pEnd;
	int m_line = 1;
	Kind m_kind = Kind::Data;
	const std::string& m_path;
	std::string& m_err;

	bool Fail(int line, const char* pFormat, ...)
	{
		va_list args;
		va_start(args, pFormat);
		m_err = m_path + ":" + std::to_string(line) + ": " + Format(pFormat, args);
		va_end(args);
		return false;
	}
	bool Eof() const
	{
		return m_p >= m_pEnd;
	}
	char Peek() const
	{
		return Eof() ? 0 : *m_p;
	}

	// Blanks and a comment, not the end of the line.
	void SkipBlank()
	{
		while (!Eof() && (*m_p == ' ' || *m_p == '\t' || *m_p == '\r'))
			m_p++;
		if (Peek() == '#')
			while (!Eof() && *m_p != '\n')
				m_p++;
	}
	// Blanks, comments and line ends.
	void SkipAll()
	{
		for (;;)
		{
			SkipBlank();
			if (Peek() != '\n')
				return;
			m_p++;
			m_line++;
		}
	}
	std::string ReadName()
	{
		const char* pStart = m_p;
		if (Peek() == '%')
			m_p++;
		while (!Eof() && IsNameChar(*m_p))
			m_p++;
		return std::string(pStart, m_p);
	}
	// The rest of the line, up to a comment, trimmed.
	std::string ReadRest()
	{
		const char* pStart = m_p;
		while (!Eof() && *m_p != '\n' && *m_p != '#')
			m_p++;
		const char* pStop = m_p;
		while (pStop > pStart && (pStop[-1] == ' ' || pStop[-1] == '\t' || pStop[-1] == '\r'))
			pStop--;
		return std::string(pStart, pStop);
	}

	bool Header(File& out);
	bool EndOfStatement(const std::string& what);
	bool Text(const std::string& key, const char* pStops, std::string& out);
	bool Value(Node& node);
	bool Statements(std::vector<Node>& kids, Node* pOwner, int depth);
	bool Directive(std::vector<Node>& kids, Node* pOwner, File* pFile, int depth);
};

bool Parser::EndOfStatement(const std::string& what)
{
	SkipBlank();
	const char c = Peek();
	if (c == 0 || c == '\n' || c == ';' || c == '}')
		return true;
	return Fail(m_line, "`%c` after %s: one statement a line, or `;` between them", c, what.c_str());
}

// One line each, the first two of the file.
bool Parser::Header(File& out)
{
	static const char* const apWant[2] = {"@version ", "@kind "};
	for (int i = 0; i < 2; i++)
	{
		if (m_line != i + 1 || (size_t)(m_pEnd - m_p) < strlen(apWant[i]) ||
			strncmp(m_p, apWant[i], strlen(apWant[i])) != 0)
			return Fail(m_line, "line %d of a .dfscript is `%s<...>`", i + 1, apWant[i]);
		m_p += strlen(apWant[i]);
		SkipBlank();
		const std::string arg = ReadRest();
		if (i == 0)
		{
			if (arg == "1")
				out.version = 1;
			else if (arg == "2")
				out.version = 2;
			else
				return Fail(m_line, "@version `%s`: this reader knows versions 1 and 2", arg.c_str());
		}
		else if (arg == "data")
		{
			if (out.version != 1)
				return Fail(m_line, "@kind data requires @version 1");
			out.kind = Kind::Data;
		}
		else if (arg == "script")
		{
			if (out.version != 1)
				return Fail(m_line, "@kind script requires @version 1");
			out.kind = Kind::Script;
		}
		else if (arg == "dfm")
		{
			if (out.version != 2)
				return Fail(m_line, "@kind dfm requires @version 2");
			out.kind = Kind::Dfm;
		}
		else if (arg == "music")
		{
			if (out.version != 1)
				return Fail(m_line, "@kind music requires @version 1");
			out.kind = Kind::Music;
		}
		else
			return Fail(m_line, "@kind `%s` is not data, script, dfm or music", arg.c_str());
		SkipBlank();
		if (Peek() != '\n' && !Eof())
			return Fail(m_line, "the header line holds one directive");
		if (!Eof())
		{
			m_p++;
			m_line++;
		}
	}
	return true;
}

// Words up to a stop character, blanks inside collapsed to one.
bool Parser::Text(const std::string& key, const char* pStops, std::string& out)
{
	out.clear();
	bool bBlank = false;
	while (!Eof() && !strchr(pStops, *m_p) && *m_p != '\n' && *m_p != '#')
	{
		const char c = *m_p++;
		if (c == '{' || c == '(' || c == ')')
			return Fail(m_line, "`%s`: `%c` inside a value", key.c_str(), c);
		if (c == ' ' || c == '\t' || c == '\r')
			bBlank = !out.empty();
		else
		{
			if (bBlank)
				out += ' ';
			bBlank = false;
			out += c;
		}
	}
	if (out.empty())
		return Fail(m_line, "`%s`: an empty value", key.c_str());
	return true;
}

// `item, item, (x, y, z)`; a line may break after a comma.
bool Parser::Value(Node& node)
{
	for (;;)
	{
		Item item;
		SkipBlank();
		if (Peek() == '(')
		{
			m_p++;
			item.bVector = true;
			for (;;)
			{
				std::string part;
				SkipAll();
				if (!Text(node.name, ",)", part))
					return false;
				item.vec.push_back(part);
				if (Peek() == ')')
				{
					m_p++;
					break;
				}
				if (Peek() != ',')
					return Fail(m_line, "`%s`: a vector closes with `)` on its line", node.name.c_str());
				m_p++;
			}
		}
		else if (!Text(node.name, ",;}", item.text))
			return false;
		node.items.push_back(item);
		SkipBlank();
		if (Peek() != ',')
			return true;
		m_p++;
		SkipAll();
	}
}

bool Parser::Directive(std::vector<Node>& kids, Node* pOwner, File* pFile, int depth)
{
	const int line = m_line;
	m_p++;
	const std::string word = ReadName();
	SkipBlank();
	if (word == "include")
	{
		if (pOwner || !pFile || !pFile->sections.empty())
			return Fail(line, "@include comes after the header, before the first section");
		const std::string path = ReadRest();
		if (path.empty() || path.find(' ') != std::string::npos)
			return Fail(line, "@include takes one path from the data root");
		pFile->includes.push_back(path);
		pFile->includeLines.push_back(line);
		return true;
	}
	if (word == "extend")
	{
		const int minDepth = (m_kind == Kind::Dfm || m_kind == Kind::Music) ? 1 : 2;
		if (!pOwner || depth < minDepth)
			return Fail(line, "@extend is in an object's block, not at the top or in a section");
		if (!kids.empty() || !pOwner->extends.empty())
			return Fail(line, "@extend is the first line of its block, and once");
		const std::string name = ReadName();
		if (name.empty() || name == "%")
			return Fail(line, "@extend takes a block name");
		if (name == pOwner->name)
			return Fail(line, "`%s` extends itself", name.c_str());
		pOwner->extends = name;
		pOwner->extendsLine = line;
		return EndOfStatement("@extend " + name);
	}
	if (word == "version" || word == "kind")
		return Fail(line, "@%s is line %d of the file and nowhere else", word.c_str(), word == "version" ? 1 : 2);
	return Fail(line, "`@%s` is not a directive (include, extend)", word.c_str());
}

bool Parser::Statements(std::vector<Node>& kids, Node* pOwner, int depth)
{
	if (depth > kMaxDepth)
		return Fail(m_line, "blocks nested deeper than %d", kMaxDepth);
	for (;;)
	{
		SkipAll();
		if (Eof())
		{
			if (pOwner)
				return Fail(pOwner->line, "block `%s` opened here is not closed", pOwner->name.c_str());
			return true;
		}
		const char c = *m_p;
		if (c == '}')
		{
			if (!pOwner)
				return Fail(m_line, "`}` with no block open");
			m_p++;
			return true;
		}
		if (c == ';')
		{
			if (!pOwner)
				return Fail(m_line, "`;` outside a block");
			m_p++;
			continue;
		}
		if (c == '@')
		{
			if (!Directive(kids, pOwner, nullptr, depth))
				return false;
			continue;
		}

		Node node;
		node.file = m_path;
		node.line = m_line;
		node.name = ReadName();
		if (node.name.empty() || node.name == "%")
			return Fail(m_line, "`%c` where a name starts", c);
		if (Node* pPrev = FindKid(kids, node.name))
			return Fail(m_line, "`%s` a second time on one level (first at line %d)", node.name.c_str(), pPrev->line);
		SkipBlank();
		if (Peek() == '{')
		{
			if (!pOwner && node.IsBase() && m_kind != Kind::Dfm && m_kind != Kind::Music)
				return Fail(m_line, "a section is not a base block: `%s`", node.name.c_str());
			m_p++;
			node.bBlock = true;
			if (!Statements(node.kids, &node, depth + 1))
				return false;
		}
		else if (Peek() == ':')
		{
			if (!pOwner)
				return Fail(m_line, "`%s:` outside a block: the top level holds sections", node.name.c_str());
			if (node.IsBase())
				return Fail(m_line, "`%s`: only a block is a base", node.name.c_str());
			m_p++;
			if (!Value(node))
				return false;
		}
		else
			return Fail(m_line, "`%s` takes `:` and a value, or `{`", node.name.c_str());
		kids.push_back(node);
		if (!EndOfStatement("`" + node.name + "`"))
			return false;
	}
}

bool Parser::Run(File& out)
{
	out = File();
	out.path = m_path;
	if (memchr(m_p, 0, (size_t)(m_pEnd - m_p)))
		return Fail(1, "a NUL byte: not text");
	const char* pStart = m_p;
	if (!Header(out))
		return false;
	m_kind = out.kind;
	if (out.kind == Kind::Script)
	{
		out.bodyOffset = (size_t)(m_p - pStart);
		out.bodyLine = m_line;
		return true;
	}
	// The top level: @include first, then sections.
	for (;;)
	{
		SkipAll();
		if (Peek() != '@')
			break;
		if (!Directive(out.sections, nullptr, &out, 0))
			return false;
	}
	return Statements(out.sections, nullptr, 0);
}

// The kids of a block with the parent's first: an own key replaces the
// parent's in its place, a new one comes after.
bool ResolveOne(std::vector<Node>& kids, size_t i, std::vector<int>& state,
                const std::vector<Node>* topLevel, std::string& err)
{
	if (state[i] == 2)
		return true;
	Node& node = kids[i];
	if (state[i] == 1)
		return FailAt(err, node.file, node.extendsLine, "@extend cycle through `%s`", node.name.c_str());
	state[i] = 1;
	size_t parent = kids.size();
	for (size_t j = 0; j < kids.size(); j++)
		if (kids[j].name == node.extends)
			parent = j;

	const Node* pParentNode = nullptr;
	if (parent < kids.size())
	{
		if (!kids[parent].bBlock)
			return FailAt(err, node.file, node.extendsLine, "@extend `%s`: a value, not a block", node.extends.c_str());
		if (!kids[parent].extends.empty() && !ResolveOne(kids, parent, state, topLevel, err))
			return false;
		pParentNode = &kids[parent];
	}
	else if (topLevel && topLevel != &kids)
	{
		// Allow nested blocks (e.g. `cue { stingers { @extend %common_stingers } }`)
		// to inherit from already-resolved top-level %base blocks.
		for (const Node& top : *topLevel)
		{
			if (top.name == node.extends && top.bBlock && top.IsBase())
			{
				pParentNode = &top;
				break;
			}
		}
	}

	if (!pParentNode)
		return FailAt(err, node.file, node.extendsLine, "@extend `%s`: no such block beside `%s`", node.extends.c_str(),
					  node.name.c_str());
	std::vector<Node> merged = pParentNode->kids;
	for (const Node& own : kids[i].kids)
	{
		if (Node* pSame = FindKid(merged, own.name))
			*pSame = own;
		else
			merged.push_back(own);
	}
	kids[i].kids = merged;
	state[i] = 2;
	return true;
}

bool ResolveExtendsRec(std::vector<Node>& kids, const std::vector<Node>* topLevel, std::string& err)
{
	// Resolve extends at this level first so top-level %base blocks are ready
	// before child blocks (such as cue.stingers) extend them.
	std::vector<int> state(kids.size(), 0);
	for (size_t i = 0; i < kids.size(); i++)
		if (!kids[i].extends.empty() && !ResolveOne(kids, i, state, topLevel, err))
			return false;
	for (Node& k : kids)
		if (k.bBlock && !ResolveExtendsRec(k.kids, topLevel, err))
			return false;
	return true;
}
} // namespace

const Node* Node::Kid(const std::string& n) const
{
	for (const Node& k : kids)
		if (k.name == n)
			return &k;
	return nullptr;
}

std::string Node::Where() const
{
	return file + ":" + std::to_string(line);
}

const Node* Doc::Section(const std::string& n) const
{
	for (const Node& s : sections)
		if (s.name == n)
			return &s;
	return nullptr;
}

bool Parse(const char* pText, size_t len, const std::string& path, File& out, std::string& err)
{
	Parser parser(pText ? pText : "", pText ? len : 0, path, err);
	return parser.Run(out);
}

bool ResolveExtends(std::vector<Node>& kids, std::string& err)
{
	return ResolveExtendsRec(kids, &kids, err);
}

namespace
{
bool LoadFile(const std::string& path, const std::string& from, const ReadFn& read, Doc& out, std::string& err)
{
	for (const std::string& f : out.files)
		if (f == path)
		{
			err = from + ": `" + path + "` is already loaded: a file comes in once";
			return false;
		}
	out.files.push_back(path);
	std::string text;
	if (!read(path, text, err))
	{
		if (err.empty())
			err = from + ": cannot read `" + path + "`";
		return false;
	}
	File file;
	if (!Parse(text.data(), text.size(), path, file, err))
		return false;
	if (file.kind != Kind::Data && file.kind != Kind::Dfm && file.kind != Kind::Music)
		return FailAt(err, path, 2, "@kind script: expected data, dfm or music");
	for (size_t i = 0; i < file.includes.size(); i++)
		if (!LoadFile(file.includes[i], path + ":" + std::to_string(file.includeLines[i]), read, out, err))
			return false;
	for (Node& section : file.sections)
	{
		Node* pHave = FindKid(out.sections, section.name);
		if (!pHave)
		{
			out.sections.push_back(section);
			continue;
		}
		if (file.kind == Kind::Dfm)
			return FailAt(err, section.file, section.line, "`%s` is already defined at %s",
						  section.name.c_str(), pHave->Where().c_str());
		for (Node& obj : section.kids)
		{
			if (const Node* pPrev = FindKid(pHave->kids, obj.name))
				return FailAt(err, obj.file, obj.line, "`%s` in `%s` is taken at %s", obj.name.c_str(),
							  section.name.c_str(), pPrev->Where().c_str());
			pHave->kids.push_back(obj);
		}
	}
	return true;
}
} // namespace

bool Load(const std::vector<std::string>& paths, const ReadFn& read, Doc& out, std::string& err)
{
	out = Doc();
	for (const std::string& p : paths)
		if (!LoadFile(p, "(start)", read, out, err))
			return false;
	if (!ResolveExtends(out.sections, err))
		return false;
	return true;
}

const Node* FindObject(const Doc& doc, const std::string& section, const std::string& name, bool bAllowBase,
					   const std::string& where, std::string& err)
{
	const Node* pSection = doc.Section(section);
	const Node* pObj = pSection ? pSection->Kid(name) : nullptr;
	if (!pObj)
	{
		err = where + ": no `" + name + "` in `" + section + "`";
		return nullptr;
	}
	if (pObj->IsBase() && !bAllowBase)
	{
		err = where + ": `" + name + "` is a base block: only @extend takes it";
		return nullptr;
	}
	return pObj;
}

bool CheckKeys(const Node& block, const std::vector<std::string>& allowed, std::string& err)
{
	for (const Node& k : block.kids)
	{
		bool bKnown = false;
		for (const std::string& a : allowed)
			bKnown = bKnown || a == k.name;
		if (!bKnown)
			return FailAt(err, k.file, k.line, "`%s` is not a key of `%s`", k.name.c_str(), block.name.c_str());
	}
	return true;
}

bool Difficulties(const Doc& doc, std::vector<std::string>& out, std::string& err)
{
	out.clear();
	const Node* pGame = doc.Section("game");
	const Node* pList = pGame ? pGame->Kid("difficulty") : nullptr;
	if (!pList || pList->bBlock)
	{
		err = "`game { difficulty: ... }` lists no difficulties";
		return false;
	}
	for (const Item& it : pList->items)
	{
		if (it.bVector || it.text.find(' ') != std::string::npos)
			return FailAt(err, pList->file, pList->line, "difficulty: `%s` is not a name", it.text.c_str());
		for (const std::string& d : out)
			if (d == it.text)
				return FailAt(err, pList->file, pList->line, "difficulty `%s` a second time", d.c_str());
		out.push_back(it.text);
	}
	return true;
}

const Node* Pick(const Node& key, const std::vector<std::string>& difficulties, int which, std::string& err)
{
	if (!key.bBlock)
		return &key;
	if (difficulties.empty())
	{
		FailAt(err, key.file, key.line, "`%s` has a value a difficulty, but `game` lists no difficulty",
			   key.name.c_str());
		return nullptr;
	}
	for (const Node& k : key.kids)
	{
		bool bKnown = false;
		for (const std::string& d : difficulties)
			bKnown = bKnown || d == k.name;
		if (!bKnown || k.bBlock)
		{
			FailAt(err, k.file, k.line, "`%s`: `%s` is not a difficulty", key.name.c_str(), k.name.c_str());
			return nullptr;
		}
	}
	for (const std::string& d : difficulties)
		if (!key.Kid(d))
		{
			FailAt(err, key.file, key.line, "`%s`: no value for difficulty `%s`", key.name.c_str(), d.c_str());
			return nullptr;
		}
	if (which < 0 || which >= (int)difficulties.size())
	{
		FailAt(err, key.file, key.line, "`%s`: difficulty %d of %d", key.name.c_str(), which, (int)difficulties.size());
		return nullptr;
	}
	return key.Kid(difficulties[which]);
}

namespace
{
bool One(const Node& v, std::string& err)
{
	if (v.bBlock || v.items.size() != 1 || v.items[0].bVector)
		return FailAt(err, v.file, v.line, "`%s` takes one value", v.name.c_str());
	return true;
}

bool Number(const Node& v, const std::string& text, double& out, std::string& err)
{
	char* pEnd = nullptr;
	errno = 0;
	out = strtod(text.c_str(), &pEnd);
	if (text.empty() || *pEnd || errno || !std::isfinite(out))
		return FailAt(err, v.file, v.line, "`%s`: `%s` is not a number", v.name.c_str(), text.c_str());
	return true;
}
} // namespace

bool Int(const Node& v, int& out, std::string& err)
{
	if (!One(v, err))
		return false;
	const std::string& t = v.items[0].text;
	char* pEnd = nullptr;
	errno = 0;
	const long long n = strtoll(t.c_str(), &pEnd, 10);
	if (t.empty() || *pEnd || errno || n < -2147483647LL - 1 || n > 2147483647LL)
		return FailAt(err, v.file, v.line, "`%s`: `%s` is not a whole number", v.name.c_str(), t.c_str());
	out = (int)n;
	return true;
}

bool Float(const Node& v, double& out, std::string& err)
{
	return One(v, err) && Number(v, v.items[0].text, out, err);
}

bool Bool(const Node& v, bool& out, std::string& err)
{
	if (!One(v, err))
		return false;
	if (v.items[0].text != "yes" && v.items[0].text != "no")
		return FailAt(err, v.file, v.line, "`%s`: yes or no, not `%s`", v.name.c_str(), v.items[0].text.c_str());
	out = v.items[0].text == "yes";
	return true;
}

bool Vector3(const Node& v, double out[3], std::string& err)
{
	if (v.bBlock || v.items.size() != 1 || !v.items[0].bVector || v.items[0].vec.size() != 3)
		return FailAt(err, v.file, v.line, "`%s` takes a vector (x, y, z)", v.name.c_str());
	for (int i = 0; i < 3; i++)
		if (!Number(v, v.items[0].vec[i], out[i], err))
			return false;
	return true;
}

bool Word(const Node& v, std::string& out, std::string& err)
{
	if (!One(v, err))
		return false;
	if (v.items[0].text.find(' ') != std::string::npos)
		return FailAt(err, v.file, v.line, "`%s` takes one word", v.name.c_str());
	out = v.items[0].text;
	return true;
}
} // namespace dfscript
