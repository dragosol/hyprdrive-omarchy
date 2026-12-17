-- hyprdrive fragment 25-rules -- window rules the house presentation needs.
--
-- MACHINE-OWNED above the raw-snippet marker; USER-OWNED below it. Everything
-- above BEGIN is rewritten wholesale when this fragment is regenerated;
-- everything between BEGIN and END is carried across verbatim.
--
-- These are rules for windows the plugin CAUSES but does not own. A preview
-- the dock opened is still an ordinary toplevel belonging to another process.

-- GNOME Sushi / Nautilus Previewer -- SPACE over a dock stack item, and
-- Nautilus's own spacebar, both open this window. Float and centre it; leave
-- opacity and blur to Omarchy's window rules so a preview is not the one
-- surface that ignores the theme. The `hyprdrive-float` tag keeps it out of a
-- Mosaic desktop: a passing preview, not a member that re-packs the rest.
-- (A float rule alone already keeps a window floating everywhere; the tag
-- floats one that no rule floats -- tag any other app the same way.)
o.window({ class = [[^(org\.gnome\.NautilusPreviewer|folio-preview)$]] }, {
    float = true,
    center = true,
    tag = "+hyprdrive-float",
})
-- Omarchy's Folio previews (`folio preview`, app_id folio-preview) get the
-- same three rules: they replace Sushi from Omarchy 4.6 (user, 2026-12-15).
-- A preview is not an app either: the `hyprdrive-nodock` tag keeps it out of
-- the dock (it had no desktop entry to name it there; user, 2026-12-07), and
-- `hyprdrive-over-fullscreen` lets it float over a fullscreen app on its own
-- desktop instead of opening on the next one (user, 2026-12-08).
o.window({ class = [[^(org\.gnome\.NautilusPreviewer|folio-preview)$]] }, { tag = "+hyprdrive-nodock" })
o.window({ class = [[^(org\.gnome\.NautilusPreviewer|folio-preview)$]] }, { tag = "+hyprdrive-over-fullscreen" })
-- Omarchy 4.6+ puts its hyprbars titlebar on every floating window across all
-- workspaces (default/hypr/workspace-modes.lua). A Quick Look preview is a
-- frameless popover, not a titled window; guard on hl.plugin.hyprbars so
-- installs without omarchy-hyprland-titlebars (or before it finishes loading)
-- do not raise an unknown window-rule effect error.
if hl.plugin and hl.plugin.hyprbars then
    o.window({ class = [[^(org\.gnome\.NautilusPreviewer|folio-preview)$]] }, {
        ["hyprbars:no_bar"] = true,
    })
end

-- Restate default-opacity after plugin load so mapped windows keep a rule.
-- Values match ~/.config/hypr/windows.lua (0.985 focused / 0.85 unfocused).
-- Apps that opt out (`-default-opacity`) are untouched.
o.window({ tag = "default-opacity" }, { opacity = "0.985 override 0.85 override" })
