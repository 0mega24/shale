# SceneFX rendering effects: implementation and artifact-avoidance guide

Research date: 2026-09-09

This is a source-level porting guide, not a configuration guide. It describes the
current SceneFX 0.5/main design used by SwayFX and Mango, and compares it with the
older mwc and archived dwl integrations. The central lesson is that blur,
rounding, shadows, dimming, opacity, damage, and scene ordering cannot be ported
as independent cosmetic toggles. They form one rendering contract.

Companion documents:

- `FX_CODE_TRACE.md` follows the exact SceneFX renderer and compositor call
  paths, fields and source locations.
- `WM_EFFECTS_AND_ANIMATIONS.md` inventories every effect in the inspected
  compositors and specifies open, move, close, workspace/tag and layer-shell
  animation lifecycles, including retained-buffer ownership.
- `SOURCE_MANIFEST.md` records the downloaded upstream revisions.

## Sources pinned for this analysis

| Project | Revision inspected | Role |
| --- | --- | --- |
| SceneFX | `3606f3d3bb4bb97e13228adc5190bf57fc687c88` | Current renderer and scene implementation |
| SwayFX | `663cf66f92c2d4c99b9c2c4c79ce3538d37470ac` | Full-featured current integration |
| Mango | `33687f490509523afc7f266cf433bb4e1f9efc38` | Current SceneFX 0.5 integration with animations |
| mwc | `33b49684edb7a8ac65bbca4d7378959208fbe604` | SceneFX 0.2 integration; useful historically |
| dwl patches | `462f12a29ebc1cd4c6be984d1ac121fcbac69e93` | Archived/stale SceneFX patch; do not port literally |

The downloaded trees are under `sources/`. SceneFX itself warns that it is not
yet a stable 1.0 API. Pin the SceneFX and wlroots versions together. SwayFX and
Mango currently require SceneFX 0.5 and wlroots 0.20; mwc pins SceneFX 0.2 and
wlroots 0.18.

## The short answer: the required visual order

Recommended within each window subtree, render back-to-front:

```text
shadow (analytic, outside the window; center cut out)
  -> backdrop blur (samples only already-rendered content)
    -> border/background decoration
      -> client surface and subsurfaces
        -> inactive dim overlay (if using true dimming)
          -> transient UI that should not be dimmed
```

At output level, render back-to-front:

```text
opaque output clear/background
  -> wallpaper/background layer
    -> optimized background-blur cache marker
      -> bottom layer
        -> tiled windows
          -> floating/fullscreen layers
            -> top/overlay/session-lock layers
              -> software cursor
```

The optimized blur marker must be above exactly the static content it caches and
below everything that may consume that cache. A normal backdrop blur must be
immediately below the window/layer surface it belongs to. Scene traversal builds
a top-to-bottom render list and then renders the list in reverse, so a blur node
sees only the pixels already drawn beneath it.

Do not blur a finished screenshot of the whole output and then mask it into every
window. That pulls foreground pixels into lower windows and produces the classic
screen-space halo/feedback artifacts.

## Recommended scene graph

```text
scene root
├── output background (opaque)
├── background layer / wallpaper
├── per-output optimized-blur marker [optional cache boundary]
├── bottom layer surfaces
├── tiled window layer
│   └── window tree
│       ├── shadow
│       ├── blur
│       ├── border
│       ├── client surface tree
│       └── dim overlay
├── floating/top layers (same per-window structure)
├── shell overlay
├── session lock / block layer
└── cursor (normally added after scene rendering)
```

SceneFX appends newly created children to the parent's list. Its box traversal
walks that list in reverse (top-to-bottom); the output render loop reverses the
result (bottom-to-top). Explicit `lower_to_bottom`, `place_above`, and reparenting
are therefore part of correctness, not just organization.

SwayFX creates each container's blur first, then shadow, title bar, border tree,
content tree, and dim rectangle; its actual order is therefore blur then shadow
then content. Mango explicitly lowers border, blur, and shadow and ends with the
shadow below the blur. The difference is safe only because the window interior
is cut out of the shadow and its remaining footprint is normally outside the
blur rectangle. Prefer Mango's unambiguous `shadow -> blur -> content` order in a
new renderer. Both agree on the essential sampling rule: blur must execute before
the client pixels and must see only lower-z content.

## Exact frame algorithm

The following is the portable functional structure distilled from
`wlr_scene_output_build_state()` and `fx_pass.c`. Keep this order.

```c
bool build_output_frame(Output *out, OutputState *state) {
    // 1. Resolve output geometry once for this frame.
    Frame f = {
        .logical_origin = out->layout_position,
        .logical_size = transformed_resolution(out) / out->scale,
        .buffer_size = pending_mode_size(state),
        .transform = pending_or_current_transform(out, state),
        .scale = pending_or_current_scale(out, state),
    };

    // 2. Update scene visibility and construct a top-to-bottom render list.
    // Rounded nodes must not advertise their corner squares as opaque.
    RenderList list = collect_visible_nodes_top_to_bottom(out->scene, f);

    // 3. Reject direct scanout whenever any effect/composition is required.
    if (direct_scanout_is_safe(list, state))
        return attach_scanout_buffer(state);

    // 4. Acquire the output swapchain buffer and begin one render pass.
    Buffer *target = acquire_output_buffer(out, state);
    RenderPass *pass = begin_pass(target, output_color_transform(out, state));

    // 5. Rotate the damage ring for this specific buffer age.
    Region damage = damage_ring_rotate(out->damage_ring, target);

    // 6. Allocate/reuse output-sized FX buffers before processing blur.
    // Two ping-pong RGBA buffers plus optimized/cache and saved-pixel buffers.
    FxBuffers *fx = ensure_fx_buffers(out, target->width, target->height);

    // 7. Expand damage for every blur kernel that can sample the damage.
    // Also update state->damage; changing only the GL scissor is insufficient.
    BlurCompensation bc = prepare_blur_damage(
        list, damage, state->damage, output_bounds(f), fx);

    // 8. Before redrawing, save the padding pixels that must survive. This
    // prevents old higher-z pixels from becoming input to a lower-z blur.
    if (!region_empty(bc.padding))
        copy_region(fx->saved_pixels, target, bc.padding, REPLACE);

    // 9. Clear only damaged, non-occluded background to opaque black.
    Region background = subtract_visible_opaque_regions(damage, list);
    draw_solid(target, background, premul_rgba(0, 0, 0, 1), REPLACE);

    // 10. Draw scene back-to-front. A blur samples target at its exact z point.
    for_each_reverse(list, entry)
        render_scene_entry(pass, entry, damage, f, fx);

    // 11. Debug overlays, then software cursors.
    draw_damage_debug_if_enabled(pass);
    draw_software_cursor(pass, damage);

    // 12. Restore saved padding over blur contamination artifacts.
    if (!region_empty(bc.padding))
        copy_region(target, fx->saved_pixels, bc.padding, REPLACE);

    // 13. Submit. On failure, invalidate the entire damage ring.
    if (!submit(pass)) {
        damage_ring_add_whole(out->damage_ring);
        return false;
    }
    attach_buffer_and_fences(state, target);
    return true;
}
```

### Why step 7 is subtle

For SceneFX's dual-Kawase implementation, the conservative sampling extent is:

```text
sample_extent = 2^(passes + 1) * radius
```

For each active nontrivial blur node:

1. Copy original frame damage.
2. Expand it by `sample_extent`.
3. Intersect it with that blur node's visible region in **output buffer
   coordinates**.
4. Clip the result to `[0, output_buffer_width) × [0, output_buffer_height)`.
5. Union that intersection into both render damage and backend/output-state
   damage.
6. Expand the intersection again by `sample_extent`; this is potential artifact
   padding.
7. Remove the original render damage from the padding region.
8. Save those padding pixels before rendering and restore them afterward.

Do not decide that damage is “full screen” from its bounding extents. A sparse
region can have screen-sized extents. Use a region containment test against the
whole output rectangle. SceneFX fixed precisely this bug in commit `3606f3d`.

Do not publish negative or out-of-output compensated damage. A blur node may
straddle outputs while its `visible` region is still in layout coordinates.
Translate to the current output, convert to buffer coordinates, and intersect
with output bounds before unioning into `state->damage`. SceneFX fixed this in
`06fb6d8`; the failure could terminate monitor screencasts with invalid buffer
damage.

## Coordinate-space contract

Use explicit names/types if your project permits it. At minimum, document every
region and box as one of:

| Space | Used for |
| --- | --- |
| Scene/layout logical | Node positions, multi-output layout, scene visibility |
| Output logical | Layout coordinates minus the output origin |
| Output buffer | Damage, framebuffer scissors, `gl_FragCoord`, offscreen copies |
| Texture normalized | Shader sampling in `[0,1]`, after source-box normalization |

The safe conversion order for scene regions is:

```text
scene logical
  -> subtract output logical origin
  -> scale (round outward for damage/visibility)
  -> apply inverse output transform
  -> output buffer coordinates
  -> clip to output buffer bounds
```

Boxes use edge-consistent rounding: compute scaled end minus scaled start rather
than independently rounding width. This prevents one-pixel seams at fractional
scales.

Offscreen blur framebuffers are already in output-buffer orientation. Every
downsample and upsample pass must therefore use a normal texture transform.
Do not carry a client buffer's transform or an output transform into those
passes. SceneFX fixed rotated-output blur corruption in commit `1d5ce45` by
forcing `WL_OUTPUT_TRANSFORM_NORMAL` inside its offscreen blur routine.

## Background blur

### Non-optimized blur

At the blur node's z-position:

1. Start from the current output target, which contains only lower-z content.
2. Expand blur damage by the complete sampling extent.
3. Ping-pong through two full-size offscreen buffers:
   - downsample `passes` times with the first Kawase kernel;
   - upsample `passes` times with the second kernel.
4. Apply brightness/contrast/saturation/noise once, after spatial blur.
5. Bind the main output target again.
6. If transparent pixels should be ignored, render the owning client texture
   into stencil with transparent fragments discarded.
7. Composite the blurred full-output texture through the window rectangle,
   rounded-corner mask, damage clip, and optional stencil mask.

SceneFX uses bilinear filtering for every blur pass. Nearest filtering produces
sampling artifacts and is explicitly rejected in the current blur path.

The ping-pong destination must never equal the sampled source. After each pass,
swap the current buffer pointer. Set blend mode to replace/disabled for blur
generation; use premultiplied blending only when compositing the result back.

### Optimized background blur

An optimized blur marker snapshots two output-sized buffers at a chosen scene
boundary:

- blurred content below the marker;
- the same content below the marker without blur.

A later blur node can sample the cached blurred buffer directly. If animated
blur strength is below 1, SceneFX re-blurs the cached non-blurred buffer using
the reduced kernel instead of incorrectly alpha-fading a fully blurred image.

The cache is valid only while every lower-z input is unchanged. Mark it dirty
when:

- the wallpaper/background surface commits or changes;
- the output mode, transform, scale, or layout position changes;
- the cache marker's size changes;
- global blur parameters change;
- any other node below the cache boundary changes.

SwayFX explicitly marks the per-output optimized node dirty for background layer
commits and output arrangement changes. Mango does the same for background layer
surfaces. This invalidation is easy to miss and yields “stuck wallpaper” or stale
rectangles behind transparent windows.

Do not use the optimized path for overlapping windows if the intended blur is
the complete live stack beneath each window. SwayFX chooses optimized blur for
non-overlapping tiled containers, or globally for xray mode, and disables it for
floating/animated overlap. In SceneFX terminology,
`should_only_blur_bottom_layer=true` means sample the cached bottom layer;
`false` means sample the current framebuffer at this z-position.

### Transparency mask

The blur geometry and the transparency mask are different data:

- geometry/corners constrain the outer blur footprint;
- the client texture's alpha optionally determines which interior pixels admit
  blur.

Use the client's actual source box and transform for stencil generation, but use
normal transform for the output-oriented offscreen blur buffers. Popups and
subsurfaces usually should not each create a blur; one blur node sized to the
main toplevel is more predictable.

## Rounded corners

Rounded corners are a fragment mask applied while drawing the client texture or
rectangle. They are not a post-process over the finished output.

Implementation rules:

1. Store four radii, not only a global radius. Transform the corner identities
   when the buffer/output is rotated or flipped.
2. Scale radii into output-buffer pixels before passing them to a shader using
   `gl_FragCoord`.
3. Clamp radii so opposing corners cannot exceed the box dimensions.
4. Evaluate a rounded-box signed distance only inside the corner squares; use a
   one-pixel `smoothstep` coverage ramp for antialiasing.
5. Multiply sampled premultiplied RGBA by corner coverage and object opacity.
6. Treat the corner squares as non-opaque during visibility culling. It is safe
   to subtract the entire radius-sized squares from the CPU opaque region; it is
   conservative and prevents background/blur from being culled behind the arc.
7. Damage both the old and new bounds/radii whenever geometry or radius changes.

SceneFX applies quarter-pixel/half-pixel offsets (`size - 0.5`, `position +
0.25` for textures; slightly different alignment for solid quads) to align
coverage with pixel centers. If your projection or framebuffer origin differs,
derive these offsets with a pixel-grid test rather than copying constants.

For a decorated window, distinguish:

- outer radius: border/shadow silhouette;
- inner radius: client clip, normally `max(outer_radius - border_width, 0)`;
- titlebar/content corner selection: top-only or bottom-only where two pieces
  join.

Apply radii only to the buffers that touch a corresponding outer corner.
Blindly rounding every subsurface or popup causes holes and detached popup
corners. SwayFX and Mango skip popup/subsurface rounding or select corners based
on the buffer's position within the toplevel.

## Shadows

SceneFX renders a shadow analytically from a rounded-rectangle mask; it does not
blur a captured window texture. The shader integrates a Gaussian approximation
around the rounded box, which avoids another multipass render target.

Required structure:

```c
shadow_box.x = configured_offset_x - spread_or_padding;
shadow_box.y = configured_offset_y - spread_or_padding;
shadow_box.w = window_width  + 2 * spread_or_padding;
shadow_box.h = window_height + 2 * spread_or_padding;

// Convert the window/shadow intersection into shadow-local coordinates.
cutout = intersect(window_box, shadow_box);
cutout.x -= shadow_box.x;
cutout.y -= shadow_box.y;

draw_shadow(shadow_box,
            outer_corner_radius,
            blur_sigma,
            premultiplied_shadow_color,
            rounded_cutout = cutout);
```

Place the shadow below blur/border/content in a new integration. Cut out the window interior so a
semi-transparent client does not reveal its own shadow through itself. Clip the
shadow box to output bounds for rendering, but translate the cutout after any
left/top clipping so it remains shadow-local. Mango's current implementation is
a particularly clear example of this bookkeeping.

Disable or resize shadows for fullscreen windows and recompute on geometry,
scale, output, radius, sigma, and offset changes. Use premultiplied color data.
SceneFX temporarily switches to straight-alpha blending for the analytic shadow
shader and restores the renderer's usual premultiplied blend function afterward;
leaking that GL state will corrupt everything drawn later.

## Inactive dimming versus inactive opacity

These are different effects:

### True dimming (SwayFX pattern)

Create a non-input-accepting rounded rectangle above the client content and size
it to the content box. Use premultiplied color:

```c
premul.rgb = configured_rgb * configured_alpha * dim_amount;
premul.a   = configured_alpha * dim_amount;
```

Set its alpha to zero for focused windows. Because it is above content, it darkens
the client without exposing lower windows. Give it the same applicable corner
radii as the content. Keep popups/transients above it if they should remain
undimmed.

### Inactive opacity (Mango/mwc pattern)

Set opacity on every client scene buffer. This makes lower-z content visible and
therefore changes blur inputs and occlusion. When opacity becomes less than one,
the node must no longer be considered opaque. Apply the same animated opacity to
the blur node's strength/alpha if blur should fade with the window; otherwise the
blur remains as a full-strength rectangle after the client has faded.

Use dim overlay for “make inactive windows darker.” Use buffer opacity only for
intentional translucency/fade animations.

## Damage and visibility invariants

These invariants prevent most screen-space artifacts:

- Every property setter that changes pixels damages both the old and new visual
  result through the scene update path.
- Render damage and the damage published to the backend describe the same final
  rectangles after blur expansion.
- Damage/scissor regions are always output-buffer coordinates and clipped to the
  output.
- Fractional-scale visibility/damage rounds outward; do not cull a fractional
  edge on inward rounding.
- Rounded corner squares and clipped/cutout regions are removed from CPU opaque
  regions.
- Blur and shadow nodes are always transparent to visibility culling and input
  hit testing.
- A dirty optimized-blur marker disables opaque culling beneath it so every
  input needed to rebuild the cache is rendered.
- Full output damage is tested by region coverage, not extents.
- Kernel damage expands by total sampling reach, not only one pass's radius.
- Offscreen copies use replace blending and identical source/destination buffer
  coordinates.
- Direct scanout is disabled whenever composition/effects are required.
- On render failure, invalidate the full damage history because the acquired
  buffer contents are undefined.

## Minimal current SceneFX integration shape

This is an API-order sketch, not copy-paste-complete code:

```c
server->backend = wlr_backend_autocreate(loop, &session);
server->renderer = fx_renderer_create(server->backend);
server->allocator = wlr_allocator_autocreate(server->backend,
                                              server->renderer);
server->scene = wlr_scene_create();

// Create output-wide layers in bottom-to-top order.
background = wlr_scene_tree_create(&server->scene->tree);
blur_cache_layer = wlr_scene_tree_create(&server->scene->tree);
tiled = wlr_scene_tree_create(&server->scene->tree);
floating = wlr_scene_tree_create(&server->scene->tree);
overlay = wlr_scene_tree_create(&server->scene->tree);
lock = wlr_scene_tree_create(&server->scene->tree);

optimized = wlr_scene_optimized_blur_create(blur_cache_layer, out_w, out_h);
wlr_scene_set_blur_data(server->scene,
    passes, radius, noise, brightness, contrast, saturation);

// Per toplevel. Ensure the final sibling order is shadow, blur, decorations,
// client, dim. Use explicit placement calls instead of relying on creation order.
win = wlr_scene_tree_create(tiled_or_floating);
shadow = wlr_scene_shadow_create(win, 0, 0, radius, sigma, premul_shadow);
blur = wlr_scene_blur_create(win, 0, 0);
border = wlr_scene_rect_create(win, 0, 0, premul_border);
client = wlr_scene_xdg_surface_create(win, xdg_surface);
dim = wlr_scene_rect_create(win, 0, 0, transparent_black);
dim->accepts_input = false;

wlr_scene_node_lower_to_bottom(&shadow->node);
wlr_scene_node_place_above(&blur->node, &shadow->node);
// Explicitly place border/client/dim above blur in their intended order too.

wlr_scene_blur_set_size(blur, content_w, content_h);
wlr_scene_blur_set_corner_radii(blur, inner_corners);
wlr_scene_blur_set_should_only_blur_bottom_layer(blur, can_use_cache);
wlr_scene_blur_set_transparency_mask_source(blur,
    ignore_transparent ? main_client_buffer : NULL);

// In the output frame callback, let SceneFX build the state and commit it.
wlr_scene_output_commit(scene_output, NULL);
```

The current API uses explicit `wlr_scene_blur` nodes. The old calls seen in mwc
and the archived dwl patch—`wlr_scene_buffer_set_backdrop_blur()` and its
`_optimized` / `_ignore_transparent` companions—belong to SceneFX 0.2-era code.
Do not base a new port on them.

## What each compositor contributes

### SwayFX (current, strongest general reference)

- Clean per-output layer order with the optimized blur marker between shell
  bottom/background and normal windows.
- Per-container node order: blur, shadow, decorations, client content, dim.
- True inactive dim overlay using premultiplied color and matching corner radii.
- Decides cached-versus-live blur from possible overlap/animation state.
- Applies corner radii per buffer and avoids rounding subsurfaces.
- Updates layer-shell blur masks, corner radii, and shadows together.

### Mango (current, strongest animation/clipping reference)

- Explicit global layer enum: background, blur cache, bottom, tiled, maximized,
  top, special dim, special windows, fade-out, overlay, IM popup, block.
- Updates blur alpha/strength alongside animated client opacity.
- Carefully clips shadows at output edges and converts the window cutout to
  shadow-local coordinates after clipping.
- Uses explicit blur nodes for clients and layer surfaces and invalidates the
  cache when background layer surfaces change.
- Separates a monitor-wide special-mode dim layer from per-client opacity.

### mwc (historical reference only)

- Concise examples of selecting only the outermost buffer corners and excluding
  popups/subsurfaces.
- Clear border cutout and shadow cutout calculations.
- Uses SceneFX 0.2 per-buffer blur APIs, so its blur integration is obsolete.

### Archived dwl SceneFX patch (do not port)

- Confirms the same intended cache/layer/shadow structure.
- Is explicitly under `stale-patches`, pins old SceneFX commits, documents blur
  incompatibilities, and uses removed per-buffer blur APIs.

## Artifact-focused validation plan

First run with SceneFX's built-in diagnostics:

```sh
WLR_SCENE_DEBUG_DAMAGE=rerender    # control: artifacts gone => damage bug
WLR_SCENE_DEBUG_DAMAGE=highlight   # see which regions actually redraw
WLR_SCENE_DISABLE_VISIBILITY=1     # control: artifacts gone => opaque/culling bug
WLR_SCENE_DISABLE_DIRECT_SCANOUT=1 # force composition while testing effects
WLR_SCENE_HIGHLIGHT_TRANSPARENT_REGION=1
```

Test this matrix rather than only a single desktop screenshot:

1. Move a small opaque window immediately beside and across a blurred window.
2. Move a window across two outputs, including different scale and transform.
3. Use 90°, 180°, and 270° output transforms with a non-square blur mask.
4. Test scale 1, 1.25, 1.5, and 2 with one-pixel borders.
5. Toggle focus rapidly with dimming, opacity, blur, and shadow enabled.
6. Animate window position, size, opacity, and corner radius simultaneously.
7. Put a translucent popup and a subsurface partly outside the parent.
8. Change wallpaper/background while an optimized blurred window is visible.
9. Toggle fullscreen and direct-scanout eligibility.
10. Record each output through a screencast while dragging a window across the
    output boundary.
11. Force a full-damage region represented by multiple rectangles to ensure the
    coverage test takes the full-damage path.
12. Compare incremental damage output pixel-for-pixel against forced full
    rerender output. Any difference outside intentional time-based noise is a
    correctness bug.

For deterministic pixel comparisons, set blur noise to zero. Capture both modes,
then compute an absolute difference image. Bright seams indicate coordinate or
damage expansion errors; stale rectangles indicate cache invalidation; foreground
ghosts inside lower blurred windows indicate wrong z-order or missing saved-pixel
restoration; black rounded corners indicate bad opaque culling or an uninitialized
offscreen area.

## Source map

Current core paths:

- `sources/scenefx/types/scene/wlr_scene.c`: scene ordering, opaque regions,
  coordinate conversion, damage, render-list construction, and complete output
  frame order.
- `sources/scenefx/render/fx_renderer/fx_pass.c`: GL state, rounded texture/quad
  rendering, analytic shadows, ping-pong blur, optimized cache, and buffer copies.
- `sources/scenefx/render/fx_renderer/shaders/blur1.frag` and `blur2.frag`:
  dual-Kawase kernels.
- `sources/scenefx/render/fx_renderer/shaders/corner_alpha.frag`: rounded-corner
  signed-distance/coverage mask.
- `sources/scenefx/render/fx_renderer/shaders/box_shadow.frag`: analytic rounded
  shadow.
- `sources/scenefx/types/fx/blur_data.c`: sampling-extent and strength formulas.

Integration paths:

- `sources/swayfx/sway/tree/output.c`: output layer/cache placement.
- `sources/swayfx/sway/tree/container.c`: container scene structure and dim color.
- `sources/swayfx/sway/desktop/output.c`: per-frame buffer, blur, opacity, and
  corner configuration.
- `sources/swayfx/sway/desktop/transaction.c`: geometry, clip, dim, and blur
  sizing.
- `sources/mango/include/mango/common/server.h`: explicit global layer order.
- `sources/mango/src/manage/client.c`: window scene creation, shadow clipping,
  blur sizing, opacity, and corner updates.
- `sources/mango/src/animation/client.c`: coordinated effect animation.
- `sources/mango/src/manage/layer.c`: layer-surface blur and cache invalidation.
- `sources/mwc/src/rendering.c`: compact historical integration patterns.
- `sources/dwl-patches/stale-patches/scenefx/`: archived old-API patch.

Relevant upstream history to inspect with `git -C sources/scenefx show <commit>`:

- `3606f3d`: full blur damage must be tested by region coverage.
- `1d5ce45`: offscreen blur uses normal transform.
- `06fb6d8`: clip compensated damage to the current output.
- `51d9081`: current optimized rounded-corner shader structure.
- `bb223e3`: rounded opaque black nodes must not be over-culled.
- `b8a41b6`: corner coverage must include object opacity.
- `3e92db3`: transparency stencil must respect source box and transform.
- `c3813fe`: major blur damage/artifact correction.
- `be3eea1`, `bf8c9d6`, `f056261`: shadow damage, premultiplication, and offset
  fixes.

## Porting decision

If the target project already has a wlroots 0.20 scene graph, the lowest-risk
route is to integrate SceneFX 0.5 as a version-locked replacement and port the
SwayFX/Mango node structure. If the target has its own renderer, port the frame
algorithm and invariants above—not only the shaders. The shaders are the easy
part; stale-cache inputs, z-order sampling, mixed coordinate spaces, incomplete
damage, and incorrect opaque regions are what create screen-space artifacts.
