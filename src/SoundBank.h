#pragma once


//Includes
#include <filesystem>
#include <vector>
#include "Shared.h"


//The short sound effects. Loaded fully into memory once at startup and never
//changed after, so any thread can read them.
struct SoundBank
{
	std::vector<float> Kick;
	std::vector<float> Snare;

	const std::vector<float>& Get(ESoundId Sound) const
	{
		if (Sound == ESoundId::Snare) return Snare;

		return Kick;
	}
};

//a missing file just leaves that sound empty (= silent)
SoundBank LoadSoundBank(const std::filesystem::path& KickFile, const std::filesystem::path& SnareFile);
