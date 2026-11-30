#pragma once

// INPUT METHODS IN HYPRDRIVE'S OWN TEXT FIELDS (hyprdrive-omarchy#20).
//
// The overview's search, the dock menu's filter and Rename fields and the stack
// pane are drawn by the plugin and read keys in the key hook (TextInput::keyFor),
// cancelling them there: an input method (fcitx5 pinyin, ibus) never saw them
// and could not compose anything.
//
// So, while a field is open and an input method is registered, the field acts
// as an ordinary application's text field. A helper process
// (ui/ime/hyprdrive-ime.c, an ordinary Wayland client installed beside the .so)
// maps an invisible 1x1 overlay layer surface at the field's caret, on-demand
// keyboard-interactive, and enables text-input-v3 on it. Hyprland then sends
// the keys through the input method and draws and places its candidate popup;
// the helper reports back the composition (preedit), the committed text, and
// the keys the input method passed on.
//
// The key hook cannot tell a physical key from the copy an input method
// forwards (IKeyboard::SKeyEvent carries no keyboard), so in this mode the
// helper is the one source of the field's keys: the hook leaves every plain key
// alone (routing() + the hook's own imePassesKey), the input method takes what
// it composes with, and what it passes on reaches the helper's surface and is
// replayed here through the hook's own logic -- arrows, Enter, Escape, a
// Backspace with nothing composed and every other key do exactly what they did.
// Chords (Super/Ctrl/Alt held), Super itself and the desktop keys (Print, XF86)
// take the old path from the physical key, as before.
//
// With no input method registered, the setting off (general:input_method), no
// helper installed, or the helper dead or unresponsive, nothing here is
// running and every key takes the old path, unchanged.
//
// Only one read of Hyprland's private input-method state:
// g_pInputManager->m_relay.m_inputMethod (registered or not).

#include "globals.hpp"

#include <hyprland/src/helpers/Color.hpp>
#include <hyprland/src/helpers/math/Math.hpp>

#include <cstdint>
#include <functional>
#include <string>

class CWLSurfaceResource;

namespace Hyprdrive::Ime {
    enum class EField : uint8_t {
        None,
        Search,     // the overview's search pill
        DockFilter, // a dock menu's type-to-filter field
        DockRename, // a stack's Rename field in the dock menu
        Stack,      // the stack pane / fan filter
    };

    // What the field does with the input method's results.
    struct SFieldOps {
        std::function<void(const std::string&)> insert;  // committed text, at the caret (the end)
        std::function<void(size_t bytes)>       erase;   // delete_surrounding_text: bytes before the caret
        std::function<void()>                   changed; // the preedit changed: redraw (and wake the field)
        std::function<std::string()>            text;    // the field's text, for the report
    };

    void setField(EField field, SFieldOps ops);
    // Which field takes typed text right now (the hook's own order).
    void setResolver(std::function<EField()> resolver);
    // The hook's logic, run for a key the input method passed on.
    void setReplay(std::function<void(uint32_t keycode, bool pressed, uint32_t timeMs)> replay);
    // Whether a key from the hook is left to the input method (the hook's rule).
    void setPassRule(std::function<bool(uint32_t keycode, bool pressed)> rule);
    bool passes(uint32_t keycode, bool pressed);
    // Whether an overview is up that keeps the seat's keyboard focus empty.
    void setOverviewHoldsKeyboard(std::function<bool()> fn);

    void init();
    void shutdown();

    // Open, move or close the helper's surface to match the field that is up.
    // Cheap; called from the key hook, the fields' frames and a timer.
    void reconcile();
    // Now, not on the next idle: an overview starting to close.
    void closeNow();

    // The helper's surface has the text input: plain keys go to the input method.
    bool routing();
    // A key the input method passed on is being run through the hook.
    bool replaying();
    // A physical key went past the hook to the input method (the watchdog's cue).
    void notePassedKey();
    // The seat's keyboard focus is the helper's surface (nothing may null it).
    bool holdsKeyboard();
    bool isHelperSurface(const SP<CWLSurfaceResource>& surface);

    // The composition in `field` (empty when none, or when it is another's).
    const std::string& preedit(EField field);

    // Each frame a field draws: its caret, in the monitor's render px.
    void noteCaret(EField field, const PHLMONITOR& monitor, const CBox& caretPx);
    // The preedit's underline, x0..x1 at y (render px), clipped to `clip`.
    void drawUnderline(const CBox& clip, float x0, float x1, float y, float scale, const CHyprColor& color, float alpha);

    std::string report(); // `hyprdrive:debug ime`
}
