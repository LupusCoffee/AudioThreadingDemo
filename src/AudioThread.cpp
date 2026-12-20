#include "AudioThread.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include "miniaudio.h"


static const float HalfPi = 1.57079632679f;
static const float MusicVolume = 0.55f;
static const float MusicFadeSeconds = 1.5f;
static const float MusicFadeStep = 1.0f / (MusicFadeSeconds * SampleRate);


static void DeviceCallback(ma_device* Device, void* Output, const void* Input, ma_uint32 FrameCount)
{
	(void)Input;

	AudioThread* Audio = (AudioThread*)Device->pUserData;
	Audio->Render((float*)Output, FrameCount);
}


//Setup
AudioThread::AudioThread(SharedChannels& InChannels, SharedStats& InStats, const SoundBank& InSounds)
	: Channels(InChannels), Stats(InStats), Sounds(InSounds)
{
	std::fill(std::begin(EmitterPan), std::end(EmitterPan), 0.5f);

	//calm track fades in when the program starts
	Music[TrackCalm].Target = 1.0f;
}

AudioThread::~AudioThread()
{
	Stop();
}

bool AudioThread::Start()
{
	ma_device_config Config = ma_device_config_init(ma_device_type_playback);
	Config.playback.format = ma_format_f32;
	Config.playback.channels = ChannelCount;
	Config.sampleRate = SampleRate;
	Config.periodSizeInFrames = 480;	//ask for the next 10 ms at a time
	Config.dataCallback = DeviceCallback;
	Config.pUserData = this;

	Device = new ma_device();

	if (ma_device_init(nullptr, &Config, Device) != MA_SUCCESS)
	{
		delete Device;
		Device = nullptr;
		return false;
	}

	if (ma_device_start(Device) != MA_SUCCESS)
	{
		Stop();
		return false;
	}

	return true;
}

void AudioThread::Stop()
{
	if (!Device) return;

	ma_device_uninit(Device);	//stops the audio thread and waits for it
	delete Device;
	Device = nullptr;
}


//Render
void AudioThread::Render(float* Output, uint32_t FrameCount)
{
	auto StartTime = std::chrono::steady_clock::now();


	//Messages from the game thread
	//never waits: when there are no more messages, Pop just returns false
	AudioMessage Message;
	while (Channels.AudioMessages.Pop(Message))
		HandleMessage(Message);


	//Mixing
	std::fill(Output, Output + FrameCount * ChannelCount, 0.0f);

	bool bMusicWasLate = false;
	for (int Track = 0; Track < TrackCount; Track++)
		bMusicWasLate |= MixMusic(Track, Output, FrameCount);

	int SoundsPlaying = MixVoices(Output, FrameCount);


	//Keep in range + send a thinned-out copy to the display
	for (uint32_t Frame = 0; Frame < FrameCount; Frame++)
	{
		float& Left = Output[Frame * 2];
		float& Right = Output[Frame * 2 + 1];

		Left = std::clamp(Left, -1.0f, 1.0f);
		Right = std::clamp(Right, -1.0f, 1.0f);

		//every fourth frame. if the mailbox is full, the display just misses a point
		if (ScopeCounter % 4 == 0) Channels.Scope.Push(0.5f * (Left + Right));
		ScopeCounter++;
	}


	//Glitch measurement
	//a glitch = music wasn't ready in time, OR mixing took longer than the sound we were asked for
	std::chrono::duration<float> Elapsed = std::chrono::steady_clock::now() - StartTime;
	float TimeLimit = (float)FrameCount / SampleRate;
	float TimeUsed = Elapsed.count() / TimeLimit;

	if (bMusicWasLate) Stats.LateMusic++;
	if (TimeUsed > 1.0f) Stats.OverTimeLimit++;


	//Stats for the display
	TimeUsedPeak = std::max(TimeUsed, TimeUsedPeak * 0.97f);

	Stats.TimeUsed = TimeUsedPeak;
	Stats.SoundsPlaying = SoundsPlaying;

	for (int Track = 0; Track < TrackCount; Track++)
		Stats.MusicGain[Track] = Music[Track].Gain;
}


//Messages
void AudioThread::HandleMessage(const AudioMessage& Message)
{
	switch (Message.Type)
	{
		case EAudioMessageType::PlaySound:
			StartVoice(Message);
			break;

		case EAudioMessageType::SetMusic:
			for (int Track = 0; Track < TrackCount; Track++)
				Music[Track].Target = (Track == Message.Track) ? 1.0f : 0.0f;
			break;

		case EAudioMessageType::UpdateEmitter:
			if (Message.Emitter >= 0 && Message.Emitter < EmitterCount) EmitterPan[Message.Emitter] = Message.Pan;
			break;
	}
}

void AudioThread::StartVoice(const AudioMessage& Message)
{
	const std::vector<float>& Samples = Sounds.Get(Message.Sound);
	if (Samples.size() < 2) return;	//sound file is missing

	//use a free voice. if all are busy, replace the one that has played the longest
	Voice* Chosen = &Voices[0];

	for (Voice& Candidate : Voices)
	{
		if (!Candidate.bIsActive)
		{
			Chosen = &Candidate;
			break;
		}

		if (Candidate.StartOrder < Chosen->StartOrder) Chosen = &Candidate;
	}


	float Pan = Message.Pan;
	if (Message.Emitter >= 0 && Message.Emitter < EmitterCount) Pan = EmitterPan[Message.Emitter];
	Pan = std::clamp(Pan, 0.0f, 1.0f);

	VoicesStarted++;

	Chosen->Samples = Samples.data();
	Chosen->Length = Samples.size();
	Chosen->Position = 0.0;
	Chosen->Rate = std::clamp(Message.Pitch, 0.25f, 4.0f);
	Chosen->GainLeft = Message.Gain * std::cos(Pan * HalfPi);	//equal power panning
	Chosen->GainRight = Message.Gain * std::sin(Pan * HalfPi);
	Chosen->StartOrder = VoicesStarted;
	Chosen->bIsActive = true;
}


//Mixing
bool AudioThread::MixMusic(int Track, float* Output, uint32_t FrameCount)
{
	//returns true if the music stream thread didn't deliver in time (= a gap you would hear)

	MusicTrack& Current = Music[Track];

	//a silent track is left alone. its mailbox stays full, and THAT is what tells
	//the music stream thread to stop reading the file
	if (Current.Gain <= 0.0f && Current.Target <= 0.0f) return false;


	Mailbox<float>& MusicMailbox = Channels.GetMusic(Track);
	bool bWasLate = false;

	uint32_t Done = 0;
	while (Done < FrameCount)
	{
		uint32_t Frames = std::min<uint32_t>(FrameCount - Done, ScratchFrames);
		size_t Wanted = (size_t)Frames * ChannelCount;
		size_t Received = MusicMailbox.PopMany(Scratch, Wanted);

		if (Received < Wanted)
		{
			std::fill(Scratch + Received, Scratch + Wanted, 0.0f);
			bWasLate = true;
		}

		float* Out = Output + Done * ChannelCount;

		for (uint32_t Frame = 0; Frame < Frames; Frame++)
		{
			if (Current.Gain < Current.Target) Current.Gain = std::min(Current.Target, Current.Gain + MusicFadeStep);
			else if (Current.Gain > Current.Target) Current.Gain = std::max(Current.Target, Current.Gain - MusicFadeStep);

			//equal power curve --> loudness stays even during the crossfade
			float Volume = std::sin(Current.Gain * HalfPi) * MusicVolume;

			Out[Frame * 2] += Scratch[Frame * 2] * Volume;
			Out[Frame * 2 + 1] += Scratch[Frame * 2 + 1] * Volume;
		}

		Done += Frames;
	}

	return bWasLate;
}

int AudioThread::MixVoices(float* Output, uint32_t FrameCount)
{
	int Playing = 0;

	for (Voice& Current : Voices)
	{
		if (!Current.bIsActive) continue;

		Playing++;

		for (uint32_t Frame = 0; Frame < FrameCount; Frame++)
		{
			size_t Index = (size_t)Current.Position;

			if (Index + 1 >= Current.Length)
			{
				Current.bIsActive = false;
				break;
			}

			//read between two samples, so the pitch can change smoothly
			float Blend = (float)(Current.Position - (double)Index);
			float Sample = Current.Samples[Index] + (Current.Samples[Index + 1] - Current.Samples[Index]) * Blend;

			Output[Frame * 2] += Sample * Current.GainLeft;
			Output[Frame * 2 + 1] += Sample * Current.GainRight;

			Current.Position += Current.Rate;
		}
	}

	return Playing;
}
