#include "GameThread.h"

#include <chrono>
#include <cmath>


static const double TickSeconds = 1.0 / 60.0;

//overload: sent every tick, way more than the mailbox can hold
static const int CrowdUpdatesPerTick = 2000;
static const int CrowdSoundsPerTick = 4;


//Setup
GameThread::GameThread(SharedChannels& InChannels, SharedStats& InStats)
	: Channels(InChannels), Stats(InStats)
{
}

GameThread::~GameThread()
{
	Stop();
}

void GameThread::Start()
{
	bIsRunning = true;
	Thread = std::thread([this] { Run(); });
}

void GameThread::Stop()
{
	bIsRunning = false;

	if (Thread.joinable()) Thread.join();
}


//Tick
void GameThread::Run()
{
	using Clock = std::chrono::steady_clock;
	auto Tick = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(TickSeconds));
	auto NextTick = Clock::now();

	while (bIsRunning)
	{
		//important messages from earlier ticks go first, to keep their order
		ResendWaiting();

		EInputEvent Event;
		while (Channels.Input.Pop(Event))
			HandleInput(Event);

		if (bOverload) SimulateCrowd();

		Time += TickSeconds;
		NextTick += Tick;
		std::this_thread::sleep_until(NextTick);
	}
}


//Input
void GameThread::HandleInput(EInputEvent Event)
{
	AudioMessage Message;

	switch (Event)
	{
		case EInputEvent::Kick:
			Message.Type = EAudioMessageType::PlaySound;
			Message.Sound = ESoundId::Kick;
			Message.Gain = 0.8f;
			SendImportant(Message);
			break;

		case EInputEvent::Snare:
			Message.Type = EAudioMessageType::PlaySound;
			Message.Sound = ESoundId::Snare;
			Message.Gain = 0.9f;
			SendImportant(Message);
			break;

		case EInputEvent::EnemySpotted:
			Message.Type = EAudioMessageType::SetMusic;
			Message.Track = TrackChase;
			SendImportant(Message);
			break;

		case EInputEvent::EnemyDead:
			Message.Type = EAudioMessageType::SetMusic;
			Message.Track = TrackCalm;
			SendImportant(Message);
			break;

		case EInputEvent::OverloadOn:
			bOverload = true;
			Stats.bOverload = true;
			break;

		case EInputEvent::OverloadOff:
			bOverload = false;
			Stats.bOverload = false;
			break;
	}
}


//Overload
void GameThread::SimulateCrowd()
{
	//pretend a crowd of emitters is moving around and making noise

	std::uniform_int_distribution<int> RandomEmitter(0, EmitterCount - 1);

	//sounds first, so the position updates don't crowd them out
	for (int i = 0; i < CrowdSoundsPerTick; i++)
	{
		AudioMessage Sound;
		Sound.Type = EAudioMessageType::PlaySound;
		Sound.Sound = ESoundId::Kick;
		Sound.Emitter = (int16_t)RandomEmitter(Random);
		Sound.Gain = 0.10f;

		SendSkippable(Sound);
	}

	for (int i = 0; i < CrowdUpdatesPerTick; i++)
	{
		int Emitter = NextEmitter;
		NextEmitter = (NextEmitter + 1) % EmitterCount;

		AudioMessage Update;
		Update.Type = EAudioMessageType::UpdateEmitter;
		Update.Emitter = (int16_t)Emitter;
		Update.Pan = 0.5f + 0.45f * (float)std::sin(Time * 0.7 + Emitter * 0.1);

		SendSkippable(Update);
	}
}


//Sending
void GameThread::SendImportant(const AudioMessage& Message)
{
	//if older messages are still waiting, queue behind them (keeps the order)
	if (WaitingMessages.empty() && Channels.AudioMessages.Push(Message))
	{
		Stats.MessagesSent++;
		return;
	}

	WaitingMessages.push_back(Message);
}

void GameThread::SendSkippable(const AudioMessage& Message)
{
	if (Channels.AudioMessages.Push(Message)) Stats.MessagesSent++;
	else Stats.UpdatesSkipped++;
}

void GameThread::ResendWaiting()
{
	while (!WaitingMessages.empty() && Channels.AudioMessages.Push(WaitingMessages.front()))
	{
		WaitingMessages.pop_front();
		Stats.MessagesSent++;
	}
}
