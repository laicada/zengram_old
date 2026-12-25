/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

namespace Zengram {

// A thin crack going down from the top edge, unique for each account.
struct CrackLine {
	std::vector<QPointF> points;
	float64 from = 0.; // Distance from the top where the line starts growing.
	float64 length = 0.;
	float64 width = 0.;
};

struct CrackShape {
	std::vector<CrackLine> lines; // The first one is the main crack.
	float64 length = 0.; // Distance to grow until every line is complete.
	QSize size;
};

struct CrackColors {
	QColor line;
	QColor glow;
	QColor edge; // The other side of the crack, gives it some depth.
};

[[nodiscard]] CrackShape GenerateCrack(uint64 seed, float64 scale);
[[nodiscard]] CrackColors CrackColorsOn(QColor background);

// The area that reacts to the mouse, wider than the line itself.
[[nodiscard]] QPainterPath CrackArea(const CrackShape &shape, float64 width);

void PaintCrack(
	QPainter &p,
	const CrackShape &shape,
	const CrackColors &colors,
	float64 scale,
	float64 progress);

} // namespace Zengram
