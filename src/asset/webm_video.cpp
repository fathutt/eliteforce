/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "webm_video.h"

#include <nestegg/nestegg.h>
#include <vpx/vp8dx.h>
#include <vpx/vpx_decoder.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <deque>

namespace df3::video
{
namespace
{

struct MemoryReader
{
	const uint8_t* data = nullptr;
	int64_t size = 0;
	int64_t pos = 0;
};

int64_t MemRead(void* buffer, size_t length, void* user)
{
	MemoryReader* r = (MemoryReader*)user;
	if (r->pos >= r->size)
		return 0;
	const int64_t n = std::min<int64_t>((int64_t)length, r->size - r->pos);
	std::memcpy(buffer, r->data + r->pos, (size_t)n);
	r->pos += n;
	return n;
}

int MemSeek(int64_t offset, int whence, void* user)
{
	MemoryReader* r = (MemoryReader*)user;
	int64_t base = 0;
	if (whence == SEEK_CUR)
		base = r->pos;
	else if (whence == SEEK_END)
		base = r->size;
	const int64_t to = base + offset;
	if (to < 0 || to > r->size)
		return -1;
	r->pos = to;
	return 0;
}

int64_t MemTell(void* user)
{
	return ((MemoryReader*)user)->pos;
}

int64_t FileRead(void* buffer, size_t length, void* user)
{
	std::FILE* f = (std::FILE*)user;
	const size_t n = std::fread(buffer, 1, length, f);
	if (n == 0 && std::ferror(f))
		return -1;
	return (int64_t)n;
}

int FileSeek(int64_t offset, int whence, void* user)
{
	std::FILE* f = (std::FILE*)user;
#ifdef _WIN32
	return _fseeki64(f, offset, whence) == 0 ? 0 : -1;
#else
	return fseeko(f, (off_t)offset, whence) == 0 ? 0 : -1;
#endif
}

int64_t FileTell(void* user)
{
	std::FILE* f = (std::FILE*)user;
#ifdef _WIN32
	return (int64_t)_ftelli64(f);
#else
	return (int64_t)ftello(f);
#endif
}

} // namespace

struct WebmVideo::State
{
	std::vector<uint8_t> bytes;
	MemoryReader reader;
	std::FILE* file = nullptr;
	nestegg_io io = {};
	nestegg* demux = nullptr;
	vpx_codec_ctx_t codec = {};
	bool codecOpen = false;
	vpx_codec_iter_t iter = nullptr;
	bool draining = false;
	bool ended = false;
	bool eof = false;
	uint32_t videoTrack = 0;
	int32_t audioTrack = -1;
	double packetSeconds = 0.0;

	struct Packet
	{
		std::vector<uint8_t> data;
		double seconds;
	};
	std::deque<Packet> videoQueue;
	std::deque<Packet> audioQueue;
	std::vector<std::vector<uint8_t>> audioHeaders;
	uint32_t containerRange = 0;
	uint32_t containerMatrix = 2;
	WebmVideoInfo info;

	~State()
	{
		if (codecOpen)
			vpx_codec_destroy(&codec);
		if (demux)
			nestegg_destroy(demux);
		if (file)
			std::fclose(file);
	}

	WebmVideoResult ReadPacket()
	{
		nestegg_packet* packet = nullptr;
		const int r = nestegg_read_packet(demux, &packet);
		if (r < 0)
			return WebmVideoResult::Broken;
		if (r == 0)
		{
			eof = true;
			return WebmVideoResult::Ok;
		}
		unsigned int track = 0;
		nestegg_packet_track(packet, &track);
		std::deque<Packet>* queue = nullptr;
		if (track == videoTrack)
			queue = &videoQueue;
		else if (audioTrack >= 0 && track == (unsigned int)audioTrack)
			queue = &audioQueue;

		if (queue)
		{
			uint64_t ns = 0;
			const double seconds = (nestegg_packet_tstamp(packet, &ns) == 0) ? ((double)ns * 1e-9) : 0.0;
			unsigned int count = 0;
			nestegg_packet_count(packet, &count);
			for (unsigned int i = 0; i < count; ++i)
			{
				unsigned char* data = nullptr;
				size_t size = 0;
				if (nestegg_packet_data(packet, i, &data, &size) != 0)
				{
					nestegg_free_packet(packet);
					return WebmVideoResult::Broken;
				}
				queue->push_back({ std::vector<uint8_t>(data, data + size), seconds });
			}
		}
		nestegg_free_packet(packet);
		return WebmVideoResult::Ok;
	}
};

WebmVideo::WebmVideo() = default;
WebmVideo::~WebmVideo() = default;

void WebmVideo::Close()
{
	m_state.reset();
}

const WebmVideoInfo& WebmVideo::GetInfo() const
{
	static const WebmVideoInfo kNone;
	return m_state ? m_state->info : kNone;
}

WebmVideoResult WebmVideo::Open(std::vector<uint8_t> bytes, int32_t threads)
{
	Close();
	if (bytes.empty() || nestegg_sniff_webm(bytes.data(), std::min<size_t>(bytes.size(), 4096)) != 1)
	{
		return WebmVideoResult::NotWebm;
	}
	auto s = std::make_unique<State>();
	s->bytes = std::move(bytes);
	s->reader.data = s->bytes.data();
	s->reader.size = (int64_t)s->bytes.size();
	s->io = { MemRead, MemSeek, MemTell, &s->reader };
	return Start(std::move(s), threads);
}

WebmVideoResult WebmVideo::OpenFile(const char* path, int32_t threads)
{
	Close();
	if (!path || !path[0])
		return WebmVideoResult::Broken;
	auto s = std::make_unique<State>();
	s->file = std::fopen(path, "rb");
	if (!s->file)
		return WebmVideoResult::Broken;
	uint8_t head[4096];
	const size_t got = std::fread(head, 1, sizeof(head), s->file);
	if (got == 0 || nestegg_sniff_webm(head, got) != 1)
		return WebmVideoResult::NotWebm;
	FileSeek(0, SEEK_SET, s->file);
	s->io = { FileRead, FileSeek, FileTell, s->file };
	return Start(std::move(s), threads);
}

WebmVideoResult WebmVideo::Start(std::unique_ptr<State> s, int32_t threads)
{
	if (nestegg_init(&s->demux, s->io, nullptr, -1) != 0)
	{
		s->demux = nullptr;
		return WebmVideoResult::Broken;
	}

	unsigned int tracks = 0;
	if (nestegg_track_count(s->demux, &tracks) != 0)
		return WebmVideoResult::Broken;

	int32_t video = -1, audio = -1, videoCount = 0, audioCount = 0;
	for (unsigned int t = 0; t < tracks; ++t)
	{
		const int type = nestegg_track_type(s->demux, t);
		if (type == NESTEGG_TRACK_VIDEO)
		{
			video = (int32_t)t;
			++videoCount;
		}
		else if (type == NESTEGG_TRACK_AUDIO)
		{
			audio = (int32_t)t;
			++audioCount;
		}
	}
	if (videoCount != 1 || audioCount > 1)
		return WebmVideoResult::BadTracks;

	const int codec = nestegg_track_codec_id(s->demux, (unsigned int)video);
	if (codec == NESTEGG_CODEC_AV1)
		return WebmVideoResult::Av1NotBuilt;
	if (codec != NESTEGG_CODEC_VP9)
		return WebmVideoResult::NotVp9;
	if (audio >= 0 && nestegg_track_codec_id(s->demux, (unsigned int)audio) != NESTEGG_CODEC_VORBIS)
		return WebmVideoResult::NotVorbis;
	if (!nestegg_has_cues(s->demux))
		return WebmVideoResult::NoCues;

	nestegg_video_params vp = {};
	if (nestegg_track_video_params(s->demux, (unsigned int)video, &vp) != 0)
		return WebmVideoResult::Broken;
	if (vp.width == 0 || vp.height == 0 || (vp.width & 1u) || (vp.height & 1u))
		return WebmVideoResult::OddSize;

	s->videoTrack = (uint32_t)video;
	s->containerRange = vp.range;
	s->containerMatrix = vp.matrix_coefficients;
	s->info.width = vp.width;
	s->info.height = vp.height;

	uint64_t ns = 0;
	if (nestegg_track_default_duration(s->demux, (unsigned int)video, &ns) == 0)
		s->info.frameSeconds = (double)ns * 1e-9;
	if (nestegg_duration(s->demux, &ns) == 0)
		s->info.durationSeconds = (double)ns * 1e-9;

	if (audio >= 0)
	{
		nestegg_audio_params ap = {};
		if (nestegg_track_audio_params(s->demux, (unsigned int)audio, &ap) != 0)
			return WebmVideoResult::Broken;
		s->info.hasAudio = true;
		s->info.audioRate = (uint32_t)ap.rate;
		s->info.audioChannels = ap.channels;
		s->audioTrack = audio;

		unsigned int headers = 0;
		if (nestegg_track_codec_data_count(s->demux, (unsigned int)audio, &headers) != 0 || headers != 3)
			return WebmVideoResult::NotVorbis;
		for (unsigned int i = 0; i < headers; ++i)
		{
			unsigned char* data = nullptr;
			size_t size = 0;
			if (nestegg_track_codec_data(s->demux, (unsigned int)audio, i, &data, &size) != 0)
				return WebmVideoResult::Broken;
			s->audioHeaders.emplace_back(data, data + size);
		}
	}

	vpx_codec_dec_cfg_t cfg = {};
	cfg.threads = (unsigned int)std::max<int32_t>(threads, 1);
	cfg.w = vp.width;
	cfg.h = vp.height;
	if (vpx_codec_dec_init(&s->codec, vpx_codec_vp9_dx(), &cfg, 0) != VPX_CODEC_OK)
		return WebmVideoResult::DecodeFailed;
	s->codecOpen = true;

	m_state = std::move(s);
	return WebmVideoResult::Ok;
}

WebmVideoResult WebmVideo::NextFrame(WebmVideoFrame* out)
{
	State* s = m_state.get();
	if (!s || s->ended)
		return WebmVideoResult::End;

	for (;;)
	{
		if (vpx_image_t* img = vpx_codec_get_frame(&s->codec, &s->iter))
		{
			const bool supportedFmt = (img->fmt == VPX_IMG_FMT_I420 ||
									   img->fmt == VPX_IMG_FMT_I422 ||
									   img->fmt == VPX_IMG_FMT_I444);
			if (!supportedFmt || img->bit_depth != 8)
				return WebmVideoResult::NotProfile0;

			bool limited = (img->range != VPX_CR_FULL_RANGE);
			if (s->containerRange == 1)
				limited = true;
			else if (s->containerRange == 2)
				limited = false;

			ColorMatrix matrix = ColorMatrix::Bt709;
			const uint32_t m = s->containerMatrix;
			if (m == 1)
				matrix = ColorMatrix::Bt709;
			else if (m == 5 || m == 6)
				matrix = ColorMatrix::Bt601;
			else if (m != 2)
				return WebmVideoResult::BadColour;
			else if (img->cs == VPX_CS_BT_601 || img->cs == VPX_CS_SMPTE_170)
				matrix = ColorMatrix::Bt601;
			else if (img->cs != VPX_CS_BT_709 && img->cs != VPX_CS_UNKNOWN)
				return WebmVideoResult::BadColour;

			for (int p = 0; p < 3; ++p)
			{
				out->plane[p] = img->planes[p];
				out->stride[p] = img->stride[p];
			}
			out->width = img->d_w;
			out->height = img->d_h;
			out->seconds = s->packetSeconds;
			out->limitedRange = limited;
			out->matrix = matrix;
			out->xChromaShift = (uint8_t)img->x_chroma_shift;
			out->yChromaShift = (uint8_t)img->y_chroma_shift;
			return WebmVideoResult::Ok;
		}
		if (s->draining)
		{
			s->ended = true;
			return WebmVideoResult::End;
		}

		if (s->videoQueue.empty())
		{
			if (!s->eof)
			{
				const WebmVideoResult r = s->ReadPacket();
				if (r != WebmVideoResult::Ok)
					return r;
				continue;
			}
			s->draining = true;
			s->iter = nullptr;
			vpx_codec_decode(&s->codec, nullptr, 0, nullptr, 0);
			continue;
		}

		const State::Packet packet = std::move(s->videoQueue.front());
		s->videoQueue.pop_front();
		s->iter = nullptr;
		s->packetSeconds = packet.seconds;
		if (vpx_codec_decode(&s->codec, packet.data.data(), (unsigned int)packet.data.size(), nullptr, 0) != VPX_CODEC_OK)
			return WebmVideoResult::DecodeFailed;
	}
}

const std::vector<std::vector<uint8_t>>& WebmVideo::AudioHeaders() const
{
	static const std::vector<std::vector<uint8_t>> kNone;
	return m_state ? m_state->audioHeaders : kNone;
}

WebmVideoResult WebmVideo::NextAudio(WebmAudioPacket* out)
{
	State* s = m_state.get();
	if (!s || s->audioTrack < 0)
		return WebmVideoResult::End;
	while (s->audioQueue.empty())
	{
		if (s->eof)
			return WebmVideoResult::End;
		const WebmVideoResult r = s->ReadPacket();
		if (r != WebmVideoResult::Ok)
			return r;
	}
	out->data = std::move(s->audioQueue.front().data);
	out->seconds = s->audioQueue.front().seconds;
	s->audioQueue.pop_front();
	return WebmVideoResult::Ok;
}

const char* WebmVideoResultText(WebmVideoResult result)
{
	switch (result)
	{
	case WebmVideoResult::Ok:           return "ok";
	case WebmVideoResult::End:          return "end of clip";
	case WebmVideoResult::NotWebm:      return "not WebM";
	case WebmVideoResult::Broken:       return "WebM container is broken";
	case WebmVideoResult::BadTracks:    return "cutscene must have 1 video track and at most 1 audio track";
	case WebmVideoResult::NotVp9:       return "video codec is not VP9";
	case WebmVideoResult::Av1NotBuilt:  return "AV1 is reserved (spec 1.8) but decoder is not built";
	case WebmVideoResult::NoCues:       return "WebM file has no Cues";
	case WebmVideoResult::OddSize:      return "video width and height must be even";
	case WebmVideoResult::DecodeFailed: return "VP9 decoder refused a frame";
	case WebmVideoResult::NotProfile0:  return "VP9 profile 0 (8-bit 4:2:0) required";
	case WebmVideoResult::BadColour:    return "colour matrix must be BT.709 or BT.601";
	case WebmVideoResult::NotVorbis:    return "audio track must be Vorbis";
	}
	return "unknown webm error";
}

} // namespace df3::video
