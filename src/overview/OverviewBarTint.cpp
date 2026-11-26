// COverview: the top bar with light text while the overview is up (BarTint.hpp).
#include "OverviewParts.hpp"
#include "BarTint.hpp"

#include <drm_fourcc.h>

using namespace OverviewDetail;

bool COverview::renderLightBar(PHLMONITOR monitor, const PHLLS& ls, const Time::steady_tp& now, float progress, int wallpaperMode, size_t& firstLayerElement) {
    if (!monitor || !Hyprdrive::BarTint::isBar(ls))
        return false;
    if (!Hyprdrive::Config::getValue<bool>("plugin:hyprdrive:light_bar_text")) {
        // Switched on again while the overview is up: decided afresh then.
        barTintSeen.clear();
        Hyprdrive::BarTint::note(monitor->m_id, {}, 0.F, false);
        return false;
    }

    // (a) and (b), from the bar's own pixels, once per bar as this overview
    // first draws it -- the first frame of the open, where the progress is ~0,
    // so the decision never shows as a jump. A reopen mid-close keeps it.
    std::erase_if(barTintSeen, [](const SBarTintSeen& s) { return !s.ls; });
    auto IT = std::ranges::find_if(barTintSeen, [&](const SBarTintSeen& s) { return s.ls.lock() == ls; });
    if (IT == barTintSeen.end()) {
        barTintSeen.push_back(SBarTintSeen{.ls = ls, .m = Hyprdrive::BarTint::measure(ls)});
        IT = std::prev(barTintSeen.end());
    }
    const auto  M = IT->m;
    const float K = std::clamp(progress, 0.F, 1.F);
    if (!M.eligible || K <= 0.001F) {
        Hyprdrive::BarTint::note(monitor->m_id, M, M.eligible ? K : 0.F, false);
        return false;
    }

    auto&          ctx = g_pHyprRenderer->context();
    const Vector2D RES = monitor->m_pixelSize;
    if (RES.x < 2 || RES.y < 2)
        return false;
    if (!frost.barFB)
        frost.barFB = g_pHyprRenderer->createFB("hyprdrive_bar_tint");
    if (!frost.barFB)
        return false;
    if (!frost.barFB->isAllocated() || frost.barFB->m_size != RES) {
        frost.barFB->release();
        if (!frost.barFB->alloc(sc<int>(RES.x), sc<int>(RES.y), DRM_FORMAT_ARGB8888))
            return false;
    }
    if (ctx.m_data.currentFB)
        frost.barFB->setImageDescription(ctx.m_data.currentFB->imageDescription());

    // What is queued so far draws first (it is under the bar), then the bar
    // alone into its own buffer, exactly as it would have drawn here.
    blockOverviewLayerBlurOptimization(firstLayerElement);
    OverviewRender::flushPass(monitor);
    firstLayerElement = 0;
    {
        auto          bindBar = g_pHyprRenderer->bindTempFB(ctx, frost.barFB);
        const CRegion FULL{CBox{0, 0, monitor->m_transformedSize.x, monitor->m_transformedSize.y}};
        g_pHyprRenderer->draw(ctx, CClearPassElement::SClearData{CHyprColor{0.F, 0.F, 0.F, 0.F}}, FULL);
        g_pHyprRenderer->renderLayer(ctx, ls, monitor, now);
        blockOverviewLayerBlurOptimization(0);
        OverviewRender::flushPass(monitor);
    }

    // Only the bar's box (as drawn this frame, a little wider) is recoloured.
    const auto BOX = ls->logicalBox().value_or(ls->m_geometry);
    CBox       clip{(BOX.x - monitor->m_position.x - 2.0) * monitor->m_scale, (BOX.y - monitor->m_position.y - 2.0) * monitor->m_scale, (BOX.w + 4.0) * monitor->m_scale,
              (BOX.h + 4.0) * monitor->m_scale};
    clip = clip.intersection(CBox{0, 0, monitor->m_transformedSize.x, monitor->m_transformedSize.y}).round();

    const bool HASBACKDROP = wallpaperMode != 1 && frost.backdropFB && frost.backdropFB->isAllocated() && frost.backdropFB->getTexture();
    Hyprdrive::BarTint::queue(Hyprdrive::BarTint::SDraw{
        .bar      = frost.barFB->getTexture(),
        .backdrop = HASBACKDROP ? frost.backdropFB->getTexture() : SP<Render::ITexture>{},
        .clip     = clip,
        .m        = M,
        .k        = K,
    });
    Hyprdrive::BarTint::note(monitor->m_id, M, K, true);
    return true;
}
