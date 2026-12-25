/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

namespace Zengram::Look {

// What the theme editor sets beyond the palette. Kept in
// tdata/zengram_look.json and inside exported themes as zengram.json.
struct Values {
	int radiusLarge = -1; // Bubble corners in px at 100%, -1 for default.
	int radiusSmall = -1;
	int glow = 100;
	int shadow = 0;
	int opacity = 100;
	bool tails = true;
	bool outline = false;
	int dim = 0;
	bool zenAnywhere = false;
	bool zenWater = true;
	bool zenWavesShown = false; // Instead of the horizon.
	int zenWaves = 100;
	bool zenRipples = true;
	bool zenMessageRing = false;
	bool zenGlow = true;
	bool zenSound = true;
	bool zenSurfacing = true;
	bool winterSnow = true;
	bool winterGarlands = true;

	friend inline bool operator==(const Values &, const Values &) = default;
};

[[nodiscard]] const Values &Current();
void Set(const Values &values);
[[nodiscard]] rpl::producer<> Changes();

[[nodiscard]] QByteArray Serialize(const Values &values);
[[nodiscard]] std::optional<Values> Parse(const QByteArray &json);

enum class Zen {
	Water,
	Ripples,
	MessageRing,
	Glow,
	Sound,
	Surfacing,
};
[[nodiscard]] bool ZenWanted(bool zenTheme);
[[nodiscard]] bool ZenEffect(Zen effect);

// In any theme, from December to February.
[[nodiscard]] bool WinterSnow();
[[nodiscard]] bool WinterGarlands();

} // namespace Zengram::Look
