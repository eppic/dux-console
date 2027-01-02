#pragma once

#include <ghostty/vt.h>

#include <QImage>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <cstdint>
#include <QRect>
#include <map>
#include <unordered_map>
#include <utility>
#include <vector>

class QPainter;

// Images that programs show with the Kitty graphics protocol. The terminal stores and places
// them; this reads what is on screen and draws it.
namespace images {

// The cell a program writes where a part of an image should go (tmux works that way). Not text.
constexpr char32_t Placeholder = 0x10EEEE;

// Lets terminals take PNG images. Call it before the first terminal exists.
void installPngDecoder();

// Decodes a PNG to RGBA, as the terminal library asks for it. Public for the tests.
bool decodePng(void* user, const GhosttyAllocator* allocator, const uint8_t* data, size_t len, GhosttySysImage* out);

// Text without image placeholders, and empty if there was nothing else.
QString withoutPlaceholders(const QString& text);

// The cells that the images of the showing screen cover, rows counted from the oldest line of
// history. Without those placed by placeholder cells. Needs the lock of the terminal.
[[nodiscard]] std::vector<QRect> areas(GhosttyTerminal terminal);

struct Geometry {
	QRectF grid;  // where the cells are, in item coordinates
	QSizeF cell;  // in item coordinates
	QSize pixels; // the size of a cell that programs are told
	qreal scale = 1; // device pixels per item pixel
};

// Passes on what programs write. libghostty-vt (1.1.0) scrolls by one screen at most to make room
// for an image, so text after a taller one would be drawn on it. This scrolls the rest of the way.
// And without a history, as on the alternate screen, an image that scrolls out at the top gets stuck in
// the first row. This remembers where such images really are.
class Writer {
public:
	// Needs the lock of the terminal.
	void write(GhosttyTerminal terminal, const char* data, size_t len);

	// Resizes the terminal, which would lose track of images otherwise. Needs its lock, too.
	void resize(GhosttyTerminal terminal, uint16_t cols, uint16_t rows, uint32_t cellWidth, uint32_t cellHeight);

	struct Start {
		int col = 0;
		int row = 0;       // negative above the screen
		bool gone = false; // scrolled out completely
		bool operator==(const Start&) const = default;
	};
	// Where the placements of an image begin that the terminal has in the first cell of the alternate
	// screen. `placement` is 0 for all that the program gave no ID.
	[[nodiscard]] std::vector<Start> stuckStarts(uint32_t image, uint32_t placement) const;

	Writer() = default;
	~Writer();
	Q_DISABLE_COPY_MOVE(Writer)

private:
	struct Cursor {
		uint16_t x = 0;
		uint16_t y = 0;
	};
	void makeRoom(GhosttyTerminal terminal);
	void follow(GhosttyTerminal terminal);

	// An image on the alternate screen. Its last row is tracked, which leaves the screen last.
	struct Followed {
		GhosttyTrackedGridRef row = nullptr;
		int above = 0; // how many rows further up the image starts
		int height = 0; // in rows
		int col = 0;
		uint64_t generation = 0;

		[[nodiscard]] Start start() const;
		void track(GhosttyTerminal terminal, int startRow);
	};
	std::map<std::pair<uint32_t, uint32_t>, Followed> mFollowed; // by image and placement (numbered by the terminal if the program does not)

	// How far into ESC _ G ... ESC \ the output is. It can arrive in pieces of any size.
	enum class State { Text, Escape, Apc, Command, CommandEscape };
	State mState = State::Text;
	Cursor mCursor;          // where the current command found the cursor
	uint64_t mGeneration = 0; // of all images, before the current command
};

// The images of one painted frame, with a copy of their pixels: the terminal changes meanwhile.
class Frame {
public:
	// Reads the placements of a completed render state. Needs the lock of the terminal.
	// `cell` is the size of a cell that programs are told.
	void read(GhosttyRenderState render, GhosttyTerminal terminal, const Writer& writer, QSize cell);
	void clear();
	void paint(QPainter* p, GhosttyImageLayer layer, const Geometry& geometry);
	// Images that take part in the frame. For the tests.
	[[nodiscard]] size_t count() const { return this->mImages.size(); }

private:
	struct Placement {
		uint64_t image = 0; // its generation, which no other image or animation frame ever has
		GhosttyImageLayer layer = GHOSTTY_IMAGE_LAYER_BELOW_TEXT;
		int32_t z = 0;
		uint32_t id = 0;
		uint32_t placementId = 0;
		int32_t col = 0;
		int32_t row = 0;
		uint32_t offsetX = 0;
		uint32_t offsetY = 0;
		uint32_t width = 0;
		uint32_t height = 0;
		QRectF source;
		bool hidden = false; // behind another image, or without pixels
	};

	std::vector<Placement> mPlacements; // in the order to draw them
	// Each image in full size, then halved again and again as far as it was needed.
	std::unordered_map<uint64_t, std::vector<QImage>> mImages;
	GhosttyRenderStateImageIterator mIterator = nullptr;

public:
	Frame() = default;
	~Frame();
	Q_DISABLE_COPY_MOVE(Frame)
};

} // namespace images
