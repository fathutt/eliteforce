/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "webm_vorbis.h"

#define STB_VORBIS_HEADER_ONLY
#include "stb/stb_vorbis.c"

#include <cmath>
#include <cstring>

namespace df3::video
{
namespace
{

// Ogg CRC-32 (RFC 3533): polynomial 0x04c11db7, non-reflected, initial 0.
struct OggCrcTable
{
	uint32_t entries[256];
	OggCrcTable()
	{
		for (uint32_t i = 0; i < 256; ++i)
		{
			uint32_t r = i << 24;
			for (int b = 0; b < 8; ++b)
			{
				r = (r & 0x80000000u) ? ((r << 1) ^ 0x04c11db7u) : (r << 1);
			}
			entries[i] = r;
		}
	}
};

const uint32_t* GetOggCrcTable()
{
	static const OggCrcTable table;
	return table.entries;
}

constexpr uint32_t kOggSerial = 0x7d31a2c1u;

} // namespace

WebmVorbis::~WebmVorbis()
{
	Close();
}

void WebmVorbis::Close()
{
	if (m_dec)
	{
		stb_vorbis_close(m_dec);
		m_dec = nullptr;
	}
	m_sequence = 0;
}

void WebmVorbis::WrapOggPage(const uint8_t* packet, size_t size, uint8_t flags, std::vector<uint8_t>* out)
{
	const uint32_t* table = GetOggCrcTable();
	size_t done = 0;
	bool first = true;
	for (;;)
	{
		uint8_t lacing[255];
		int segments = 0;
		size_t bytes = 0;
		bool ends = false;
		while (segments < 255)
		{
			const size_t left = size - done - bytes;
			const uint8_t seg = (left >= 255) ? 255u : (uint8_t)left;
			lacing[segments++] = seg;
			bytes += seg;
			if (seg < 255)
			{
				ends = true;
				break;
			}
		}

		const size_t start = out->size();
		const size_t length = 27u + (size_t)segments + bytes;
		out->resize(start + length);
		uint8_t* p = out->data() + start;
		std::memcpy(p, "OggS", 4);
		p[4] = 0;
		p[5] = (uint8_t)((first ? 0u : 1u) | (first ? flags : 0u));
		std::memset(p + 6, 0, 8);
		const uint32_t serial = kOggSerial;
		const uint32_t seq = m_sequence++;
		for (int i = 0; i < 4; ++i)
		{
			p[14 + i] = (uint8_t)(serial >> (8 * i));
			p[18 + i] = (uint8_t)(seq >> (8 * i));
			p[22 + i] = 0;
		}
		p[26] = (uint8_t)segments;
		std::memcpy(p + 27, lacing, (size_t)segments);
		if (bytes > 0)
		{
			std::memcpy(p + 27 + segments, packet + done, bytes);
		}
		uint32_t crc = 0;
		for (size_t i = 0; i < length; ++i)
		{
			crc = (crc << 8) ^ table[((crc >> 24) & 0xffu) ^ p[i]];
		}
		for (int i = 0; i < 4; ++i)
		{
			p[22 + i] = (uint8_t)(crc >> (8 * i));
		}
		done += bytes;
		first = false;
		if (ends)
		{
			break;
		}
	}
}

WebmVorbisResult WebmVorbis::Open(const std::vector<std::vector<uint8_t>>& headers)
{
	Close();
	if (headers.size() != 3)
	{
		return WebmVorbisResult::BadHeaders;
	}

	std::vector<uint8_t> pages;
	WrapOggPage(headers[0].data(), headers[0].size(), 2u, &pages);
	WrapOggPage(headers[1].data(), headers[1].size(), 0u, &pages);
	WrapOggPage(headers[2].data(), headers[2].size(), 0u, &pages);

	int used = 0;
	int error = 0;
	m_dec = stb_vorbis_open_pushdata(pages.data(), (int)pages.size(), &used, &error, nullptr);
	if (!m_dec)
	{
		return WebmVorbisResult::BadHeaders;
	}

	const stb_vorbis_info info = stb_vorbis_get_info(m_dec);
	if (info.channels < 1 || info.channels > 2)
	{
		Close();
		return WebmVorbisResult::NotStereo;
	}
	if (info.sample_rate < 8000 || info.sample_rate > 96000)
	{
		Close();
		return WebmVorbisResult::Not48k;
	}

	size_t at = (size_t)used;
	while (at < pages.size())
	{
		int channels = 0;
		int samples = 0;
		float** output = nullptr;
		const int n = stb_vorbis_decode_frame_pushdata(
			m_dec, pages.data() + at, (int)(pages.size() - at), &channels, &output, &samples);
		if (n <= 0)
		{
			break;
		}
		at += (size_t)n;
	}
	return WebmVorbisResult::Ok;
}

WebmVorbisResult WebmVorbis::Decode(const uint8_t* packet, size_t size, std::vector<int16_t>* out)
{
	if (!m_dec || !packet || !size || !out)
	{
		return WebmVorbisResult::BadPacket;
	}
	m_page.clear();
	WrapOggPage(packet, size, 0u, &m_page);
	size_t at = 0;
	while (at < m_page.size())
	{
		int channels = 0;
		int samples = 0;
		float** output = nullptr;
		const int n = stb_vorbis_decode_frame_pushdata(
			m_dec, m_page.data() + at, (int)(m_page.size() - at), &channels, &output, &samples);
		if (n <= 0)
		{
			return WebmVorbisResult::BadPacket;
		}
		at += (size_t)n;
		if (samples > 0 && (channels == 1 || channels == 2))
		{
			const size_t base = out->size();
			out->resize(base + (size_t)samples * (size_t)channels);
			int16_t* dst = out->data() + base;
			for (int i = 0; i < samples; ++i)
			{
				for (int c = 0; c < channels; ++c)
				{
					const int32_t v = (int32_t)std::lrintf(output[c][i] * 32767.0f);
					dst[i * channels + c] = (int16_t)(v > 32767 ? 32767 : (v < -32768 ? -32768 : v));
				}
			}
		}
	}
	return WebmVorbisResult::Ok;
}

const char* WebmVorbisResultText(WebmVorbisResult result)
{
	switch (result)
	{
	case WebmVorbisResult::Ok:         return "ok";
	case WebmVorbisResult::BadHeaders: return "Vorbis headers are missing or broken";
	case WebmVorbisResult::NotStereo:  return "cutscene sound must be stereo (2 channels)";
	case WebmVorbisResult::Not48k:     return "cutscene sound must be 48 000 Hz";
	case WebmVorbisResult::BadPacket:  return "Vorbis audio packet was refused";
	}
	return "unknown vorbis error";
}

} // namespace df3::video
