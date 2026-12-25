/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

namespace Zengram::Water {

// The horizon of the ZEN chat background: a thin line of light over dark
// water, strength is 1. for the default look.
[[nodiscard]] QRect HorizonRect(QSize fill);
void PaintHorizon(
	QPainter &p,
	QSize fill,
	QColor color,
	float64 seconds,
	float64 strength);

// Moving waves, the other look of the ZEN chat background.
void PaintWaves(
	QPainter &p,
	QSize fill,
	QColor color,
	float64 seconds,
	float64 strength);

// Colored garlands hanging from the top and along the sides.
[[nodiscard]] QRegion GarlandsRegion(QSize fill, int top);
void PaintGarlands(
	QPainter &p,
	QSize fill,
	int top,
	QColor wire,
	float64 seconds);

// A small garland along the top of some panel, the sag is already scaled.
[[nodiscard]] int GarlandHeight(int sag);
void PaintGarland(
	QPainter &p,
	int width,
	int sag,
	QColor wire,
	float64 seconds);

// Falling snow, looks like the one in the main menu cover.
void PaintSnow(QPainter &p, QSize fill, QColor color, float64 seconds);

// A circle on the water spreading from under a message bubble.
[[nodiscard]] QRect RingRect(QRect bubble);
void PaintRing(QPainter &p, QRect bubble, QColor color, float64 progress);

} // namespace Zengram::Water
