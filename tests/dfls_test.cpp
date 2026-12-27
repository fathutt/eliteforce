/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "asset/dfls.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace
{

int gFails = 0;

void Check(bool cond, const char* expr, int line)
{
	if (!cond)
	{
		std::fprintf(stderr, "FAIL line %d: %s\n", line, expr);
		++gFails;
	}
}

#define CHECK(x) Check((x), #x, __LINE__)

void TestBinaryRoundtripAndValidation()
{
	using namespace df3::dfls;
	Track src;
	src.durationMs = 1520;
	src.cues = {
		{ 0, Viseme::X },
		{ 120, Viseme::A },
		{ 240, Viseme::D },
		{ 510, Viseme::F },
		{ 800, Viseme::H },
		{ 1250, Viseme::X },
	};

	std::vector<uint8_t> bytes;
	std::string err;
	CHECK(Encode(src, bytes, err));
	CHECK(bytes.size() == 16u + src.cues.size() * 8u);

	Track dst;
	CHECK(Decode(bytes.data(), bytes.size(), dst, err));
	CHECK(dst.durationMs == src.durationMs);
	CHECK(dst.cues.size() == src.cues.size());
	for (size_t i = 0; i < src.cues.size(); ++i)
	{
		CHECK(dst.cues[i].timeMs == src.cues[i].timeMs);
		CHECK(dst.cues[i].viseme == src.cues[i].viseme);
	}

	// Reject bad magic.
	std::vector<uint8_t> bad = bytes;
	bad[0] = 'X';
	CHECK(!Decode(bad.data(), bad.size(), dst, err));

	// Reject bad version.
	bad = bytes;
	bad[4] = 99;
	CHECK(!Decode(bad.data(), bad.size(), dst, err));

	// Reject truncated payload.
	CHECK(!Decode(bytes.data(), bytes.size() - 4u, dst, err));

	// Reject invalid viseme ID.
	bad = bytes;
	bad[16 + 4] = 42;
	CHECK(!Decode(bad.data(), bad.size(), dst, err));

	// Reject unsorted cues.
	Track unsorted = src;
	unsorted.cues[2].timeMs = 50;
	CHECK(!Encode(unsorted, bytes, err));
}

void TestRhubarbParsers()
{
	using namespace df3::dfls;
	const char* tsv =
		"# comment\n"
		"0.00\tX\n"
		"0.15\tB\n"
		"0.32\tD\n"
		"0.60\tG\n"
		"0.95\tX\n";

	Track t;
	std::string err;
	CHECK(ParseRhubarbTsv(tsv, std::strlen(tsv), t, err));
	CHECK(t.cues.size() == 5u);
	CHECK(t.durationMs == 950u);
	CHECK(t.cues[1].timeMs == 150u && t.cues[1].viseme == Viseme::B);
	CHECK(t.cues[2].timeMs == 320u && t.cues[2].viseme == Viseme::D);

	const char* json =
		"{\n"
		"  \"metadata\": { \"soundFile\": \"kyle.wav\", \"duration\": 1.25 },\n"
		"  \"mouthCues\": [\n"
		"    { \"start\": 0.00, \"end\": 0.12, \"value\": \"X\" },\n"
		"    { \"start\": 0.12, \"end\": 0.40, \"value\": \"C\" },\n"
		"    { \"start\": 0.40, \"end\": 0.75, \"value\": \"E\" },\n"
		"    { \"start\": 0.75, \"end\": 1.25, \"value\": \"X\" }\n"
		"  ]\n"
		"}\n";

	Track j;
	CHECK(ParseRhubarbJson(json, std::strlen(json), j, err));
	CHECK(j.durationMs == 1250u);
	CHECK(j.cues.size() == 4u);
	CHECK(j.cues[1].timeMs == 120u && j.cues[1].viseme == Viseme::C);
	CHECK(j.cues[2].timeMs == 400u && j.cues[2].viseme == Viseme::E);

	// Invalid viseme rejected.
	const char* badTsv = "0.00\tZ\n";
	CHECK(!ParseRhubarbTsv(badTsv, std::strlen(badTsv), t, err));
}

void TestSmoothSamplingAndPaths()
{
	using namespace df3::dfls;
	Track t;
	t.durationMs = 1000;
	t.cues = {
		{ 0, Viseme::X },
		{ 200, Viseme::D },
		{ 500, Viseme::F },
		{ 800, Viseme::X },
	};

	// Before speech -> closed.
	Sample s0 = SampleViseme(t, 0.05f, 0.05f);
	CHECK(s0.viseme == Viseme::X);
	CHECK(s0.weight == 0.0f);
	CHECK(s0.openness < 0.01f);

	// Mid-transition X -> D at 0.225s (halfway through 50ms window).
	Sample sMid = SampleViseme(t, 0.225f, 0.05f);
	CHECK(sMid.viseme == Viseme::D);
	CHECK(sMid.prevViseme == Viseme::X);
	CHECK(std::fabs(sMid.weight - 0.5f) < 0.05f);
	CHECK(sMid.openness > 0.35f && sMid.openness < 0.65f);

	// Fully settled in D at 0.35s.
	Sample sFull = SampleViseme(t, 0.35f, 0.05f);
	CHECK(sFull.viseme == Viseme::D);
	CHECK(sFull.weight > 0.99f);
	CHECK(sFull.openness > 0.99f);

	// Path mapping (including EF1 sound/voice and sound/vox_d paths, FACE-01).
	CHECK(SoundPathToLipsyncPath("sound/chars/kyle/01kyk001.mp3") == "lipsync/chars/kyle/01kyk001.dfls");
	CHECK(SoundPathToLipsyncPath("SOUND\\Chars\\Jan\\Line02.WAV") == "lipsync/chars/jan/line02.dfls");
	CHECK(SoundPathToLipsyncPath("chars/luke/hello") == "lipsync/chars/luke/hello.dfls");
	CHECK(SoundPathToLipsyncPath("sound/voice/janeway/cin/01/captainslog1.mp3") ==
		  "lipsync/voice/janeway/cin/01/captainslog1.dfls");
	CHECK(SoundPathToLipsyncPath("sound/vox_d/dockmaster/voy8/heymunro.wav") ==
		  "lipsync/vox_d/dockmaster/voy8/heymunro.dfls");

	// Deterministic rung fallback.
	Sample fbOff = FallbackFromRung(0, 1, 100);
	CHECK(fbOff.viseme == Viseme::X && fbOff.weight == 0.0f);
	Sample fb1 = FallbackFromRung(4, 3, 250);
	Sample fb2 = FallbackFromRung(4, 3, 250);
	CHECK(fb1.viseme == fb2.viseme && fb1.weight == fb2.weight && fb1.openness > 0.4f);
}

} // namespace

int main()
{
	TestBinaryRoundtripAndValidation();
	TestRhubarbParsers();
	TestSmoothSamplingAndPaths();
	if (gFails != 0)
		return 1;
	std::puts("dfls_test: PASS");
	return 0;
}
