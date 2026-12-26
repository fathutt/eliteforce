/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "video_source_webm.h"

#include "webm_video.h"
#include "webm_vorbis.h"

#include <cmath>
#include <cstring>

namespace df3::video
{
namespace
{

class WebmFrameSource final : public IFrameSource
{
public:
	WebmFrameSource() = default;

	bool Init(std::vector<uint8_t> bytes, std::string& outErr)
	{
		m_rawBytes = std::move(bytes);
		return Reopen(outErr);
	}

	const Info& GetInfo() const override { return m_info; }

	StepResult Step(int64_t movieTimeUs, AudioCallback onAudio, void* user,
					bool* outFrameUpdated) override
	{
		if (outFrameUpdated)
			*outFrameUpdated = false;

		// Keep audio buffered ~150 ms ahead of video clock so OpenAL never starves.
		if (m_vorbis.IsOpen() && !m_audioEnded)
		{
			const double audioHorizonSec = (double)(movieTimeUs + 150000LL) * 1e-6;
			while (!m_audioEnded && m_lastAudioSec <= audioHorizonSec)
			{
				WebmAudioPacket pkt;
				const WebmVideoResult ar = m_video.NextAudio(&pkt);
				if (ar == WebmVideoResult::End)
				{
					m_audioEnded = true;
					break;
				}
				if (ar != WebmVideoResult::Ok)
				{
					return StepResult::Error;
				}
				m_lastAudioSec = pkt.seconds;
				if (onAudio)
				{
					m_pcmScratch.clear();
					const WebmVorbisResult vr = m_vorbis.Decode(pkt.data.data(), pkt.data.size(), &m_pcmScratch);
					if (vr != WebmVorbisResult::Ok)
					{
						return StepResult::Error;
					}
					if (!m_pcmScratch.empty())
					{
						const int ch = (m_info.audioChannels > 0) ? (int)m_info.audioChannels : 2;
						const int rate = (m_info.audioRate > 0) ? (int)m_info.audioRate : 48000;
						const int frames = (int)(m_pcmScratch.size() / (size_t)ch);
						onAudio(m_pcmScratch.data(), frames, rate, ch, user);
					}
				}
			}
		}

		// Decode frame 0 immediately on first step, then advance whenever movieTimeUs
		// reaches the next frame's presentation timestamp.
		bool decodedAny = false;
		WebmVideoFrame latest = {};

		for (;;)
		{
			if (!m_hasPending && !m_videoEnded)
			{
				const WebmVideoResult fr = m_video.NextFrame(&m_pendingFrame);
				if (fr == WebmVideoResult::Ok)
				{
					m_hasPending = true;
				}
				else if (fr == WebmVideoResult::End)
				{
					m_videoEnded = true;
				}
				else
				{
					return StepResult::Error;
				}
			}

			if (!m_hasPending)
			{
				break;
			}

			const int64_t pendingPtsUs = (int64_t)std::llround(m_pendingFrame.seconds * 1e6);
			if (m_hasCurrent && pendingPtsUs > movieTimeUs)
			{
				break;
			}

			latest = m_pendingFrame;
			m_hasPending = false;
			decodedAny = true;

			// If this was the first frame (frame 0), stop right here so CIN_holdFirst
			// and frame-0 presentation never skip past it.
			if (!m_hasCurrent)
			{
				break;
			}
		}

		if (decodedAny)
		{
			const size_t need = (size_t)latest.width * (size_t)latest.height * 4u;
			if (m_rgba.size() != need)
			{
				m_rgba.resize(need);
			}
			ConvertYuv420ToRgba(latest.plane, latest.stride, latest.width, latest.height,
								latest.matrix, latest.limitedRange, m_rgba.data(),
								latest.xChromaShift, latest.yChromaShift);
			m_current.rgba = m_rgba.data();
			for (int p = 0; p < 3; ++p)
			{
				m_current.yuvPlanes[p] = latest.plane[p];
				m_current.yuvStride[p] = latest.stride[p];
			}
			m_current.width = latest.width;
			m_current.height = latest.height;
			m_current.ptsUs = (int64_t)std::llround(latest.seconds * 1e6);
			m_current.matrix = latest.matrix;
			m_current.limitedRange = latest.limitedRange;
			m_hasCurrent = true;
			if (outFrameUpdated)
				*outFrameUpdated = true;
		}

		if (m_videoEnded && !m_hasPending && !decodedAny)
		{
			// Allow the final frame to linger for one frame period before signalling End.
			const int64_t periodUs = (m_info.frameSeconds > 0.0)
				? (int64_t)std::llround(m_info.frameSeconds * 1e6)
				: 33333LL;
			if (!m_hasCurrent || movieTimeUs >= m_current.ptsUs + periodUs)
			{
				return StepResult::End;
			}
		}

		return StepResult::Ok;
	}

	bool GetCurrentFrame(Frame* out) const override
	{
		if (!m_hasCurrent || !out)
			return false;
		*out = m_current;
		return true;
	}

	bool Reset() override
	{
		std::string err;
		return Reopen(err);
	}

private:
	bool Reopen(std::string& outErr)
	{
		m_vorbis.Close();
		m_video.Close();
		m_hasCurrent = false;
		m_hasPending = false;
		m_videoEnded = false;
		m_audioEnded = false;
		m_lastAudioSec = -1.0;

		const WebmVideoResult vr = m_video.Open(m_rawBytes, 2);
		if (vr != WebmVideoResult::Ok)
		{
			if (vr != WebmVideoResult::NotWebm)
			{
				outErr = WebmVideoResultText(vr);
			}
			return false;
		}

		const WebmVideoInfo& wi = m_video.GetInfo();
		m_info.codec = Codec::Vp9;
		m_info.width = wi.width;
		m_info.height = wi.height;
		m_info.frameSeconds = wi.frameSeconds;
		m_info.durationSeconds = wi.durationSeconds;
		m_info.hasAudio = wi.hasAudio;
		m_info.audioRate = wi.audioRate;
		m_info.audioChannels = wi.audioChannels;

		if (wi.hasAudio)
		{
			const WebmVorbisResult ar = m_vorbis.Open(m_video.AudioHeaders());
			if (ar != WebmVorbisResult::Ok)
			{
				outErr = WebmVorbisResultText(ar);
				m_video.Close();
				return false;
			}
		}

		return true;
	}

	std::vector<uint8_t> m_rawBytes;
	WebmVideo m_video;
	WebmVorbis m_vorbis;
	Info m_info;
	Frame m_current = {};
	WebmVideoFrame m_pendingFrame = {};
	std::vector<uint8_t> m_rgba;
	std::vector<int16_t> m_pcmScratch;
	bool m_hasCurrent = false;
	bool m_hasPending = false;
	bool m_videoEnded = false;
	bool m_audioEnded = false;
	double m_lastAudioSec = -1.0;
};

std::unique_ptr<IFrameSource> OpenWebmInternal(std::vector<uint8_t> bytes, std::string& outErr)
{
	auto src = std::make_unique<WebmFrameSource>();
	if (!src->Init(std::move(bytes), outErr))
		return nullptr;
	return src;
}

} // namespace

SourceOpener WebmSourceOpener()
{
	return { "webm-vp9", Codec::Vp9, OpenWebmInternal };
}

std::unique_ptr<IFrameSource> OpenWebmSource(std::vector<uint8_t> bytes, std::string& outErr)
{
	const SourceOpener opener = WebmSourceOpener();
	return OpenFromBytes(&opener, 1, std::move(bytes), outErr);
}

} // namespace df3::video
