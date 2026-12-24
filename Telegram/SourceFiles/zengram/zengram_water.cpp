/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "zengram/zengram_water.h"

#include "ui/style/style_core_scale.h"

namespace Zengram::Water {
namespace {

constexpr auto kHorizonLevel = 0.2;
constexpr auto kHorizonLineWidth = 1.2;
constexpr auto kHorizonLineOpacity = 0.55;
constexpr auto kHorizonGlowOpacity = 0.2;
constexpr auto kHorizonGlowWidth = 0.54;
constexpr auto kHorizonGlowSquash = 0.16;
constexpr auto kHorizonGlowMaxHeight = 72.;

constexpr auto kLightStep = 38.;
constexpr auto kLightRadius = 1.3;
constexpr auto kLightGlowRadius = 6.;
constexpr auto kLightOpacity = 0.5;
constexpr auto kLightGlowOpacity = 0.22;

constexpr auto kSnowAreaPerFlake = 24000.;
constexpr auto kSnowMaxFlakes = 48;
constexpr auto kSnowFarShare = 0.55;
constexpr auto kSnowMeltDuration = 1.6;

constexpr auto kRingRadius = 230.;
constexpr auto kRingSquash = 0.42;
constexpr auto kRingLineWidth = 1.2;
constexpr auto kRingOpacity = 0.5;
constexpr auto kRingAppear = 0.08;
constexpr auto kSecondRingDelay = 0.09;
constexpr auto kSecondRingOpacity = 0.6;
constexpr auto kRingBubbleInset = 60.;

[[nodiscard]] QColor WithOpacity(QColor color, float64 opacity) {
	color.setAlphaF(std::clamp(color.alphaF() * opacity, 0., 1.));
	return color;
}

[[nodiscard]] float64 Random(uint32 index, uint32 salt) {
	auto value = index * 0x9E3779B1U + salt * 0x85EBCA77U;
	value = (value ^ (value >> 15)) * 0x2C1B3C6DU;
	value = (value ^ (value >> 12)) * 0x297A2D39U;
	return (value ^ (value >> 15)) / 4294967296.;
}

[[nodiscard]] QColor Mix(QColor a, QColor b, float64 ratio) {
	return QColor::fromRgbF(
		a.redF() + (b.redF() - a.redF()) * ratio,
		a.greenF() + (b.greenF() - a.greenF()) * ratio,
		a.blueF() + (b.blueF() - a.blueF()) * ratio);
}

[[nodiscard]] float64 HorizonGlowHeight(QSize fill) {
	return std::min(
		fill.width() * kHorizonGlowWidth * kHorizonGlowSquash,
		style::ConvertFloatScale(kHorizonGlowMaxHeight));
}

[[nodiscard]] float64 RingStartRadius(QRect bubble) {
	return std::max(
		bubble.width() / 2. - style::ConvertFloatScale(kRingBubbleInset),
		0.);
}

} // namespace

QRect HorizonRect(QSize fill) {
	const auto top = fill.height() * kHorizonLevel;
	const auto half = HorizonGlowHeight(fill)
		+ style::ConvertFloatScale(kHorizonLineWidth);
	return QRectF(
		0.,
		top - half,
		fill.width(),
		2 * half).toAlignedRect();
}

void PaintHorizon(
		QPainter &p,
		QSize fill,
		QColor color,
		float64 seconds,
		float64 strength) {
	const auto shimmer = (0.75 + 0.25 * std::sin(0.5 * seconds)) * strength;
	const auto width = float64(fill.width());
	const auto center = QPointF(width / 2., fill.height() * kHorizonLevel);
	const auto radius = width * kHorizonGlowWidth;
	if (radius < 1.) {
		return;
	}

	p.save();
	p.setRenderHint(QPainter::Antialiasing);
	p.setPen(Qt::NoPen);

	auto glow = QRadialGradient(QPointF(), radius);
	glow.setColorAt(0., WithOpacity(color, kHorizonGlowOpacity * shimmer));
	glow.setColorAt(1., WithOpacity(color, 0.));
	p.save();
	p.translate(center);
	p.scale(1., HorizonGlowHeight(fill) / radius);
	p.setBrush(glow);
	p.drawEllipse(QPointF(), radius, radius);
	p.restore();

	auto line = QLinearGradient(0., 0., width, 0.);
	line.setColorAt(0., WithOpacity(color, 0.));
	line.setColorAt(0.5, WithOpacity(color, kHorizonLineOpacity * shimmer));
	line.setColorAt(1., WithOpacity(color, 0.));
	const auto thickness = style::ConvertFloatScale(kHorizonLineWidth);
	p.fillRect(
		QRectF(0., center.y() - thickness / 2., width, thickness),
		line);

	p.restore();
}

void PaintGarland(QPainter &p, QSize fill, QColor color, float64 seconds) {
	const auto tints = std::array{
		color,
		QColor(0xdc, 0xe8, 0xff),
		QColor(0x7f, 0xd8, 0xe0),
		QColor(0xa9, 0x9c, 0xf5),
	};
	const auto width = float64(fill.width());
	const auto level = fill.height() * kHorizonLevel;
	const auto step = style::ConvertFloatScale(kLightStep);
	const auto radius = style::ConvertFloatScale(kLightRadius);
	const auto glowRadius = style::ConvertFloatScale(kLightGlowRadius);
	const auto count = int(width / step);

	p.save();
	p.setRenderHint(QPainter::Antialiasing);
	p.setPen(Qt::NoPen);
	for (auto i = 0; i < count; ++i) {
		const auto x = (width - (count - 1) * step) / 2. + i * step;
		const auto edge = 1. - std::abs(2. * x / width - 1.);
		const auto phase = Random(i, 1) * 2. * M_PI;
		const auto speed = 0.4 + 0.4 * Random(i, 2);
		const auto light = std::min(edge * 2., 1.)
			* (0.65 + 0.35 * std::sin(seconds * speed + phase));
		const auto tint = tints[i % tints.size()];
		const auto center = QPointF(x, level);
		auto glow = QRadialGradient(center, glowRadius);
		glow.setColorAt(0., WithOpacity(tint, kLightGlowOpacity * light));
		glow.setColorAt(1., WithOpacity(tint, 0.));
		p.setBrush(glow);
		p.drawEllipse(center, glowRadius, glowRadius);
		p.setBrush(WithOpacity(tint, kLightOpacity * light));
		p.drawEllipse(center, radius, radius);
	}
	p.restore();
}

void PaintSnow(QPainter &p, QSize fill, QColor color, float64 seconds) {
	const auto width = float64(fill.width());
	const auto height = float64(fill.height());
	const auto level = height * kHorizonLevel;
	const auto scale = style::ConvertFloatScale(1.);
	const auto count = std::min(
		int(width * height / (kSnowAreaPerFlake * scale * scale)),
		kSnowMaxFlakes);
	const auto white = Mix(color, Qt::white, 0.6);

	p.save();
	p.setRenderHint(QPainter::Antialiasing);
	p.setPen(Qt::NoPen);
	for (auto i = 0; i < count; ++i) {
		const auto depth = std::max(Random(i, 1) - kSnowFarShare, 0.)
			/ (1. - kSnowFarShare);
		const auto land = level + (height * 0.9 - level) * depth;
		const auto speed = (12. + 14. * depth + 5. * Random(i, 2)) * scale;
		const auto falling = land / speed;
		const auto period = falling + kSnowMeltDuration;
		const auto total = seconds / period + Random(i, 3);
		const auto cycle = std::floor(total);
		const auto elapsed = (total - cycle) * period;
		const auto melted = std::clamp(
			(elapsed - falling) / kSnowMeltDuration,
			0.,
			1.);
		const auto start = Random(i, 4 + uint32(int64(cycle) & 0xFFFF));
		const auto sway = std::sin(elapsed * 0.6 + i) * 7. * scale;
		const auto radius = (0.8 + 0.8 * depth) * scale;
		const auto opacity = (0.3 + 0.12 * depth)
			* std::min(elapsed, 1.)
			* (1. - melted);
		p.setBrush(WithOpacity(white, opacity));
		p.drawEllipse(
			QPointF(start * width + sway, std::min(elapsed * speed, land)),
			radius * (1. + melted),
			radius * (1. - 0.6 * melted));
	}
	p.restore();
}

QRect RingRect(QRect bubble) {
	const auto radius = RingStartRadius(bubble)
		+ style::ConvertFloatScale(kRingRadius + kRingLineWidth);
	const auto center = QRectF(bubble).center();
	return QRectF(
		center.x() - radius,
		center.y() - radius * kRingSquash,
		radius * 2,
		radius * 2 * kRingSquash
	).toAlignedRect().marginsAdded({ 1, 1, 1, 1 });
}

void PaintRing(QPainter &p, QRect bubble, QColor color, float64 progress) {
	const auto center = QRectF(bubble).center();
	const auto start = RingStartRadius(bubble);
	const auto paint = [&](float64 value, float64 opacity) {
		if (value <= 0. || value >= 1.) {
			return;
		}
		const auto radius = start
			+ style::ConvertFloatScale(kRingRadius) * value;
		const auto fade = (1. - value) * (1. - value);
		const auto appear = std::min(value / kRingAppear, 1.);
		p.setPen(QPen(
			WithOpacity(color, kRingOpacity * opacity * fade * appear),
			style::ConvertFloatScale(kRingLineWidth)));
		p.drawEllipse(center, radius, radius * kRingSquash);
	};
	p.save();
	p.setRenderHint(QPainter::Antialiasing);
	p.setBrush(Qt::NoBrush);
	paint(progress, 1.);
	paint(progress - kSecondRingDelay, kSecondRingOpacity);
	p.restore();
}

} // namespace Zengram::Water
