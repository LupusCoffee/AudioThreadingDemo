//Threaded Game Audio Demo
//
//Four threads, connected only by lock-free mailboxes:
//
//   window thread  --input-->  game thread  --messages-->  audio thread
//                                                              ^
//                              music stream thread  --music----+

#include <chrono>
#include <filesystem>
#include <string>
#include <thread>
#include <windows.h>

#include "AudioThread.h"
#include "Display.h"
#include "GameThread.h"
#include "MusicStreamThread.h"
#include "Shared.h"
#include "SoundBank.h"


//Helpers
static std::filesystem::path GetProgramFolder()
{
	wchar_t Path[MAX_PATH] = {};
	GetModuleFileNameW(nullptr, Path, MAX_PATH);

	return std::filesystem::path(Path).parent_path();
}

static bool FindAudioFile(const wchar_t* FolderName, const wchar_t* FileName, std::filesystem::path& OutFile)
{
	//the folder sits next to the program, or a few folders above it (the project folder)
	std::filesystem::path Folder = GetProgramFolder();

	for (int i = 0; i < 4; i++)
	{
		if (std::filesystem::exists(Folder / FolderName)) break;

		Folder = Folder.parent_path();
	}

	const wchar_t* Extensions[] = {L".wav", L".flac", L".mp3"};

	for (const wchar_t* Extension : Extensions)
	{
		std::filesystem::path Candidate = Folder / FolderName / (std::wstring(FileName) + Extension);
		if (!std::filesystem::exists(Candidate)) continue;

		OutFile = Candidate;
		return true;
	}

	return false;
}

static int Fail(const std::wstring& Message)
{
	MessageBoxW(nullptr, Message.c_str(), L"Threaded Game Audio Demo", MB_OK | MB_ICONERROR);
	return 1;
}


int WINAPI WinMain(HINSTANCE Instance, HINSTANCE, LPSTR, int)
{
	SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

	SharedChannels Channels;
	SharedStats Stats;


	//Sound effect files (a missing one just stays silent)
	std::filesystem::path KickFile;
	std::filesystem::path SnareFile;
	FindAudioFile(L"sounds", L"kick", KickFile);
	FindAudioFile(L"sounds", L"snare", SnareFile);

	SoundBank Sounds = LoadSoundBank(KickFile, SnareFile);


	//Music files
	std::wstring Error;
	std::filesystem::path MusicFiles[TrackCount];
	if (!FindAudioFile(L"music", L"calm", MusicFiles[TrackCalm])) return Fail(L"Missing music file: music/calm (.wav, .flac or .mp3)");
	if (!FindAudioFile(L"music", L"chase", MusicFiles[TrackChase])) return Fail(L"Missing music file: music/chase (.wav, .flac or .mp3)");


	//Music stream thread goes first, so music is ready before anything plays
	MusicStreamThread MusicStream(Channels, Stats);
	if (!MusicStream.Start(MusicFiles, Error)) return Fail(Error);

	auto GiveUpTime = std::chrono::steady_clock::now() + std::chrono::seconds(3);
	while (Channels.CalmMusic.GetSizeApprox() < Channels.CalmMusic.GetCapacity() / 2)
	{
		if (std::chrono::steady_clock::now() > GiveUpTime) break;

		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	}


	//Audio thread
	AudioThread Audio(Channels, Stats, Sounds);
	if (!Audio.Start()) return Fail(L"Could not open the sound output device.");


	//Game thread
	GameThread Game(Channels, Stats);
	Game.Start();


	//This thread becomes the window thread until the window is closed
	int Result = RunDisplay(Instance, Channels, Stats);


	//Stop in reverse order: first the thread that sends, then the threads that receive
	Game.Stop();
	Audio.Stop();
	MusicStream.Stop();

	return Result;
}
