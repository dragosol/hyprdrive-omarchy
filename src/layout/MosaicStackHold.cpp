// Mosaic: STACKS IN COLUMNS, the compositor half (MosaicStackModel.hpp has the
// pure half and the owner's request). While a Super+drag carries a window over
// a Mosaic desktop with mosaic:stack_columns on -- Hyprland's own drag, or the
// zoomed-out canvas's (CMosaicAlgorithm::zoomPress/zoomMove: the window
// carried where it is drawn, zoomed) -- the pointer held in another
// window's top or bottom zone (MosaicStack::zoneAt) for mosaic:stack_hold_ms
// arms a stack: the window and the rest of its stack light up as one group,
// a bar in the gap shows where the dragged window goes, and the dragged window
// takes hold to swap's dim and label ("Stack"). Let go there and the layout
// joins them (CMosaicAlgorithm::joinHeldStack asks armedStackFor). Moving
// away -- another window, the middle of one, nowhere -- puts the highlight out,
// eased; coming back while it still shows lights it again from where it is.
//
// ONE DESIGN LANGUAGE: the group's ring and wash fade on BorderFade (the
// compositor's own `border` animation, what every hover ring in Hyprdrive
// rides, reversible mid-fade), in the theme's highlight colour; the dragged
// window's dim and label are the overview's hold to swap (OverviewDrag.cpp
// renderSwapLabel), its icon line art beside the word, without the swap's
// OutBack pop so it reverses as smoothly as it comes in.
//
// THE WARM-UP (owner, 2026-12-03: "I get no indication it's working ... it
// should also start 'heating up the selection candidates for a column'";
// mosaic:stack_warmup, on by default): from a short grace into the hold
// (MosaicStack::WARM_GRACE_MS, so a drag sweeping across windows does not
// flicker them), the candidate group's wash and ring rise toward half light
// and the bar in the gap grows from nothing to its armed width, as the hold's
// progress; armed, the BorderFade light carries the plate on to full and the
// dim and the label come in. Leaving fades it from where it is; coming back
// while it still shows resumes there (MosaicStack::SWarm, warmHeldMs). Off,
// nothing shows, and nothing is asked for, before the hold completes: a drag
// that never completes the hold draws and damages exactly what it did before. A drop
// before the hold completes never stacks, warm or not.
//
// ZOOMED OUT the hit test, the zones and the light use the windows as the
// zoomed view draws them (zoomDrawnBox; the gap and the zones' least depth
// scaled with it), and the release (zoomRelease) joins the stack.
//
// The hold is counted on a timer (a still hand sends no motion), the light's
// frames come from that timer too (FramePump::request after the pass, never
// from inside it).
#include "MosaicParts.hpp"
#include "MosaicStackModel.hpp"
#include "BorderFade.hpp"
#include "BuiltinIcons.hpp"
#include "FramePump.hpp"

#include <hyprland/src/render/pass/RectPassElement.hpp>
#include <hyprland/src/render/pass/BorderPassElement.hpp>
#include <hyprland/src/render/pass/TexPassElement.hpp>

namespace Hyprdrive::Mosaic {

    using namespace MosaicDetail;

    namespace {
        constexpr float WASH_A  = 0.16F; // the group's wash at full light, over its windows
        constexpr float DIM_A   = 0.62F; // hold to swap's dim (OverviewDrag.cpp SWAP_DIM_A)
        constexpr int   TICK_MS = 8;     // half a 60 Hz frame while the light moves
        using TP                = std::chrono::steady_clock::time_point;

        MosaicStack::SHold g_hold;
        PHLWINDOWREF       g_dragged;     // the window the drag carries
        PHLWINDOWREF       g_over;        // the window it is held above or below
        MosaicStack::EZone g_zone = MosaicStack::EZone::NONE;
        // What the light is drawn around: the group as it was when it was
        // armed (or last armed), kept while it fades out.
        std::vector<PHLWINDOWREF> g_group;
        PHLWINDOWREF              g_litOver;
        // The dragged window's place in the group: where it is while lit,
        // frozen where it was when the light went out (it fades out in place
        // instead of stretching after the hand), cleared with the group.
        std::optional<CBox>       g_dragBox;
        std::optional<CBox>       g_lastPlate; // render px, last requested: the next damage covers it too
        MosaicStack::EZone        g_litZone = MosaicStack::EZone::NONE;
        PHLMONITORREF             g_monitor;
        bool                      g_lit       = false; // the light's target: on
        float                     g_level     = 0.F;   // the light now, 0..1 (BorderFade, read each tick and each frame)
        MONITORID                 g_drewOn    = MONITOR_INVALID; // the plate went down this frame (under the dragged window)
        // The warm-up (MosaicStack::SWarm): the progress shown, and whether
        // its target follows the hold (the candidate is the group shown).
        MosaicStack::SWarm        g_warm;
        bool                      g_warmFollow = false;
        // The drag is the zoomed-out canvas's; the scale the windows are drawn
        // at (kept while the light fades out after it).
        bool                      g_zoomed = false;
        double                    g_scale  = 1.0;
        wl_event_source*          g_timer     = nullptr;
        CHyprSignalListener       g_renderHook;

        uint64_t lightKey() {
            static const uint64_t K = Hyprdrive::BorderFade::key(std::string_view{"mosaic-stack-group"});
            return K;
        }

        bool drawable(const CBox& b) {
            return std::isfinite(b.x) && std::isfinite(b.y) && std::isfinite(b.w) && std::isfinite(b.h) && b.w >= 2 && b.h >= 2;
        }

        bool warmupOn() {
            if (!Hyprdrive::Config::g_pluginKeysRegistered)
                return true;
            static auto& VAL = Hyprdrive::Config::valueRef<Hyprlang::INT>("plugin:hyprdrive:mosaic:stack_warmup");
            return *VAL != 0;
        }

        double holdMs() {
            if (!Hyprdrive::Config::g_pluginKeysRegistered)
                return 1500.0;
            static auto& VAL = Hyprdrive::Config::valueRef<Hyprlang::INT>("plugin:hyprdrive:mosaic:stack_hold_ms");
            return std::clamp(sc<double>(*VAL), 500.0, 5000.0);
        }

        // A window's box as it is drawn now (its border included), global logical.
        CBox drawnBox(const PHLWINDOW& w) {
            const double   B = w->presentation().borderSize();
            const Vector2D P = w->positionAnimation()->value(), S = w->sizeAnimation()->value();
            return CBox{P.x - B, P.y - B, S.x + 2 * B, S.y + 2 * B};
        }

        CBox toRender(const CBox& b, const PHLMONITOR& m) {
            return CBox{(b.pos() - m->m_position) * m->m_scale, b.size() * m->m_scale};
        }

        std::vector<PHLWINDOW> liveGroup() {
            std::vector<PHLWINDOW> out;
            for (const auto& R : g_group)
                if (const auto W = R.lock(); W && Desktop::View::validMapped(W))
                    out.push_back(W);
            return out;
        }

        CBox unite(const CBox& a, const CBox& b) {
            const double X0 = std::min(a.x, b.x), Y0 = std::min(a.y, b.y);
            const double X1 = std::max(a.x + a.w, b.x + b.w), Y1 = std::max(a.y + a.h, b.y + b.h);
            return CBox{X0, Y0, X1 - X0, Y1 - Y0};
        }

        // The plate around the group -- the windows held over and the dragged
        // one, "highlighted in a group" -- render px on `m`: their union, out
        // to the middle of the gap around it.
        std::optional<CBox> plateBox(const PHLMONITOR& m, double gap) {
            const auto G = liveGroup();
            if (G.empty())
                return std::nullopt;
            CBox u = drawnBox(G.front());
            for (size_t i = 1; i < G.size(); ++i)
                u = unite(u, drawnBox(G[i]));
            if (g_dragBox)
                u = unite(u, *g_dragBox);
            const double PAD = std::max(2.0, gap / 2.0 - 1.0);
            return toRender(CBox{u.x - PAD, u.y - PAD, u.w + 2 * PAD, u.h + 2 * PAD}, m);
        }

        double gapOf() {
            static auto PGAPSIN = CConfigValue<::Config::IComplexConfigValue>("general:gaps_in");
            const auto* GAPS    = sc<::Config::CCssGapData*>(PGAPSIN.ptr());
            return GAPS ? sc<double>(GAPS->m_left + GAPS->m_right) : 10.0;
        }

        // The gap as the windows are drawn (smaller on the zoomed-out canvas).
        double drawnGap() {
            return gapOf() * g_scale;
        }

        // Where on the screen the light (and the label) are: what a tick damages.
        void requestFrames() {
            const auto M = g_monitor.lock();
            if (!M)
                return;
            if (const auto P = plateBox(M, drawnGap())) {
                const double R    = 8.0 * M->m_scale; // the ring and the bar, outside the plate
                const CBox   AREA = CBox{P->x - R, P->y - R, P->w + 2 * R, P->h + 2 * R};
                Hyprdrive::FramePump::request(M, g_lastPlate ? unite(AREA, *g_lastPlate) : AREA);
                g_lastPlate = AREA;
            }
            if (const auto D = g_dragged.lock(); D && Desktop::View::validMapped(D))
                Hyprdrive::FramePump::request(M, toRender(drawnBox(D), M));
        }

        int tickCb(void*);
        void arm(int ms) {
            if (!g_timer && g_pCompositor && g_pCompositor->m_wlEventLoop)
                g_timer = wl_event_loop_add_timer(g_pCompositor->m_wlEventLoop, tickCb, nullptr);
            if (g_timer)
                wl_event_source_timer_update(g_timer, std::max(1, ms));
        }
        void disarm() {
            if (g_timer)
                wl_event_source_timer_update(g_timer, 0);
        }

        // The Mosaic desktop shown where the pointer is, and its layout.
        CMosaicAlgorithm* algoAt(const Vector2D& p) {
            const auto MON = State::monitorState()->query().vec(p).run();
            const auto WS  = MON ? MON->m_activeWorkspace : PHLWORKSPACE{};
            if (!WS || (MON->m_activeSpecialWorkspace && MON->m_activeSpecialWorkspace != WS))
                return nullptr;
            for (auto* A : g_instances)
                if (A->workspace() == WS)
                    return A;
            return nullptr;
        }

        // The drag under way (a Super+drag MOVE of a window), or nothing.
        PHLWINDOW draggedNow() {
            if (!g_layoutManager)
                return nullptr;
            const auto& DC = g_layoutManager->dragController();
            const auto  T  = DC->target();
            if (!T || DC->mode() != MBIND_MOVE)
                return nullptr;
            const auto W = T->window();
            return W && Desktop::View::validMapped(W) ? W : nullptr;
        }

        // The window carried now: Hyprland's drag, or the zoomed-out canvas's
        // (Mosaic::zoomCarried: moved, not a corner being resized). `zoomed`
        // and `algo` say which, and whose canvas.
        PHLWINDOW carriedNow(bool* zoomed = nullptr, CMosaicAlgorithm** algo = nullptr) {
            if (zoomed)
                *zoomed = false;
            if (const auto W = draggedNow())
                return W;
            auto* A = liveZoomed();
            const auto W = A ? zoomCarried() : PHLWINDOW{};
            if (!W || !Desktop::View::validMapped(W))
                return nullptr;
            if (zoomed)
                *zoomed = true;
            if (algo)
                *algo = A;
            return W;
        }

        // The warm-up's target at `now`: the hold's progress while it follows
        // the hold (1 once armed), 0 otherwise.
        double warmTargetNow(TP now) {
            if (!g_warmFollow)
                return 0.0;
            return g_hold.armed ? 1.0 : MosaicStack::warmProgress(MosaicStack::heldMs(g_hold, now), holdMs());
        }
        bool warmMovingNow(TP now) {
            return MosaicStack::warmMoving(g_warm, warmTargetNow(now));
        }

        // One step of the hold: the candidate under the pointer, the clock,
        // the light's target, and when to look again.
        void update() {
            const auto        NOW = std::chrono::steady_clock::now();
            bool              zoomed = false;
            CMosaicAlgorithm* A      = nullptr;
            const auto        DRAGGED = stacksOn() ? carriedNow(&zoomed, &A) : PHLWINDOW{};
            PHLWINDOW         over;
            auto              zone  = MosaicStack::EZone::NONE;
            double            scale = 1.0;
            if (DRAGGED) {
                const Vector2D P = g_pInputManager->getMouseCoordsInternal();
                if (!zoomed)
                    A = algoAt(P);
                if (A) {
                    // Zoomed out: the windows where they are drawn, the gap and
                    // the zones' least depth at the drawn scale (a small tile
                    // keeps a middle to drop on).
                    scale              = zoomed ? std::clamp(A->zoomDrawScale(), 0.05, 1.0) : 1.0;
                    const double GAP   = gapOf() * scale;
                    const double DEPTH = zoomed ? std::max(MosaicStack::ZONE_MIN_ZOOMED, MosaicStack::ZONE_MIN * scale) : MosaicStack::ZONE_MIN;
                    for (const auto& W : A->stackableWindows(zoomed)) {
                        if (W == DRAGGED)
                            continue;
                        const auto T = W->layoutTarget();
                        if (!T)
                            continue;
                        const auto ZB = zoomed ? A->zoomDrawnBox(W) : std::optional<CBox>{T->position()};
                        if (!ZB)
                            continue;
                        const CBox B = *ZB;
                        const auto Z = MosaicStack::zoneAt({B.x, B.y, B.w, B.h}, P.x, P.y, GAP, DEPTH);
                        if (Z != MosaicStack::EZone::NONE) {
                            over = W;
                            zone = Z;
                            break;
                        }
                    }
                }
            }
            if (DRAGGED != g_dragged.lock())
                g_hold = {};
            g_dragged = DRAGGED;
            if (DRAGGED) {
                g_zoomed = zoomed;
                g_scale  = scale;
            }
            const bool WARM = warmupOn();
            // The candidate is the group shown (warming, lit, or still fading).
            bool same = over && over == g_litOver.lock() && zone == g_litZone && !g_group.empty();
            // Back on it while its warm-up still shows: the hold goes on from there.
            const double RESUME = WARM && same && !g_lit ? MosaicStack::warmHeldMs(g_warm.p, holdMs()) : 0.0;
            const double LEFT   = MosaicStack::step(g_hold, over.get(), zone, NOW, holdMs(), g_level > 0.F, RESUME);
            g_over              = over;
            g_zone              = zone;

            const bool WAS = g_lit;
            g_lit          = DRAGGED && over && g_hold.armed;
            if (g_lit && (!WAS || over != g_litOver.lock() || zone != g_litZone)) {
                // The group as it stands: the window held over and its stack.
                const bool KNOWN = same;
                g_group.clear();
                for (const auto& W : A->stackWindows(over))
                    g_group.emplace_back(W);
                if (!KNOWN)
                    g_dragBox.reset();
                g_litOver = over;
                g_litZone = zone;
                g_monitor = over->m_monitor;
                same      = true;
                trace(std::format("stack hold: {} {} {} -- lit ({} in the group{})", appOf(DRAGGED), zone == MosaicStack::EZone::ABOVE ? "above" : "below", appOf(over),
                                  g_group.size(), zoomed ? ", zoomed out" : ""));
            } else if (!g_lit && WAS)
                trace("stack hold: out");

            // The warm-up: a new candidate takes the light once the grace is
            // over and whatever showed before has gone out (one plate, never a
            // jump from one group to another).
            const double PROG = DRAGGED && over && !g_hold.armed ? MosaicStack::warmProgress(MosaicStack::heldMs(g_hold, NOW), holdMs()) : 0.0;
            g_warmFollow      = WARM && DRAGGED && over && same;
            MosaicStack::advance(g_warm, warmTargetNow(NOW), NOW);
            if (WARM && DRAGGED && over && !same && PROG > 0.0 && !g_lit && g_level <= 0.F && g_warm.p <= 0.0) {
                g_group.clear();
                for (const auto& W : A->stackWindows(over))
                    g_group.emplace_back(W);
                g_litOver    = over;
                g_litZone    = zone;
                g_monitor    = over->m_monitor;
                g_warm       = {};
                g_warmFollow = true;
                same         = true;
                g_dragBox.reset();
                MosaicStack::advance(g_warm, warmTargetNow(NOW), NOW);
                trace(std::format("stack hold: {} {} {} -- warming ({} in the group{})", appOf(DRAGGED), zone == MosaicStack::EZone::ABOVE ? "above" : "below", appOf(over),
                                  g_group.size(), zoomed ? ", zoomed out" : ""));
            }

            bool shifted = false;
            if (DRAGGED && same && (g_lit || g_warm.p > 0.0)) {
                const CBox NEW = drawnBox(DRAGGED);
                shifted        = !g_dragBox || g_dragBox->pos() != NEW.pos() || g_dragBox->size() != NEW.size();
                g_dragBox      = NEW;
            }
            // The light at this instant (BorderFade lands exactly on 0 or 1).
            if (!g_group.empty())
                g_level = Hyprdrive::BorderFade::mix(g_monitor.lock(), lightKey(), g_lit);
            // Frames while the light moves; a wake-up when the grace or the
            // hold completes.
            const bool MOVING = (g_lit ? g_level < 1.F : g_level > 0.F) || (!g_group.empty() && warmMovingNow(NOW));
            if (MOVING) {
                requestFrames();
                arm(TICK_MS);
            } else if (shifted) {
                // Lit and settled: the plate follows the dragged window (a
                // motion inside the zone) -- its old and new edges repainted.
                requestFrames();
                arm(50);
            } else if (WARM && DRAGGED && over && !same && PROG > 0.0) {
                arm(TICK_MS); // the candidate takes the light at the next look
            } else if (DRAGGED && over && LEFT > 0) {
                // Before the grace is over (warm-up on): wake when it is, to
                // start the light; otherwise when the hold completes.
                const double HELD  = MosaicStack::heldMs(g_hold, NOW);
                const double GRACE = MosaicStack::WARM_GRACE_MS - HELD;
                arm(sc<int>(std::ceil(WARM && GRACE > 0.0 ? std::min(GRACE, LEFT) : LEFT)) + 1);
            } else if (DRAGGED && g_lit)
                arm(50); // lit and still: a slow look (the pointer may rest; a window may close)
            else {
                disarm();
                if (!g_lit && g_level <= 0.F && g_warm.p <= 0.0) {
                    g_group.clear();
                    g_litOver.reset();
                    g_litZone = MosaicStack::EZone::NONE;
                    g_dragBox.reset();
                    g_lastPlate.reset();
                    g_warm = {};
                }
            }
        }

        int tickCb(void*) {
            update();
            return 0;
        }

        // ---- the light -----------------------------------------------------
        // 0.57: the render stage's own context while it runs (a stage callback
        // uses the ctx it is handed, docs/port057/render.md), else the live one.
        Render::CRenderContext* g_stageCtx = nullptr;
        auto&                   stagePass() {
            return (g_stageCtx ? *g_stageCtx : g_pHyprRenderer->context()).m_pass;
        }
        void drawRect(const CBox& box, const CHyprColor& c, int round, float power) {
            if (!drawable(box) || c.a < 0.004)
                return;
            CRectPassElement::SRectData r;
            r.box           = box;
            r.color         = c;
            r.round         = round;
            r.roundingPower = power;
            stagePass().add(makeUnique<CRectPassElement>(r));
        }
        void drawRing(const CBox& box, const CHyprColor& c, float a, int px, int round, float power) {
            if (!drawable(box) || a < 0.004F)
                return;
            CBorderPassElement::SBorderData b;
            b.box           = box;
            b.grad1         = ::Config::CGradientValueData(c.modifyA(1.F));
            b.a             = a;
            b.borderSize    = std::max(1, px);
            b.round         = round;
            b.roundingPower = power;
            stagePass().add(makeUnique<CBorderPassElement>(b));
        }

        // The group plate (wash + ring) and the bar in the gap where the
        // dragged window goes. Under the dragged window when it is drawn here.
        // Its light: the armed light (g_level) or the warm-up's, whichever is
        // more -- the warm-up rises to WARM_PEAK, the armed light carries it
        // on to 1, and either fades out alone.
        void drawPlate(const PHLMONITOR& m) {
            const auto G = liveGroup();
            if (G.empty())
                return;
            g_level         = Hyprdrive::BorderFade::mix(m, lightKey(), g_lit);
            const auto NOW  = std::chrono::steady_clock::now();
            const double WP = MosaicStack::advance(g_warm, warmTargetNow(NOW), NOW); // time-based: the same value the tick would read
            const float  PL = std::max(g_level, sc<float>(MosaicStack::warmPlate(WP)));
            if (PL <= 0.F)
                return;
            const double GAP   = drawnGap();
            const auto   PLATE = plateBox(m, GAP);
            if (!PLATE)
                return;
            const float  SC    = m->m_scale;
            const auto   ACC   = Hyprdrive::Config::highlightColor();
            const float  POWER = Hyprdrive::Config::themeRoundingPower();
            const double PAD   = std::max(2.0, GAP / 2.0 - 1.0);
            const int    ROUND = sc<int>(std::round((sc<double>(G.front()->presentation().rounding()) + G.front()->presentation().borderSize() + PAD) * SC));
            // An eased rise: the plate grows out of the group by a few px as it
            // lights (fewer on the zoomed-out canvas's small tiles).
            const double GROW = (1.0 - PL) * 6.0 * SC * std::clamp(g_scale, 0.35, 1.0);
            CBox         P{PLATE->x + GROW, PLATE->y + GROW, PLATE->w - 2 * GROW, PLATE->h - 2 * GROW};
            P.round();
            const int R = std::clamp(ROUND, 0, sc<int>(std::min(P.w, P.h) / 2.0));
            drawRect(P, ACC.modifyA(WASH_A * PL), R, POWER);
            drawRing(P, ACC, PL, sc<int>(std::round(2.0 * SC)), R, POWER);

            // The bar: across the window held over, in the gap on its zone's side.
            const auto OVER = g_litOver.lock();
            if (!OVER || !Desktop::View::validMapped(OVER))
                return;
            const CBox   O     = drawnBox(OVER);
            const double THICK = std::clamp(GAP * 0.5, 3.0, 6.0);
            const double EDGE  = g_litZone == MosaicStack::EZone::ABOVE ? O.y - GAP / 2.0 : O.y + O.h + GAP / 2.0;
            // Armed: 40% of the window growing to 60% with the light. Warming:
            // growing from nothing as the hold's progress -- the hold counting.
            const double W  = O.w * std::max(g_level > 0.F ? 0.4 + 0.2 * g_level : 0.0, MosaicStack::warmBarWidth(WP));
            const float  BA = std::max(g_level, sc<float>(MosaicStack::warmBarAlpha(WP)));
            if (W < 1.0 || BA <= 0.F)
                return;
            CBox BAR = toRender(CBox{O.x + (O.w - W) / 2.0, EDGE - THICK / 2.0, W, THICK}, m);
            BAR.round();
            drawRect(BAR, ACC.modifyA(BA), sc<int>(BAR.h / 2.0), 2.F);
        }

        // Over the dragged window: hold to swap's dim and its label, "Stack".
        void drawLabel(const PHLMONITOR& m, const PHLWINDOW& dragged) {
            if (g_level <= 0.F)
                return;
            CBox box = toRender(drawnBox(dragged), m);
            box.round();
            const float SC    = m->m_scale;
            const int   ROUND = sc<int>(std::round((sc<double>(dragged->presentation().rounding()) + dragged->presentation().borderSize()) * SC));
            drawRect(box, Hyprdrive::Config::dockBackgroundColor().modifyA(DIM_A * g_level), std::clamp(ROUND, 0, sc<int>(std::min(box.w, box.h) / 2.0)),
                     Hyprdrive::Config::themeRoundingPower());

            const int  SIZE = sc<int>(std::round(std::clamp(sc<float>(box.h) * 0.10F, 14.F * SC, 40.F * SC)));
            const auto TEXT = OverviewRender::text("Stack", Hyprdrive::Config::themeForeground().modifyA(1.F), SIZE, false, "", 0, 700);
            const auto ICON = OverviewRender::appIcon(std::string(Hyprdrive::BuiltinIcons::COLUMN));
            if (!TEXT || !TEXT->ok())
                return;
            const float  ICONPX = ICON && ICON->ok() ? sc<float>(SIZE) * 1.25F : 0.F;
            const float  GAPPX  = ICONPX > 0.F ? sc<float>(SIZE) * 0.4F : 0.F;
            const float  TW = sc<float>(TEXT->m_size.x), TH = sc<float>(TEXT->m_size.y);
            const float  K    = 0.92F + 0.08F * g_level; // grows in, shrinks out: no overshoot, reversible
            const double CX   = box.x + box.w / 2.0;
            const double CY   = box.y + box.h / 2.0 + (1.0 - g_level) * 6.0 * SC;
            const double LEFT = CX - (ICONPX + GAPPX + TW) * K / 2.0;
            if (ICONPX > 0.F) {
                CTexPassElement::SRenderData icon;
                icon.tex = ICON;
                icon.box = CBox{std::round(LEFT), std::round(CY - ICONPX * K / 2.0), ICONPX * K, ICONPX * K};
                icon.a   = g_level;
                if (drawable(icon.box))
                    stagePass().add(makeUnique<CTexPassElement>(std::move(icon)));
            }
            CTexPassElement::SRenderData label;
            label.tex = TEXT;
            label.box = CBox{std::round(LEFT + (ICONPX + GAPPX) * K), std::round(CY - TH * K / 2.0), TW * K, TH * K};
            label.a   = g_level;
            if (drawable(label.box))
                stagePass().add(makeUnique<CTexPassElement>(std::move(label)));
        }

        // 0.57: the frame's state is the stage's context (ctx.m_data), not the
        // renderer's m_renderData; the elements still go to the live pass.
        void onRenderStage(eRenderStage stage, Render::CRenderContext& ctx) {
            // The cheap test first: every window of every frame passes here.
            if (g_group.empty() || ctx.m_renderingSnapshot)
                return;
            const auto M = ctx.m_data.pMonitor.lock();
            if (!M || M != g_monitor.lock())
                return;
            const auto DRAGGED = g_dragged.lock();
            if (stage == RENDER_BEGIN) {
                // A frame that never reached POST_WINDOWS (a direct scanout)
                // must not leave the next one thinking the plate is down.
                g_drewOn = MONITOR_INVALID;
            } else if (stage == RENDER_PRE_WINDOW) {
                const auto W = ctx.m_data.currentWindow.lock();
                if (W && W == DRAGGED && g_drewOn != M->m_id) {
                    drawPlate(M);
                    g_drewOn = M->m_id;
                }
            } else if (stage == RENDER_POST_WINDOW) {
                const auto W = ctx.m_data.currentWindow.lock();
                if (W && W == DRAGGED && g_drewOn == M->m_id && carriedNow() == W)
                    drawLabel(M, W); // after its main pass: on the window, under its popups' turn
            } else if (stage == RENDER_POST_WINDOWS) {
                // Not drawn under the dragged window (it is not on this
                // output, or it was let go and the light is fading out over
                // the windows moving into their stack): over everything.
                if (g_drewOn != M->m_id)
                    drawPlate(M);
                g_drewOn = MONITOR_INVALID;
            }
        }
    }

    namespace MosaicDetail {
        bool stacksOn() {
            if (!Hyprdrive::Config::g_pluginKeysRegistered)
                return false;
            static auto& VAL = Hyprdrive::Config::valueRef<Hyprlang::INT>("plugin:hyprdrive:mosaic:stack_columns");
            return *VAL != 0;
        }

        std::optional<SStackDrop> armedStackFor(const PHLWINDOW& dragged) {
            if (!dragged || !g_lit || g_dragged.lock() != dragged)
                return std::nullopt;
            const auto OVER = g_litOver.lock();
            if (!OVER || OVER == dragged)
                return std::nullopt;
            // Taken: the drop ends the hold (the light fades out from here,
            // around the stack forming: the dropped window is one of it now).
            g_group.emplace_back(dragged);
            g_dragBox.reset();
            g_hold = {};
            g_lit  = false;
            arm(1);
            return SStackDrop{.over = OVER, .zone = g_litZone};
        }
    }

    void stackPointer() {
        if (draggedNow() || g_dragged.lock() || g_level > 0.F || g_lit || g_warm.p > 0.0 || (stacksOn() && carriedNow()))
            update();
    }

    bool stackAnimating(const PHLMONITOR& monitor) {
        return !g_group.empty() && monitor && monitor == g_monitor.lock() &&
            ((g_lit ? g_level < 1.F : g_level > 0.F) || warmMovingNow(std::chrono::steady_clock::now()));
    }

    std::string stackReport() {
        const auto   D = g_dragged.lock(), O = g_over.lock();
        const auto   NOW  = std::chrono::steady_clock::now();
        const double PROG = g_hold.armed ? 1.0 : g_hold.target ? MosaicStack::warmProgress(MosaicStack::heldMs(g_hold, NOW), holdMs()) : 0.0;
        // progress: the hold's share done (1 = armed); warm: the warm-up's
        // light shown (0..1, the plate at WARM_PEAK of it); plate: the light
        // drawn (the armed level or the warm-up's, whichever is more).
        return std::format("stack: on={} dragging={} zoomed={} over={} zone={} armed={} lit={} level={:.3f} group={} holdMs={:.0f} warmup={} progress={:.3f} "
                           "warm={:.3f} plate={:.3f} scale={:.3f}",
                           stacksOn() ? 1 : 0, D ? appOf(D) : "-", D && g_zoomed ? 1 : 0, O ? appOf(O) : "-",
                           g_zone == MosaicStack::EZone::ABOVE ? "above" : g_zone == MosaicStack::EZone::BELOW ? "below" : "none", g_hold.armed ? 1 : 0, g_lit ? 1 : 0, g_level,
                           g_group.size(), holdMs(), warmupOn() ? 1 : 0, PROG, g_warm.p, std::max(sc<double>(g_level), MosaicStack::warmPlate(g_warm.p)), g_scale);
    }

    // OUT OF ITS STACK, beside its former column (CMosaicAlgorithm::leaveStack):
    // the overview tile menu's "Remove from Stack".
    bool inStack(const PHLWINDOW& w) {
        if (!w || !stacksOn())
            return false;
        for (auto* A : g_instances)
            if (A->workspace() == w->m_workspace)
                return A->stackWindows(w).size() > 1;
        return false;
    }
    bool unstack(const PHLWINDOW& w) {
        if (!w)
            return false;
        for (auto* A : g_instances)
            if (A->workspace() == w->m_workspace)
                return A->leaveStack(w, true);
        return false;
    }

    void stackInit() {
        g_renderHook = Event::bus()->m_events.render.stage.listen([](Event::SRenderStageEvent e) {
            if (!e.context) // PRE and POST have no live context; nothing is drawn there
                return;
            g_stageCtx = &e.context->get();
            onRenderStage(e.stage, *g_stageCtx);
            g_stageCtx = nullptr;
        });
    }

    void stackShutdown() {
        g_renderHook.reset();
        if (g_timer) {
            wl_event_source_remove(g_timer);
            g_timer = nullptr;
        }
        g_hold = {};
        g_group.clear();
        g_dragged.reset();
        g_over.reset();
        g_litOver.reset();
        g_dragBox.reset();
        g_lastPlate.reset();
        g_lit        = false;
        g_level      = 0.F;
        g_warm       = {};
        g_warmFollow = false;
        g_zoomed     = false;
        g_scale      = 1.0;
    }
}
