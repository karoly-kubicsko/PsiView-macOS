// The look of the widgets on the panes of glass. The panes themselves are drawn by the renderer below the widgets.
#pragma once

inline constexpr const char* kStyle = R"css(
.psiview { background: none; }
.pane, .glass { background: none; border: none; box-shadow: none; }
.header-glass { border-radius: 999px; padding: 3px 4px; }
.header-glass button { min-width: 30px; min-height: 30px; padding: 0; }
.header-glass menubutton > button { background: none; border-radius: 999px; }
.header-glass menubutton > button:hover { background-color: alpha(currentColor, 0.07); }
.header-glass menubutton > button:checked { background-color: alpha(currentColor, 0.13); }
.shares button { padding: 1px 4px; min-height: 22px; min-width: 0; border-radius: 8px; font-weight: 550; background-color: alpha(currentColor, 0.05); margin: 0 2px; }
.header-title { font-weight: 700; }
.header-subtitle { font-size: 0.82em; opacity: 0.62; }
.title-glass { padding: 3px 18px; border-radius: 999px; }

.capsule { background-color: alpha(currentColor, 0.055); border-radius: 999px; padding: 3px; }
.capsule > button { border-radius: 999px; padding: 4px 8px; min-height: 22px; background: none; box-shadow: none; font-weight: 500; color: alpha(currentColor, 0.62); }
.capsule > button:hover { background-color: alpha(currentColor, 0.05); }
.capsule > button:checked { background-color: alpha(currentColor, 0.13); color: currentColor; font-weight: 650; }
.capsule.small > button { font-size: 0.9em; min-height: 18px; padding: 3px 6px; }

.group { background-color: alpha(currentColor, 0.045); border-radius: 13px; }
.group-title { font-size: 0.86em; font-weight: 650; opacity: 0.62; margin-left: 12px; }
.list-title { font-size: 0.86em; font-weight: 650; opacity: 0.62; }
.row-line { padding: 5px 12px; min-height: 28px; }
.group > .row-line:not(:first-child), .group > .cell:not(:first-child), .group > box > .row-line { border-top: 1px solid alpha(currentColor, 0.065); }
.cell { padding: 9px 12px; }
.small-text { font-size: 0.88em; }
.dim { opacity: 0.62; }
.note { font-size: 0.86em; opacity: 0.68; }
.numeric { font-feature-settings: "tnum"; }

.rows { background: none; }
.rows > row { border-radius: 9px; padding: 0 9px; margin: 0; min-height: 27px; background: none; }
.rows > row:hover { background-color: alpha(currentColor, 0.05); }
.rows > row:selected { background-color: alpha(@accent_bg_color, 0.22); }
.rows > row:selected .strong { font-weight: 700; }
.frontier { color: @accent_color; font-weight: 600; }
.imaginary { color: @error_color; }

.field-button { border-radius: 10px; padding: 6px 10px; background: none; font-weight: 500; }
.field-button:hover { background-color: alpha(currentColor, 0.06); }
.field-button:checked { background-color: alpha(@accent_bg_color, 0.24); font-weight: 650; }

.choice > button { background-color: alpha(currentColor, 0.06); border-radius: 9px; min-height: 24px; padding: 2px 8px; }
.level-entry { min-height: 24px; padding: 0 8px; border-radius: 8px; background-color: alpha(currentColor, 0.06); }
.palette { padding: 0; min-width: 34px; min-height: 22px; border-radius: 999px; background: none; }
.palette:checked { box-shadow: inset 0 0 0 2px alpha(currentColor, 0.55); }

.playback { padding: 5px 14px 5px 7px; border-radius: 999px; }
.measurement { padding: 5px 7px 5px 16px; border-radius: 999px; font-weight: 600; }
.welcome { padding: 26px 30px 24px 30px; }
.welcome-title { font-size: 1.9em; font-weight: 750; }
.example { border-radius: 12px; padding: 8px 12px; background-color: alpha(currentColor, 0.05); font-weight: normal; }
.example:hover { background-color: alpha(currentColor, 0.10); }
.warning-text { color: @warning_color; font-size: 0.88em; }
)css";
