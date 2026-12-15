// The shrink back into the item (QuickLook.cpp): once a preview window is
// unmapped, what is on screen is no longer the window but its FADEOUT -- a
// snapshot with its own position and size (Desktop::CWindowFadeout, Hyprland
// 0.56+), animated by windowsOut. Retargeted at the item, the closing preview
// goes back into it while it fades. Those animvars are protected, hence this
// TU's private=public block (as ShowDesktop.cpp's, Z19): every std header
// first, then everything that defines those classes.
#include <sstream>
#include <fstream>
#include <iostream>
#include <chrono>
#include <format>
#include <map>
#include <unordered_map>
#include <set>
#include <unordered_set>
#include <deque>
#include <list>
#include <array>
#include <ranges>
#include <mutex>
#include <thread>
#include <variant>
#include <span>
#include <tuple>
#include <regex>
#include <atomic>
#include <cstring>
#include <cstdio>
#include <expected>
#include <filesystem>
#include <algorithm>
#include <any>
#include <cmath>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#define private public
#define protected public
#include <hyprutils/animation/AnimatedVariable.hpp>
#include "globals.hpp"
#include <hyprland/src/desktop/state/Fadeout.hpp>
#include <hyprland/src/desktop/state/FadingOutState.hpp>
#include <hyprland/src/desktop/state/WindowFadeout.hpp>
#include <hyprland/src/desktop/view/window/Window.hpp>
#undef protected
#undef private

namespace Hyprdrive::QuickLook::Detail {

    std::vector<const void*> fadeoutsNow() {
        std::vector<const void*> out;
        for (const auto& F : Desktop::fadingOutState()->fadeouts())
            if (F)
                out.push_back(F.get());
        return out;
    }

    // The window fadeout that appeared since `before`, sent into `item` with
    // the window's own shape (fitted inside, centred). False: none found.
    bool retargetNewFadeout(const std::vector<const void*>& before, const CBox& item) {
        for (const auto& F : Desktop::fadingOutState()->fadeouts()) {
            if (!F || std::ranges::find(before, sc<const void*>(F.get())) != before.end())
                continue;
            auto* W = dynamic_cast<Desktop::CWindowFadeout*>(F.get());
            if (!W || !W->m_realPosition || !W->m_realSize)
                continue;
            const Vector2D SIZE = W->m_sourceSize.x > 0 ? W->m_sourceSize : W->m_realSize->value();
            const double   K    = std::min(item.w / std::max(1.0, SIZE.x), item.h / std::max(1.0, SIZE.y));
            const Vector2D END  = {std::max(1.0, SIZE.x * K), std::max(1.0, SIZE.y * K)};
            *W->m_realPosition  = Vector2D{item.x + (item.w - END.x) / 2.0, item.y + (item.h - END.y) / 2.0};
            *W->m_realSize      = END;
            return true;
        }
        return false;
    }

    // Its activation requests (Sushi presents itself on every ShowFile)
    // neither focus it nor warp the pointer: CWindow::onActivationRequest.
    void suppressActivation(const PHLWINDOW& w) {
        if (!w)
            return;
        w->m_requestSuppression.activate          = true;
        w->m_requestSuppression.activateFocusOnly = true;
    }
}
