-- Timeouts are total elapsed inactivity; "dim" clears on activity.
local M = {}

function M.setup()
    idle{
        {timeout_ms = 30 * 1000, action = "dim"},
        {timeout_ms = 15 * 60 * 1000, action = '"${XDG_CONFIG_HOME:-$HOME/.config}/quickshell/scripts/shellctl" suspend'},
    }
end

return M
