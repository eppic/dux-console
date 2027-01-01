#include "images.hpp"

#include <QBuffer>
#include <QImageReader>
#include <QPainter>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>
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

void Frame::clear() {
	this->mPlacements.clear();
	this->mImages.clear();
}

void Frame::read(GhosttyRenderState render, GhosttyTerminal terminal, QSize cell) {
	this->mPlacements.clear();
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

} // namespace images
