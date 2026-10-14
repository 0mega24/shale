# Downloaded source manifest

Sources were downloaded on 2026-09-09 for the accompanying implementation guide.

| Local path | Upstream | Revision |
| --- | --- | --- |
| `sources/scenefx` | https://github.com/wlrfx/scenefx | `3606f3d3bb4bb97e13228adc5190bf57fc687c88` |
| `sources/swayfx` | https://github.com/wlrfx/swayfx | `663cf66f92c2d4c99b9c2c4c79ce3538d37470ac` |
| `sources/mango` | https://github.com/mangowm/mango | `33687f490509523afc7f266cf433bb4e1f9efc38` |
| `sources/mwc` | https://github.com/dqrk0jeste/mwc | `33b49684edb7a8ac65bbca4d7378959208fbe604` |
| `sources/dwl-patches` | https://codeberg.org/dwl/dwl-patches | `462f12a29ebc1cd4c6be984d1ac121fcbac69e93` |

`sources/scenefx` was deepened to include the artifact-related history referenced
by `RENDERING_FX_IMPLEMENTATION_GUIDE.md`. The other repositories are shallow
clones at the revisions above.

Research outputs:

- `RENDERING_FX_IMPLEMENTATION_GUIDE.md`: render ordering, blur/damage pipeline,
  coordinate spaces and artifact prevention.
- `FX_CODE_TRACE.md`: exact functions, state and pinned source locations.
- `WM_EFFECTS_AND_ANIMATIONS.md`: full cross-compositor effect inventory and
  opening/closing/movement/workspace/layer animation implementation.
