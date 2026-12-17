/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// Deterministic standalone driver for libFuzzer-compatible harnesses
// (AUD-08). Exercises every corpus seed verbatim, boundary truncations, and
// seeded PRNG mutations (bit/byte flips, boundary integers, slice/insert/
// splice) under ASan/UBSan in CTest without requiring clang/libFuzzer.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size);

namespace
{

struct XorShift64
{
	uint64_t state = 0xDF3F0221A1B2C3D4ULL;

	uint64_t Next()
	{
		uint64_t x = state;
		x ^= x << 13;
		x ^= x >> 7;
		x ^= x << 17;
		state = x;
		return x;
	}

	size_t Uniform(size_t bound)
	{
		return bound ? static_cast<size_t>(Next() % bound) : 0;
	}
};

bool ReadWholeFile(const std::filesystem::path& path, std::vector<uint8_t>& out)
{
	std::ifstream in(path, std::ios::binary | std::ios::ate);
	if (!in)
	{
		return false;
	}
	const std::streamoff end = in.tellg();
	if (end < 0)
	{
		return false;
	}
	out.resize(static_cast<size_t>(end));
	in.seekg(0, std::ios::beg);
	if (!out.empty() && !in.read(reinterpret_cast<char*>(out.data()), end))
	{
		return false;
	}
	return true;
}

void MutateOnce(std::vector<uint8_t>& buf, const std::vector<std::vector<uint8_t>>& corpus, XorShift64& rng)
{
	static constexpr uint8_t kInteresting8[] = { 0x00, 0x01, 0x02, 0x04, 0x7F, 0x80, 0xFE, 0xFF };
	static constexpr uint32_t kInteresting32[] = {
		0x00000000u, 0x00000001u, 0x0000FFFFu, 0x00010000u,
		0x7FFFFFFFu, 0x80000000u, 0xFFFFFFFEu, 0xFFFFFFFFu,
	};
	constexpr size_t kMaxMutatedSize = 64 * 1024;

	const size_t op = rng.Uniform(8);
	if (buf.empty())
	{
		buf.push_back(kInteresting8[rng.Uniform(sizeof(kInteresting8))]);
		return;
	}

	switch (op)
	{
	case 0: // flip 1 bit
	{
		const size_t pos = rng.Uniform(buf.size());
		buf[pos] ^= static_cast<uint8_t>(1u << rng.Uniform(8));
		break;
	}
	case 1: // overwrite 1 byte with interesting value
	{
		const size_t pos = rng.Uniform(buf.size());
		buf[pos] = kInteresting8[rng.Uniform(sizeof(kInteresting8))];
		break;
	}
	case 2: // overwrite 4-byte little-endian integer with interesting boundary
	{
		if (buf.size() >= 4)
		{
			const size_t pos = rng.Uniform(buf.size() - 3);
			const uint32_t v = kInteresting32[rng.Uniform(sizeof(kInteresting32) / sizeof(kInteresting32[0]))];
			std::memcpy(buf.data() + pos, &v, 4);
		}
		else
		{
			buf[rng.Uniform(buf.size())] ^= 0xFFu;
		}
		break;
	}
	case 3: // truncate
	{
		const size_t newLen = rng.Uniform(buf.size());
		buf.resize(newLen);
		break;
	}
	case 4: // delete small slice
	{
		const size_t pos = rng.Uniform(buf.size());
		const size_t del = 1 + rng.Uniform(std::min<size_t>(16, buf.size() - pos));
		buf.erase(buf.begin() + static_cast<std::ptrdiff_t>(pos),
		          buf.begin() + static_cast<std::ptrdiff_t>(pos + del));
		break;
	}
	case 5: // insert repeated or random bytes
	{
		if (buf.size() < kMaxMutatedSize)
		{
			const size_t pos = rng.Uniform(buf.size() + 1);
			const size_t ins = 1 + rng.Uniform(std::min<size_t>(16, kMaxMutatedSize - buf.size()));
			const uint8_t fill = static_cast<uint8_t>(rng.Next());
			buf.insert(buf.begin() + static_cast<std::ptrdiff_t>(pos), ins, fill);
		}
		break;
	}
	case 6: // copy a small chunk within buffer
	{
		if (buf.size() >= 4 && buf.size() < kMaxMutatedSize)
		{
			const size_t src = rng.Uniform(buf.size());
			const size_t len = 1 + rng.Uniform(std::min<size_t>(32, buf.size() - src));
			std::vector<uint8_t> chunk(buf.begin() + static_cast<std::ptrdiff_t>(src),
			                           buf.begin() + static_cast<std::ptrdiff_t>(src + len));
			const size_t dst = rng.Uniform(buf.size() + 1);
			const size_t cap = std::min(chunk.size(), kMaxMutatedSize - buf.size());
			buf.insert(buf.begin() + static_cast<std::ptrdiff_t>(dst), chunk.begin(),
			           chunk.begin() + static_cast<std::ptrdiff_t>(cap));
		}
		break;
	}
	case 7: // splice with another seed
	default:
	{
		if (!corpus.empty())
		{
			const auto& other = corpus[rng.Uniform(corpus.size())];
			if (!other.empty())
			{
				const size_t cutA = rng.Uniform(buf.size() + 1);
				const size_t cutB = rng.Uniform(other.size());
				const size_t take = std::min(other.size() - cutB,
				                             kMaxMutatedSize > cutA ? kMaxMutatedSize - cutA : 0);
				buf.resize(cutA);
				buf.insert(buf.end(), other.begin() + static_cast<std::ptrdiff_t>(cutB),
				           other.begin() + static_cast<std::ptrdiff_t>(cutB + take));
			}
		}
		break;
	}
	}
}

} // namespace

int main(int argc, char** argv)
{
	if (argc < 2)
	{
		std::fprintf(stderr, "usage: %s <corpus-dir> [mutation-rounds]\n", argv[0]);
		return 2;
	}

	const std::filesystem::path corpusDir(argv[1]);
	size_t rounds = 256;
	if (argc >= 3)
	{
		const long parsed = std::strtol(argv[2], nullptr, 10);
		if (parsed > 0)
		{
			rounds = static_cast<size_t>(parsed);
		}
	}

	if (!std::filesystem::is_directory(corpusDir))
	{
		std::fprintf(stderr, "FAIL: corpus dir does not exist: %s\n", corpusDir.string().c_str());
		return 1;
	}

	std::vector<std::filesystem::path> files;
	for (const auto& entry : std::filesystem::directory_iterator(corpusDir))
	{
		if (entry.is_regular_file())
		{
			files.push_back(entry.path());
		}
	}
	std::sort(files.begin(), files.end());

	if (files.empty())
	{
		std::fprintf(stderr, "FAIL: corpus dir is empty: %s\n", corpusDir.string().c_str());
		return 1;
	}

	std::vector<std::vector<uint8_t>> corpus;
	corpus.reserve(files.size());
	for (const auto& path : files)
	{
		std::vector<uint8_t> bytes;
		if (!ReadWholeFile(path, bytes))
		{
			std::fprintf(stderr, "FAIL: could not read seed: %s\n", path.string().c_str());
			return 1;
		}
		corpus.push_back(std::move(bytes));
	}

	size_t executed = 0;

	// Edge cases: empty and 1-byte inputs.
	const uint8_t dummy = 0;
	LLVMFuzzerTestOneInput(nullptr, 0);
	LLVMFuzzerTestOneInput(&dummy, 0);
	executed += 2;

	static constexpr uint8_t kSingleBytes[] = { 0x00, 0x01, 0x20, 0x23, 0x40, 0x7B, 0x7D, 0x7F, 0xFF };
	for (uint8_t b : kSingleBytes)
	{
		LLVMFuzzerTestOneInput(&b, 1);
		++executed;
	}

	// All seeds verbatim + key prefix truncations.
	for (const auto& seed : corpus)
	{
		LLVMFuzzerTestOneInput(seed.empty() ? &dummy : seed.data(), seed.size());
		++executed;

		const size_t cuts[] = { 1, 2, 4, 8, 12, 16, 24, 32, seed.size() / 2, seed.size() > 0 ? seed.size() - 1 : 0 };
		for (size_t cut : cuts)
		{
			if (cut > 0 && cut < seed.size())
			{
				LLVMFuzzerTestOneInput(seed.data(), cut);
				++executed;
			}
		}
	}

	// Seeded deterministic mutation rounds.
	XorShift64 rng;
	for (size_t r = 0; r < rounds; ++r)
	{
		std::vector<uint8_t> buf = corpus[r % corpus.size()];
		const size_t steps = 1 + rng.Uniform(4);
		for (size_t s = 0; s < steps; ++s)
		{
			MutateOnce(buf, corpus, rng);
		}
		LLVMFuzzerTestOneInput(buf.empty() ? &dummy : buf.data(), buf.size());
		++executed;
	}

	std::printf("fuzz_driver: %s: %zu seeds, %zu inputs OK\n",
	            corpusDir.filename().string().c_str(), corpus.size(), executed);
	return 0;
}
