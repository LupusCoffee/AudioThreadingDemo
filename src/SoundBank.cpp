#include "SoundBank.h"

#include "miniaudio.h"


static std::vector<float> LoadSound(const std::filesystem::path& File)
{
	std::vector<float> Samples;

	if (File.empty()) return Samples;

	//sound effects are mono, the mixer pans them itself
	ma_decoder_config Config = ma_decoder_config_init(ma_format_f32, 1, SampleRate);

	ma_decoder Decoder;
	if (ma_decoder_init_file_w(File.c_str(), &Config, &Decoder) != MA_SUCCESS) return Samples;

	float Piece[4096];

	while (true)
	{
		ma_uint64 FramesRead = 0;
		ma_decoder_read_pcm_frames(&Decoder, Piece, 4096, &FramesRead);
		if (FramesRead == 0) break;

		Samples.insert(Samples.end(), Piece, Piece + FramesRead);
	}

	ma_decoder_uninit(&Decoder);

	return Samples;
}

SoundBank LoadSoundBank(const std::filesystem::path& KickFile, const std::filesystem::path& SnareFile)
{
	SoundBank Bank;
	Bank.Kick = LoadSound(KickFile);
	Bank.Snare = LoadSound(SnareFile);

	return Bank;
}
