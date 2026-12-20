#pragma once


//Includes
#include <atomic>
#include <deque>
#include <random>
#include <thread>
#include "Shared.h"


//Stands in for a game's main loop. 60 times per second it reads what the player did
//and tells the audio thread what should be heard. Never touches audio data itself.
class GameThread
{
public:
	GameThread(SharedChannels& InChannels, SharedStats& InStats);
	~GameThread();

	void Start();
	void Stop();


private:
	//Variables --> Shared
	SharedChannels& Channels;
	SharedStats& Stats;

	//Variables --> Thread
	std::thread Thread;
	std::atomic<bool> bIsRunning{false};

	//Variables --> Hidden
	std::deque<AudioMessage> WaitingMessages;	//important messages that didn't fit yet
	std::mt19937 Random{20261220u};
	bool bOverload = false;
	double Time = 0.0;
	int NextEmitter = 0;


	//Methods
	void Run();
	void HandleInput(EInputEvent Event);
	void SimulateCrowd();

	//Methods --> Sending
	void SendImportant(const AudioMessage& Message);	//must arrive, retried next tick if full
	void SendSkippable(const AudioMessage& Message);	//fine to drop, a newer one replaces it
	void ResendWaiting();
};
