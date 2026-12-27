#include "compositor.hpp"

#include <cstring>

#include <wayland-client.h>

namespace {

// Looks through the compositor's globals on a connection of its own, which leaves Qt's alone.
bool hasGlobal(const char* name) {
	auto* display = wl_display_connect(nullptr);
	if (!display) return false;

	struct Search {
		const char* name;
		bool found = false;
	} search {name};
	static constexpr wl_registry_listener Listener {
	    .global = [](void* data, wl_registry*, uint32_t, const char* interface, uint32_t) {
		    auto* search = static_cast<Search*>(data);
		    if (std::strcmp(interface, search->name) == 0) search->found = true;
	    },
	    .global_remove = [](void*, wl_registry*, uint32_t) {},
	};
	auto* registry = wl_display_get_registry(display);
	wl_registry_add_listener(registry, &Listener, &search);
	wl_display_roundtrip(display);
	wl_registry_destroy(registry);
	wl_display_disconnect(display);
	return search.found;
}

} // namespace

bool Compositor::canBlur() const {
	static const bool can = hasGlobal("ext_background_effect_manager_v1");
	return can;
}
