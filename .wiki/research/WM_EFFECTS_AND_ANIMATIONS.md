# SceneFX compositor effects and animation implementation atlas

Research date: 2026-09-09. Revisions are pinned in `SOURCE_MANIFEST.md`.

This document covers every visual effect found in the four SceneFX integrations
inspected here: current SwayFX and Mango, historical mwc, and the archived dwl
SceneFX patch. It is a companion to `RENDERING_FX_IMPLEMENTATION_GUIDE.md`
(rendering contract) and `FX_CODE_TRACE.md` (renderer call trace).

The most important animation rule is this:

> Animate one compositor-owned visual object containing the shadow, blur mask,
> decoration, retained client pixels, rounding and dim/opacity state. Damage its
> old and new extents. A closing client cannot remain the source of its pixels.

If the effects and the retained pixels do not share a lifetime and transform,
the border/shadow/blur will detach, pop, or sample the wrong screen region.

## 1. Complete effect inventory

| Facility | SceneFX primitive | SwayFX | Mango | mwc | archived dwl patch |
| --- | --- | --- | --- | --- | --- |
| Rounded buffers | per-buffer corner radii | yes | yes, per-corner selection | yes, old API | yes, old API |
| Rounded solid rectangles | rounded rect render path | borders/decorations | borders, shields, group UI | borders | borders |
| Backdrop blur | explicit blur scene node in 0.5 | windows and layer shell | windows and layer shell | old buffer property | old buffer property |
| Transparent-pixel blur mask | blur `transparency_mask_source` plus stencil | `blur_ignore_transparent` | `blur_ignore_transparent` | old equivalent | old equivalent |
| X-ray/static blur | optimized-blur cache marker | global and per-layer xray | `blur_optimized` | old optimization flag | old optimization flag |
| Blur grading | brightness, contrast, saturation, noise | configurable | configurable | subset/version-specific | subset/version-specific |
| Shadows | analytic rounded shadow node | windows/layers | windows/layers | old SceneFX shadow | old SceneFX shadow |
| Inactive dim | ordinary premultiplied rect above content | true colored overlay | no; uses opacity | no dedicated overlay | no dedicated overlay |
| Window opacity | scene-buffer opacity | rule/command plus animation alpha | focused/unfocused plus fade | focused/unfocused | opacity patch behavior |
| Focus transition | compositor state | immediate dim/opacity | timed Bezier opacity | timed/configured behavior | none found |
| Borders/titlebars | rounded rects and buffers | full server-side titlebars/borders | border rects/group bar | border rects | border rects |
| Open/move/resize | compositor animation | cubic pop-in and geometry | zoom/slide/fade/none | geometry animation | none found |
| Close | retained buffers | pop-out with saved surface buffers | snapshot into fade-out layer | none found | none found |
| Workspace/tag change | compositor animation | crossfade | directional per-client tag motion | workspace movement scheduling | none found |
| Layer-shell animation | compositor animation | effects but no equivalent layer open/close path found | zoom/slide/fade open and close | none found | none found |
| Overview/switcher | compositor feature | normal Sway workspace UI | overview cards, labels and timed transitions | none found | none found |
| Capture shield | rounded scene rect/buffer | session-lock/capture policy elsewhere | per-client/layer shield above content | none found | none found |
| Gradient rectangles | renderer-only pass functions | no scene-node consumer found | no scene-node consumer found | no | no |

SceneFX's public renderer exposes `fx_render_pass_add_rect_grad()` and
`fx_render_pass_add_rounded_rect_grad()` at
`sources/scenefx/include/scenefx/render/pass.h:120`, implemented in
`sources/scenefx/render/fx_renderer/fx_pass.c:579` and `:701`. The normal scene
leaf dispatch has no gradient-node type. Treat gradients as a low-level renderer
facility until you add a scene node or custom render callback; do not assume a
compositor currently exercises them.

## 2. The window visual object

Use an explicit structure so effect state cannot drift across unrelated nodes:

```c
struct window_visual {
    struct wlr_scene_tree *root;       // animated position
    struct wlr_scene_shadow *shadow;   // first/backmost
    struct wlr_scene_blur *blur;       // below pixels it belongs to
    struct wlr_scene_tree *decor;
    struct wlr_scene_tree *content;    // live surface OR retained snapshot
    struct wlr_scene_rect *dim;        // last/frontmost, input-inert

    struct box current, from, to;      // layout coordinates
    float opacity_from, opacity_to;
    struct animation animation;
    enum { CONTENT_LIVE, CONTENT_RETAINED, CONTENT_FLAT_TEXTURE } content_kind;
};
```

Back-to-front children should be `shadow -> blur -> decorations/client -> dim`.
SwayFX literally creates blur before shadow, but its shadow has a rounded interior
cutout; the footprints normally do not collide. The ordering above is the safer
general contract when porting.

Do not scale only the client buffer. Every animation tick must derive all of the
following from the same current geometry:

- root position and content destination size;
- border rectangles and titlebar geometry;
- buffer corner radii and conservative opaque regions;
- blur position, size, corner mask, clipping and sample damage;
- shadow quad, sigma padding, offset and interior cutout;
- dim rectangle size/color; and
- input region, only while the object is live and interactive.

Mango demonstrates this recomputation model in
`sources/mango/src/animation/client.c:920`: `client_apply_clip()` updates border,
shadow, blur, shield, groupbar, surface destination sizes and corners from the
animated box. Its frame tick calls that function at `client.c:1145`.

## 3. Frame-clock and interpolation contract

Use elapsed monotonic time, not a frame count:

```c
double linear = duration_ns == 0 ? 1.0
    : clamp((now_monotonic_ns - start_ns) / (double)duration_ns, 0.0, 1.0);
double eased = cubic_bezier_y_for_x(curve, linear);

box = lerp_box(from_box, to_box, eased);
opacity = lerp(from_opacity, to_opacity, opacity_curve(linear));
```

Mango does the correct elapsed-time part with `CLOCK_MONOTONIC` in
`sources/mango/src/animation/client.c:1082` and `:1145`. It pre-bakes 256 samples
for seven curves (move, open, tag, close, focus, fade-in, fade-out) in
`sources/mango/src/animation/common.c:46`; `find_animation_curve_at()` at `:89`
binary-searches sampled x values. For higher precision, interpolate between the
two bracketing samples or solve Bezier x with Newton/bisection.

SwayFX's `sources/swayfx/sway/animation_manager.c:32` instead advances a fixed
`tick_time / duration` amount and uses `ease_out_cubic(p)`. It selects the
fastest output period with a 16.6667 ms fallback at `:99`. This is easy to port,
but elapsed monotonic time is safer under missed frames, VRR and mixed-refresh
outputs. mwc is also frame-based: duration is converted to total frames and
`passed_frames / total_frames` drives its baked curve.

On interruption, first sample the old animation at `now`, assign that result to
the new `from`, then install the new target. SwayFX does this with
`snap_animation_position()` and `get_animated_value()` in
`sources/swayfx/sway/desktop/transaction.c:139`; Mango starts subsequent geometry
changes from `animation.current`. Never restart from the old original value.

## 4. Exact SwayFX animation path

### Opening and moving

`sources/swayfx/sway/desktop/transaction.c:730` receives the committed target
box. With `POPIN_FACTOR = 0.8` (`:24`), a first map sets:

```c
to = {x, y, width, height};
from = {
    .x = x + width  * 0.1,
    .y = y + height * 0.1,
    .width  = width  * 0.8,
    .height = height * 0.8,
};
from_alpha = 0.0;
to_alpha = 1.0;
```

It queues `anim_update_callback`, then immediately arranges at `from` at
`transaction.c:776`. That immediate application prevents a one-frame flash at
the final position after a scene reparent. Each update interpolates x/y/w/h at
`:76`, calls `_arrange_container()`, and refreshes decorations. Output rendering
obtains the same animated alpha in `sources/swayfx/sway/desktop/output.c:270`;
the client buffer receives that opacity and live blur strength tracks it. Thus a
half-visible opening window does not show a full-strength blur rectangle.

A move/resize samples the in-flight global position and alpha, uses current
width/height as `from`, and restarts toward the new committed box. Seat-driven
interactive move/resize bypasses this interpolation.

### Closing and saved buffers

The close begins only when the destroyed transaction instruction loses its last
node reference in `sources/swayfx/sway/desktop/transaction.c:148`. It samples the
current in-flight state, then targets centered 80% size and alpha zero at
`:170`:

```c
to.x = from.x + from.width  * 0.1;
to.y = from.y + from.height * 0.1;
to.width  = from.width  * 0.8;
to.height = from.height * 0.8;
to_alpha = 0.0;
```

The live Wayland surface cannot safely supply pixels after unmap. SwayFX's
`view_save_buffer()` at `sources/swayfx/sway/tree/view.c:1304` recursively clones
every scene-buffer leaf. The iterator at `:1279` copies destination size, opaque
region, opacity, filter, source box, transform, transfer function, primaries and
corner radii, and retains the backing `wlr_buffer`. The replacement tree is
built disabled; then live content is disabled and the saved tree enabled so no
partially constructed frame is visible.

SwayFX retains only the surface buffers. The container-owned shadow, blur,
border/titlebar and dim nodes survive around that saved content until
`close_anim_complete_callback()` removes the saved tree and destroys the
container. This is why its close animation preserves more of the window visual
than a buffer-only fade layer.

### Workspace crossfade

At `sources/swayfx/sway/desktop/transaction.c:891`, the new workspace begins at
alpha zero and targets one while the old workspace targets zero. The update at
`:108` arranges both; completion at `:118` disables the outgoing workspace and
its floating tree. Reversing direction samples the old current alpha before
retargeting. Since entire workspaces overlap during this transition, opaque
culling must not assume the nominally opaque incoming workspace has already
reached alpha one.

## 5. Exact Mango animation paths

### Window opening

`set_client_open_animation()` at
`sources/mango/src/animation/client.c:133` constructs the initial box:

- `fade`: start box equals final box;
- `zoom`: multiply width/height by `zoom_initial_ratio` and recenter;
- `slide`: start just beyond a chosen output edge; layout can influence the
  direction, otherwise the nearest edge is used;
- `none`: normal geometry with animation disabled by the caller.

Map creates the shadow, blur, borders and surface tree before marking the OPEN
action (`sources/mango/src/manage/client.c:1864`). Resize commits the target and
start time. `client_animation_next_tick()` at `animation/client.c:1145` uses the
OPEN curve, moves the root and calls `client_apply_clip()` for the complete
effect geometry.

`client_apply_focus_opacity()` at `animation/client.c:1620` separately evaluates
the OPAFADEIN curve. With fade-in enabled:

```c
open_alpha = fadein_begin_opacity
           + eased_fade_in * (1.0 - fadein_begin_opacity);
visible_alpha = min(open_alpha, focused_or_unfocused_target_opacity);
```

It applies alpha to every live client buffer. For non-optimized blur it applies
the same value as blur `strength` and `alpha`, avoiding a fully developed blur
behind barely visible pixels.

### Window closing

The unmap handler calls `init_fadeout_client()` at
`sources/mango/src/animation/client.c:1205` before ordinary teardown. It copies
the visible scene into `server.layers[LyrFadeOut]`, disables the original, and
creates an independent holder with current geometry and close duration.

`scene_node_snapshot()` at `sources/mango/src/animation/common.c:123` recursively
copies tree and buffer leaves and retains each backing buffer. For buffers it
copies destination size, opaque region, source box, transform, filter, opacity
and corners. Current literal limitations are critical:

- rectangle snapshot code is commented out;
- blur nodes are skipped;
- copied shadows are immediately disabled; and
- optimized-blur marker nodes are ignored.

Consequently Mango's current close visual is chiefly retained client buffers.
Borders implemented as rects, live backdrop blur and shadows can disappear at
unmap. This is useful source code for buffer lifetime and a fade-out layer, but
not a complete whole-window snapshot to copy unchanged.

`fadeout_client_animation_next_tick()` at `animation/client.c:1082` moves toward
one of these targets:

- `fade`: position remains local `(0,0)`; opacity supplies the effect;
- `zoom`: centered `zoom_end_ratio` size and resized snapshot buffers;
- `slide`: offscreen target selected from output position.

Geometry uses the CLOSE curve. Alpha uses the separate OPAFADEOUT curve:

```c
alpha = max(fadeout_begin_opacity
          - eased_fade_out * fadeout_begin_opacity, 0.0);
```

At completion it unlinks the holder, destroys the snapshot tree, releases the
retained buffers and frees the holder.

### Layer-shell opening and closing

Mango applies the same model to top/overlay layer surfaces in
`sources/mango/src/animation/layer.c`:

- `layer_set_pending_state()` at `:511` selects zoom, nearest-edge slide or
  unchanged fade geometry;
- `layer_animation_next_tick()` at `:324` interpolates geometry and fade-in,
  resizes surface buffers for zoom, updates live blur size, then redraws shadow
  and capture shield through `layer_draw_frame()` at `:591`;
- `init_fadeout_layers()` at `:403` snapshots into `LyrFadeOut`; and
- `fadeout_layer_animation_next_tick()` at `:258` performs close geometry and
  opacity before destroying the holder.

Bottom/background layers are deliberately not close-animated, and capture-
shielded layer surfaces are excluded. The same snapshot omissions listed above
apply to layer close animations.

### Tags, focus and overview

Tag switching is per-client directional movement, not a flattened output
transition. `set_tagin_animation()` and `set_tagout_animation()` at
`sources/mango/src/animation/tag.c:9` and `:100` place windows beyond the output
edge according to tag direction, keep outgoing nodes enabled until motion ends,
and disable them afterward. Focus opacity has an independent FOCUS curve and
duration in `client_apply_focus_opacity()`.

Mango's overview and switcher add compositor UI nodes and drive them with
monotonic time (`sources/mango/src/overview/overview.c:328` and
`sources/mango/src/switcher/switcher.c:444`). They are higher-level layouts, not
new SceneFX shader primitives. Preserve the same rule: every card's buffer,
border, corner and shadow geometry must derive from its animated card box.

## 6. Historical mwc and dwl behavior

mwc defines `struct mwc_animation` in `sources/mwc/src/rendering.h:13` with
initial/current boxes, `total_frames`, `passed_frames`, `running` and
`should_animate`. Its opening state is a 1x1 box at the target center, moving to
the final box. `toplevel_animation_next_tick()` in
`sources/mwc/src/rendering.c:215` evaluates a 256-entry baked cubic curve and
updates the scene root. The per-frame draw path then recomputes border, shadow,
clip and other effects and schedules another output frame while active.

mwc has no retained-buffer close animation in the inspected revision; unmap
removes the toplevel. Its SceneFX calls are also 0.2-era buffer properties. Keep
the recompute-per-tick pattern, but use current SceneFX 0.5 nodes and elapsed
time.

The archived dwl SceneFX patch provides blur, rounding, shadows and opacity on
the removed API, but no general opening/closing lifecycle. It is evidence for
effect placement in a tiny compositor, not an animation implementation target.

## 7. A robust opening implementation

This is the recommended call order for a new compositor:

```c
void map_window(struct window *w) {
    build_visual_tree_disabled(w);          // shadow, blur, decor, content, dim
    attach_live_surface_tree(w);
    resolve_rules_and_target_geometry(w);

    w->anim.from = opening_box(w->anim.to); // centered zoom, edge slide, etc.
    w->anim.from_opacity = configured_open_alpha;
    w->anim.to_opacity = effective_focus_opacity(w);
    w->anim.start_ns = monotonic_now_ns();
    w->anim.duration_ns = config.open_duration_ns;

    apply_visual_state(w, 0.0);              // before enabling: no final-box flash
    set_tree_enabled(w->visual.root, true);
    damage_visual_bounds(w, w->visual_bounds);
    schedule_intersecting_outputs(w);
}
```

Per output frame:

```c
old_bounds = compute_effect_bounds(w);       // includes shadow and blur reach
t = normalized_monotonic_progress(w);
apply_visual_state(w, t);                    // geometry first, all FX from it
new_bounds = compute_effect_bounds(w);
damage(union(old_bounds, new_bounds));

render_output_with_blur_damage_compensation();
commit_output();
if (t < 1.0) schedule_intersecting_outputs(w);
```

`apply_visual_state()` should run in this internal order:

```text
1. interpolate logical/global geometry and alpha
2. position the root
3. resize/clip retained or live buffers
4. update buffer corners and opaque regions
5. lay out decorations
6. update blur geometry, corners, mask source, strength and alpha
7. update shadow geometry and interior cutout
8. resize/update dim or shield overlays
9. update input only for live windows
```

Then the normal SceneFX frame path expands blur damage, saves padding pixels,
renders the scene, restores padding and renders cursors as described in the main
guide. Do not run blur before animation state has been applied for that frame.

## 8. A robust closing implementation

Closing has a two-phase lifetime:

```text
live window       closing visual                  gone
surface commits -> retained immutable content -> buffers unlocked/free
interactive       no protocol/input dependency    no scene nodes
```

The reliable sequence is:

```c
void begin_close(struct window *w) {
    sample_in_flight_animation(w, monotonic_now_ns());
    disable_input_immediately(w);

    struct retained_content *snap = snapshot_surface_buffers(w->content);
    if (!snap) { destroy_window_now(w); return; }

    // Build disabled and swap atomically.
    set_tree_enabled(snap->tree, false);
    place_replacement_at_same_z(snap->tree, w->content);
    set_tree_enabled(w->content, false);
    set_tree_enabled(snap->tree, true);
    w->visual.content = snap->tree;
    w->visual.content_kind = CONTENT_RETAINED;

    // Keep compositor-owned shadow/blur/decor/dim nodes alive.
    detach_protocol_objects_but_keep_visual(w);
    w->anim.from = w->visual.current;
    w->anim.to = closing_box(w->anim.from);
    w->anim.from_opacity = w->visual.opacity;
    w->anim.to_opacity = 0.0;
    start_monotonic_animation(w);
    schedule_intersecting_outputs(w);
}
```

Copy, lock or retain every buffer before the client object can release it. Copy
the exact buffer presentation state: source box, destination size, transform,
filter, opacity, opaque region, color metadata and four corner radii. Preserve
subsurface relative positions and z-order. Never keep raw pointers to a destroyed
`wlr_surface` or role object.

At animation completion:

```c
damage(last_effect_bounds);
destroy(shadow, blur, decor, dim, retained_tree);
unlock_all_retained_buffers();
remove_closing_record();
```

There are two sound snapshot designs:

1. **Retained leaf buffers, SwayFX-style.** Retain each surface buffer and keep
   compositor effects live. This preserves sharp content while geometry changes
   and lets backdrop blur remain live. It requires exact subtree cloning.
2. **Flattened window texture/FBO.** Render the complete window visual to an
   offscreen texture once and animate one quad. This perfectly freezes borders
   and shadows and is simpler to transform, but a frozen backdrop blur will move
   like painted pixels. If blur must remain physically correct, exclude blur
   from the flat snapshot and maintain a live animated blur node beneath it.

For most ports, use retained client leaves plus live compositor-owned effects.
It matches the expected semantics: as the window moves or shrinks, its backdrop
blur samples the background at its current location.

## 9. Damage required by animations

For every tick damage the union of old and new **effect bounds**, not merely
window boxes:

```c
old = expand_for_shadow_and_blur(old_visual_box);
new = expand_for_shadow_and_blur(new_visual_box);
damage_output(intersect(output_box, union(old, new)));
```

The old region is needed to erase trails. The expanded blur sample region is
needed because a blur output pixel depends on pixels outside the visible window.
When a closing visual crosses outputs, schedule and damage every intersecting
output; do not tie it only to the output on which the client was unmapped.

Recompute visibility/opaque culling after opacity changes. A buffer with alpha
below one cannot occlude lower nodes even if its client-declared opaque region
was full. Rounded buffers must subtract conservative corner squares from opaque
coverage. These rules prevent stale wedges and rectangular flicker during zoom.

## 10. Effect-specific animation rules

### Blur

- Animate the blur node's geometry with the window before rendering that frame.
- Fade blur `alpha`; if matching Mango, also fade `strength`. Alpha-only keeps
  the kernel stable and merely fades the result; strength changes the visual
  radius/intensity and may be more expensive.
- Keep its mask source linked to the corresponding retained/live main buffer.
  A retained snapshot API may need an explicit replacement mask source.
- Never snapshot an already composited full-screen blur result and then move its
  crop; the sampled background will be in the wrong coordinate space.

### Rounding and clipping

- Interpolate geometry, not radius unless a radius animation is intentional.
- Convert configured logical radius to output-buffer pixels exactly once.
- Clamp each radius to half the current destination width/height.
- Update the conservative opaque region on every destination-size/radius change.
- Apply identical corners to content, blur mask and shadow cutout or colored
  slivers will appear at the edge.

### Shadow

- Recompute the shadow quad and interior clipped region from the animated box.
- Include `ceil(3*sigma)`-style support/padding plus configured offset in damage
  bounds (use the exact support convention of your shader).
- Scale sigma only if the desired animation is a physically shrinking shadow;
  holding sigma constant usually looks steadier during a small pop animation.

### Dim versus opacity

SwayFX dim is a colored premultiplied rectangle above the client/decorations;
Mango focus opacity multiplies client buffer alpha. They are not interchangeable.
For a black dim amount `d`, use premultiplied RGBA `(0,0,0,d)` with `ONE,
ONE_MINUS_SRC_ALPHA`. For colored dim, premultiply RGB by alpha. Make the dim
node input-inert. During open/close, choose deliberately whether dim alpha tracks
window alpha (`effective_dim_alpha = dim * window_alpha`) so it cannot appear as
a dark full-strength rectangle ahead of the content.

### Borders, titlebars, shields and overlays

These are geometry consumers, not postprocessing. Resize/reposition them before
blur/shadow extents are finalized. Any overlay intended to follow the window
must live in its animated tree. Any overlay intended to remain screen-fixed
(selection UI, global lock UI) must not.

## 11. Artifact checklist for an animation port

| Symptom | Usually means |
| --- | --- |
| One-frame jump on map | final geometry was enabled before initial animation state |
| Content fades but border/shadow pops off | close snapshot lifetime excludes compositor effects |
| Moving blur contains the old window | whole-screen image was blurred, or blur is above its own content |
| Blur trails behind animated window | old+new expanded effect bounds were not damaged |
| Dark rectangle precedes fade-in | dim/blur alpha was not coupled to opening alpha |
| Corner wedges during zoom | opaque region/corner mask not recomputed for current destination size |
| Shadow fills window center | clipped-region coordinates not transformed into shadow-local space |
| Close animation crashes after unmap | snapshot retained surface pointers, not backing buffers |
| Animation speed changes under load | progress is frame-count based instead of monotonic-time based |
| Different outputs show different phases | each output owns progress instead of sampling one global timestamp |
| Fade-out moves behind unrelated windows | snapshot inserted at wrong global layer/z position |
| Cursor or overlay is blurred | it was rendered before/inside the backdrop source rather than afterward |

## 12. Recommended porting choices

For a new SceneFX 0.5 compositor, the strongest combination from these sources
is:

- SceneFX's current explicit blur-node renderer and exact damage compensation;
- SwayFX's atomic retained-buffer replacement and compositor-effect lifetime;
- Mango's monotonic elapsed-time engine, independent curves, effect geometry
  recomputation, layer-shell animations and directional tag transitions; and
- neither project's quirks: avoid SwayFX's fixed progress delta and avoid
  Mango's incomplete rect/blur/shadow close snapshot.

This produces opening, moving and closing visuals that remain internally
coherent without sampling foreground pixels or leaving screen-space trails.
