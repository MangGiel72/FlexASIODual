#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

#include <portaudio.h>
#include <pa_win_wasapi.h>

namespace flexasio {

	// Second WASAPI output, fed from the master stream callback through a
	// single producer / single consumer ring buffer. Linear resampling with a
	// small ratio correction compensates for clock drift.
	class DualOutput final {
	public:
		DualOutput(const std::string& deviceName, double sampleRate, int channelCount, PaSampleFormat format, size_t masterFrames) :
			channels(channelCount),
			sampleFormat(format & ~paNonInterleaved),
			target(masterFrames * 2 + static_cast<size_t>(sampleRate / 50)),
			ring(capacity * 2) {
			PaStreamParameters parameters = {};
			parameters.device = FindDevice(deviceName);
			parameters.channelCount = 2;
			parameters.sampleFormat = paFloat32;
			parameters.suggestedLatency = 0.02;

			PaWasapiStreamInfo wasapi = {};
			wasapi.size = sizeof(wasapi);
			wasapi.hostApiType = paWASAPI;
			wasapi.version = 1;
			wasapi.flags = paWinWasapiAutoConvert;
			parameters.hostApiSpecificStreamInfo = &wasapi;

			Check(Pa_OpenStream(&stream, nullptr, &parameters, sampleRate, paFramesPerBufferUnspecified, paNoFlag, &Callback, this));
			const auto error = Pa_StartStream(stream);
			if (error != paNoError) {
				Pa_CloseStream(stream);
				Check(error);
			}
		}
		DualOutput(const DualOutput&) = delete;
		DualOutput& operator=(const DualOutput&) = delete;
		~DualOutput() {
			Pa_AbortStream(stream);
			Pa_CloseStream(stream);
		}

		// Master audio thread: no locks, no allocations.
		void Push(const void* const* planar, size_t frames) noexcept {
			const auto write = writeCount.load(std::memory_order_relaxed);
			const auto used = static_cast<size_t>(write - readCount.load(std::memory_order_acquire));
			if (frames > capacity - used) return;
			for (size_t frame = 0; frame < frames; ++frame) {
				const auto slot = static_cast<size_t>((write + frame) % capacity) * 2;
				ring[slot] = Read(planar[0], frame);
				ring[slot + 1] = Read(planar[channels > 1 ? 1 : 0], frame);
			}
			writeCount.store(write + frames, std::memory_order_release);
		}

	private:
		static constexpr size_t capacity = 65536;

		static void Check(PaError error) {
			if (error != paNoError) throw std::runtime_error(std::string("output2: ") + Pa_GetErrorText(error));
		}

		static PaDeviceIndex FindDevice(const std::string& name) {
			for (PaDeviceIndex index = 0; index < Pa_GetDeviceCount(); ++index) {
				const auto info = Pa_GetDeviceInfo(index);
				if (info == nullptr || info->maxOutputChannels < 1 || name != info->name) continue;
				const auto api = Pa_GetHostApiInfo(info->hostApi);
				if (api != nullptr && api->type == paWASAPI) return index;
			}
			throw std::runtime_error("output2: device not found: " + name);
		}

		float Read(const void* buffer, size_t frame) const noexcept {
			const auto bytes = static_cast<const unsigned char*>(buffer);
			if (sampleFormat == paFloat32) {
				float value;
				std::memcpy(&value, bytes + frame * 4, 4);
				return value;
			}
			const size_t size = sampleFormat == paInt16 ? 2 : sampleFormat == paInt24 ? 3 : 4;
			uint32_t raw = 0;
			for (size_t i = 0; i < size; ++i)
				raw |= static_cast<uint32_t>(bytes[frame * size + i]) << (8 * (4 - size + i));
			return static_cast<float>(static_cast<int32_t>(raw)) / 2147483648.0f;
		}

		static int Callback(const void*, void* output, unsigned long frames, const PaStreamCallbackTimeInfo*, PaStreamCallbackFlags, void* userData) noexcept {
			static_cast<DualOutput*>(userData)->Pull(static_cast<float*>(output), frames);
			return paContinue;
		}

		void Pull(float* output, size_t frames) noexcept {
			std::fill(output, output + frames * 2, 0.0f);
			auto read = readCount.load(std::memory_order_relaxed);
			const auto write = writeCount.load(std::memory_order_acquire);
			const auto fill = static_cast<size_t>(write - read);
			if (!primed) {
				if (fill < target + frames) return;
				primed = true;
				smoothedFill = static_cast<double>(fill);
			}
			smoothedFill += 0.01 * (static_cast<double>(fill) - smoothedFill);
			const double error = (smoothedFill - static_cast<double>(target)) / static_cast<double>(target);
			const double step = 1.0 + std::clamp(error * 0.005, -0.005, 0.005);
			for (size_t frame = 0; frame < frames; ++frame) {
				if (write - read < 2) { primed = false; break; }
				const auto first = static_cast<size_t>(read % capacity) * 2;
				const auto second = static_cast<size_t>((read + 1) % capacity) * 2;
				const auto mix = static_cast<float>(fraction);
				output[frame * 2] = ring[first] + (ring[second] - ring[first]) * mix;
				output[frame * 2 + 1] = ring[first + 1] + (ring[second + 1] - ring[first + 1]) * mix;
				fraction += step;
				while (fraction >= 1.0) { fraction -= 1.0; ++read; }
			}
			readCount.store(read, std::memory_order_release);
		}

		const int channels;
		const PaSampleFormat sampleFormat;
		const size_t target;
		std::vector<float> ring;
		std::atomic<uint64_t> writeCount{ 0 };
		std::atomic<uint64_t> readCount{ 0 };
		double fraction = 0;
		double smoothedFill = 0;
		bool primed = false;
		PaStream* stream = nullptr;
	};

}
