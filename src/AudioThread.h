#pragma once


//Includes
#include <cstdint>
#include "Shared.h"
#include "SoundBank.h"
struct ma_device;


//The operating system creates this thread and calls Render() every few milliseconds,
//asking for the next piece of sound. If Render() is ever late, the speakers crackle.
//So inside it: NO locks, NO waiting, NO memory allocation, NO file access.
//Everything it needs arrives through mailboxes.
class AudioThread
{
public:
	AudioThread(SharedChannels& InChannels, SharedStats& InStats, const SoundBank& InSounds);
	~AudioThread();

	bool Start();
	void Stop();

	void Render(float* Output, uint32_t FrameCount);	//runs ON the audio thread


private:
	static constexpr int VoiceCount = 32;
	static constexpr int ScratchFrames = 1024;

	//Structs
	struct Voice	//one sound effect that is playing right now
	{
		const float* Samples = nullptr;
		size_t Length = 0;
		double Position = 0.0;
		double Rate = 1.0;
		float GainLeft = 0.0f;
		float GainRight = 0.0f;
		uint64_t StartOrder = 0;
		bool bIsActive = false;
	};

	struct MusicTrack
	{
		float Gain = 0.0f;		//where the fade is now (0 to 1)
		float Target = 0.0f;	//where the fade is going
	};


	//Variables --> Shared
	SharedChannels& Channels;
	SharedStats& Stats;
	const SoundBank& Sounds;

	//Variables --> Hidden
	ma_device* Device = nullptr;

	//Variables --> Hidden, only ever touched by the audio thread
	Voice Voices[VoiceCount];
	MusicTrack Music[TrackCount];
	float EmitterPan[EmitterCount];
	float Scratch[ScratchFrames * ChannelCount];
	uint64_t VoicesStarted = 0;
	unsigned ScopeCounter = 0;
	float TimeUsedPeak = 0.0f;


	//Methods
	void HandleMessage(const AudioMessage& Message);
	void StartVoice(const AudioMessage& Message);

	//Methods --> Mixing
	bool MixMusic(int Track, float* Output, uint32_t FrameCount);
	int MixVoices(float* Output, uint32_t FrameCount);
};
