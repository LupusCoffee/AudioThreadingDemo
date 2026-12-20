#include "MusicStreamThread.h"

#include <chrono>
#include <cstring>
#include "miniaudio.h"


static const int PieceFrames = 2048;	//one piece = about 43 ms of music
static const int PieceSamples = PieceFrames * ChannelCount;


struct MusicStreamThread::DecoderData
{
	ma_decoder Decoder[TrackCount];
	bool bIsOpen[TrackCount] = {};
	float Piece[PieceSamples];
};


//Setup
MusicStreamThread::MusicStreamThread(SharedChannels& InChannels, SharedStats& InStats)
	: Channels(InChannels), Stats(InStats)
{
}

MusicStreamThread::~MusicStreamThread()
{
	Stop();
}

bool MusicStreamThread::Start(const std::filesystem::path Files[TrackCount], std::wstring& OutError)
{
	Decoders = new DecoderData();

	//the decoder converts every file to the format the mixer uses
	ma_decoder_config Config = ma_decoder_config_init(ma_format_f32, ChannelCount, SampleRate);

	for (int Track = 0; Track < TrackCount; Track++)
	{
		if (ma_decoder_init_file_w(Files[Track].c_str(), &Config, &Decoders->Decoder[Track]) != MA_SUCCESS)
		{
			OutError = L"Could not open music file:\n" + Files[Track].wstring();
			Stop();
			return false;
		}

		Decoders->bIsOpen[Track] = true;
	}

	bIsRunning = true;
	Thread = std::thread([this] { Run(); });
	return true;
}

void MusicStreamThread::Stop()
{
	bIsRunning = false;

	if (Thread.joinable()) Thread.join();

	if (!Decoders) return;

	for (int Track = 0; Track < TrackCount; Track++)
	{
		if (Decoders->bIsOpen[Track]) ma_decoder_uninit(&Decoders->Decoder[Track]);
	}

	delete Decoders;
	Decoders = nullptr;
}


//Tick
void MusicStreamThread::Run()
{
	while (bIsRunning)
	{
		bool bReadSomething = false;

		for (int Track = 0; Track < TrackCount; Track++)
			bReadSomething |= ReadPiece(Track);

		//every mailbox is full --> nothing to do until the audio thread takes some
		if (!bReadSomething) std::this_thread::sleep_for(std::chrono::milliseconds(2));
	}
}

bool MusicStreamThread::ReadPiece(int Track)
{
	Mailbox<float>& MusicMailbox = Channels.GetMusic(Track);

	if (MusicMailbox.GetCapacity() - MusicMailbox.GetSizeApprox() < (size_t)PieceSamples) return false;


	ma_decoder& Decoder = Decoders->Decoder[Track];
	float* Piece = Decoders->Piece;

	int FramesDone = 0;
	int EmptyReads = 0;

	while (FramesDone < PieceFrames)
	{
		ma_uint64 FramesRead = 0;
		ma_decoder_read_pcm_frames(&Decoder, Piece + FramesDone * ChannelCount, PieceFrames - FramesDone, &FramesRead);
		FramesDone += (int)FramesRead;

		if (FramesRead > 0) continue;

		//end of the file --> back to the start so the music loops
		EmptyReads++;
		if (EmptyReads > 2) break;
		if (ma_decoder_seek_to_pcm_frame(&Decoder, 0) != MA_SUCCESS) break;
	}

	//only for an empty or broken file: fill the rest with silence
	if (FramesDone < PieceFrames)
		memset(Piece + FramesDone * ChannelCount, 0, sizeof(float) * (PieceFrames - FramesDone) * ChannelCount);


	//room was checked above and only this thread pushes here, so the whole piece always fits
	MusicMailbox.PushMany(Piece, PieceSamples);

	Stats.FramesRead[Track] += PieceFrames;

	return true;
}
