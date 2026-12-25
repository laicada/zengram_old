/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "zengram/zengram_crack_shape.h"

#include "ui/painter.h"

#include <QtGui/QPainterPathStroker>
#include <QtCore/QLineF>

namespace Zengram {
namespace {

constexpr auto kWidth = 88;
constexpr auto kHeight = 106;
constexpr auto kTopX = 60.;
constexpr auto kBottomX = 32.;
constexpr auto kBottomY = 96.;
constexpr auto kLineWidth = 1.15;
constexpr auto kBranchWidth = 0.75;
constexpr auto kTipWidth = 0.35;
constexpr auto kGlowWidth = 3.2;
constexpr auto kGlowOpacity = 0.13;
constexpr auto kEdgeShift = 0.8;
constexpr auto kLightBackground = 0.6;

class Generator final {
public:
	explicit Generator(uint64 seed) : _state(seed) {
	}

	[[nodiscard]] float64 between(float64 from, float64 till) {
		return from + (till - from) * (next() >> 11) / float64(1ULL << 53);
	}

private:
	[[nodiscard]] uint64 next() {
		_state += 0x9E3779B97F4A7C15ULL;
		auto value = _state;
		value = (value ^ (value >> 30)) * 0xBF58476D1CE4E5B9ULL;
		value = (value ^ (value >> 27)) * 0x94D049BB133111EBULL;
		return value ^ (value >> 31);
	}

	uint64 _state = 0;

};

// Uneven steps around a direction: mostly tiny turns, sometimes a sharp one.
[[nodiscard]] std::vector<QPointF> Break(
		Generator &random,
		QPointF from,
		QPointF till,
		float64 roughness) {
	const auto direction = QLineF(from, till);
	const auto normal = direction.normalVector().unitVector();
	const auto side = QPointF(normal.dx(), normal.dy());
	const auto length = direction.length();
	auto result = std::vector<QPointF>{ from };
	auto passed = 0.;
	auto shift = 0.;
	while (true) {
		passed += random.between(2.5, 10.);
		if (passed > length - 2.5) {
			break;
		}
		const auto sharp = (random.between(0., 1.) < 0.3);
		const auto turn = random.between(-1., 1.) * (sharp ? 2.6 : 0.9);
		shift = shift * 0.8 + turn * roughness;
		result.push_back(direction.pointAt(passed / length) + side * shift);
	}
	result.push_back(till);
	return result;
}

[[nodiscard]] float64 Length(const std::vector<QPointF> &points) {
	auto result = 0.;
	for (auto i = 1; i < int(points.size()); ++i) {
		result += QLineF(points[i - 1], points[i]).length();
	}
	return result;
}

// Calls callback(from, till, distance) for each visible segment.
template <typename Callback>
void EnumerateSegments(
		const CrackLine &line,
		float64 visible,
		Callback &&callback) {
	auto passed = 0.;
	for (auto i = 1; i < int(line.points.size()); ++i) {
		auto segment = QLineF(line.points[i - 1], line.points[i]);
		const auto length = segment.length();
		if (passed + length > visible) {
			segment.setLength(visible - passed);
		}
		callback(segment.p1(), segment.p2(), passed);
		passed += length;
		if (passed >= visible) {
			return;
		}
	}
}

} // namespace

CrackShape GenerateCrack(uint64 seed, float64 scale) {
	auto random = Generator(seed);
	auto result = CrackShape();
	result.size = QSize(
		int(std::ceil(kWidth * scale)),
		int(std::ceil(kHeight * scale)));

	const auto scaled = [&](std::vector<QPointF> points) {
		for (auto &point : points) {
			point *= scale;
		}
		return points;
	};
	const auto top = QPointF(kTopX + random.between(-4., 4.), 0.);
	const auto bottom = QPointF(
		kBottomX + random.between(-8., 6.),
		kBottomY - random.between(0., 14.));
	const auto points = Break(random, top, bottom, 1.);
	const auto length = Length(points);
	result.lines.push_back({
		.points = scaled(points),
		.length = length * scale,
		.width = kLineWidth * scale,
	});
	result.length = length * scale;

	const auto count = (random.between(0., 1.) < 0.5) ? 2 : 3;
	auto sign = 1.; // The top branch goes right, away from the back button.
	for (auto i = 0; i != count; ++i) {
		const auto part = (i + random.between(0.5, 1.)) / (count + 0.4);
		const auto node = std::clamp(
			int(part * points.size()),
			1,
			int(points.size()) - 2);
		auto line = QLineF(top, bottom);
		line.translate(points[node] - top);
		line.setAngle(line.angle() + sign * random.between(28., 52.));
		line.setLength(random.between(11., 27.));

		auto from = 0.;
		for (auto j = 1; j <= node; ++j) {
			from += QLineF(points[j - 1], points[j]).length();
		}
		const auto branch = Break(random, line.p1(), line.p2(), 0.6);
		const auto branchLength = Length(branch);
		result.lines.push_back({
			.points = scaled(branch),
			.from = from * scale,
			.length = branchLength * scale,
			.width = kBranchWidth * scale,
		});
		result.length = std::max(
			result.length,
			(from + branchLength) * scale);
		sign = -sign;
	}
	return result;
}

CrackColors CrackColorsOn(QColor background) {
	const auto luminance = 0.299 * background.redF()
		+ 0.587 * background.greenF()
		+ 0.114 * background.blueF();
	return (luminance > kLightBackground)
		? CrackColors{
			.line = QColor(58, 72, 108, 215),
			.glow = QColor(110, 146, 232),
			.edge = QColor(255, 255, 255, 200),
		}
		: CrackColors{
			.line = QColor(214, 226, 255, 225),
			.glow = QColor(140, 173, 255),
			.edge = QColor(0, 0, 0, 90),
		};
}

QPainterPath CrackArea(const CrackShape &shape, float64 width) {
	auto path = QPainterPath();
	for (const auto &line : shape.lines) {
		path.moveTo(line.points.front());
		for (const auto &point : line.points | ranges::views::drop(1)) {
			path.lineTo(point);
		}
	}
	auto stroker = QPainterPathStroker();
	stroker.setWidth(width);
	stroker.setCapStyle(Qt::RoundCap);
	stroker.setJoinStyle(Qt::RoundJoin);
	auto result = stroker.createStroke(path);
	result.setFillRule(Qt::WindingFill);
	return result;
}

void PaintCrack(
		QPainter &p,
		const CrackShape &shape,
		const CrackColors &colors,
		float64 scale,
		float64 progress) {
	const auto grown = shape.length * progress;
	auto hq = PainterHighQualityEnabler(p);
	p.setBrush(Qt::NoBrush);

	auto glow = QPainterPath();
	for (const auto &line : shape.lines) {
		if (grown > line.from) {
			glow.moveTo(line.points.front());
			EnumerateSegments(line, grown - line.from, [&](
					QPointF,
					QPointF till,
					float64) {
				glow.lineTo(till);
			});
		}
	}
	auto color = colors.glow;
	color.setAlphaF(kGlowOpacity);
	auto pen = QPen(color, kGlowWidth * scale);
	pen.setCapStyle(Qt::RoundCap);
	pen.setJoinStyle(Qt::RoundJoin);
	p.strokePath(glow, pen);

	const auto paintLines = [&](const QColor &color, QPointF shift) {
		pen.setColor(color);
		for (const auto &line : shape.lines) {
			if (grown <= line.from) {
				continue;
			}
			EnumerateSegments(line, grown - line.from, [&](
					QPointF from,
					QPointF till,
					float64 distance) {
				pen.setWidthF(line.width
					+ (kTipWidth * scale - line.width)
						* (distance / line.length));
				p.setPen(pen);
				p.drawLine(from + shift, till + shift);
			});
		}
	};
	paintLines(colors.edge, QPointF(kEdgeShift * scale, 0.));
	paintLines(colors.line, QPointF());
}

} // namespace Zengram
