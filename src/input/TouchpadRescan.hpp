#pragma once

// DEFERRED TOUCHPAD RESCAN (#23). Pure over wl_event_loop: no Hyprland, so
// tests/unit/touchpad_rescan_test.cpp exercises it against a real Wayland
// event loop (deferral, coalescing, cancel, and teardown).
//
// Opening/re-scanning input devices synchronously inside the swipe-begin
// signal emission crashed Hyprland in TouchpadRaw::rescan() while device
// teardown/mutation was in flight. Deferring by one event-loop turn (1 ms
// timer; 0 disarms a Wayland timer) runs the rescan at the top level once
// the emission has returned. The first swipe after a lost node falls back
// to plain libinput; later swipes get the raw reader.

#include <functional>
#include <wayland-server-core.h>

namespace Hyprdrive::TouchpadRescan {

    class CScheduler {
      public:
        using Callback = std::function<void()>;

        // Arm a one-shot timer on `loop` to invoke `fn` on the next turn.
        // Coalesces repeated calls while one is already pending. Never runs
        // `fn` synchronously.
        bool schedule(wl_event_loop* loop, Callback fn) {
            if (!loop || !fn)
                return false;
            if (m_pending)
                return true;
            if (!m_timer) {
                m_timer = wl_event_loop_add_timer(loop, onTimer, this);
                if (!m_timer)
                    return false;
            }
            m_fn = std::move(fn);
            if (wl_event_source_timer_update(m_timer, 1) < 0) {
                m_fn = nullptr;
                return false;
            }
            m_pending = true;
            return true;
        }

        // Disarm any pending turn (e.g. a synchronous rescan ran first).
        void cancel() {
            m_pending = false;
            m_fn      = nullptr;
            if (m_timer)
                wl_event_source_timer_update(m_timer, 0);
        }

        // Remove the timer source from the event loop (PLUGIN_EXIT / teardown).
        void shutdown() {
            m_pending = false;
            m_fn      = nullptr;
            if (m_timer) {
                wl_event_source_remove(m_timer);
                m_timer = nullptr;
            }
        }

        bool pending() const {
            return m_pending;
        }

      private:
        static int onTimer(void* data) {
            auto* self      = static_cast<CScheduler*>(data);
            self->m_pending = false;
            auto fn         = std::move(self->m_fn);
            self->m_fn      = nullptr;
            if (fn)
                fn();
            return 0;
        }

        wl_event_source* m_timer   = nullptr;
        bool             m_pending = false;
        Callback         m_fn;
    };

} // namespace Hyprdrive::TouchpadRescan
