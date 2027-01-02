#include "images.hpp"

#include <QBuffer>
#include <QImageReader>
#include <QPainter>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>
#include <set>
#include <tuple>

namespace images {

namespace {

// A copy of the terminal's pixels in the format that is painted fastest.
QImage copyPixels(GhosttyKittyGraphicsImage image) {
	uint32_t width = 0;
	uint32_t height = 0;
	GhosttyKittyImageFormat format = GHOSTTY_KITTY_IMAGE_FORMAT_RGBA;
	GhosttyString pixels {};
	ghostty_kitty_graphics_image_get(image, GHOSTTY_KITTY_GRAPHICS_IMAGE_DATA_WIDTH, &width);
	ghostty_kitty_graphics_image_get(image, GHOSTTY_KITTY_GRAPHICS_IMAGE_DATA_HEIGHT, &height);
	ghostty_kitty_graphics_image_get(image, GHOSTTY_KITTY_GRAPHICS_IMAGE_DATA_FORMAT, &format);
	if (ghostty_kitty_graphics_image_get(image, GHOSTTY_KITTY_GRAPHICS_IMAGE_DATA_PIXELS, &pixels) != GHOSTTY_SUCCESS) return {};

	size_t bytes = 0;
	switch (format) {
	case GHOSTTY_KITTY_IMAGE_FORMAT_RGB: bytes = 3; break;
	case GHOSTTY_KITTY_IMAGE_FORMAT_RGBA: bytes = 4; break;
	case GHOSTTY_KITTY_IMAGE_FORMAT_GRAY_ALPHA: bytes = 2; break;
	case GHOSTTY_KITTY_IMAGE_FORMAT_GRAY: bytes = 1; break;
	default: return {};
	}
	constexpr uint32_t MaxSide = 32767; // what QPainter can handle
	if (width == 0 || height == 0 || width > MaxSide || height > MaxSide || pixels.len < bytes * width * height) return {};

	const int w = static_cast<int>(width);
	const int h = static_cast<int>(height);
	const auto wrap = [&](QImage::Format f) { return QImage(pixels.ptr, w, h, static_cast<qsizetype>(bytes) * w, f); };
	switch (format) {
	case GHOSTTY_KITTY_IMAGE_FORMAT_RGB: return wrap(QImage::Format_RGB888).convertToFormat(QImage::Format_RGB32);
	case GHOSTTY_KITTY_IMAGE_FORMAT_RGBA: return wrap(QImage::Format_RGBA8888).convertToFormat(QImage::Format_ARGB32_Premultiplied);
	case GHOSTTY_KITTY_IMAGE_FORMAT_GRAY: return wrap(QImage::Format_Grayscale8).convertToFormat(QImage::Format_RGB32);
	default: break;
	}
	QImage out(w, h, QImage::Format_ARGB32_Premultiplied);
	if (out.isNull()) return {};
	const uint8_t* from = pixels.ptr;
	for (int y = 0; y < h; y++) {
		auto* line = reinterpret_cast<QRgb*>(out.scanLine(y));
		for (int x = 0; x < w; x++, from += 2) line[x] = qPremultiply(qRgba(from[0], from[0], from[0], from[1]));
	}
	return out;
}

} // namespace

bool decodePng(void* /*user*/, const GhosttyAllocator* allocator, const uint8_t* data, size_t len, GhosttySysImage* out) {
	auto bytes = QByteArray::fromRawData(reinterpret_cast<const char*>(data), static_cast<qsizetype>(len));
	QBuffer buffer(&bytes);
	buffer.open(QIODevice::ReadOnly);
	QImageReader reader(&buffer, "png"); // nothing but PNG, whatever the data looks like
	const auto image = reader.read().convertToFormat(QImage::Format_RGBA8888);
	if (image.isNull()) return false;

	const auto line = static_cast<size_t>(image.width()) * 4;
	const auto size = line * static_cast<size_t>(image.height());
	auto* pixels = ghostty_alloc(allocator, size);
	if (!pixels) return false;
	for (int y = 0; y < image.height(); y++) std::memcpy(pixels + line * static_cast<size_t>(y), image.constScanLine(y), line);
	out->width = static_cast<uint32_t>(image.width());
	out->height = static_cast<uint32_t>(image.height());
	out->data = pixels;
	out->data_len = size;
	return true;
}

void installPngDecoder() {
	static std::once_flag once;
	std::call_once(once, [] {
		ghostty_sys_set(GHOSTTY_SYS_OPT_DECODE_PNG, reinterpret_cast<const void*>(&decodePng)); // NOLINT: the C API takes callbacks as void pointers
	});
}

QString withoutPlaceholders(const QString& text) {
	const auto placeholder = QString::fromUcs4(&Placeholder, 1);
	if (!text.contains(placeholder)) return text;
	// The marks after it say which part of the image it is.
	static const QRegularExpression cells(QStringLiteral("\\x{10EEEE}\\p{M}*"));
	auto out = text;
	out.remove(cells);
	return out.trimmed().isEmpty() ? QString() : out;
}

Frame::~Frame() {
	ghostty_render_state_image_iterator_free(this->mIterator);
}

namespace {

template<typename T>
T terminalValue(GhosttyTerminal terminal, GhosttyTerminalData data) {
	T value {};
	ghostty_terminal_get(terminal, data, &value);
	return value;
}

bool onAlternateScreen(GhosttyTerminal terminal) {
	return terminalValue<GhosttyTerminalScreen>(terminal, GHOSTTY_TERMINAL_DATA_ACTIVE_SCREEN) == GHOSTTY_TERMINAL_SCREEN_ALTERNATE;
}

// One line down, scrolling at the bottom, in the same column.
void index(GhosttyTerminal terminal, int64_t lines) {
	// An image has at most 10000 pixels per side, but a program can ask for any number of rows.
	constexpr int64_t Most = 1000;
	static constexpr char Index[] = "\x1b" "D";
	for (int64_t i = std::min(lines, Most); i > 0; i--) ghostty_terminal_vt_write(terminal, reinterpret_cast<const uint8_t*>(Index), 2);
}

uint64_t imagesGeneration(GhosttyTerminal terminal) {
	uint64_t generation = 0;
	const auto graphics = terminalValue<GhosttyKittyGraphics>(terminal, GHOSTTY_TERMINAL_DATA_KITTY_GRAPHICS);
	if (graphics) ghostty_kitty_graphics_get(graphics, GHOSTTY_KITTY_GRAPHICS_DATA_GENERATION, &generation);
	return generation;
}

} // namespace

void Frame::clear() {
	this->mPlacements.clear();
	this->mImages.clear();
}

void Frame::read(GhosttyRenderState render, GhosttyTerminal terminal, const Writer& writer, QSize cell) {
	this->mPlacements.clear();
	const bool alternate = onAlternateScreen(terminal);
	std::map<std::pair<uint32_t, uint32_t>, size_t> stuck; // how many of them were read
	GhosttyKittyGraphics graphics = nullptr;
	if (!this->mIterator) ghostty_render_state_image_iterator_new(nullptr, &this->mIterator);
	if (ghostty_terminal_get(terminal, GHOSTTY_TERMINAL_DATA_KITTY_GRAPHICS, &graphics) != GHOSTTY_SUCCESS
	    || ghostty_render_state_get(render, GHOSTTY_RENDER_STATE_DATA_IMAGE_ITERATOR, &this->mIterator) != GHOSTTY_SUCCESS) {
		this->mImages.clear();
		return;
	}

	while (ghostty_render_state_image_iterator_next(this->mIterator)) {
		const auto get = [this](GhosttyRenderStateImageData data, auto* out) {
			return ghostty_render_state_image_get(this->mIterator, data, out) == GHOSTTY_SUCCESS;
		};
		GhosttyImageProtocol protocol = GHOSTTY_IMAGE_PROTOCOL_KITTY;
		if (!get(GHOSTTY_RENDER_STATE_IMAGE_DATA_PROTOCOL, &protocol) || protocol != GHOSTTY_IMAGE_PROTOCOL_KITTY) continue;

		Placement placement;
		uint32_t x = 0;
		uint32_t y = 0;
		uint32_t width = 0;
		uint32_t height = 0;
		get(GHOSTTY_RENDER_STATE_IMAGE_DATA_IMAGE_ID, &placement.id);
		get(GHOSTTY_RENDER_STATE_IMAGE_DATA_KITTY_PLACEMENT_ID, &placement.placementId);
		get(GHOSTTY_RENDER_STATE_IMAGE_DATA_IMAGE_GENERATION, &placement.image);
		get(GHOSTTY_RENDER_STATE_IMAGE_DATA_LAYER, &placement.layer);
		get(GHOSTTY_RENDER_STATE_IMAGE_DATA_Z, &placement.z);
		get(GHOSTTY_RENDER_STATE_IMAGE_DATA_VIEWPORT_COL, &placement.col);
		get(GHOSTTY_RENDER_STATE_IMAGE_DATA_VIEWPORT_ROW, &placement.row);
		get(GHOSTTY_RENDER_STATE_IMAGE_DATA_CELL_OFFSET_X, &placement.offsetX);
		get(GHOSTTY_RENDER_STATE_IMAGE_DATA_CELL_OFFSET_Y, &placement.offsetY);
		get(GHOSTTY_RENDER_STATE_IMAGE_DATA_PIXEL_WIDTH, &placement.width);
		get(GHOSTTY_RENDER_STATE_IMAGE_DATA_PIXEL_HEIGHT, &placement.height);
		get(GHOSTTY_RENDER_STATE_IMAGE_DATA_SOURCE_X, &x);
		get(GHOSTTY_RENDER_STATE_IMAGE_DATA_SOURCE_Y, &y);
		get(GHOSTTY_RENDER_STATE_IMAGE_DATA_SOURCE_WIDTH, &width);
		get(GHOSTTY_RENDER_STATE_IMAGE_DATA_SOURCE_HEIGHT, &height);
		if (placement.width == 0 || placement.height == 0 || width == 0 || height == 0) continue;
		placement.source = QRectF(x, y, width, height);
		if (alternate && placement.col == 0 && placement.row == 0) {
			const auto starts = writer.stuckStarts(placement.id, placement.placementId);
			if (const auto nth = stuck[{placement.id, placement.placementId}]++; nth < starts.size()) {
				if (starts[nth].gone) continue;
				placement.col = starts[nth].col;
				placement.row = starts[nth].row;
			}
		}

		this->mPlacements.push_back(placement);
	}

	// Of two images at the same height the one with the higher ID is on top, says the protocol. A
	// video can come as ever new images on top of each other.
	std::ranges::sort(this->mPlacements, {}, [](const Placement& it) { return std::tuple(it.layer, it.z, it.id, it.placementId, it.row, it.col); });

	// From the top down, so that what is hidden behind other images costs nothing.
	std::unordered_map<uint64_t, std::vector<QImage>> images;
	std::vector<QRectF> opaque;
	for (auto it = this->mPlacements.rbegin(); it != this->mPlacements.rend(); ++it) {
		const QRectF area(static_cast<qreal>(it->col) * cell.width() + it->offsetX, static_cast<qreal>(it->row) * cell.height() + it->offsetY, it->width, it->height);
		if (std::ranges::any_of(opaque, [&area](const QRectF& above) { return above.contains(area); })) {
			it->hidden = true;
			continue;
		}
		if (!images.contains(it->image)) {
			auto known = this->mImages.find(it->image);
			std::vector<QImage> sizes;
			if (known != this->mImages.end()) sizes = std::move(known->second);
			else if (auto pixels = copyPixels(ghostty_kitty_graphics_image(graphics, it->id)); !pixels.isNull()) sizes.push_back(std::move(pixels));
			if (sizes.empty()) {
				it->hidden = true;
				continue;
			}
			images.emplace(it->image, std::move(sizes));
		}
		if (!images.at(it->image).front().hasAlphaChannel()) opaque.push_back(area);
	}
	std::erase_if(this->mPlacements, [](const Placement& it) { return it.hidden; });
	this->mImages = std::move(images); // what is no longer on screen is read again when it comes back
}

void Frame::paint(QPainter* p, GhosttyImageLayer layer, const Geometry& geometry) {
	if (std::ranges::none_of(this->mPlacements, [layer](const Placement& it) { return it.layer == layer; })) return;
	// Programs count in whole pixels per cell; a cell on screen can be a fraction off that.
	const qreal fx = geometry.cell.width() / geometry.pixels.width();
	const qreal fy = geometry.cell.height() / geometry.pixels.height();

	p->save();
	p->setClipRect(geometry.grid, Qt::IntersectClip);
	p->setRenderHint(QPainter::SmoothPixmapTransform, true);
	for (const auto& it: this->mPlacements) {
		if (it.layer != layer) continue;
		const QRectF target(geometry.grid.x() + it.col * geometry.cell.width() + it.offsetX * fx,
		    geometry.grid.y() + it.row * geometry.cell.height() + it.offsetY * fy, it.width * fx, it.height * fy);
		if (!target.intersects(geometry.grid)) continue;

		// Drawn at less than half its size an image would flicker and show jagged lines.
		auto& sizes = this->mImages.at(it.image);
		const qreal shrink = std::min(it.source.width() / (target.width() * geometry.scale), it.source.height() / (target.height() * geometry.scale));
		const size_t level = shrink >= 2 ? static_cast<size_t>(std::log2(shrink)) : 0;
		while (sizes.size() <= level && sizes.back().width() > 1 && sizes.back().height() > 1) {
			const auto& last = sizes.back();
			sizes.push_back(last.scaled(last.width() / 2, last.height() / 2, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
		}
		const auto& image = sizes[std::min(level, sizes.size() - 1)];
		const qreal sx = static_cast<qreal>(image.width()) / sizes.front().width();
		const qreal sy = static_cast<qreal>(image.height()) / sizes.front().height();
		p->drawImage(target, image, QRectF(it.source.x() * sx, it.source.y() * sy, it.source.width() * sx, it.source.height() * sy));
	}
	p->restore();
}

void Writer::write(GhosttyTerminal terminal, const char* data, size_t len) {
	constexpr char Esc = '\x1b';
	const char* const end = data + len;
	const char* written = data;
	const auto writeUntil = [&](const char* to) {
		if (to > written) ghostty_terminal_vt_write(terminal, reinterpret_cast<const uint8_t*>(written), static_cast<size_t>(to - written));
		written = to;
	};

	for (const char* at = data; at < end; at++) {
		switch (this->mState) {
		case State::Text:
		case State::Command:
			at = static_cast<const char*>(std::memchr(at, Esc, static_cast<size_t>(end - at)));
			if (!at) {
				writeUntil(end);
				return;
			}
			if (this->mState == State::Text) {
				this->mState = State::Escape;
				break;
			}
			// The terminal runs the command at this ESC already.
			writeUntil(at);
			this->mCursor = {terminalValue<uint16_t>(terminal, GHOSTTY_TERMINAL_DATA_CURSOR_X), terminalValue<uint16_t>(terminal, GHOSTTY_TERMINAL_DATA_CURSOR_Y)};
			this->mGeneration = imagesGeneration(terminal);
			this->mState = State::CommandEscape;
			break;
		case State::Escape:
			this->mState = *at == '_' ? State::Apc : *at == Esc ? State::Escape : State::Text;
			break;
		case State::Apc:
			this->mState = *at == 'G' ? State::Command : *at == Esc ? State::Escape : State::Text;
			break;
		case State::CommandEscape:
			if (*at == '\\') {
				writeUntil(at + 1);
				this->makeRoom(terminal);
			}
			this->mState = *at == '_' ? State::Apc : *at == Esc ? State::Escape : State::Text;
			break;
		}
	}
	writeUntil(end);
}

// After a command: if it placed an image and the scrolling stopped early, scrolls on.
void Writer::makeRoom(GhosttyTerminal terminal) {
	if (imagesGeneration(terminal) == this->mGeneration) return;
	if (onAlternateScreen(terminal)) return this->follow(terminal);
	const int64_t rows = terminalValue<uint16_t>(terminal, GHOSTTY_TERMINAL_DATA_ROWS);
	const int64_t cursor = terminalValue<uint16_t>(terminal, GHOSTTY_TERMINAL_DATA_CURSOR_Y);
	if (cursor != rows - 1) return;

	const auto graphics = terminalValue<GhosttyKittyGraphics>(terminal, GHOSTTY_TERMINAL_DATA_KITTY_GRAPHICS);
	const auto top = static_cast<int64_t>(terminalValue<size_t>(terminal, GHOSTTY_TERMINAL_DATA_TOTAL_ROWS)) - rows;
	GhosttyKittyGraphicsPlacementIterator it = nullptr;
	if (ghostty_kitty_graphics_placement_iterator_new(nullptr, &it) != GHOSTTY_SUCCESS) return;
	uint64_t newest = 0;
	int64_t missing = 0;
	if (ghostty_kitty_graphics_get(graphics, GHOSTTY_KITTY_GRAPHICS_DATA_PLACEMENT_ITERATOR, &it) == GHOSTTY_SUCCESS) {
		while (ghostty_kitty_graphics_placement_next(it)) {
			uint32_t id = 0;
			uint64_t generation = 0;
			ghostty_kitty_graphics_placement_get(it, GHOSTTY_KITTY_GRAPHICS_PLACEMENT_DATA_IMAGE_ID, &id);
			const auto image = ghostty_kitty_graphics_image(graphics, id);
			if (!image) continue;
			ghostty_kitty_graphics_image_get(image, GHOSTTY_KITTY_GRAPHICS_IMAGE_DATA_GENERATION, &generation);
			if (generation < newest) continue;

			GhosttySelection area {};
			GhosttyPointCoordinate start {};
			uint32_t width = 0;
			uint32_t height = 0;
			if (ghostty_kitty_graphics_placement_rect(it, image, terminal, &area) != GHOSTTY_SUCCESS
			    || ghostty_terminal_point_from_grid_ref(terminal, &area.start, GHOSTTY_POINT_TAG_SCREEN, &start) != GHOSTTY_SUCCESS
			    || ghostty_kitty_graphics_placement_grid_size(it, image, terminal, &width, &height) != GHOSTTY_SUCCESS) continue;
			// Starts where the cursor was, and has moved up by exactly the one screen.
			const int64_t row = static_cast<int64_t>(start.y) - top;
			if (start.x != this->mCursor.x || row != this->mCursor.y - rows) continue;
			newest = generation;
			missing = row + height - 1 - cursor;
		}
	}
	ghostty_kitty_graphics_placement_iterator_free(it);
	index(terminal, missing);
}

std::vector<QRect> areas(GhosttyTerminal terminal) {
	std::vector<QRect> found;
	const auto graphics = terminalValue<GhosttyKittyGraphics>(terminal, GHOSTTY_TERMINAL_DATA_KITTY_GRAPHICS);
	GhosttyKittyGraphicsPlacementIterator it = nullptr;
	if (!graphics || ghostty_kitty_graphics_placement_iterator_new(nullptr, &it) != GHOSTTY_SUCCESS) return found;
	if (ghostty_kitty_graphics_get(graphics, GHOSTTY_KITTY_GRAPHICS_DATA_PLACEMENT_ITERATOR, &it) == GHOSTTY_SUCCESS) {
		while (ghostty_kitty_graphics_placement_next(it)) {
			uint32_t id = 0;
			ghostty_kitty_graphics_placement_get(it, GHOSTTY_KITTY_GRAPHICS_PLACEMENT_DATA_IMAGE_ID, &id);
			const auto image = ghostty_kitty_graphics_image(graphics, id);
			GhosttySelection area {};
			GhosttyPointCoordinate start {};
			uint32_t columns = 0;
			uint32_t rows = 0;
			if (!image || ghostty_kitty_graphics_placement_rect(it, image, terminal, &area) != GHOSTTY_SUCCESS
			    || ghostty_terminal_point_from_grid_ref(terminal, &area.start, GHOSTTY_POINT_TAG_SCREEN, &start) != GHOSTTY_SUCCESS
			    || ghostty_kitty_graphics_placement_grid_size(it, image, terminal, &columns, &rows) != GHOSTTY_SUCCESS) continue;
			found.emplace_back(start.x, static_cast<int>(start.y), static_cast<int>(columns), static_cast<int>(rows));
		}
	}
	ghostty_kitty_graphics_placement_iterator_free(it);
	return found;
}

Writer::~Writer() {
	for (const auto& [key, followed]: this->mFollowed) ghostty_tracked_grid_ref_free(followed.row);
}

std::vector<Writer::Start> Writer::stuckStarts(uint32_t image, uint32_t placement) const {
	std::vector<Start> starts;
	for (auto it = this->mFollowed.lower_bound({image, placement}); it != this->mFollowed.end() && it->first.first == image; ++it) {
		if (placement != 0 && it->first.second != placement) break;
		const auto start = it->second.start();
		if (start.gone || start.row < 0 || (start.row == 0 && start.col == 0)) starts.push_back(start);
	}
	return starts;
}

Writer::Start Writer::Followed::start() const {
	// The tracked cell is in the second column. When its row is dropped, it goes to the very first cell.
	GhosttyPointCoordinate at {};
	const bool known = this->row && ghostty_tracked_grid_ref_point(this->row, GHOSTTY_POINT_TAG_ACTIVE, &at) == GHOSTTY_SUCCESS;
	if (!known || at.x == 0) return {0, 0, true};
	return {this->col, static_cast<int>(at.y) - this->above, false};
}

void Writer::Followed::track(GhosttyTerminal terminal, int startRow) {
	const int rows = terminalValue<uint16_t>(terminal, GHOSTTY_TERMINAL_DATA_ROWS);
	const int last = std::clamp(startRow + this->height - 1, 0, rows - 1);
	GhosttyPoint point {};
	point.tag = GHOSTTY_POINT_TAG_ACTIVE;
	point.value.coordinate = {1, static_cast<uint32_t>(last)};
	this->above = last - startRow;
	ghostty_tracked_grid_ref_free(this->row);
	this->row = nullptr;
	ghostty_terminal_grid_ref_track(terminal, point, &this->row);
}

void Writer::resize(GhosttyTerminal terminal, uint16_t cols, uint16_t rows, uint32_t cellWidth, uint32_t cellHeight) {
	// A tracked row at the bottom is not cut off: the terminal would drop those at the top instead. So
	// there is none meanwhile.
	std::vector<std::pair<Followed*, int>> visible;
	if (onAlternateScreen(terminal)) {
		for (auto& [key, followed]: this->mFollowed) {
			const auto start = followed.start();
			ghostty_tracked_grid_ref_free(std::exchange(followed.row, nullptr));
			if (!start.gone) visible.emplace_back(&followed, start.row);
		}
	}
	ghostty_terminal_resize(terminal, cols, rows, cellWidth, cellHeight);
	for (const auto& [followed, row]: visible) followed->track(terminal, row);
}

// After a command on the alternate screen: remembers where new images are.
void Writer::follow(GhosttyTerminal terminal) {
	const int rows = terminalValue<uint16_t>(terminal, GHOSTTY_TERMINAL_DATA_ROWS);
	const auto graphics = terminalValue<GhosttyKittyGraphics>(terminal, GHOSTTY_TERMINAL_DATA_KITTY_GRAPHICS);
	GhosttyKittyGraphicsPlacementIterator it = nullptr;
	if (ghostty_kitty_graphics_placement_iterator_new(nullptr, &it) != GHOSTTY_SUCCESS) return;

	struct New {
		std::pair<uint32_t, uint32_t> key;
		Start start;
		int height = 0;
		uint64_t generation = 0;
	};
	std::vector<New> added;
	std::set<std::pair<uint32_t, uint32_t>> present;
	int64_t missing = 0;
	if (ghostty_kitty_graphics_get(graphics, GHOSTTY_KITTY_GRAPHICS_DATA_PLACEMENT_ITERATOR, &it) == GHOSTTY_SUCCESS) {
		while (ghostty_kitty_graphics_placement_next(it)) {
			New entry;
			ghostty_kitty_graphics_placement_get(it, GHOSTTY_KITTY_GRAPHICS_PLACEMENT_DATA_IMAGE_ID, &entry.key.first);
			ghostty_kitty_graphics_placement_get(it, GHOSTTY_KITTY_GRAPHICS_PLACEMENT_DATA_PLACEMENT_ID, &entry.key.second);
			const auto image = ghostty_kitty_graphics_image(graphics, entry.key.first);
			if (!image) continue;
			ghostty_kitty_graphics_image_get(image, GHOSTTY_KITTY_GRAPHICS_IMAGE_DATA_GENERATION, &entry.generation);
			GhosttySelection area {};
			GhosttyPointCoordinate at {};
			uint32_t width = 0;
			uint32_t height = 0;
			if (ghostty_kitty_graphics_placement_rect(it, image, terminal, &area) != GHOSTTY_SUCCESS
			    || ghostty_terminal_point_from_grid_ref(terminal, &area.start, GHOSTTY_POINT_TAG_ACTIVE, &at) != GHOSTTY_SUCCESS
			    || ghostty_kitty_graphics_placement_grid_size(it, image, terminal, &width, &height) != GHOSTTY_SUCCESS) continue;
			present.insert(entry.key);
			entry.height = static_cast<int>(std::clamp<uint32_t>(height, 1, 100000));
			entry.start = {at.x, static_cast<int>(at.y)};

			const auto known = this->mFollowed.find(entry.key);
			const bool first = entry.start == Start {}; // in the first cell: really, or stuck there
			if (known != this->mFollowed.end()) {
				if (known->second.start() == entry.start) continue;
				const bool again = this->mCursor.x == 0 && this->mCursor.y == 0 && known->second.generation != entry.generation;
				if (first && !again) continue;
			} else if (first) {
				// Maybe stuck already, as the terminal scrolled to make room for it.
				if (const int needed = this->mCursor.y + entry.height - rows; needed > 0 && (this->mCursor.x != 0 || this->mCursor.y != 0)) {
					entry.start = {this->mCursor.x, this->mCursor.y - needed};
					missing = needed - rows;
				}
			}
			added.push_back(entry);
		}
	}
	ghostty_kitty_graphics_placement_iterator_free(it);

	index(terminal, missing);
	for (const auto& entry: added) {
		auto& followed = this->mFollowed[entry.key];
		followed.height = entry.height;
		followed.col = entry.start.col;
		followed.generation = entry.generation;
		followed.track(terminal, entry.start.row);
	}
	std::erase_if(this->mFollowed, [&](const auto& entry) {
		if (present.contains(entry.first)) return false;
		ghostty_tracked_grid_ref_free(entry.second.row);
		return true;
	});
}

} // namespace images
