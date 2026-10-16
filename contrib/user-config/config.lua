-- All runtime settings. Keybindings, monitors, rules, startup and idle have their own files.
-- Sizes are logical pixels; durations are milliseconds; colors are #RRGGBB or #RRGGBBAA.
local M = {}

-- Colors come from theme.lua, written by the Quickshell shell from its live
-- palette. Loaded with dofile inside setup() so a reload picks up changes.
-- The fallback keeps Shale usable if the file is missing or broken.
local function load_theme()
    local base = os.getenv("XDG_CONFIG_HOME") or (os.getenv("HOME") .. "/.config")
    local ok, theme = pcall(dofile, base .. "/shale/theme.lua")
    if ok and type(theme) == "table" then
        return theme
    end
    theme = {
        background = "#1f1924", surface = "#2b2432", raised = "#382f40",
        foreground = "#eeecff", muted = "#aca2b8", accent = "#b2aac6",
        on_accent = "#1f1924", container = "#463d52", border = "#4b4056",
        red = "#ffa0b6", green = "#b4c6a7", yellow = "#ecd39a",
        shadow = "#000000", shadow_alpha = 0.55,
        window_radius = 14, small_radius = 10, radius = 14, large_radius = 20,
    }
    function theme.alpha(color, a)
        return color .. string.format("%02x", math.floor(a * 255 + 0.5))
    end
    return theme
end

function M.setup()
    local theme = load_theme()
    local alpha = theme.alpha
    config{

        -- Keyboard
        ["keyboard.rules"]           = "", -- empty XKB strings inherit environment defaults
        ["keyboard.model"]           = "",
        ["keyboard.layout"]          = "",
        ["keyboard.variant"]         = "",
        ["keyboard.options"]         = "",
        ["keyboard.repeat_rate"]     = 25, -- characters/sec; 0 disables application repeat
        ["keyboard.repeat_delay_ms"] = 600,

        -- Mouse, touchpad and tablet
        ["input.tablet_output"]  = "", -- empty = full layout; otherwise an output name
        ["input.tap_to_click"]   = true,
        ["input.natural_scroll"] = false,
        ["input.left_handed"]    = false,
        ["input.accel_speed"]    = 0, -- -1 to 1
        ["input.accel_profile"]  = "adaptive", -- adaptive | flat

        -- Session and rendering
        ["session.vt_switching"] = true,
        ["xwayland.enabled"]     = true,
        ["render.allow_tearing"] = false,

        -- Borders and gaps
        border_width         = 2,
        window_gap           = 4, -- outer gap
        window_gap_inner     = 4, -- total gap between neighboring windows
        focused_border_color = theme.focused or theme.accent,
        normal_border_color  = theme.border,
        urgent_border_color  = theme.red,

        -- Tiling and minimum window size
        split_ratio                        = 0.5,
        borderless_monocle                 = true,
        gapless_monocle                    = true,
        ["layout.min_window_width"]        = 80,
        ["layout.min_window_height"]       = 60,
        ["layout.min_window_width_ratio"]  = 0.10,
        ["layout.min_window_height_ratio"] = 0.10,
        ["bsp.overflow_policy"]            = "float",
        ["navigation.cross_monitor"]       = false, -- directional focus may cross monitors when true

        -- Floating window size
        ["floating.width_ratio"]  = 0.5,
        ["floating.height_ratio"] = 0.6,

        -- Preselection
        presel_feedback_mode       = "retile", -- retile | overlay
        presel_feedback_color      = theme.accent,
        presel_feedback_fill_alpha = 0.5,

        -- Modifier + mouse buttons (1 = left, 2 = middle, 3 = right)
        pointer_modifier = "super",
        pointer_action1  = "move", -- move | resize_side | resize_corner | none
        pointer_action2  = "resize_side",
        pointer_action3  = "resize_corner",

        -- Window drag preview
        pointer_move_preview_color            = theme.accent,
        pointer_move_preview_fill_alpha       = 0.5,
        pointer_move_preview_empty_fill_alpha = 0.14,
        pointer_move_preview_empty_scale      = 0.72,
        pointer_move_preview_fade_duration_ms = 100,
        pointer_move_preview_duration_ms      = 140,

        -- Opacity
        ["opacity.enabled"] = true,
        ["opacity.default"] = 1.0,

        -- Blur (also requires blur = true in rules.lua)
        ["blur.enabled"]            = true,
        ["blur.strength"]           = 7, -- -1 = default; otherwise 0 to 10
        ["blur.exclude"]            = "",
        ["blur.xray"]               = false,
        ["blur.ignore_transparent"] = false,
        ["blur.passes"]             = 3,
        ["blur.radius"]             = 5,
        ["blur.noise"]              = 0.02,
        ["blur.brightness"]         = 0.9,
        ["blur.contrast"]           = 0.9,
        ["blur.saturation"]         = 1.1,

        -- Shadows
        ["shadow.enabled"]    = false,
        ["shadow.blur_sigma"] = 20,
        ["shadow.offset_x"]   = 0,
        ["shadow.offset_y"]   = 0,
        ["shadow.color"]      = alpha(theme.shadow, theme.shadow_alpha),

        -- Inactive window dimming
        ["dim_inactive.default"]         = 0.0,
        ["dim_inactive.unfocused_color"] = alpha(theme.dim or "#000000", 1),
        ["dim_inactive.urgent_color"]    = alpha(theme.red, 1),

        -- Rounded corners
        ["corner.radius"]      = theme.window_radius,
        ["corner.sdf.enabled"] = true,
        ["corner.mask_color"]  = "#00000000",

        -- Animation
        ["animation.profile"]      = "default", -- default | appear | slide-right | slide-up | skippy | none
        ["animation.curve"]        = "",
        ["animation.window_open"]  = 0, -- legacy durations below only apply when profile duration is 0
        ["animation.window_close"] = 0,
        ["animation.move"]         = 0,
        ["animation.resize"]       = 0,
        ["animation.workspace"]    = 0,

        -- Scratchpad size and default (named app profiles are in rules.lua)
        ["scratchpad.spawn_command"] = "setsid alacritty --class shale-scratch",
        ["scratchpad.default"]       = "term",
        ["scratch.width_ratio"]      = 0.75,
        ["scratch.height_ratio"]     = 0.75,

        -- Keybinding timing
        ["bindings.chain_timeout_ms"]   = 1000,
        ["bindings.repeat_delay_ms"]    = 0, -- 0 = one action per press; positive enables repeat globally
        ["bindings.repeat_interval_ms"] = 40,

        -- EasyMotion window labels
        ["easymotion.keys"]             = "abcdefghijklmnopqrstuvwxyz",
        ["easymotion.font"]             = "Sans Bold",
        ["easymotion.font_file"]        = "",
        ["easymotion.font_size"]        = 16,
        ["easymotion.padding_x"]        = 10,
        ["easymotion.padding_y"]        = 5,
        ["easymotion.min_width"]        = 28,
        ["easymotion.min_height"]       = 24,
        ["easymotion.corner_radius"]    = theme.small_radius,
        ["easymotion.border_width"]     = 1,
        ["easymotion.background_color"] = alpha(theme.background, 0.9),
        ["easymotion.border_color"]     = alpha(theme.accent, 1),
        ["easymotion.text_color"]       = alpha(theme.foreground, 1),

        -- Overview behavior
        ["overview.mode"]                = "expose", -- expose | switch | workspaces | activities
        ["overview.filter"]              = "all-desktops", -- all-desktops | current-desktop | current-app
        ["overview.layout"]              = "natural", -- natural | grid
        ["overview.animation"]           = "skippy",
        ["overview.blur"]                = false,
        ["overview.focus_follows_mouse"] = true,
        ["overview.switch_release_key"]  = "Super_L",
        ["overview.action"]              = "node -f {}",

        -- Overview spacing and appearance
        ["overview.outer_gap"]                  = 32,
        ["overview.inner_gap"]                  = 20,
        ["overview.section_gap"]                = 32,
        ["overview.section_label_height"]       = 0,
        ["overview.min_preview_short_edge"]     = 48,
        ["overview.max_preview_scale"]          = 1,
        ["overview.dim_color"]                  = alpha(theme.dim or "#000000", 0.63),
        ["overview.selection_color"]            = alpha(theme.accent, 1),
        ["overview.selection_width"]            = 4,
        ["overview.workspace_gap"]              = 20,
        ["overview.workspace_strip_height"]     = 0.30,
        ["overview.activities_strip_height"]    = 0.16,
        ["overview.workspace_background_color"] = alpha(theme.surface, 0.85),

        -- Idle dim overlay (timeouts are in idle.lua)
        ["idle.dim_color"]              = alpha(theme.dim or "#000000", 0.56),
        ["idle.fade_duration_ms"]       = 2000,
        ["idle.power_fade_duration_ms"] = 5000,
    }
end

return M
