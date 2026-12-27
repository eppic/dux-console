#pragma once

#include <QObject>

// What the Wayland compositor can do, for the settings window.
class Compositor: public QObject {
	Q_OBJECT
	// Whether it can blur what is behind a window (ext-background-effect-v1).
	Q_PROPERTY(bool canBlur READ canBlur CONSTANT)

public:
	using QObject::QObject;

	[[nodiscard]] bool canBlur() const;
};
