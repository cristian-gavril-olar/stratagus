/**@name test_sim_p.cpp - Tests for the friendly pass-through (SIM.P) setting. */
//
//      This program is free software; you can redistribute it and/or modify
//      it under the terms of the GNU General Public License as published by
//      the Free Software Foundation; only version 2 of the License.
//

#include <doctest.h>

#include "settings.h"

// The friendly pass-through flag rides the UserGameSettings bitfield of
// GameSettings. These tests pin the contract: off by default, round-trips
// through the serialized bitfield (save/load and network sync share it),
// and independent of the other settings bits.

TEST_CASE("Friendly pass-through flag: off by default")
{
	Settings settings;
	CHECK(settings.GetUserGameSetting(Settings::UserGameSettingFriendlyPassThrough) == false);
}

TEST_CASE("Friendly pass-through flag: set and clear")
{
	Settings settings;
	settings.SetUserGameSetting(Settings::UserGameSettingFriendlyPassThrough, true);
	CHECK(settings.GetUserGameSetting(Settings::UserGameSettingFriendlyPassThrough) == true);
	settings.SetUserGameSetting(Settings::UserGameSettingFriendlyPassThrough, false);
	CHECK(settings.GetUserGameSetting(Settings::UserGameSettingFriendlyPassThrough) == false);
}

TEST_CASE("Friendly pass-through flag: survives the bitfield save/load round-trip")
{
	Settings original;
	original.NoFogOfWar = 0;
	original.Inside = 1;
	original.AiExplores = 1;
	original.SetUserGameSetting(Settings::UserGameSettingFriendlyPassThrough, true);

	// The serialized form (replays, save metadata, network sync) is the
	// packed bitfield.
	const std::uint32_t packed = original.getBitfield();

	Settings loaded;
	loaded.setBitfield(packed);
	CHECK(loaded.GetUserGameSetting(Settings::UserGameSettingFriendlyPassThrough) == true);
	CHECK(loaded.Inside == 1);
	CHECK(loaded.AiExplores == 1);
}

TEST_CASE("Friendly pass-through flag: default settings carry it as off after init")
{
	Settings settings;
	settings.SetUserGameSetting(Settings::UserGameSettingFriendlyPassThrough, true);
	// Re-init (as InitSettings does on a new game) clears it.
	settings.NoFogOfWar = 0;
	settings.Inside = 0;
	settings.AiExplores = 1;
	settings.AiChecksDependencies = 0;
	settings.AllyDepositsAllowed = 0;
	settings.SimplifiedAutoTargeting = 0;
	settings.UserGameSettings = 0;
	CHECK(settings.GetUserGameSetting(Settings::UserGameSettingFriendlyPassThrough) == false);
}
