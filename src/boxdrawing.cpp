#include "boxdrawing.hpp"

#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <array>
#include <map>
#include <tuple>
#include <vector>

namespace boxdrawing {

namespace {

enum Line { None = 0, Light = 1, Heavy = 2, Double = 3 };

// The lines from the center to the left, top, right and bottom edge, a hex digit each. 0 for those
// that are drawn in another way.
constexpr std::array<uint16_t, 128> Lines {
    0x1010, 0x2020, 0x0101, 0x0202, 0x0000, 0x0000, 0x0000, 0x0000, // ─━│┃┄┅┆┇
    0x0000, 0x0000, 0x0000, 0x0000, 0x0011, 0x0021, 0x0012, 0x0022, // ┈┉┊┋┌┍┎┏
    0x1001, 0x2001, 0x1002, 0x2002, 0x0110, 0x0120, 0x0210, 0x0220, // ┐┑┒┓└┕┖┗
    0x1100, 0x2100, 0x1200, 0x2200, 0x0111, 0x0121, 0x0211, 0x0112, // ┘┙┚┛├┝┞┟
    0x0212, 0x0221, 0x0122, 0x0222, 0x1101, 0x2101, 0x1201, 0x1102, // ┠┡┢┣┤┥┦┧
    0x1202, 0x2201, 0x2102, 0x2202, 0x1011, 0x2011, 0x1021, 0x2021, // ┨┩┪┫┬┭┮┯
    0x1012, 0x2012, 0x1022, 0x2022, 0x1110, 0x2110, 0x1120, 0x2120, // ┰┱┲┳┴┵┶┷
    0x1210, 0x2210, 0x1220, 0x2220, 0x1111, 0x2111, 0x1121, 0x2121, // ┸┹┺┻┼┽┾┿
    0x1211, 0x1112, 0x1212, 0x2211, 0x1221, 0x2112, 0x1122, 0x2221, // ╀╁╂╃╄╅╆╇
    0x2122, 0x2212, 0x1222, 0x2222, 0x0000, 0x0000, 0x0000, 0x0000, // ╈╉╊╋╌╍╎╏
    0x3030, 0x0303, 0x0031, 0x0013, 0x0033, 0x3001, 0x1003, 0x3003, // ═║╒╓╔╕╖╗
    0x0130, 0x0310, 0x0330, 0x3100, 0x1300, 0x3300, 0x0131, 0x0313, // ╘╙╚╛╜╝╞╟
    0x0333, 0x3101, 0x1303, 0x3303, 0x3031, 0x1013, 0x3033, 0x3130, // ╠╡╢╣╤╥╦╧
    0x1310, 0x3330, 0x3131, 0x1313, 0x3333, 0x0000, 0x0000, 0x0000, // ╨╩╪╫╬╭╮╯
    0x0000, 0x0000, 0x0000, 0x0000, 0x1000, 0x0100, 0x0010, 0x0001, // ╰╱╲╳╴╵╶╷
    0x2000, 0x0200, 0x0020, 0x0002, 0x1020, 0x0102, 0x2010, 0x0201, // ╸╹╺╻╼╽╾╿
};

// One direction of a cell, so that lines only have to be worked out once. All in device pixels.
struct Axis {
	int from = 0;  // the edges of the cell
	int to = 0;
	int line = 0;  // where a light line that crosses this axis in the middle starts
	int thick = 1; // of a light line

	// What a line of this kind covers, across its direction. Double: the whole with the gap.
	[[nodiscard]] int start(int kind) const {
		return kind == Heavy ? this->line - this->thick / 2 : kind == Double ? this->line - this->thick : this->line;
	}
	[[nodiscard]] int end(int kind) const {
		return kind == Heavy ? this->start(Heavy) + 2 * this->thick : kind == Double ? this->line + 2 * this->thick : this->line + this->thick;
	}
};

struct Cell {
	Axis x;
	Axis y;

	explicit Cell(const QRect& r) {
		const int thick = std::max(1, qRound(r.width() / 10.0));
		this->x = {r.left(), r.left() + r.width(), r.left() + (r.width() - thick) / 2, thick};
		this->y = {r.top(), r.top() + r.height(), r.top() + (r.height() - thick) / 2, thick};
	}
};

class Canvas {
public:
	Canvas(cellpainter::Rects& rects, const QColor& color): mRects(rects), mColor(color) {}

	void rect(int x1, int y1, int x2, int y2) { this->mRects.add(QRect(QPoint(x1, y1), QPoint(x2 - 1, y2 - 1)), this->mColor); }
	// `along` is the direction of the line, `across` its width.
	void line(bool horizontal, int along1, int along2, int across1, int across2) {
		if (horizontal) this->rect(along1, across1, along2, across2);
		else this->rect(across1, along1, across2, along2);
	}

private:
	cellpainter::Rects& mRects;
	QColor mColor;
};

// The line from one edge to the middle. `low` is the left or top edge, `opposite` the line on the other
// side, `before` and `after` the crossing ones towards the left or top and the right or bottom.
void drawArm(Canvas& canvas, bool horizontal, const Axis& along, const Axis& across, bool low, int kind, int opposite, int before, int after) {
	if (kind == None) return;
	const int crossing = std::max(before, after); // never a double and a heavy one
	// Where it ends: far enough to cover the crossing line, or at the nearer one of a double line.
	const int farEdge = low ? along.end(crossing) : along.start(crossing);
	const int nearLine = low ? along.line : along.line + along.thick;
	const int middle = along.from + (along.to - along.from) / 2;
	const auto draw = [&](int end, int across1, int across2) {
		if (low) canvas.line(horizontal, along.from, end, across1, across2);
		else canvas.line(horizontal, end, along.to, across1, across2);
	};

	if (kind != Double) {
		int end = farEdge;
		if (crossing == None) end = middle;
		else if (crossing == Double && opposite == None && before != None && after != None) end = nearLine;
		draw(end, across.start(kind), across.end(kind));
		return;
	}
	for (const bool first: {true, false}) {
		const int towards = first ? before : after; // the crossing line on this side
		int end = farEdge;
		if (crossing == None || (crossing != Double && opposite != None)) end = middle;
		else if (crossing == Double && towards == Double) end = nearLine;
		const int at = first ? across.line - across.thick : across.line + across.thick;
		draw(end, at, at + across.thick);
	}
}

void drawDashes(Canvas& canvas, bool horizontal, const Axis& along, const Axis& across, int kind, int count) {
	const int length = along.to - along.from;
	const int gap = std::max(1, length / (count * 3));
	for (int i = 0; i < count; i++) {
		const int start = along.from + length * i / count;
		const int end = along.from + length * (i + 1) / count;
		canvas.line(horizontal, start + gap / 2, std::max(start + gap / 2 + 1, end - (gap - gap / 2)), across.start(kind), across.end(kind));
	}
}

// Curves and diagonals pixel by pixel: OpenGL would draw them with jagged edges.
struct Pixel {
	int x = 0;
	int y = 0;
	float strength = 0;
};

std::vector<Pixel> drawSmooth(char32_t c, QSize size) {
	const Cell cell(QRect(QPoint(0, 0), size));
	const auto& [x, y] = cell;
	const qreal thick = x.thick;
	QPainterPath path;
	if (c >= 0x2571) { // diagonals, drawn past the corners so that they are full there
		const qreal w = size.width(), h = size.height();
		if (c != 0x2572) {
			path.moveTo(2 * w, -h);
			path.lineTo(-w, 2 * h);
		}
		if (c != 0x2571) {
			path.moveTo(-w, -h);
			path.lineTo(2 * w, 2 * h);
		}
	} else { // round corners
		const bool toRight = c == 0x256d || c == 0x2570;
		const bool toBottom = c <= 0x256e;
		const qreal midX = x.line + thick / 2;
		const qreal midY = y.line + thick / 2;
		const qreal endX = toRight ? x.to : x.from;
		const qreal endY = toBottom ? y.to : y.from;
		// The same radius in all four corners, as large as fits.
		const qreal r = std::min({midX, size.width() - midX, midY, size.height() - midY});
		const QRectF circle(toRight ? midX : midX - 2 * r, toBottom ? midY : midY - 2 * r, 2 * r, 2 * r);
		path.moveTo(endX, midY);
		path.arcTo(circle, toBottom ? 90 : 270, toRight == toBottom ? 90 : -90);
		path.lineTo(midX, endY);
	}

	QImage image(size, QImage::Format_ARGB32_Premultiplied);
	image.fill(0);
	QPainter p(&image);
	p.setRenderHint(QPainter::Antialiasing, true);
	p.strokePath(path, QPen(Qt::white, thick, Qt::SolidLine, Qt::FlatCap));
	p.end();
	std::vector<Pixel> pixels;
	for (int row = 0; row < size.height(); row++) {
		for (int column = 0; column < size.width(); column++) {
			if (const int alpha = qAlpha(image.pixel(column, row)); alpha > 0) pixels.push_back({column, row, static_cast<float>(alpha) / 255});
		}
	}
	return pixels;
}

const std::vector<Pixel>& smoothPixels(char32_t c, QSize size) {
	using Key = std::tuple<char32_t, int, int>;
	thread_local std::map<Key, std::vector<Pixel>> known;
	const Key key(c, size.width(), size.height());
	const auto it = known.find(key);
	if (it != known.end()) return it->second;
	if (known.size() > 200) known.clear(); // zoomed a lot
	return known.emplace(key, drawSmooth(c, size)).first->second;
}

void drawBlock(Canvas& canvas, char32_t c, const QRect& r, const QColor& color, cellpainter::Rects& rects) {
	const int x1 = r.left(), y1 = r.top(), x2 = x1 + r.width(), y2 = y1 + r.height();
	const auto wide = [&r](int eighths) { return std::max(1, qRound(r.width() * eighths / 8.0)); };
	const auto high = [&r](int eighths) { return std::max(1, qRound(r.height() * eighths / 8.0)); };
	const int midX = x1 + wide(4);
	const int midY = y2 - high(4);
	if (c == 0x2580) canvas.rect(x1, y1, x2, midY);
	else if (c <= 0x2588) canvas.rect(x1, y2 - high(static_cast<int>(c - 0x2580)), x2, y2);
	else if (c <= 0x258f) canvas.rect(x1, y1, x1 + wide(static_cast<int>(0x2590 - c)), y2);
	else if (c == 0x2590) canvas.rect(midX, y1, x2, y2);
	else if (c <= 0x2593) { // shades
		auto shade = color;
		shade.setAlphaF(color.alphaF() * static_cast<float>(c - 0x2590) / 4);
		rects.add(r, shade);
	} else if (c == 0x2594) canvas.rect(x1, y1, x2, y1 + high(1));
	else if (c == 0x2595) canvas.rect(x2 - wide(1), y1, x2, y2);
	else { // quadrants: upper left, upper right, lower left, lower right
		constexpr std::array<uint8_t, 10> Quadrants {0b0010, 0b0001, 0b1000, 0b1011, 0b1001, 0b1110, 0b1101, 0b0100, 0b0110, 0b0111};
		const auto parts = Quadrants.at(c - 0x2596);
		if (parts & 0b1000) canvas.rect(x1, y1, midX, midY);
		if (parts & 0b0100) canvas.rect(midX, y1, x2, midY);
		if (parts & 0b0010) canvas.rect(x1, midY, midX, y2);
		if (parts & 0b0001) canvas.rect(midX, midY, x2, y2);
	}
}

void drawBraille(Canvas& canvas, uint32_t dots, const QRect& r) {
	constexpr std::array<std::array<int, 2>, 8> At {{{0, 0}, {0, 1}, {0, 2}, {1, 0}, {1, 1}, {1, 2}, {0, 3}, {1, 3}}}; // column, row
	const int size = std::max(1, std::min(r.width() / 4, r.height() / 8));
	for (size_t i = 0; i < At.size(); i++) {
		if (!(dots >> i & 1)) continue;
		const int x = r.left() + qRound(r.width() * (2 * At[i][0] + 1) / 4.0 - size / 2.0);
		const int y = r.top() + qRound(r.height() * (2 * At[i][1] + 1) / 8.0 - size / 2.0);
		canvas.rect(x, y, x + size, y + size);
	}
}

} // namespace

void draw(char32_t c, const QRect& r, const QColor& color, cellpainter::Rects& rects) {
	Canvas canvas(rects, color);
	if (c >= 0x2800) return drawBraille(canvas, c - 0x2800, r);
	if (c >= 0x2580) return drawBlock(canvas, c, r, color, rects);

	const Cell cell(r);
	if (const int lines = Lines.at(c - 0x2500); lines != 0) {
		const int left = lines >> 12, up = lines >> 8 & 15, right = lines >> 4 & 15, down = lines & 15;
		drawArm(canvas, true, cell.x, cell.y, true, left, right, up, down);
		drawArm(canvas, true, cell.x, cell.y, false, right, left, up, down);
		drawArm(canvas, false, cell.y, cell.x, true, up, down, left, right);
		drawArm(canvas, false, cell.y, cell.x, false, down, up, left, right);
		return;
	}
	if (c >= 0x256d && c <= 0x2573) {
		auto shade = color;
		for (const auto& pixel: smoothPixels(c, r.size())) {
			shade.setAlphaF(color.alphaF() * pixel.strength);
			rects.add(QRect(r.topLeft() + QPoint(pixel.x, pixel.y), QSize(1, 1)), shade);
		}
		return;
	}
	// Dashed: light and heavy, horizontal and vertical in turn.
	const int count = c <= 0x2507 ? 3 : c <= 0x250b ? 4 : 2;
	const bool horizontal = (c & 2) == 0;
	drawDashes(canvas, horizontal, horizontal ? cell.x : cell.y, horizontal ? cell.y : cell.x, c & 1 ? Heavy : Light, count);
}

} // namespace boxdrawing
