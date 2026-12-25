-- SPDX-License-Identifier: BSD-2-Clause
-- Media keys for volume, playback and screen brightness.
-- They need wpctl (from WirePlumber), playerctl and brightnessctl.

-- while_locked: the key also works while the session is locked, for anyone at the computer. The microphone key does not have it,
-- so only you can unmute the microphone. repeat_delay_ms: a held key repeats after this time.
local held = 400

bind("XF86AudioRaiseVolume", "wpctl set-volume -l 1 @DEFAULT_AUDIO_SINK@ 5%+", -- never above 100 %
    {label = "Volume up", while_locked = true, repeat_delay_ms = held})
bind("XF86AudioLowerVolume", "wpctl set-volume @DEFAULT_AUDIO_SINK@ 5%-",
    {label = "Volume down", while_locked = true, repeat_delay_ms = held})
bind("XF86AudioMute", "wpctl set-mute @DEFAULT_AUDIO_SINK@ toggle", {label = "Toggle mute", while_locked = true})
bind("XF86AudioMicMute", "wpctl set-mute @DEFAULT_AUDIO_SOURCE@ toggle", {label = "Toggle microphone mute"})

bind("XF86AudioPlay", "playerctl play-pause", {label = "Play or pause", while_locked = true})
bind("XF86AudioPause", "playerctl play-pause", {label = "Play or pause", while_locked = true}) -- sent by some headphones
bind("XF86AudioStop", "playerctl stop", {label = "Stop playback", while_locked = true})
bind("XF86AudioNext", "playerctl next", {label = "Next track", while_locked = true})
bind("XF86AudioPrev", "playerctl previous", {label = "Previous track", while_locked = true})

bind("XF86MonBrightnessUp", "brightnessctl set 5%+", {label = "Brightness up", while_locked = true, repeat_delay_ms = held})
bind("XF86MonBrightnessDown", "brightnessctl --min-value=1 set 5%-", -- never fully dark
    {label = "Brightness down", while_locked = true, repeat_delay_ms = held})
