#pragma once


//Includes
#include <atomic>
#include <filesystem>
#include <string>
#include <thread>
#include "Shared.h"


//Music files are too big to keep in memory, and reading a file can stall for any amount
//of time, so the audio thread must never do it. This thread reads the files in small
//pieces, ahead of time, into one mailbox per track.
//
//It only reads when a mailbox has room. The audio thread only takes music from a track
//you can hear --> a silent track's mailbox stays full and its file is left alone.
class MusicStreamThread
{
public:
	MusicStreamThread(SharedChannels& InChannels, SharedStats& InStats);
	~MusicStreamThread();

	bool Start(const std::filesystem::path Files[TrackCount], std::wstring& OutError);
	void Stop();


private:
	struct DecoderData;	//keeps miniaudio out of this header

	//Variables --> Shared
	SharedChannels& Channels;
	SharedStats& Stats;

	//Variables --> Thread
	std::thread Thread;
	std::atomic<bool> bIsRunning{false};

	//Variables --> Hidden
	DecoderData* Decoders = nullptr;


	//Methods
	void Run();
	bool ReadPiece(int Track);
};
