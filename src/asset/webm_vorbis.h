/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_ASSET_WEBM_VORBIS_H
#define DF3_ASSET_WEBM_VORBIS_H

// Cutscene audio decoder: bare Matroska Vorbis packets wrapped into Ogg pages
// for bundled stb_vorbis push API (CIN-07, DF-Shared-AV-Spec 1.3).
// Enforces 48 000 Hz stereo output as interleaved s16 PCM; zero extra Vorbis libs.

#include <cstddef>
#include <cstdint>
#include <vector>

struct stb_vorbis;

namespace df3::video
{

enum class WebmVorbisResult : uint8_t
{
	Ok = 0,
	BadHeaders, // not three headers, or stb_vorbis refused them
	NotStereo,  // two channels required (spec 1.3)
	Not48k,     // 48 000 Hz required (spec 1.3)
	BadPacket,  // stb_vorbis refused an audio packet
};

class WebmVorbis
{
public:
	WebmVorbis() = default;
	~WebmVorbis();
	WebmVorbis(const WebmVorbis&) = delete;
	WebmVorbis& operator=(const WebmVorbis&) = delete;

	WebmVorbisResult Open(const std::vector<std::vector<uint8_t>>& headers);
	WebmVorbisResult Decode(const uint8_t* packet, size_t size, std::vector<int16_t>* out);
	void Close();
	bool IsOpen() const { return m_dec != nullptr; }

private:
	void WrapOggPage(const uint8_t* packet, size_t size, uint8_t flags, std::vector<uint8_t>* out);

	stb_vorbis* m_dec = nullptr;
	uint32_t m_sequence = 0;
	std::vector<uint8_t> m_page;
};

const char* WebmVorbisResultText(WebmVorbisResult result);

} // namespace df3::video

#endif // DF3_ASSET_WEBM_VORBIS_H
