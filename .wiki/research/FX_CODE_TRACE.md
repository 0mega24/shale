# Exact SceneFX code trace and compositor integration details

This companion to `RENDERING_FX_IMPLEMENTATION_GUIDE.md` maps every effect to
the precise functions, state, ordering, and source locations in the pinned
trees. Descriptions marked **upstream behavior** report what the inspected code
does. Descriptions marked **port recommendation** resolve ambiguity or a known
quirk for a new renderer.

## 1. Version boundary

Current integrations:

- SwayFX uses `scenefx-0.5` and `wlroots-0.20` in
  [`sources/swayfx/meson.build:43`](../../../sources/swayfx/meson.build#L43).
- Mango uses `scenefx-0.5` and `wlroots-0.20` in
  [`sources/mango/meson.build:33`](../../../sources/mango/meson.build#L33).

Historical integrations:

- mwc requires SceneFX 0.2/wlroots 0.18 in
  [`sources/mwc/meson.build:69`](../../../sources/mwc/meson.build#L69).
- The dwl patch is explicitly archived under `stale-patches`, pins old SceneFX
  revisions, and uses removed buffer-level backdrop-blur calls.

The current API represents blur as its own scene node. If a source calls
`wlr_scene_buffer_set_backdrop_blur()`, it describes the old API and must be
translated, not copied.

## 2. Exact object model

SceneFX extends the scene-node type enum at
[`wlr_scene.h:66`](../../../sources/scenefx/include/scenefx/types/wlr_scene.h#L66):

```c
enum wlr_scene_node_type {
    WLR_SCENE_NODE_TREE,
    WLR_SCENE_NODE_RECT,
    WLR_SCENE_NODE_BUFFER,
    WLR_SCENE_NODE_SHADOW,
    WLR_SCENE_NODE_OPTIMIZED_BLUR,
    WLR_SCENE_NODE_BLUR,
};
```

### `wlr_scene_shadow`

Defined at [`wlr_scene.h:162`](../../../sources/scenefx/include/scenefx/types/wlr_scene.h#L162):

| Field | Exact meaning |
| --- | --- |
| `node` | Position is relative to the owning window/layer tree. |
| `width`, `height` | Total shader quad, including blur padding. |
| `corner_radius` | Radius of the shadow-generating rounded rectangle in output-scaled pixels at render time. |
| `color[4]` | Color forwarded to the shader. The current compositors prepare premultiplied values. |
| `blur_sigma` | Gaussian parameter; also used by compositors to size padding. |
| `clipped_region` | Rounded cutout, normally the window interior in shadow-local coordinates. |

### `wlr_scene_blur`

Defined at [`wlr_scene.h:172`](../../../sources/scenefx/include/scenefx/types/wlr_scene.h#L172):

| Field | Exact meaning |
| --- | --- |
| `width`, `height` | Destination/mask geometry of the backdrop effect. |
| `corners` | Four outer radii for the blur result. |
| `clipped_region` | Optional additional rounded cutout. |
| `strength` | Recalculates kernel size and post-effect intensity. It is not merely result opacity. |
| `alpha` | Alpha used when compositing the blur result. |
| `should_only_blur_bottom_layer` | Selects the optimized cache instead of the current output target. |
| `transparency_mask_source` | Linked main client buffer used to build an alpha stencil. |

### `wlr_scene_optimized_blur`

Defined at [`wlr_scene.h:188`](../../../sources/scenefx/include/scenefx/types/wlr_scene.h#L188):

| Field | Exact meaning |
| --- | --- |
| `width`, `height` | Output-local cache rectangle. |
| `dirty` | Whether traversal at this marker must rebuild both cached buffers. |

It is a cache-boundary node, not a visible blurred rectangle.

### `wlr_scene_buffer`

Effect-relevant fields begin at
[`wlr_scene.h:213`](../../../sources/scenefx/include/scenefx/types/wlr_scene.h#L213):

- `opacity`
- `filter_mode`
- normalized/render source `src_box`
- destination `dst_width`, `dst_height`
- buffer transform
- declared opaque region
- four SceneFX corner radii
- color transfer/primaries/encoding/range
- explicit synchronization timeline/point
- linked node used by a blur's mask reference

All setters eventually call `scene_node_update()`. Do not mutate these fields
directly in a port unless the caller deliberately handles damage itself.

### Global blur data

Defined at
[`blur_data.h:6`](../../../sources/scenefx/include/scenefx/types/fx/blur_data.h#L6):

```c
struct blur_data {
    int num_passes;
    float radius;
    float noise;
    float brightness;
    float contrast;
    float saturation;
};
```

Defaults from [`blur_data.c:3`](../../../sources/scenefx/types/fx/blur_data.c#L3) are
`passes=3`, `radius=5`, `noise=.02`, `brightness=.9`, `contrast=.9`, and
`saturation=1.1`.

The exact conservative kernel reach at
[`blur_data.c:25`](../../../sources/scenefx/types/fx/blur_data.c#L25) is:

```c
pow(2, num_passes + 1) * radius
```

At the defaults, SceneFX therefore expands by `2^4 * 5 = 80` buffer pixels.

## 3. Renderer startup and GL baseline

All current consumers replace the ordinary renderer creation call with:

```c
renderer = fx_renderer_create(backend);
```

References:

- SwayFX:
  [`server.c:278`](../../../sources/swayfx/sway/server.c#L278)
- Mango:
  [`main.c:438`](../../../sources/mango/src/main.c#L438)
- mwc:
  [`mwc.c:194`](../../../sources/mwc/src/mwc.c#L194)

Scene creation remains `wlr_scene_create()`, but it resolves to SceneFX's scene
implementation through its headers/library.

`fx_begin_buffer_pass()` at
[`fx_pass.c:1304`](../../../sources/scenefx/render/fx_renderer/fx_pass.c#L1304) establishes
the per-pass baseline:

1. Verify the GL context has not reset.
2. Materialize the target buffer's FBO.
3. Allocate and initialize `fx_gles_render_pass`.
4. Lock the target buffer and retain the explicit-sync timeline.
5. Set `fx_offscreen_buffers = NULL`, initialize empty blur padding, and set
   `has_blur = false`.
6. Build a projection for the buffer dimensions with
   `WL_OUTPUT_TRANSFORM_FLIPPED_180`. This reconciles wlroots/output coordinates
   with GL framebuffer orientation.
7. Bind the target FBO.
8. Set viewport to the whole buffer.
9. Set the normal premultiplied blend function:
   `glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA)`.
10. Disable scissor testing. SceneFX clips by generating triangles for every
    pixman damage rectangle rather than changing GL scissor per rectangle.

Any custom pass inserted into this renderer must restore that baseline before
returning.

## 4. The five per-output auxiliary buffers

`fx_render_pass_init_offscreen_buffers()` at
[`fx_pass.c:50`](../../../sources/scenefx/render/fx_renderer/fx_pass.c#L50) gets or creates
one `fx_offscreen_buffers` addon per output, then ensures five buffers match the
current output buffer dimensions:

| Buffer | Alpha allocation | Contents/lifetime |
| --- | --- | --- |
| `blur_saved_pixels_buffer` | false | Original padding pixels saved before partial blur redraw and restored after scene rendering. |
| `effects_buffer` | true | First ping-pong target for down/up sampling and post-effects. |
| `effects_buffer_swapped` | true | Second ping-pong target. |
| `optimized_blur_buffer` | false | Cached fully blurred content below the optimized marker. |
| `optimized_no_blur_buffer` | false | Cached unblurred content below the marker, used when strength is below one. |

The struct is at
[`fx_offscreen_buffers.h:9`](../../../sources/scenefx/include/scenefx/render/fx_renderer/fx_offscreen_buffers.h#L9).
The buffers are output addons and are released when the output is destroyed in
[`fx_offscreen_buffers.c:9`](../../../sources/scenefx/render/fx_renderer/fx_offscreen_buffers.c#L9).

Allocation details at
[`fx_framebuffer.c:62`](../../../sources/scenefx/render/fx_renderer/fx_framebuffer.c#L62):

1. Reuse only if width and height still match.
2. Query renderer-supported texture formats.
3. Select the DRM format corresponding to GLES `GL_RGBA` / `GL_UNSIGNED_BYTE`,
   with or without meaningful alpha.
4. Allocate through the output allocator.
5. Import the dma-buf as an EGL image.
6. Attach the EGL image to a GL renderbuffer and then `GL_COLOR_ATTACHMENT0`.
7. Allocate an output-sized `GL_STENCIL_INDEX8` renderbuffer and attach it.
8. Require `GL_FRAMEBUFFER_COMPLETE`.

**Port recommendation:** treat every resize, mode change, and format change as
invalidating all five buffers. SceneFX currently keys reuse on dimensions; a
renderer supporting dynamic output formats should include the format in that
cache key too.

## 5. Exact scene ordering mechanics

`scene_node_init()` appends a node to the tail of its parent's child list at
[`wlr_scene.c:97`](../../../sources/scenefx/types/scene/wlr_scene.c#L97).

`_scene_nodes_in_box()` traverses children with `wl_list_for_each_reverse` at
[`wlr_scene.c:238`](../../../sources/scenefx/types/scene/wlr_scene.c#L238), producing a
top-to-bottom render list. The actual render loop iterates that list from the end
to the start at
[`wlr_scene.c:3437`](../../../sources/scenefx/types/scene/wlr_scene.c#L3437), drawing
bottom-to-top.

Consequences:

- Later sibling in the child list means visually higher.
- A live blur samples the main output FBO at the moment its node is encountered.
- Every sibling below the blur is included.
- No sibling above the blur is included.
- Explicit placement calls are safer than depending on creation order.

## 6. Output-frame call trace

The public flow is:

```text
wlr_scene_output_commit()
  -> wlr_scene_output_needs_frame()
  -> wlr_scene_output_build_state()
  -> wlr_output_commit_state()
```

The substantive path begins at
[`wlr_scene.c:3076`](../../../sources/scenefx/types/scene/wlr_scene.c#L3076).

### Phase A: freeze output-space state

`wlr_scene_output_build_state()` snapshots:

- pending/current output transform;
- pending/current scale;
- pending/current resolution;
- output position in the global layout;
- transformed width/height;
- logical output rectangle.

A scale or transform change immediately damages the entire output.

### Phase B: visibility and render list

`construct_render_list_iterator()` begins at
[`wlr_scene.c:2614`](../../../sources/scenefx/types/scene/wlr_scene.c#L2614).

For every enabled leaf node intersecting the output logical rectangle, it stores:

```c
struct render_list_entry {
    struct wlr_scene_node *node;
    bool highlight_transparent_region;
    int x, y; // absolute scene-layout logical position
};
```

Special black-background culling is allowed only when the node is completely
opaque and has no rounded/cutout regions. The guards are at
[`wlr_scene.c:2594`](../../../sources/scenefx/types/scene/wlr_scene.c#L2594).

### Phase C: direct scanout

SceneFX attempts direct scanout only for one render-list entry, no output color
transform requiring composition, and no damage-highlight mode. In your own
renderer, add an explicit `effects_active == false` condition if effect-only
nodes are not represented in the render list.

### Phase D: acquire target and rotate damage

The function configures/acquires a swapchain buffer, begins the FX renderer
pass, then calls `wlr_damage_ring_rotate_buffer()` to compute repaint damage for
that particular aged buffer.

### Phase E: blur damage compensation

The code begins at
[`wlr_scene.c:3307`](../../../sources/scenefx/types/scene/wlr_scene.c#L3307).

Exact order:

1. Initialize the five FX buffers.
2. Copy current render damage to `original_damage`.
3. Construct the exact whole-output rectangle from the acquired buffer size.
4. Test `pixman_region32_contains_rectangle(...) == PIXMAN_REGION_IN`.
5. Walk the top-to-bottom render list.
6. For each blur node that requires expansion, call `apply_blur_region()`.
7. If full damage is already present, only set `has_blur` and stop compensating.
8. Otherwise calculate saved padding, union it into render damage, clamp it to
   output bounds, and copy the old pixels from target to saved-pixel buffer.

`should_blur_node_extend_damage()` at
[`wlr_scene.c:2873`](../../../sources/scenefx/types/scene/wlr_scene.c#L2873) skips:

- a full-strength blur that only samples the already complete optimized cache;
- a clean optimized marker;
- non-blur nodes;
- disabled blur parameters.

For blur strength below one, it reduces the effective kernel before calculating
the expansion.

`apply_blur_region()` at
[`wlr_scene.c:2904`](../../../sources/scenefx/types/scene/wlr_scene.c#L2904) performs:

```text
node->visible                            [scene logical]
  - scene_output position               [output logical]
  -> scale outward
  -> inverse output transform           [output buffer]

expanded_original = expand(original_damage, sample_extent)
affected = expanded_original ∩ node_visible ∩ output_bounds

render_damage |= affected
output_state.damage |= affected
padding |= expand(affected, sample_extent)
```

The caller later computes:

```text
saved_padding = (padding - render_damage) ∩ output_bounds
render_damage = (render_damage ∪ saved_padding) ∩ output_bounds
```

It then copies `saved_padding` from the current output target before drawing.

### Phase F: opaque background clear

SceneFX starts with the compensated render damage, subtracts opaque visible
regions from all higher nodes, expands once for fractional scale, intersects
again with damage, and paints the result opaque black. This guarantees defined
pixels wherever rounded corners or transparent content expose the background.

### Phase G: leaf rendering

`scene_entry_render()` at
[`wlr_scene.c:1965`](../../../sources/scenefx/types/scene/wlr_scene.c#L1965) does, for each
leaf:

1. Start from the node's precomputed visible region.
2. Translate it from layout to current-output logical coordinates.
3. scale/transform to output-buffer coordinates, rounding damage outward.
4. Intersect with compensated render damage.
5. Convert the node box using edge-consistent scale and inverse output transform.
6. Dispatch by node type.

Dispatch is exactly:

| Node | Render call |
| --- | --- |
| Rectangle, no outer radii | `fx_render_pass_add_rect()` |
| Rectangle, rounded | `fx_render_pass_add_rounded_rect()` |
| Buffer | `fx_render_pass_add_texture()` |
| Shadow | `fx_render_pass_add_box_shadow()` |
| Optimized marker | `fx_render_pass_add_optimized_blur()` if dirty |
| Blur | `fx_render_pass_add_blur()` |

### Phase H: finish

After all scene leaves:

1. Draw optional damage debug overlay.
2. Draw software cursors.
3. Copy saved padding from the saved-pixel FBO back to the output target using
   replace blending.
4. Submit the render pass.
5. On submit failure, damage the whole ring because target contents are not
   trustworthy.
6. Attach the target and explicit-sync fence to output state.

## 7. Coordinate conversion, exactly

Regions use `logical_to_buffer_coords()` at
[`wlr_scene.c:439`](../../../sources/scenefx/types/scene/wlr_scene.c#L439):

```c
transform = wlr_output_transform_invert(data->transform);
wlr_region_scale(region, region, data->scale);
if (round_up && floor(scale) != scale)
    wlr_region_expand(region, region, 1);
wlr_region_transform(region, region, transform,
                     transformed_width, transformed_height);
```

Boxes use `transform_output_box()` at
[`wlr_scene.c:465`](../../../sources/scenefx/types/scene/wlr_scene.c#L465). Width and
height are calculated as:

```c
round((offset + length) * scale) - round(offset * scale)
```

This is important. `round(length * scale)` alone can disagree with adjacent
boxes and create one-pixel gaps.

Corner identities are transformed by the composed node/output transform before
their radii are scaled.

## 8. Live backdrop blur, exact renderer trace

`fx_render_pass_add_blur()` begins at
[`fx_pass.c:1100`](../../../sources/scenefx/render/fx_renderer/fx_pass.c#L1100).

### Buffer selection

```text
if use_optimized_blur && strength == 1:
    source = optimized_blur_buffer
else if use_optimized_blur && strength < 1:
    source = optimized_no_blur_buffer
    run get_main_buffer_blur(source, reduced strength)
else:
    source = current output target
    run get_main_buffer_blur(source, requested strength)
```

This distinction matters during opacity/fade animation. Alpha-blending a full
blur at 50% is not visually equivalent to a half-sized blur kernel.

### Kernel-strength conversion

`blur_data_apply_strength()` at
[`blur_data.c:41`](../../../sources/scenefx/types/fx/blur_data.c#L41):

- strength `>= 1`: keep kernel, fully apply post-effects;
- strength `<= 0`: zero passes/radius and reset post-effects toward identity;
- otherwise:
  - `new_size = full_sample_extent * strength`;
  - choose passes from `ceil(log2(new_size / original_radius))`, clamped;
  - choose radius from `new_size / 2^(passes+1)`, clamped;
  - linearly interpolate brightness/contrast/saturation from 1 and noise from 0.

### Blur-region setup

`get_main_buffer_blur()` at
[`fx_pass.c:978`](../../../sources/scenefx/render/fx_renderer/fx_pass.c#L978):

1. Force `transform = WL_OUTPUT_TRANSFORM_NORMAL` because the sampled FBO is
   already output-oriented.
2. Copy the incoming damage clip.
3. Expand by the effective total sample extent.
4. Intersect with buffer bounds.
5. Set full-buffer source and destination boxes.
6. Use bilinear filtering.
7. Use a separate scaled-damage pixman region for every pyramid level.

### Downsample/upsample sequence

```c
for (i = 0; i < passes; ++i) {
    scaled_damage = scale(damage, 1.0 / (1 << (i + 1)));
    render_blur_segments(..., blur1_shader);
}

for (i = passes - 1; i >= 0; --i) {
    scaled_damage = scale(damage, 1.0 / (1 << i));
    render_blur_segments(..., blur2_shader);
}
```

`render_blur_segments()` at
[`fx_pass.c:834`](../../../sources/scenefx/render/fx_renderer/fx_pass.c#L834):

- binds the ping-pong destination different from `current_buffer`;
- creates a texture view of `current_buffer`;
- disables blending and stencil;
- uses bilinear min/mag filtering;
- draws only the scaled damage rectangles;
- destroys the temporary texture view;
- swaps `current_buffer`.

### Exact downsample shader

[`blur1.frag`](../../../sources/scenefx/render/fx_renderer/shaders/blur1.frag) doubles the
interpolated texture coordinate and weights five taps:

```text
center * 4
four diagonal taps * 1 each
divide by 8
```

For this pass:

```text
halfpixel = (0.5 / (texture_width / 2),
             0.5 / (texture_height / 2))
```

### Exact upsample shader

[`blur2.frag`](../../../sources/scenefx/render/fx_renderer/shaders/blur2.frag) halves the
interpolated coordinate and weights eight taps:

```text
four axial taps * 1
four diagonal taps * 2
divide by 12
```

For this pass:

```text
halfpixel = (0.5 / (texture_width * 2),
             0.5 / (texture_height * 2))
```

Both shaders multiply offsets by configured radius.

### Color/noise post-pass

After spatial blur, `render_blur_effects()` applies, in shader multiplication
order:

```glsl
brightnessMatrix() * contrastMatrix() * saturationMatrix() * color
```

It then adds coordinate-hashed noise to RGB. Because noise varies by texture
coordinate, disable it for incremental-versus-full-render image comparisons.

### Transparency mask/stencil

If `ignore_transparent` and a mask texture exist:

1. Clear stencil to zero and enable stencil testing.
2. Set stencil replace with reference 1.
3. Disable color writes.
4. Render the mask texture with its source box and client transform, setting
   `discard_transparent=true`.
5. Re-enable color writes.
6. Accept only stencil value 1.
7. Draw the blurred output-sized texture through the blur's geometry/corners.
8. Clear and disable stencil.

The current shader discards only fragments whose resulting alpha is exactly
zero. **Port recommendation:** if client buffers contain compression/filtering
fringes, use a small configurable threshold or preserve exact client alpha
semantics deliberately; do not introduce a threshold accidentally.

## 9. Optimized blur cache, exact trace

When traversal encounters a dirty optimized marker,
`fx_render_pass_add_optimized_blur()` at
[`fx_pass.c:1180`](../../../sources/scenefx/render/fx_renderer/fx_pass.c#L1180):

1. Build a clip rectangle equal to the marker's transformed destination box.
2. Blur the current main output buffer through the ordinary pyramid path.
3. Copy that blurred result into `optimized_blur_buffer` for the marker clip.
4. Copy the current unblurred main output buffer into
   `optimized_no_blur_buffer` for the same clip.
5. Return success; scene code clears `dirty` only on success.

When dirty, the marker also resets visibility beneath it to the update region at
[`wlr_scene.c:689`](../../../sources/scenefx/types/scene/wlr_scene.c#L689). This prevents
opaque nodes above/beside the cache boundary from culling inputs needed to
rebuild it.

Every global blur parameter setter calls
`mark_all_optimized_blur_nodes_dirty()` before scene update at
[`wlr_scene.c:1210`](../../../sources/scenefx/types/scene/wlr_scene.c#L1210).

## 10. Rounded corners, exact CPU and shader behavior

### CPU opaque-region correction

`scene_node_opaque_region()` at
[`wlr_scene.c:323`](../../../sources/scenefx/types/scene/wlr_scene.c#L323):

- an object is opaque only when alpha/opacity permits it;
- for every nonzero radius, subtract the entire radius-by-radius corner square
  from the CPU opaque region;
- for a rectangle cutout, subtract its entire box;
- shadows and both blur node types are always transparent to culling.

Subtracting the square is deliberately conservative. The shader draws part of
that square, but treating it as transparent ensures the background needed around
the arc is never culled.

### Fragment coverage

[`corner_alpha.frag`](../../../sources/scenefx/render/fx_renderer/shaders/corner_alpha.frag)
uses this rounded signed-distance primitive:

```glsl
min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - radius
```

It:

1. Converts `gl_FragCoord` to box-relative position.
2. Rejects/outside-handles positions beyond the box.
3. Checks whether the fragment is in any active corner square.
4. Builds four corner-local distance coordinates.
5. Takes the maximum applicable distance.
6. Converts distance to one-pixel antialiased coverage with
   `smoothstep(0, 1, distance)`.
7. Returns inside coverage or reversed cutout coverage.

Texture rendering at
[`tex.frag`](../../../sources/scenefx/render/fx_renderer/shaders/tex.frag) computes:

```glsl
sample_texture() * object_alpha * outer_corner_alpha * cutout_corner_alpha
```

Current pixel-center adjustments are:

- texture outer mask: `size - 0.5`, `position + 0.25`;
- texture cutout: `size - 1.0`, `position + 0.5`;
- rounded solid outer/cutout: `size - 1.0`, `position + 0.5`.

These constants are coupled to SceneFX's flipped-180 projection and pixel
coordinate convention.

### Per-buffer selection

SwayFX at
[`desktop/output.c:313`](../../../sources/swayfx/sway/desktop/output.c#L313):

- clears stale corners when no owning container exists;
- skips arbitrary non-surface/non-snapshot buffers;
- gives a main surface bottom corners only when it sits below a titlebar;
- gives it all corners when there is no titlebar;
- returns before sizing/altering a subsurface.

Mango at
[`animation/client.c:254`](../../../sources/mango/src/animation/client.c#L254) similarly
skips popups and updates outer radii based on the client state.

Older mwc has a compact position-based selection at
[`rendering.c:75`](../../../sources/mwc/src/rendering.c#L75): it compares each main
surface buffer's local coordinates and dimensions with the toplevel geometry and
sets only corners the buffer actually touches. The concept is useful; translate
its old enum/API to four radii.

## 11. Shadows, exact behavior

### SwayFX geometry

At [`transaction.c:536`](../../../sources/swayfx/sway/desktop/transaction.c#L536):

```c
shadow.width  = window_width  + 2 * sigma;
shadow.height = window_height + 2 * sigma;
shadow.x = offset_x - sigma;
shadow.y = offset_y - sigma;

cutout.x = sigma - offset_x; // == -shadow.x
cutout.y = sigma - offset_y; // == -shadow.y
cutout.width = window_width;
cutout.height = window_height;
```

Its outer radius is content radius plus border thickness. The cutout corners use
that same outer radius.

Layer surfaces use the same construction at
[`layer_shell.c:96`](../../../sources/swayfx/sway/desktop/layer_shell.c#L96).

### Mango geometry and output clipping

At [`animation/client.c:310`](../../../sources/mango/src/animation/client.c#L310):

1. Calculate client-local client box.
2. Calculate client-local shadow box using spread, border, and offsets.
3. Intersect the two.
4. Translate the intersection by negative shadow origin to make it shadow-local.
5. Calculate how much the absolute shadow exceeds each monitor edge.
6. Clamp those four clip amounts to shadow dimensions.
7. Move and shrink the shadow node.
8. Subtract left/top clipping from the already shadow-local cutout origin.
9. Set size and rounded cutout.

This is the more complete reference for windows moving partly outside an output.

### Shader and GL state

`fx_render_pass_add_box_shadow()` at
[`fx_pass.c:770`](../../../sources/scenefx/render/fx_renderer/fx_pass.c#L770):

1. Intersect render quad with damage clip.
2. Subtract/coarsely clip the window cutout.
3. Enable blending.
4. Temporarily set `GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA`.
5. Run the analytic rounded-box shadow shader.
6. Restore `GL_ONE, GL_ONE_MINUS_SRC_ALPHA`.

[`box_shadow.frag`](../../../sources/scenefx/render/fx_renderer/shaders/box_shadow.frag)
approximates a Gaussian integral:

- `roundedBoxShadowX()` analytically integrates in X using an approximate error
  function;
- `roundedBoxShadow()` samples four points along Y within `±3 sigma`;
- the shader uses `blur_sigma * 0.5` as the Gaussian sigma passed to the helper;
- the rounded cutout coverage removes the interior.

**Port recommendation:** choose one color convention and make shader output and
blend function agree. For premultiplied output use
`GL_ONE, GL_ONE_MINUS_SRC_ALPHA` and multiply RGB by computed coverage in the
shader. For straight output use `GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA` and keep
RGB straight. SceneFX's current compositor helpers premultiply colors while the
shadow pass temporarily selects straight-alpha blending, so this is an area to
verify with colored semi-transparent shadows instead of copying blindly.

## 12. True inactive dim, exact SwayFX trace

SwayFX creates `dim_rect` in the container's border tree after its border
rectangles at
[`tree/container.c:91`](../../../sources/swayfx/sway/tree/container.c#L91), and sets
`accepts_input=false`.

Geometry update at
[`transaction.c:688`](../../../sources/swayfx/sway/desktop/transaction.c#L688):

```c
position = (border_left, border_top);
size = (content_width, content_height);
corners = titlebar_present ? bottom_only(radius) : all(radius);
```

Color update at
[`tree/container.c:300`](../../../sources/swayfx/sway/tree/container.c#L300):

1. Choose normal inactive color.
2. Replace it with urgent inactive color when urgent.
3. Treat both directly focused and parent-focused containers as focused.
4. Use zero opacity when focused, otherwise the per-container dim amount.
5. Premultiply with:

```c
out.r = color.r * color.a * dim;
out.g = color.g * color.a * dim;
out.b = color.b * color.a * dim;
out.a = color.a * dim;
```

Because the node is above the reparented client content in the border tree, this
darkens content without revealing lower windows. This is the correct pattern for
“dim inactive,” distinct from opacity.

## 13. Opacity/focus fade, exact Mango trace

Mango's `client_set_opacity()` at
[`manage/client.c:2435`](../../../sources/mango/src/manage/client.c#L2435) clamps to
`[0,1]` and applies `wlr_scene_buffer_set_opacity()` to every buffer under the
client scene surface.

Focus animation at
[`animation/client.c:1576`](../../../sources/mango/src/animation/client.c#L1576):

- stores initial and target opacity/color;
- advances them with the configured easing curve and duration;
- applies current opacity to all client buffers;
- during opening/fade-in, also sets both blur strength and blur alpha from the
  animated value;
- snaps exactly to configured focused/unfocused opacity at completion.

CPU visibility correctly treats a buffer with opacity below one as non-opaque in
[`wlr_scene.c:323`](../../../sources/scenefx/types/scene/wlr_scene.c#L323).

**Port recommendation:** decide explicitly whether focus is dimming or opacity.
Do not combine a black dim overlay and reduced buffer opacity unless the desired
look intentionally includes both darkening and lower-window reveal.

## 14. Current SwayFX integration, function by function

### Output layers

Created bottom-to-top at
[`tree/output.c:110`](../../../sources/swayfx/sway/tree/output.c#L110):

```text
shell_background
shell_bottom
optimized blur marker
tiling
fullscreen
shell_top
shell_overlay
session_lock
```

The marker size is synchronized to output size in
[`tree/arrange.c:339`](../../../sources/swayfx/sway/tree/arrange.c#L339).

### Container nodes

Created at [`tree/container.c:67`](../../../sources/swayfx/sway/tree/container.c#L67):

```text
container tree
├── blur                 [created first/bottom]
├── shadow
├── titlebar tree
└── border tree
    ├── content tree
    ├── border rectangles
    └── dim rectangle    [created last/top within border tree]
```

This means SwayFX's literal render order is blur, shadow, title/decorations,
client content/borders, then dim over the content area. The shadow interior is
cut out, so it does not contaminate the blur area in ordinary geometry.

### Per-output frame configuration

`output_configure_scene()` at
[`desktop/output.c:247`](../../../sources/swayfx/sway/desktop/output.c#L247) recursively
walks the current scene before rendering and:

- accumulates animated container/workspace opacity;
- applies alpha-modifier protocol multiplier;
- selects bilinear filtering for downscaling;
- sets buffer opacity;
- computes per-buffer corners;
- excludes subsurfaces;
- sizes main content buffers;
- enables/disables blur;
- selects cached blur when xray is requested or overlap is impossible;
- applies animation opacity as blur strength;
- gives blur the same bottom-only/all-corner shape as content.

### Cache invalidation

SwayFX dirties the optimized marker when background or bottom layer surfaces
commit or are destroyed at
[`layer_shell.c:304`](../../../sources/swayfx/sway/desktop/layer_shell.c#L304) and
[`layer_shell.c:338`](../../../sources/swayfx/sway/desktop/layer_shell.c#L338), and after
output configuration rearranges geometry at
[`config/output.c:1079`](../../../sources/swayfx/sway/config/output.c#L1079).

## 15. Current Mango integration, function by function

### Global layers

The exact bottom-to-top enum at
[`server.h:15`](../../../sources/mango/include/mango/common/server.h#L15):

```text
background
optimized blur marker
bottom
tiled
maximized
top
special-mode dim
special tiled
special maximized
special top
fade-out snapshots
overlay
input-method popup
block/lock
```

Trees are created in enum order at
[`main.c:431`](../../../sources/mango/src/main.c#L431).

### Per-window nodes

At [`manage/client.c:1942`](../../../sources/mango/src/manage/client.c#L1942), Mango
creates/places border, shadow, blur, and capture shield. Repeated
`lower_to_bottom()` calls leave shadow below blur and blur below border/client,
which is the clearest recommended order for a new port.

### Blur

- Per-client blur is resized/positioned in
  [`animation/client.c:510`](../../../sources/mango/src/animation/client.c#L510).
- Main buffers receive matching corners in
  [`animation/client.c:254`](../../../sources/mango/src/animation/client.c#L254).
- Optimized-versus-live selection occurs at
  [`manage/client.c:2413`](../../../sources/mango/src/manage/client.c#L2413).
- Layer surfaces use the surface buffer as transparency mask and choose cache
  mode at [`manage/layer.c:134`](../../../sources/mango/src/manage/layer.c#L134).
- Background layer changes dirty the monitor cache at
  [`manage/layer.c:154`](../../../sources/mango/src/manage/layer.c#L154).

### Special dim

Mango's “special” dim is monitor-wide, not per-window. It creates a black-alpha
rect in the dedicated layer at
[`manage/monitor.c:768`](../../../sources/mango/src/manage/monitor.c#L768), sizes and
positions it to the monitor, and enables it only when special content is active
at [`manage/monitor.c:129`](../../../sources/mango/src/manage/monitor.c#L129).

## 16. mwc and dwl: exact translation notes

### mwc

Useful concepts in [`mwc/src/rendering.c`](../../../sources/mwc/src/rendering.c):

- Border is one outer rounded rectangle with a rounded content cutout.
- Shadow is expanded/offset and receives a shadow-local content cutout.
- Popups are excluded from rounding/blur.
- Only outermost surface buffers receive corner flags.
- Focus changes apply active/inactive opacity to all surface buffers.
- The optimized marker sits immediately above the background tree.

Required translations:

```text
OLD: set backdrop blur on each main scene buffer
NEW: one wlr_scene_blur sibling below the client scene tree

OLD: corner radius + enum corner flags
NEW: struct fx_corner_radii with four values

OLD: wlr_scene_set_blur_data(scene, struct blur_data)
NEW: wlr_scene_set_blur_data(scene, passes, radius,
                             noise, brightness, contrast, saturation)
```

### Archived dwl patch

Do not use as a base. Its own README notes revision-specific limitations and it
uses the same removed buffer-level blur calls. Its useful architectural clues
are limited to placing an optimized marker above the background, lowering a
shadow below content, and updating focus opacity/radius/shadow state together.

## 17. A complete port-side state split

Use separate CPU records rather than a loose collection of flags:

```c
struct FxOutputState {
    struct wlr_scene_optimized_blur *background_cache_node;
    struct FxOffscreenBuffers buffers;
    struct blur_data blur;
    bool cache_dirty;
    int buffer_width, buffer_height;
    enum wl_output_transform transform;
    float scale;
};

struct FxWindowState {
    struct wlr_scene_tree *tree;
    struct wlr_scene_shadow *shadow;
    struct wlr_scene_blur *blur;
    struct wlr_scene_tree *decoration_tree;
    struct wlr_scene_tree *client_tree;
    struct wlr_scene_rect *dim;

    struct fx_corner_radii outer_radii;
    struct fx_corner_radii inner_radii;
    struct clipped_region shadow_cutout;

    float content_opacity;
    float dim_amount;
    float blur_strength;
    float blur_alpha;
    bool use_background_cache;
    bool mask_blur_by_client_alpha;
};
```

Update order after any window state/geometry change:

```text
1. Resolve final animated outer window box.
2. Resolve borders/titlebar and final content box.
3. Clamp/derive outer and inner corner radii.
4. Position/size client tree and update its clip.
5. Select corners for only main outer-touching buffers.
6. Apply content opacity to all client buffers.
7. Position/size blur to content box.
8. Apply blur corners, strength, alpha, cache mode, and optional mask source.
9. Build shadow expanded box, output clipping, and shadow-local rounded cutout.
10. Position/size dim overlay and apply premultiplied focus/urgent color.
11. Enable/disable nodes for fullscreen, CSD, policy, and zero-sized geometry.
12. Let scene setters damage old/new results; dirty background cache when a
    lower-cache input changed.
```

## 18. Symptom-to-cause table

| Symptom | Most likely exact cause |
| --- | --- |
| Foreground window ghosts inside a lower blurred window | Blur sampled the finished screen or saved padding was not restored after partial damage. |
| Stale rectangle beside a moving window | Damage was not expanded by total kernel reach, or expanded only in renderer damage and not output-state damage. |
| Wallpaper blur fails to update | Optimized marker was not dirtied when a lower-layer surface committed. |
| Wallpaper appears instead of windows behind blur | Cached/xray mode was used where live-stack blur was intended. |
| Blur wrong on rotated output | Client/output transform leaked into output-oriented offscreen passes. |
| Crash/disconnect when screen-recording across monitors | Compensated backend damage contains negative/out-of-output rectangles. |
| Black corners | Rounded corner square was treated opaque during culling, or offscreen pixels were undefined. |
| One-pixel edge seam at fractional scale | Width/height scaled independently instead of scaling both edges; damage was not rounded outward. |
| Popup has punched-out corners | Corner mask was applied indiscriminately to popups/subsurfaces. |
| Dimmed window reveals content underneath | Opacity was used instead of an overlay dim rectangle. |
| Blur rectangle remains after fade | Client opacity changed without coordinating blur strength/alpha and node enable state. |
| Shadow visible through transparent client | Window interior was not removed with a shadow-local cutout. |
| Later draws have dark/incorrect alpha | Shadow or stencil pass leaked blend/color-mask/stencil state. |
| Optimized blur contains missing lower objects | Visibility culling was not reset while rebuilding a dirty cache marker. |
| Sparse full-output damage still artifacts | Full damage was inferred from extents instead of exact region coverage. |

## 19. Known source quirks worth auditing before a literal fork

The pinned SceneFX main branch is active, pre-1.0 code. During this trace, these
areas stood out for explicit verification in a downstream port:

- Shadow input premultiplication versus the shadow pass's temporary
  straight-alpha blend function.
- Exact-zero alpha comparison in transparency-mask discard.
- Offscreen cache reuse checks dimensions but not an independently tracked
  pixel-format identity.
- Single-pixel scene buffers take a base rectangle fast path and carry a TODO
  for rounded/blur behavior in `scene_entry_render()`.
- The source retains a “TODO: REMOVE STENCILING” comment although stencil is
  still the current transparency-mask mechanism.
- SceneFX's README explicitly says the API is not yet stable for general
  compositor consumption.

These do not invalidate the pipeline. They identify the places where “copy the
current code” and “design a durable rendering subsystem” are not automatically
the same decision.
