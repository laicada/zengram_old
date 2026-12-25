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

constexpr auto kWavesDownscale = 8;
constexpr auto kWavesOpacity = 0.11;

constexpr auto kLightStep = 24.;
constexpr auto kLightRadius = 2.2;
constexpr auto kLightGlowRadius = 10.;
constexpr auto kLightOpacity = 0.85;
constexpr auto kLightGlowOpacity = 0.35;
constexpr auto kWireOpacity = 0.22;
constexpr auto kGarlandSegments = 24;
constexpr auto kGarlandRoomShare = 0.9;
constexpr auto kGarlandMaxSag = 104.;
constexpr auto kGarlandSideWidth = 44.;
constexpr auto kGarlandSmallSpan = 130.;
constexpr auto kGarlandBackSag = 1.7;

constexpr auto kSnowAreaPerFlake = 11000.;
constexpr auto kSnowMaxFlakes = 100;
constexpr auto kSnowDuration = 10.;
constexpr auto kSnowAppear = 0.02;
constexpr auto kSnowMaxRadius = 8.;

constexpr auto kRingRadius = 230.;
constexpr auto kRingSquash = 0.42;
constexpr auto kRingLineWidth = 1.2;
constexpr auto kRingOpacity = 0.5;
constexpr auto kRingAppear = 0.08;
constexpr auto kSecondRingDelay = 0.09;
constexpr auto kSecondRingOpacity = 0.6;
constexpr auto kRingBubbleInset = 60.;

[[nodiscard]] bool Clipped(const QPainter &p, const QRectF &rect) {
	return p.hasClipping() && !p.clipBoundingRect().intersects(rect);
}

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

// The same snowflake and dots as in the main menu cover, in real pixels.
[[nodiscard]] const std::vector<QImage> &SnowSprites(
		float64 ratio,
		QColor color) {
	static auto cache = std::vector<QImage>();
	static auto cacheRatio = 0.;
	static auto cacheColor = QColor();
	if (cacheRatio == ratio && cacheColor == color) {
		return cache;
	}
	cacheRatio = ratio;
	cacheColor = color;
	cache.clear();
	const auto scale = style::ConvertFloatScale(1.) * ratio;
	const auto add = [&](float64 radius, Fn<void(QPainter&)> paint) {
		const auto side = int(std::ceil(radius * 2. * scale)) + 2;
		auto image = QImage(side, side, QImage::Format_ARGB32_Premultiplied);
		image.fill(Qt::transparent);
		auto p = QPainter(&image);
		p.setRenderHint(QPainter::Antialiasing);
		p.translate(side / 2., side / 2.);
		p.scale(scale, scale);
		paint(p);
		p.end();
		cache.push_back(std::move(image));
	};
	add(6.5, [&](QPainter &p) {
		p.setPen(QPen(color, 1., Qt::SolidLine, Qt::RoundCap));
		for (auto i = 0; i != 6; ++i) {
			p.rotate(60.);
			p.drawLine(QPointF(), QPointF(0., -6.));
			p.drawLine(QPointF(0., -4.), QPointF(1.73, -5.));
			p.drawLine(QPointF(0., -4.), QPointF(-1.73, -5.));
		}
	});
	for (const auto radius : { 1.8, 2.6, 3.4, 4.2 }) {
		add(radius, [&](QPainter &p) {
			p.setPen(Qt::NoPen);
			p.setBrush(color);
			p.drawEllipse(QPointF(), radius, radius);
		});
	}
	return cache;
}

[[nodiscard]] const std::vector<QImage> &Bulbs(float64 ratio) {
	static auto cache = std::vector<QImage>();
	static auto cacheRatio = 0.;
	if (cacheRatio == ratio) {
		return cache;
	}
	cacheRatio = ratio;
	cache.clear();
	const auto tints = std::array{
		QColor(0xff, 0x5a, 0x5a),
		QColor(0xff, 0xc8, 0x4a),
		QColor(0x58, 0xd6, 0x7c),
		QColor(0x5a, 0xa8, 0xff),
		QColor(0xe0, 0x72, 0xf0),
	};
	const auto radius = style::ConvertFloatScale(kLightRadius);
	const auto glowRadius = style::ConvertFloatScale(kLightGlowRadius);
	const auto side = int(std::ceil(glowRadius * 2 * ratio));
	const auto center = QPointF(glowRadius, glowRadius);
	for (const auto &tint : tints) {
		auto image = QImage(side, side, QImage::Format_ARGB32_Premultiplied);
		image.setDevicePixelRatio(ratio);
		image.fill(Qt::transparent);
		auto p = QPainter(&image);
		p.setRenderHint(QPainter::Antialiasing);
		p.setPen(Qt::NoPen);
		auto glow = QRadialGradient(center, glowRadius);
		glow.setColorAt(0., WithOpacity(tint, kLightGlowOpacity));
		glow.setColorAt(1., WithOpacity(tint, 0.));
		p.setBrush(glow);
		p.drawEllipse(center, glowRadius, glowRadius);
		p.setBrush(WithOpacity(tint, kLightOpacity));
		p.drawEllipse(center, radius, radius);
		p.end();
		image.setDevicePixelRatio(1.);
		cache.push_back(std::move(image));
	}
	return cache;
}

[[nodiscard]] float64 HorizonGlowHeight(QSize fill) {
	return std::min(
		fill.width() * kHorizonGlowWidth * kHorizonGlowSquash,
		style::ConvertFloatScale(kHorizonGlowMaxHeight));
}

void PaintGarlandString(
		QPainter &p,
		const std::vector<QPointF> &points,
		QColor wire,
		float64 brightness,
		float64 seconds,
		int &index) {
	const auto scale = style::ConvertFloatScale(1.);
	const auto ratio = p.device()->devicePixelRatio();
	const auto &bulbs = Bulbs(ratio);
	// One long path is stroked tens of times slower than separate lines.
	p.setPen(QPen(
		WithOpacity(wire, kWireOpacity * brightness),
		scale,
		Qt::SolidLine,
		Qt::FlatCap));
	const auto clipped = p.hasClipping();
	const auto glow = kLightGlowRadius * scale;
	const auto clip = p.clipBoundingRect().marginsAdded(
		{ glow, glow, glow, glow });
	for (auto i = 1; i < int(points.size()); ++i) {
		const auto line = QRectF(
			points[i - 1],
			points[i]).normalized().marginsAdded({ 1., 1., 1., 1. });
		if (!clipped || clip.intersects(line)) {
			p.drawLine(points[i - 1], points[i]);
		}
	}

	const auto step = kLightStep * scale;
	const auto shift = QPointF(glow, glow);
	auto left = step / 2.;

	// Bulbs are painted in real pixels, scaling images costs more.
	p.save();
	p.scale(1. / ratio, 1. / ratio);
	for (auto i = 1; i < int(points.size()); ++i) {
		const auto delta = points[i] - points[i - 1];
		const auto length = std::hypot(delta.x(), delta.y());
		for (; left < length; left += step) {
			const auto center = points[i - 1] + delta * (left / length);
			if (clipped && !clip.contains(center)) {
				++index;
				continue;
			}
			const auto phase = Random(index, 1) * 2. * M_PI;
			const auto speed = 0.6 + 0.6 * Random(index, 2);
			const auto light = brightness
				* (0.7 + 0.3 * std::sin(seconds * speed + phase));
			p.setOpacity(light);
			const auto corner = (center - shift) * ratio;
			p.drawImage(
				int(std::round(corner.x())),
				int(std::round(corner.y())),
				bulbs[index % bulbs.size()]);
			++index;
		}
		left -= length;
	}
	p.restore();
}

// Spans of a string hanging between points at the same height.
[[nodiscard]] std::vector<QPointF> GarlandSpans(
		float64 width,
		float64 span,
		float64 top,
		float64 sag,
		float64 shift) {
	const auto spans = std::max(int(std::round(width / span)), 1);
	const auto spanWidth = width / spans;
	const auto count = (spans + 1) * kGarlandSegments;
	auto result = std::vector<QPointF>();
	result.reserve(count + 1);
	for (auto i = 0; i <= count; ++i) {
		const auto part = i / float64(kGarlandSegments);
		const auto u = part - std::floor(part);
		result.emplace_back(
			(part - shift) * spanWidth,
			top + sag * 4. * u * (1. - u));
	}
	return result;
}

// Everything along the top stays above the horizon.
[[nodiscard]] float64 GarlandRoom(QSize fill, int top) {
	return std::clamp(
		(fill.height() * kHorizonLevel - top) * kGarlandRoomShare,
		0.,
		style::ConvertFloatScale(kGarlandMaxSag));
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

void PaintWaves(
		QPainter &p,
		QSize fill,
		QColor color,
		float64 seconds,
		float64 strength) {
	const auto size = QSize(
		std::max(fill.width() / kWavesDownscale, 1),
		std::max(fill.height() / kWavesDownscale, 1));
	auto frame = QImage(size, QImage::Format_ARGB32_Premultiplied);
	const auto width = size.width();
	const auto height = size.height();
	const auto aspect = width / float64(height);

	// sin(column + row) is computed from the parts, without a sine per pixel.
	struct Column {
		float64 sinA = 0.;
		float64 cosA = 0.;
		float64 sinB = 0.;
		float64 cosB = 0.;
	};
	auto columns = std::vector<Column>(width);
	for (auto x = 0; x != width; ++x) {
		const auto fx = (x / float64(width)) * aspect;
		const auto a = fx * 7. + seconds * 0.35;
		const auto b = std::sin(fx * 4. + seconds * 0.2);
		columns[x] = {
			.sinA = std::sin(a),
			.cosA = std::cos(a),
			.sinB = std::sin(b),
			.cosB = std::cos(b),
		};
	}
	for (auto y = 0; y != height; ++y) {
		const auto fy = y / float64(height);
		const auto weight = 0.2 + 0.8 * fy * fy;
		const auto rowA = std::sin(fy * 11. - seconds * 0.5) * 1.5;
		const auto rowB = fy * (24. + fy * 18.) - seconds * 0.8;
		const auto sinRowA = std::sin(rowA);
		const auto cosRowA = std::cos(rowA);
		const auto sinRowB = std::sin(rowB);
		const auto cosRowB = std::cos(rowB);
		const auto line = reinterpret_cast<uint32*>(frame.scanLine(y));
		for (auto x = 0; x != width; ++x) {
			const auto &column = columns[x];
			const auto a = column.sinA * cosRowA + column.cosA * sinRowA;
			const auto b = column.sinB * cosRowB + column.cosB * sinRowB;
			const auto v = std::max(a * b, 0.);
			const auto alpha = std::min(
				v * v * v * weight * kWavesOpacity * strength,
				1.);
			const auto a8 = int(std::round(alpha * color.alpha()));
			line[x] = (uint32(a8) << 24)
				| (uint32(color.red() * a8 / 255) << 16)
				| (uint32(color.green() * a8 / 255) << 8)
				| uint32(color.blue() * a8 / 255);
		}
	}
	p.save();
	p.setRenderHint(QPainter::SmoothPixmapTransform);
	p.drawImage(QRect(QPoint(), fill), frame);
	p.restore();
}

QRegion GarlandsRegion(QSize fill, int top) {
	const auto glow = style::ConvertFloatScale(kLightGlowRadius);
	const auto side = int(std::ceil(
		style::ConvertFloatScale(kGarlandSideWidth)));
	const auto bottom = int(std::ceil(top + GarlandRoom(fill, top) + glow));
	auto result = QRegion(0, 0, fill.width(), bottom);
	result += QRect(0, 0, side, fill.height());
	result += QRect(fill.width() - side, 0, side, fill.height());
	return result;
}

void PaintGarlands(
		QPainter &p,
		QSize fill,
		int top,
		QColor wire,
		float64 seconds) {
	const auto scale = style::ConvertFloatScale(1.);
	const auto width = float64(fill.width());
	const auto height = float64(fill.height());
	if (width < 1.
		|| height <= top
		|| Clipped(p, { 0., float64(top), width, height - top })) {
		return;
	}
	auto index = 0;
	const auto paintString = [&](
			const std::vector<QPointF> &points,
			float64 brightness) {
		PaintGarlandString(p, points, wire, brightness, seconds, index);
	};

	const auto room = GarlandRoom(fill, top) / kGarlandMaxSag;
	const auto paintTop = [&](
			float64 span,
			float64 sag,
			float64 shift,
			float64 brightness) {
		const auto points = GarlandSpans(
			width,
			span * scale,
			top,
			sag * room,
			shift);
		paintString(points, brightness);
	};
	const auto paintSide = [&](
			float64 x,
			float64 phase,
			float64 share,
			float64 brightness) {
		const auto length = (height - top) * share;
		auto points = std::vector<QPointF>();
		const auto count = std::max(int(length / (8. * scale)), 1);
		for (auto i = 0; i <= count; ++i) {
			const auto y = length * i / count;
			points.emplace_back(
				x + 4. * scale * std::sin(y / (26. * scale) + phase),
				top + y);
		}
		paintString(points, brightness);
	};

	p.save();
	p.setRenderHint(QPainter::Antialiasing);
	paintTop(400., kGarlandMaxSag, 0.25, 0.45);
	paintTop(310., 74., 0.5, 0.65);
	paintTop(220., 42., 0., 1.);
	paintSide(12. * scale, 0., 1., 0.85);
	paintSide(width - 12. * scale, M_PI, 1., 0.85);
	paintSide(28. * scale, M_PI, 0.6, 0.5);
	paintSide(width - 28. * scale, 0., 0.6, 0.5);
	p.restore();
}

int GarlandHeight(int sag) {
	return int(std::ceil(
		sag * kGarlandBackSag + style::ConvertFloatScale(kLightGlowRadius)));
}

void PaintGarland(
		QPainter &p,
		int width,
		int sag,
		QColor wire,
		float64 seconds) {
	if (width <= 0) {
		return;
	}
	const auto span = style::ConvertFloatScale(kGarlandSmallSpan);
	auto index = 0;
	p.save();
	p.setRenderHint(QPainter::Antialiasing);
	PaintGarlandString(
		p,
		GarlandSpans(width, span * 1.4, 0., sag * kGarlandBackSag, 0.5),
		wire,
		0.5,
		seconds,
		index);
	PaintGarlandString(
		p,
		GarlandSpans(width, span, 0., sag, 0.),
		wire,
		1.,
		seconds,
		index);
	p.restore();
}

void PaintSnow(QPainter &p, QSize fill, QColor color, float64 seconds) {
	const auto width = float64(fill.width());
	const auto height = float64(fill.height());
	const auto scale = style::ConvertFloatScale(1.);
	const auto count = std::min(
		int(width * height / (kSnowAreaPerFlake * scale * scale)),
		kSnowMaxFlakes);
	const auto ratio = p.device()->devicePixelRatio();
	const auto &sprites = SnowSprites(ratio, color);
	const auto clipped = p.hasClipping();
	const auto margin = kSnowMaxRadius * scale;
	const auto clip = p.clipBoundingRect().marginsAdded(
		{ margin, margin, margin, margin });

	p.save();
	p.scale(1. / ratio, 1. / ratio);
	for (auto i = 0; i < count; ++i) {
		const auto duration = kSnowDuration + 0.5 * Random(i, 1);
		const auto total = seconds / duration + Random(i, 2);
		const auto cycle = std::floor(total);
		const auto progress = total - cycle;
		const auto salt = 8 * uint32(int64(cycle) & 0xFFFFFF);
		const auto random = [&](uint32 index) {
			return Random(i, salt + index);
		};
		const auto angle = (70. + 40. * random(3)) * M_PI / 180.;
		const auto distance = (140. + 28. * random(4)) * scale * progress;
		const auto x = random(5) * width + std::cos(angle) * distance;
		const auto y = (random(6) * 1.1 - 0.1) * height
			+ std::sin(angle) * distance;
		if (clipped && !clip.contains(QPointF(x, y))) {
			continue;
		}
		const auto &sprite = (random(7) < 0.5)
			? sprites.front()
			: sprites[1 + int(random(8) * (sprites.size() - 1))];
		p.setOpacity(std::min(progress / kSnowAppear, 1.) * (1. - progress));
		p.drawImage(
			int(std::round(x * ratio - sprite.width() / 2.)),
			int(std::round(y * ratio - sprite.height() / 2.)),
			sprite);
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
