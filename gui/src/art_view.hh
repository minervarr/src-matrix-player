#pragma once
#include <string>
#include <cstdint>
#include <vector>
#include <memory>

// ── Android: there is no second window ───────────────────────────────────────
//
// This is a second TOP-LEVEL window, for putting the artwork on a second
// monitor while the controls stay on the first. A phone has neither, so the
// Android build gets a class with the same surface that simply declines.
//
// It declines rather than being #ifdef'd out of PlayerWindow because
// ensureArtWindow() (player_view.cc) already treats a refused create() as
// permanent — artWinFailed_ — which is exactly the behaviour wanted here. The
// alternative was scattering #if defined(__ANDROID__) through nine call sites
// in player_view.cc, which is the thing this whole port exists to avoid: the
// desktop app's own source must not learn that Android exists.
// The platform repository supplies the real second window as "os/art_window.hh" (class ArtWindow) and
// defines MATRIX_HAVE_ART_WINDOW; without it the stub below, which declines, is the correct answer.
#ifdef MATRIX_HAVE_ART_WINDOW
#include "os/art_window.hh"
#else

class Host;
class RasterFont;

class ArtWindow {
public:
    // A phone has no second monitor and no second top-level window, so the
    // caller ASKS instead of testing the platform. player_view.cc includes no
    // OS header and branches on one only for Win32 mouse tracking; keeping it
    // that way is what lets one file be the app on three platforms, so the
    // conditional stays in the file that already has to have one.
    static bool isSupported() { return false; }
    bool create(Host*, const RasterFont* = nullptr) { return false; }
    void show(const std::string&) {}
    void updateImage(const std::string&) {}
    void hide() {}
    bool isVisible() const { return false; }
    void drawFrame() {}
    void markDirty() {}
    void renderIfDirty() {}
    bool hasPendingFrames() const { return false; }
};

#endif
