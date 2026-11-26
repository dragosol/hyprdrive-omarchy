#include "BarTint.hpp"

#include "Config.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <map>
#include <optional>
#include <vector>

#include <drm_fourcc.h>

#include <hyprland/src/desktop/view/LayerSurface.hpp>
#include <hyprland/src/output/Monitor.hpp>
#include <hyprland/src/protocols/core/Compositor.hpp>
#include <hyprland/src/render/OpenGL.hpp>
#include <hyprland/src/render/Renderer.hpp>
#include <hyprland/src/render/Shader.hpp>
#include <hyprland/src/render/pass/PassElement.hpp>

namespace Hyprdrive::BarTint {

    namespace {
        // (a): at most this share of the sampled pixels painted. A row through
        // Omarchy's bar text with the background off is ~10% glyph; a bar with
        // any background is ~100%.
        constexpr float MAX_COVERAGE = 0.4F;
        // (b): the solid pixels' gamma luma at most this (mid grey #777 is 0.47).
        constexpr float MAX_FG_LUMA = 0.45F;
        // A pixel this opaque counts as painted / as solid text.
        constexpr int PAINTED_A = 64, SOLID_A = 192;
        // Rows of the bar's buffer sampled, as fractions of its height.
        constexpr std::array<float, 9> ROWS = {0.1F, 0.2F, 0.3F, 0.4F, 0.5F, 0.6F, 0.7F, 0.8F, 0.9F};

        float luma(float r, float g, float b) {
            return (0.2126F * r) + (0.7152F * g) + (0.0722F * b);
        }

        struct SRows {
            int                  w = 0;
            std::vector<uint8_t> rgba; // ROWS.size() rows of w RGBA pixels, premultiplied
        };

        std::optional<SRows> readShm(const SP<IHLBuffer>& buf) {
            const auto SHM = buf->shm();
            if (!SHM.success)
                return std::nullopt;
            bool bgra;
            bool alpha;
            if (SHM.format == DRM_FORMAT_ARGB8888 || SHM.format == DRM_FORMAT_XRGB8888)
                bgra = true;
            else if (SHM.format == DRM_FORMAT_ABGR8888 || SHM.format == DRM_FORMAT_XBGR8888)
                bgra = false;
            else
                return std::nullopt;
            alpha = SHM.format == DRM_FORMAT_ARGB8888 || SHM.format == DRM_FORMAT_ABGR8888;

            const auto [DATA, FMT, LEN] = buf->beginDataPtr(0);
            const int BW = sc<int>(SHM.size.x), BH = sc<int>(SHM.size.y);
            if (!DATA || BW < 8 || BH < 4 || SHM.stride < BW * 4 || LEN < sc<size_t>(SHM.stride) * BH) {
                buf->endDataPtr();
                return std::nullopt;
            }
            SRows out;
            out.w = BW;
            out.rgba.resize(sc<size_t>(BW) * 4 * ROWS.size());
            for (size_t r = 0; r < ROWS.size(); ++r) {
                const int      Y   = std::clamp(sc<int>(ROWS[r] * BH), 0, BH - 1);
                const uint8_t* ROW = DATA + sc<size_t>(Y) * SHM.stride;
                uint8_t*       O   = out.rgba.data() + r * sc<size_t>(BW) * 4;
                for (int x = 0; x < BW; ++x, O += 4) {
                    const uint8_t* P = ROW + sc<size_t>(x) * 4;
                    O[0]             = bgra ? P[2] : P[0];
                    O[1]             = P[1];
                    O[2]             = bgra ? P[0] : P[2];
                    O[3]             = alpha ? P[3] : 255;
                }
            }
            buf->endDataPtr();
            return out;
        }

        // A GPU buffer (Omarchy's Quickshell bar is one): through a scratch
        // framebuffer, the same way ScratchpadExit reads the bar.
        std::optional<SRows> readTexture(const SP<Render::ITexture>& tex) {
            if (!tex || !tex->m_texID || tex->m_type == Render::TEXTURE_EXTERNAL || tex->m_size.x < 8 || tex->m_size.y < 4)
                return std::nullopt;
            const int BW = sc<int>(tex->m_size.x), BH = sc<int>(tex->m_size.y);

            GLint prevRead = 0, prevDraw = 0;
            glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &prevRead);
            glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prevDraw);

            GLuint fbo = 0;
            glGenFramebuffers(1, &fbo);
            glBindFramebuffer(GL_FRAMEBUFFER, fbo);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex->m_texID, 0);

            std::optional<SRows> out;
            if (glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE) {
                out.emplace();
                out->w = BW;
                out->rgba.resize(sc<size_t>(BW) * 4 * ROWS.size());
                for (size_t r = 0; r < ROWS.size(); ++r)
                    glReadPixels(0, std::clamp(sc<int>(ROWS[r] * BH), 0, BH - 1), BW, 1, GL_RGBA, GL_UNSIGNED_BYTE, out->rgba.data() + r * sc<size_t>(BW) * 4);
            }

            glBindFramebuffer(GL_READ_FRAMEBUFFER, prevRead);
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, prevDraw);
            glDeleteFramebuffers(1, &fbo);
            return out;
        }

        // ---------------------------------------------------------- the shader
        SP<CShader> g_shader;
        bool        g_shaderFailed = false;
        GLint       g_locBackdrop = -1, g_locHasBackdrop = -1, g_locFrom = -1, g_locTo = -1, g_locFromLuma = -1, g_locK = -1, g_locSpan = -1;

        constexpr const char* VERT = R"#(#version 300 es
uniform mat3 proj;
in vec2 pos;
in vec2 texcoord;
out vec2 v_texcoord;
void main() {
    vec3 p = proj * vec3(pos, 1.0);
    gl_Position = vec4(p.xy, 0.0, p.z);
    v_texcoord = texcoord;
}
)#";

        // tex: the bar alone (premultiplied). backdrop: the overview's cached
        // backdrop, the same size and orientation (both are monitor-sized
        // render targets), sampled across the bar's width on this row.
        constexpr const char* FRAG = R"#(#version 300 es
precision highp float;
in vec2 v_texcoord;
uniform sampler2D tex;
uniform sampler2D uBackdrop;
uniform int   uHasBackdrop;
uniform vec3  uFrom;
uniform vec3  uTo;
uniform float uFromLuma;
uniform float uK;
uniform vec2  uSpan;
layout(location = 0) out vec4 fragColor;
float luma(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }
void main() {
    vec4 p = texture(tex, v_texcoord);
    if (p.a <= 0.0) { fragColor = vec4(0.0); return; }
    // (c) what the backdrop behind the bar is: dark text or light text reads
    // better on it? Black (no backdrop cache: the overview clears to black).
    float yb = 0.0;
    if (uHasBackdrop == 1) {
        for (int i = 0; i < 12; ++i)
            yb += luma(texture(uBackdrop, vec2(mix(uSpan.x, uSpan.y, (float(i) + 0.5) / 12.0), v_texcoord.y)).rgb);
        yb /= 12.0;
    }
    float mid  = 0.5 * (uFromLuma + luma(uTo));
    float dark = 1.0 - smoothstep(mid - 0.08, mid + 0.08, yb);
    vec3  c    = p.rgb / p.a;
    // The text's own colour and darker move all the way; what is already
    // much lighter than the text (a bright icon) stays as it is.
    float w     = 1.0 - smoothstep(uFromLuma + 0.18, uFromLuma + 0.42, luma(c));
    vec3  moved = clamp(c + (uTo - uFrom), 0.0, 1.0);
    fragColor   = vec4(mix(c, moved, w * uK * dark) * p.a, p.a);
}
)#";

        SP<CShader> shader() {
            if (g_shader || g_shaderFailed)
                return g_shader;
            auto s = makeShared<CShader>();
            if (!s->createProgram(VERT, FRAG, true, true)) {
                g_shaderFailed = true;
                Log::logger->log(Log::ERR, "[hyprdrive] bar tint shader failed to build; the bar keeps its colours in the overview");
                return nullptr;
            }
            g_locBackdrop    = glGetUniformLocation(s->program(), "uBackdrop");
            g_locHasBackdrop = glGetUniformLocation(s->program(), "uHasBackdrop");
            g_locFrom        = glGetUniformLocation(s->program(), "uFrom");
            g_locTo          = glGetUniformLocation(s->program(), "uTo");
            g_locFromLuma    = glGetUniformLocation(s->program(), "uFromLuma");
            g_locK           = glGetUniformLocation(s->program(), "uK");
            g_locSpan        = glGetUniformLocation(s->program(), "uSpan");
            g_shader         = s;
            return g_shader;
        }

        class CBarTintPassElement : public IPassElement {
          public:
            explicit CBarTintPassElement(const SDraw& d) : m_d(d) {}

            std::vector<UP<IPassElement>> draw() override {
                const auto MONITOR = g_pHyprRenderer->m_renderData.pMonitor.lock();
                const auto PROGRAM = shader();
                if (!MONITOR || !PROGRAM || !m_d.bar || !m_d.bar->ok())
                    return {};
                const Vector2D RES = MONITOR->m_pixelSize;
                if (RES.x < 2 || RES.y < 2)
                    return {};
                CRegion clip{g_pHyprRenderer->m_renderData.damage};
                clip.intersect(m_d.clip);
                if (clip.empty())
                    return {};

                const CBox FULL{0, 0, RES.x, RES.y};
                auto       transform = m_d.bar->m_transform;
                if (g_pHyprRenderer->monitorTransformEnabled())
                    transform = Math::composeTransform(Math::wlTransformToHyprutils(Math::invertTransform(MONITOR->m_transform)), transform);
                const auto MATRIX = g_pHyprRenderer->projectBoxToTarget(FULL, transform);

                const bool HASBACKDROP = m_d.backdrop && m_d.backdrop->ok();
                glActiveTexture(GL_TEXTURE1);
                (HASBACKDROP ? m_d.backdrop : m_d.bar)->bind();
                glActiveTexture(GL_TEXTURE0);
                m_d.bar->bind();
                m_d.bar->setTexParameter(GL_TEXTURE_MAG_FILTER, GL_NEAREST);
                m_d.bar->setTexParameter(GL_TEXTURE_MIN_FILTER, GL_NEAREST);

                const auto S = Render::GL::g_pHyprOpenGL->useShader(PROGRAM);
                S->setUniformMatrix3fv(SHADER_PROJ, 1, GL_TRUE, MATRIX.getMatrix());
                S->setUniformInt(SHADER_TEX, 0);
                glUniform1i(g_locBackdrop, 1);
                glUniform1i(g_locHasBackdrop, HASBACKDROP ? 1 : 0);
                glUniform3f(g_locFrom, m_d.m.fg.r, m_d.m.fg.g, m_d.m.fg.b);
                glUniform3f(g_locTo, m_d.m.light.r, m_d.m.light.g, m_d.m.light.b);
                glUniform1f(g_locFromLuma, m_d.m.fgLuma);
                glUniform1f(g_locK, std::clamp(m_d.k, 0.F, 1.F));
                // The bar's span across the backdrop (x is never flipped
                // between the two buffers; a rotated output samples it all).
                const bool NORMAL = MONITOR->m_transform == WL_OUTPUT_TRANSFORM_NORMAL;
                glUniform2f(g_locSpan, NORMAL ? sc<float>(std::clamp(m_d.clip.x / RES.x, 0.0, 1.0)) : 0.F,
                            NORMAL ? sc<float>(std::clamp((m_d.clip.x + m_d.clip.w) / RES.x, 0.0, 1.0)) : 1.F);

                Render::GL::g_pHyprOpenGL->blend(true);
                glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA); // premultiplied, Hyprland's default
                glBindVertexArray(S->getUniformLocation(SHADER_SHADER_VAO));
                clip.forEachRect([](const auto& RECT) {
                    Render::GL::g_pHyprOpenGL->scissor(&RECT, g_pHyprRenderer->m_renderData.transformDamage);
                    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
                });
                Render::GL::g_pHyprOpenGL->scissor(nullptr);
                glBindVertexArray(0);
                m_d.bar->unbind();
                glActiveTexture(GL_TEXTURE1);
                (HASBACKDROP ? m_d.backdrop : m_d.bar)->unbind();
                glActiveTexture(GL_TEXTURE0);
                return {};
            }

            ePassElementType type() override {
                return EK_CUSTOM;
            }
            bool needsLiveBlur() override {
                return false;
            }
            bool needsPrecomputeBlur() override {
                return false;
            }
            std::optional<CBox> boundingBox() override {
                const auto MONITOR = g_pHyprRenderer->m_renderData.pMonitor.lock();
                if (!MONITOR)
                    return std::nullopt;
                return m_d.clip.copy().scale(1.F / std::max(0.25F, sc<float>(MONITOR->m_scale))).round();
            }
            CRegion opaqueRegion() override {
                return {};
            }
            const char* passName() override {
                return "CBarTintPassElement";
            }

          private:
            SDraw m_d;
        };

        struct SNote {
            SMeasure m;
            float    k     = 0.F;
            bool     drawn = false;
        };
        std::map<MONITORID, SNote> g_notes;
    }

    bool isBar(const PHLLS& ls) {
        return ls && (ls->m_namespace == "omarchy-bar" || ls->m_namespace == "waybar");
    }

    SMeasure measure(const PHLLS& ls) {
        SMeasure out;
        out.light = Hyprdrive::Config::lightBarText();
        if (!ls || !ls->wlSurface() || !ls->wlSurface()->resource())
            return out;
        const auto& REF = ls->wlSurface()->resource()->m_current.buffer;
        if (!REF || !REF.m_buffer)
            return out;
        auto rows = readShm(REF.m_buffer);
        if (!rows)
            rows = readTexture(REF.m_buffer->m_texture);
        if (!rows || rows->w < 1)
            return out;

        size_t painted = 0, solid = 0, total = 0;
        double sr = 0, sg = 0, sb = 0, pr = 0, pg = 0, pb = 0;
        for (size_t i = 0; i + 3 < rows->rgba.size(); i += 4) {
            const int A = rows->rgba[i + 3];
            ++total;
            if (A < PAINTED_A)
                continue;
            ++painted;
            const double R = rows->rgba[i] / sc<double>(A), G = rows->rgba[i + 1] / sc<double>(A), B = rows->rgba[i + 2] / sc<double>(A);
            pr += R, pg += G, pb += B;
            if (A >= SOLID_A) {
                ++solid;
                sr += R, sg += G, sb += B;
            }
        }
        if (!total)
            return out;
        out.valid    = true;
        out.coverage = sc<float>(painted) / sc<float>(total);
        if (solid) {
            out.fg = CHyprColor{std::min(1.0, sr / solid), std::min(1.0, sg / solid), std::min(1.0, sb / solid), 1.0};
        } else if (painted) {
            out.fg = CHyprColor{std::min(1.0, pr / painted), std::min(1.0, pg / painted), std::min(1.0, pb / painted), 1.0};
        } else {
            return out; // nothing painted at all: nothing to recolour
        }
        out.fgLuma   = luma(out.fg.r, out.fg.g, out.fg.b);
        out.eligible = out.coverage <= MAX_COVERAGE && out.fgLuma <= MAX_FG_LUMA && luma(out.light.r, out.light.g, out.light.b) > out.fgLuma + 0.25F;
        return out;
    }

    void queue(const SDraw& d) {
        if (!d.bar || d.k <= 0.F)
            return;
        g_pHyprRenderer->m_renderPass.add(makeUnique<CBarTintPassElement>(d));
    }

    void note(MONITORID monitor, const SMeasure& m, float k, bool drawn) {
        g_notes[monitor] = SNote{.m = m, .k = k, .drawn = drawn};
    }

    std::string debugReport() {
        std::string out = std::format("hyprdrive bartint: enabled={}", Hyprdrive::Config::getValue<bool>("plugin:hyprdrive:light_bar_text") ? 1 : 0);
        for (const auto& [ID, N] : g_notes)
            out += std::format(" | mon {} valid={} eligible={} coverage={:.3f} fg=#{:02x}{:02x}{:02x} fgLuma={:.3f} light=#{:02x}{:02x}{:02x} k={:.3f} drawn={}", ID, N.m.valid ? 1 : 0,
                               N.m.eligible ? 1 : 0, N.m.coverage, sc<int>(std::round(N.m.fg.r * 255)), sc<int>(std::round(N.m.fg.g * 255)), sc<int>(std::round(N.m.fg.b * 255)),
                               N.m.fgLuma, sc<int>(std::round(N.m.light.r * 255)), sc<int>(std::round(N.m.light.g * 255)), sc<int>(std::round(N.m.light.b * 255)), N.k,
                               N.drawn ? 1 : 0);
        return out;
    }

    void shutdown() {
        g_notes.clear();
        if (Render::GL::g_pHyprOpenGL && g_shader) {
            Render::GL::g_pHyprOpenGL->makeEGLCurrent();
            g_shader.reset();
        }
        g_shaderFailed = false;
    }
}
