#pragma once


//Includes
#include <atomic>
#include <cstdint>
#include "Mailbox.h"


//Constants
constexpr int SampleRate = 48000;
constexpr int ChannelCount = 2;

constexpr int TrackCount = 2;
constexpr int TrackCalm = 0;
constexpr int TrackChase = 1;

constexpr int EmitterCount = 512;	//the overload key simulates a crowd of this many emitters


//Enums
enum class EInputEvent : uint8_t	//window thread --> game thread
{
	Kick,
	Snare,
	EnemySpotted,
	EnemyDead,
	OverloadOn,
	OverloadOff,
};

enum class ESoundId : uint8_t
{
	Kick,
	Snare,
};

enum class EAudioMessageType : uint8_t	//game thread --> audio thread
{
	PlaySound,
	SetMusic,
	UpdateEmitter,	//an emitter moved (newer updates replace older ones)
};


//Structs
struct AudioMessage
{
	EAudioMessageType Type = EAudioMessageType::PlaySound;
	ESoundId Sound = ESoundId::Kick;
	int16_t Emitter = -1;	//PlaySound: -1 = use Pan below
	int16_t Track = 0;
	float Gain = 1.0f;
	float Pan = 0.5f;		//0 = left, 1 = right
	float Pitch = 1.0f;
};

//All the mailboxes between the threads. No mutex anywhere.
struct SharedChannels
{
	Mailbox<EInputEvent> Input{256};			//window thread --> game thread
	Mailbox<AudioMessage> AudioMessages{1024};	//game thread --> audio thread
	Mailbox<float> CalmMusic{32768};			//music stream thread --> audio thread
	Mailbox<float> ChaseMusic{32768};			//(stereo samples, about a third of a second)
	Mailbox<float> Scope{8192};					//audio thread --> window thread (the wave)

	Mailbox<float>& GetMusic(int Track) { return Track == TrackCalm ? CalmMusic : ChaseMusic; }
};

//Each number is written by ONE thread and read by the window thread.
struct SharedStats
{
	//Game Thread
	std::atomic<uint64_t> MessagesSent{0};
	std::atomic<uint64_t> UpdatesSkipped{0};
	std::atomic<bool> bOverload{false};

	//Music Stream Thread
	std::atomic<uint64_t> FramesRead[TrackCount]{};

	//Audio Thread
	std::atomic<int> SoundsPlaying{0};
	std::atomic<float> TimeUsed{0.0f};			//share of the time limit used (recent peak)
	std::atomic<float> MusicGain[TrackCount]{};
	std::atomic<uint64_t> LateMusic{0};			//glitch: music was not ready in time
	std::atomic<uint64_t> OverTimeLimit{0};		//glitch: mixing took longer than the sound it made
};
