#include "framework/framework.h"
#include "framework/logger.h"
#include "framework/sound_interface.h"
#include "library/sp.h"
#include "library/vec.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <functional>
#include <list>
#include <mutex>
#include <queue>
#include <vector>

namespace
{

using namespace OpenApoc;

struct SampleData
{
	sp<Sample> sample;
	float gain;
	unsigned int sample_position; // in bytes
	SampleData(sp<Sample> sample, float gain) : sample(sample), gain(gain), sample_position(0) {}
};

struct MusicData
{
	MusicData() : sample_position(0) {}
	std::vector<unsigned char> samples;
	unsigned int sample_position; // in bytes
};

// 'samples' holds the input data on entry, and the converted data on return
static bool ConvertAudio(AudioFormat input_format, SDL_AudioSpec &output_spec, int input_size_bytes,
                         std::vector<unsigned char> &samples)
{
	SDL_AudioSpec input_spec;
	switch (input_format.format)
	{
		case AudioFormat::SampleFormat::PCM_SINT16:
			input_spec.format = SDL_AUDIO_S16LE;
			break;
		case AudioFormat::SampleFormat::PCM_UINT8:
			input_spec.format = SDL_AUDIO_U8;
			break;
		default:
			LogWarning("Unknown input sample format");
			return false;
	}
	input_spec.channels = input_format.channels;
	input_spec.freq = input_format.frequency;

	if (input_spec.format == output_spec.format && input_spec.channels == output_spec.channels &&
	    input_spec.freq == output_spec.freq)
	{
		// No conversion needed, but drop the unused end of a partly filled buffer
		samples.resize(input_size_bytes);
		return true;
	}

	Uint8 *converted = nullptr;
	int converted_len = 0;
	if (!SDL_ConvertAudioSamples(&input_spec, samples.data(), input_size_bytes, &output_spec,
	                             &converted, &converted_len))
	{
		LogWarning("Failed to convert audio: {0}", SDL_GetError());
		return false;
	}
	samples.assign(converted, converted + converted_len);
	SDL_free(converted);
	return true;
}

class SDLSampleData : public BackendSampleData
{
  public:
	SDLSampleData(sp<Sample> sample, SDL_AudioSpec &output_spec)
	{
		unsigned long int input_size =
		    sample->format.getSampleSize() * sample->format.channels * sample->sampleCount;
		this->samples.resize(input_size);
		memcpy(this->samples.data(), sample->data.get(), input_size);
		if (!ConvertAudio(sample->format, output_spec, input_size, this->samples))
		{
			LogWarning("Failed to convert sample data");
		}
	}
	~SDLSampleData() override = default;
	std::vector<unsigned char> samples;
};

static void unwrap_callback(void *userdata, SDL_AudioStream *stream, int additional_amount,
                            int total_amount);

class SDLRawBackend : public SoundBackend
{
	std::recursive_mutex audio_lock;

	std::atomic<float> overall_volume;
	std::atomic<float> music_volume;
	std::atomic<float> sound_volume;

	sp<MusicTrack> track;
	bool music_playing;

	std::function<void(void *)> music_finished_callback;
	void *music_callback_data;

	std::list<SampleData> live_samples;

	SDL_AudioStream *stream = nullptr;
	SDL_AudioSpec output_spec;
	std::vector<Uint8> mix_buffer;
	AudioFormat preferred_format;

	sp<MusicData> current_music_data;
	std::queue<sp<MusicData>> music_queue;

	std::shared_future<void> get_music_future;

	unsigned int music_queue_size;

	bool valid = false;

	void getMoreMusic()
	{
		std::lock_guard<std::recursive_mutex> lock(this->audio_lock);
		if (!this->music_playing)
		{
			// Music probably disabled in the time it took us to be scheduled?
			return;
		}
		if (!this->track)
		{
			LogWarning("Music playing but no track?");
			return;
		}
		while (this->music_queue.size() < this->music_queue_size)
		{
			auto data = mksp<MusicData>();

			unsigned int input_size = this->track->format.getSampleSize() *
			                          this->track->format.channels *
			                          this->track->requestedSampleBufferSize;
			unsigned int output_size = (SDL_AUDIO_BITSIZE(this->output_spec.format) / 8) *
			                           this->output_spec.channels *
			                           this->track->requestedSampleBufferSize;

			data->samples.resize(std::max(input_size, output_size));

			unsigned int returned_samples;

			auto ret = this->track->callback(this->track, this->track->requestedSampleBufferSize,
			                                 (void *)data->samples.data(), &returned_samples);

			// Reset the sizes, as we may have fewer returned_samples than asked for
			input_size = this->track->format.getSampleSize() * this->track->format.channels *
			             returned_samples;
			output_size = (SDL_AUDIO_BITSIZE(this->output_spec.format) / 8) *
			              this->output_spec.channels * returned_samples;

			bool convert_ret =
			    ConvertAudio(this->track->format, this->output_spec, input_size, data->samples);
			if (!convert_ret)
			{
				LogWarning("Failed to convert music data");
			}

			if (ret == MusicTrack::MusicCallbackReturn::End)
			{
				this->track = nullptr;
				if (this->music_finished_callback)
				{
					this->music_finished_callback(music_callback_data);
				}
			}
			this->music_queue.push(data);
		}
	}

  public:
	void mixingCallback(Uint8 *stream, int len)
	{
		// initialize stream buffer
		memset(stream, 0, len);
		std::lock_guard<std::recursive_mutex> lock(this->audio_lock);

		if (this->current_music_data || !this->music_queue.empty())
		{
			float music_mix_volume = clamp(this->overall_volume * this->music_volume, 0.0f, 1.0f);
			int music_bytes = 0;
			while (music_bytes < len)
			{
				if (!this->current_music_data)
				{
					this->get_music_future =
					    fw().threadPoolEnqueue(std::mem_fn(&SDLRawBackend::getMoreMusic), this);
					if (this->music_queue.empty())
					{
						LogWarning("Music underrun!");
						break;
					}
					this->current_music_data = this->music_queue.front();
					this->music_queue.pop();
				}
				int bytes_from_this_chunk =
				    std::min(len - music_bytes, (int)(this->current_music_data->samples.size() -
				                                      this->current_music_data->sample_position));
				SDL_MixAudio(stream + music_bytes,
				             this->current_music_data->samples.data() +
				                 this->current_music_data->sample_position,
				             this->output_spec.format, bytes_from_this_chunk, music_mix_volume);
				music_bytes += bytes_from_this_chunk;
				this->current_music_data->sample_position += bytes_from_this_chunk;
				LogAssert(this->current_music_data->sample_position <=
				          this->current_music_data->samples.size());
				if (this->current_music_data->sample_position ==
				    this->current_music_data->samples.size())
				{
					this->current_music_data = nullptr;
				}
			}
		}

		auto sampleIt = this->live_samples.begin();
		while (sampleIt != this->live_samples.end())
		{
			float sample_mix_volume =
			    clamp(this->overall_volume * this->sound_volume * sampleIt->gain, 0.0f, 1.0f);
			auto sampleData =
			    std::dynamic_pointer_cast<SDLSampleData>(sampleIt->sample->backendData);
			if (!sampleData)
			{
				LogWarning("Sample with invalid sample data");
				// Clear it in case we've changed drivers or something
				sampleIt->sample->backendData = nullptr;
				sampleIt = this->live_samples.erase(sampleIt);
				continue;
			}
			if (sampleIt->sample_position == sampleData->samples.size())
			{
				// Reached the end of the sample
				sampleIt = this->live_samples.erase(sampleIt);
				continue;
			}

			unsigned bytes_to_mix =
			    std::min(len, (int)(sampleData->samples.size() - sampleIt->sample_position));
			SDL_MixAudio(stream, sampleData->samples.data() + sampleIt->sample_position,
			             this->output_spec.format, bytes_to_mix, sample_mix_volume);
			sampleIt->sample_position += bytes_to_mix;
			LogAssert(sampleIt->sample_position <= sampleData->samples.size());

			sampleIt++;
		}
	}

	// Called by SDL (with the stream locked) when the device needs more data
	void streamCallback(SDL_AudioStream *stream, int len)
	{
		// Always provide whole frames
		const int frame_size = SDL_AUDIO_FRAMESIZE(this->output_spec);
		len = ((len + frame_size - 1) / frame_size) * frame_size;
		this->mix_buffer.resize(len);
		this->mixingCallback(this->mix_buffer.data(), len);
		SDL_PutAudioStreamData(stream, this->mix_buffer.data(), len);
	}

	bool isValid() const { return valid; }

	SDLRawBackend(int concurrent_sample_count)
	    : SoundBackend(concurrent_sample_count), overall_volume(1.0f), music_volume(1.0f),
	      sound_volume(1.0f), music_playing(false), music_callback_data(nullptr),
	      music_queue_size(2)
	{
		preferred_format.channels = 2;
		preferred_format.format = AudioFormat::SampleFormat::PCM_SINT16;
		preferred_format.frequency = 22050;
		LogInfo("Current audio driver: {0}", SDL_GetCurrentAudioDriver());
		LogWarning("Changing audio drivers is not currently implemented!");
		int numDevices = 0;
		SDL_AudioDeviceID *devices = SDL_GetAudioPlaybackDevices(&numDevices);

		LogInfo("Number of audio devices: {0}", numDevices);
		if (numDevices < 1)
		{
			SDL_free(devices);
			LogWarning("No audio devices found!");
			valid = false;
			return;
		}
		for (int i = 0; i < numDevices; ++i)
		{
			LogInfo("Device {0}: {1}", i, SDL_GetAudioDeviceName(devices[i]));
		}
		SDL_free(devices);
		LogWarning("Selecting audio devices not currently implemented! Selecting default device.");

		// We always mix in this format, SDL converts it to whatever the device uses
		output_spec.channels = 2;
		output_spec.format = SDL_AUDIO_S16LE;
		output_spec.freq = 22050;
		stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &output_spec,
		                                   unwrap_callback, this);
		if (!stream)
		{
			LogWarning("Failed to open audio device: {0}", SDL_GetError());
			valid = false;
			return;
		}

		SDL_AudioDeviceID devID = SDL_GetAudioStreamDevice(stream);
		LogInfo("Using audio device: {0}", SDL_GetAudioDeviceName(devID));
		SDL_AudioSpec device_spec;
		int device_sample_frames = 0;
		if (SDL_GetAudioDeviceFormat(devID, &device_spec, &device_sample_frames))
		{
			LogWarning("Audio device format: Channels {0}, format: {1} {2} {3} {4}bit, freq {5}, "
			           "samples {6}",
			           (int)device_spec.channels,
			           SDL_AUDIO_ISSIGNED(device_spec.format) ? "signed" : "unsigned",
			           SDL_AUDIO_ISFLOAT(device_spec.format) ? "float" : "int",
			           SDL_AUDIO_ISBIGENDIAN(device_spec.format) ? "BE" : "LE",
			           SDL_AUDIO_BITSIZE(device_spec.format), (int)device_spec.freq,
			           device_sample_frames);
		}

		SDL_ResumeAudioStreamDevice(stream);
		valid = true;
	}
	void playSample(sp<Sample> sample, float gain) override
	{
		// Clamp to 0..1
		gain = std::min(1.0f, std::max(0.0f, gain));
		if (!sample->backendData)
		{
			sample->backendData.reset(new SDLSampleData(sample, this->output_spec));
		}
		{
			std::lock_guard<std::recursive_mutex> l(this->audio_lock);
			if (this->live_samples.size() > this->concurrent_samples)
			{
				LogInfo("Skipping sound {0} as we already have {1} on queue", sample->path,
				        this->live_samples.size());
				return;
			}
			this->live_samples.emplace_back(sample, gain);
		}
		LogInfo("Placed sound {0} on queue", sample->path);
	}

	void playMusic(std::function<void(void *)> finishedCallback, void *callbackData) override
	{
		std::lock_guard<std::recursive_mutex> l(this->audio_lock);
		while (!music_queue.empty())
			music_queue.pop();
		music_finished_callback = finishedCallback;
		music_callback_data = callbackData;
		music_playing = true;
		this->get_music_future =
		    fw().threadPoolEnqueue(std::mem_fn(&SDLRawBackend::getMoreMusic), this);
		LogInfo("Playing music on SDL backend");
	}

	void setTrack(sp<MusicTrack> track) override
	{
		std::lock_guard<std::recursive_mutex> l(this->audio_lock);
		LogInfo("Setting track to {0}", track->path);
		this->track = track;
		while (!music_queue.empty())
			music_queue.pop();
	}

	void stopMusic() override
	{
		std::shared_future<void> outstanding_get_music;
		{
			std::lock_guard<std::recursive_mutex> l(this->audio_lock);
			this->music_playing = false;
			this->track = nullptr;
			if (this->get_music_future.valid())
				outstanding_get_music = std::move(this->get_music_future);
			while (!music_queue.empty())
				music_queue.pop();
		}
		if (outstanding_get_music.valid())
			outstanding_get_music.wait();
	}

	~SDLRawBackend() override
	{
		// Pause the device (which waits for any running callback to finish) and stop any
		// outstanding music threads to ensure everything is dead before destroying the device
		if (stream)
		{
			SDL_PauseAudioStreamDevice(stream);
		}
		this->stopMusic();
		if (stream)
		{
			// This also closes the device opened by SDL_OpenAudioDeviceStream()
			SDL_DestroyAudioStream(stream);
		}
		SDL_QuitSubSystem(SDL_INIT_AUDIO);
	}

	virtual const AudioFormat &getPreferredFormat() { return preferred_format; }

	float getGain(Gain g) override
	{
		float reqGain = 0;
		switch (g)
		{
			case Gain::Global:
				reqGain = overall_volume;
				break;
			case Gain::Sample:
				reqGain = sound_volume;
				break;
			case Gain::Music:
				reqGain = music_volume;
				break;
		}
		return reqGain;
	}
	void setGain(Gain g, float f) override
	{
		// Clamp to 0..1
		f = std::min(1.0f, std::max(0.0f, f));
		switch (g)
		{
			case Gain::Global:
				overall_volume = f;
				break;
			case Gain::Sample:
				sound_volume = f;
				break;
			case Gain::Music:
				music_volume = f;
				break;
		}
	}
};

void unwrap_callback(void *userdata, SDL_AudioStream *stream, int additional_amount,
                     int total_amount [[maybe_unused]])
{
	if (additional_amount <= 0)
	{
		return;
	}
	auto backend = reinterpret_cast<SDLRawBackend *>(userdata);
	backend->streamCallback(stream, additional_amount);
}

class SDLRawBackendFactory : public SoundBackendFactory
{
  public:
	SoundBackend *create(int concurrent_sample_count) override
	{
		LogWarning("Creating SDLRaw sound backend (Might have issues!)");
		if (!SDL_InitSubSystem(SDL_INIT_AUDIO))
		{
			LogWarning("Failed to init SDL_AUDIO - {0}", SDL_GetError());
			return nullptr;
		}
		// We do sw mixing so can support "any" concurrent sample count (though realistically
		// limited by cpu performance)
		auto *backend = new SDLRawBackend(concurrent_sample_count);
		if (backend->isValid())
		{
			return backend;
		}
		delete backend;
		return nullptr;
	}

	~SDLRawBackendFactory() override = default;
};

}; // anonymous namespace

namespace OpenApoc
{
SoundBackendFactory *getSDLSoundBackend() { return new SDLRawBackendFactory(); }
} // namespace OpenApoc
