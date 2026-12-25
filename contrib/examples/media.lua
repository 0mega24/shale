-- SPDX-License-Identifier: BSD-2-Clause
-- The keys for the volume, the music and the brightness.
-- They need wpctl (from WirePlumber), playerctl and brightnessctl.

-- while_locked: the key works while the session is locked too, for whoever stands there. The microphone does not have it, so
-- nobody but you turns that on. repeat_delay_ms: a held key goes on after this time.
local held = 400

bind("XF86AudioRaiseVolume", "wpctl set-volume -l 1 @DEFAULT_AUDIO_SINK@ 5%+", -- not above 100 %
    {label = "Louder", while_locked = true, repeat_delay_ms = held})
bind("XF86AudioLowerVolume", "wpctl set-volume @DEFAULT_AUDIO_SINK@ 5%-",
    {label = "Quieter", while_locked = true, repeat_delay_ms = held})
bind("XF86AudioMute", "wpctl set-mute @DEFAULT_AUDIO_SINK@ toggle", {label = "Sound off, and on", while_locked = true})
bind("XF86AudioMicMute", "wpctl set-mute @DEFAULT_AUDIO_SOURCE@ toggle", {label = "Microphone off, and on"})

bind("XF86AudioPlay", "playerctl play-pause", {label = "Play, and pause", while_locked = true})
bind("XF86AudioPause", "playerctl play-pause", {label = "Play, and pause", while_locked = true}) -- from some headphones
bind("XF86AudioStop", "playerctl stop", {label = "Stop the music", while_locked = true})
bind("XF86AudioNext", "playerctl next", {label = "Next track", while_locked = true})
bind("XF86AudioPrev", "playerctl previous", {label = "Track before", while_locked = true})

bind("XF86MonBrightnessUp", "brightnessctl set 5%+", {label = "Brighter", while_locked = true, repeat_delay_ms = held})
bind("XF86MonBrightnessDown", "brightnessctl --min-value=1 set 5%-", -- never black
    {label = "Darker", while_locked = true, repeat_delay_ms = held})
