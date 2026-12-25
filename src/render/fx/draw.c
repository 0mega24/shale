// SPDX-License-Identifier: BSD-2-Clause AND MIT
/* The shaders, and what goes into them. The formulas of the corners, the shadow and the blur are
 * those of SceneFX (LICENSE). All positions are pixels of the screen: gl_FragCoord is not used,
 * because NVIDIA gives it 16 bits in a shader that asks for less than highp anywhere. */
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <wlr/render/gles2.h>
#include <wlr/types/wlr_gamma_control_v1.h>
#include <wlr/render/pass.h>
#include <wlr/util/region.h>
#include <wlr/util/transform.h>

#include "base/geometry.h"
#include "render/fx/fx.h"
#include "shale.h"

static const char vertex_source[] =
    "attribute vec2 at;\n"
    "uniform vec4 target;\n" /* x, y, width, height */
    "varying highp vec2 varying_at;\n"
    "void main() {\n"
    "	varying_at = at;\n"
    "	gl_Position = vec4((at - target.xy) / target.zw * 2.0 - 1.0, 0.0, 1.0);\n"
    "}\n";

static const char common_source[] =
    "precision highp float;\n"
    "varying highp vec2 varying_at;\n"
    "vec2 pixel() { return floor(varying_at) + 0.5; }\n"
    /* How far a point lies outside of a box with round corners, near an edge of it: from 0 to 1
     * is the soft edge. Boxes are left, top, right, bottom; radii are clockwise. */
    "float beyond(vec2 at, vec4 box, vec4 radii, float inset) {\n"
    "	vec2 edge = min(at - box.xy, box.zw - at);\n"
    "	if (min(edge.x, edge.y) < 0.499) return 1.0;\n"
    "	bool left = at.x * 2.0 < box.x + box.z, top = at.y * 2.0 < box.y + box.w;\n"
    "	float radius = top ? (left ? radii.x : radii.y) : (left ? radii.w : radii.z);\n"
    "	if (radius <= 0.0) return 0.0;\n"
    "	return length(max(radius + inset - edge, 0.0)) - radius;\n"
    "}\n"
    "float inside(float far) { return 1.0 - smoothstep(0.0, 1.0, far); }\n"
    /* framed is the alpha of a border that will lie over the rest of this pixel. It lets through
     * less of what is below it, so with this much more both have their share in the end. */
    "uniform float framed;\n"
    "float share(float cover) { return cover / max(1.0 - framed * (1.0 - cover), 0.001); }\n"
    "uniform vec4 color, box, radii, hole, hole_radii;\n";

static const char rect_source[] =
    "#ifdef GRADIENT\n"
    "uniform vec4 colors[8];\n"
    "uniform vec3 along;\n" /* for a pixel, how many colors it is behind the first one */
    "vec4 paint() {\n"
    "	float place = dot(along, vec3(pixel(), 1.0));\n"
    "	vec4 found = colors[0];\n"
    "	for (int i = 1; i < 8; i++) {\n"
    "		found = mix(found, colors[i], clamp(place - float(i - 1), 0.0, 1.0));\n"
    "	}\n"
    "	return found;\n"
    "}\n"
    "#else\n"
    "vec4 paint() { return color; }\n"
    "#endif\n"
    "void main() {\n"
    "	float cover = inside(beyond(pixel(), box, radii, 0.5));\n"
    "	cover *= 1.0 - inside(beyond(pixel(), hole, hole_radii, 0.5));\n"
    "	gl_FragColor = paint() * cover;\n"
    "}\n";

/* https://madebyevan.com/shaders/fast-rounded-rectangle-shadows/ */
static const char shadow_source[] =
    "uniform float sigma, radius;\n"
    "float gaussian(float x, float s) {\n"
    "	return exp(-(x * x) / (2.0 * s * s)) / (sqrt(2.0 * 3.141592653589793) * s);\n"
    "}\n"
    "vec2 erf(vec2 x) {\n"
    "	vec2 s = sign(x), a = abs(x);\n"
    "	x = 1.0 + (0.278393 + (0.230389 + 0.078108 * (a * a)) * a) * a;\n"
    "	x *= x;\n"
    "	return s - s / (x * x);\n"
    "}\n"
    "float row(float x, float y, float s, float extent, vec2 size) {\n"
    "	float delta = min(size.y - radius - abs(y), 0.0);\n"
    "	float curved = size.x - radius + sqrt(max(0.0, radius * radius - delta * delta));\n"
    "	vec2 edges = clamp(x + vec2(-curved, curved), -extent, extent);\n"
    "	vec2 integral = 0.5 + 0.5 * erf(edges * (sqrt(0.5) / s));\n"
    "	return integral.y - integral.x;\n"
    "}\n"
    "float shadow(vec2 lower, vec2 upper, vec2 at, float s) {\n"
    "	vec2 size = (upper - lower) * 0.5;\n"
    "	at -= (lower + upper) * 0.5;\n"
    "	float extent = s * 2.0, low = at.y - size.y, high = at.y + size.y;\n"
    "	float start = clamp(-extent, low, high), end = clamp(extent, low, high);\n"
    "	float part = (end - start) / 4.0, y = start + part * 0.5, sum = 0.0;\n"
    "	for (int i = 0; i < 4; i++) {\n"
    "		sum += row(at.x, at.y - y, s, extent, size) * gaussian(y, s) * part;\n"
    "		y += part;\n"
    "	}\n"
    "	return sum / (0.954644 * 0.963166);\n" /* what the ends that are left out had */
    "}\n"
    "void main() {\n"
    "	float cover = shadow(box.xy + sigma, box.zw - sigma, pixel(), sigma * 0.5);\n"
    "	float far = beyond(pixel(), hole, hole_radii, framed > 0.0 ? 0.5 : 0.75);\n"
    "	cover *= share(1.0 - inside(far));\n"
    /* Only this color is not multiplied by its alpha yet. */
    "	gl_FragColor = vec4(color.rgb, 1.0) * color.a * cover;\n"
    "}\n";

/* A picture in a box with round corners. from_x and from_y give the place in the texture for a
 * pixel. area: where the picture has pixels; beside it the last one goes on. */
static const char picture_source[] =
    "#ifdef EXTERNAL\n"
    "uniform samplerExternalOES picture;\n"
    "#else\n"
    "uniform sampler2D picture;\n"
    "#endif\n"
    "#ifdef MASK_EXTERNAL\n"
    "uniform samplerExternalOES mask;\n"
    "#else\n"
    "uniform sampler2D mask;\n"
    "#endif\n"
    "uniform vec3 from_x, from_y, mask_x, mask_y;\n"
    "uniform vec4 area;\n"
    "uniform float alpha, solid;\n"
    "#ifdef LIGHT\n"
    /* From PQ (SMPTE ST 2084), and from the primaries of BT.2020 (BT.2087), to what the desktop is
     * drawn in: gamma 2.2 and the primaries of sRGB. Brighter than white is above 1, and a color
     * that sRGB does not have is below 0. */
    "uniform float white;\n"
    "uniform bool pq, wide;\n"
    "vec3 seen(vec3 signal) {\n"
    "	vec3 light = pow(max(signal, 0.0), vec3(2.2));\n"
    "	if (pq) {\n"
    "		vec3 part = pow(clamp(signal, 0.0, 1.0), vec3(1.0 / 78.84375));\n"
    "		part = max(part - 0.8359375, 0.0) / (18.8515625 - 18.6875 * part);\n"
    "		light = pow(part, vec3(1.0 / 0.1593017578125)) / white;\n"
    "	}\n"
    "	if (wide) {\n"
    "		light = mat3(1.6605, -0.1246, -0.0182, -0.5876, 1.1329, -0.1006,\n"
    "			     -0.0728, -0.0083, 1.1187) * light;\n"
    "	}\n"
    "	return sign(light) * pow(abs(light), vec3(1.0 / 2.2));\n"
    "}\n"
    "#endif\n"
    "void main() {\n"
    "	vec2 at = pixel();\n"
    "#ifdef MASK\n"
    "	vec3 on = vec3(at, 1.0);\n"
    "	if (texture2D(mask, vec2(dot(mask_x, on), dot(mask_y, on))).a <= 0.0) discard;\n"
    "#endif\n"
    "	float cover = share(inside(beyond(at, box, radii, framed > 0.0 ? 0.5 : 0.25)));\n"
    "	vec3 from = vec3(clamp(at, area.xy + 0.5, area.zw - 0.5), 1.0);\n"
    "	vec4 found = texture2D(picture, vec2(dot(from_x, from), dot(from_y, from)));\n"
    "	found.a = max(found.a, solid);\n"
    "#ifdef LIGHT\n"
    "	found.rgb = seen(found.rgb / max(found.a, 0.001)) * found.a;\n"
    "#endif\n"
    "	gl_FragColor = found * alpha * cover;\n"
    "}\n";

/* The blur goes down to a half, a quarter ... of the screen and up again: the dual filter of
 * Marius Bjørge (Bandwidth-Efficient Rendering, ARM, SIGGRAPH 2015). */
static const char blur_common_source[] =
    "uniform sampler2D picture;\n"
    "uniform vec4 area;\n" /* of the texture: x, y, width, height */
    "uniform float radius;\n"
    "vec4 look(vec2 at) {\n"
    "	return texture2D(picture, clamp(at - area.xy, vec2(0.5), area.zw - 0.5) / area.zw);\n"
    "}\n";

static const char down_source[] =
    "void main() {\n"
    "	vec2 at = pixel() * 2.0, off = vec2(radius, -radius);\n"
    "	gl_FragColor = (look(at) * 4.0 + look(at + off.xx) + look(at + off.yy) +\n"
    "		look(at + off.xy) + look(at + off.yx)) / 8.0;\n"
    "}\n";

static const char up_source[] =
    "vec4 up() {\n"
    "	vec2 at = pixel() * 0.5;\n"
    "	vec3 off = vec3(radius * 0.5, -radius * 0.5, 0.0);\n"
    "	return (look(at + off.xz) + look(at + off.yz) + look(at + off.zx) +\n"
    "		look(at + off.zy) + 2.0 * (look(at + off.xx * 0.5) + look(at + off.yy * 0.5) +\n"
    "		look(at + off.xy * 0.5) + look(at + off.yx * 0.5))) / 12.0;\n"
    "}\n"
    "#ifdef LAST\n"
    "uniform vec4 tint;\n" /* brightness, contrast, saturation, noise */
    /* An even grain from -0.5 to 0.5, out of rests of the prime 1997: a cube of x moves each column
     * to another place, and a square mixes it. All numbers are whole and below 2^24, where highp is
     * exact, on monitors up to 8192 pixels. With the factor 64 near pixels are least alike. */
    "float rest(float v) { return v - 1997.0 * floor(v * (1.0 / 1997.0)); }\n"
    "float grain() {\n"
    "	vec2 at = floor(varying_at) - vec2(4096.0, 0.0);\n"
    "	float v = rest(rest(at.x * at.x) * at.x) + rest(at.y * 64.0);\n"
    "	return fract(v * v * (1.0 / 1997.0)) - 0.5;\n"
    "}\n"
    "void main() {\n"
    "	vec3 seen = up().rgb;\n"
    "	seen = mix(vec3(dot(seen, vec3(0.3086, 0.6094, 0.0820))), seen, tint.z);\n"
    "	seen = (seen - 0.5) * tint.y + 0.5 + tint.x - 1.0;\n"
    "	seen += grain() * tint.w;\n"
    "	gl_FragColor = vec4(seen, 1.0);\n"
    "}\n"
    "#else\n"
    "void main() { gl_FragColor = up(); }\n"
    "#endif\n";
static const char copy_source[] = "void main() { gl_FragColor = vec4(look(pixel()).rgb, 1.0); }\n";

/* A whole picture that is turned a little, or has another signal. from_x and from_y give its pixel,
 * area its size; beside it the frame is black, and its edge is soft. */
static const char turned_source[] =
    "uniform vec3 from_x, from_y;\n"
    "#ifdef HDR\n"
    /* From gamma 2.2 and the primaries of sRGB to PQ (SMPTE ST 2084) and those of BT.2020
     * (BT.2087). 1 is white. */
    "uniform float white;\n"
    /* The gamma table of a night light, or 0 steps: a row for each color, of 16 bit in two bytes.
     * What is brighter than white changes as white does. */
    "uniform sampler2D table;\n"
    "uniform float steps;\n"
    "float entry(float at, float color) {\n"
    "	vec2 bytes = texture2D(table, vec2((at + 0.5) / steps, (color + 0.5) / 3.0)).ra;\n"
    "	return dot(bytes, vec2(255.0, 65280.0)) / 65535.0;\n"
    "}\n"
    "float bent(float value, float color) {\n"
    "	float at = min(abs(value), 1.0) * (steps - 1.0), low = min(floor(at), steps - 2.0);\n"
    "	return sign(value) * max(abs(value), 1.0) *\n"
    "		mix(entry(low, color), entry(low + 1.0, color), at - low);\n"
    "}\n"
    "vec3 signal(vec3 seen) {\n"
    "	if (steps > 0.0) {\n"
    "		seen = vec3(bent(seen.r, 0.0), bent(seen.g, 1.0), bent(seen.b, 2.0));\n"
    "	}\n"
    "	vec3 light = sign(seen) * pow(abs(seen), vec3(2.2)) * white;\n"
    "	light = mat3(0.6274, 0.0691, 0.0164, 0.3293, 0.9195, 0.0880,\n"
    "		     0.0433, 0.0114, 0.8956) * light;\n"
    "	vec3 part = pow(clamp(light, 0.0, 1.0), vec3(0.1593017578125));\n"
    "	return pow((0.8359375 + 18.8515625 * part) / (1.0 + 18.6875 * part),\n"
    "		   vec3(78.84375));\n"
    "}\n"
    "#else\n"
    "vec3 signal(vec3 seen) { return seen; }\n"
    "#endif\n"
    "void main() {\n"
    "	vec3 at = vec3(pixel(), 1.0);\n"
    "	vec2 from = vec2(dot(from_x, at), dot(from_y, at));\n"
    "	vec2 edge = clamp(min(from, area.zw - from) + 0.5, 0.0, 1.0);\n"
    "	gl_FragColor = vec4(signal(look(from).rgb * min(edge.x, edge.y)), 1.0);\n"
    "}\n";

struct source {
	const char *defines, *first, *second; /* the common part comes after defines */
};
struct program {
	struct source source;
	bool failed;
	GLuint id;
	GLint at, target, color, box, radii, hole, hole_radii, sigma, radius, picture, mask;
	GLint from_x, from_y, mask_x, mask_y, area, alpha, solid, framed, tint, colors, along;
	GLint white, pq, wide, table, steps;
};
enum { PLAIN, EXTERNAL, MASKED, MASKED_EXTERNAL, LIGHT, LIGHT_EXTERNAL, PICTURES };
static struct {
	struct program rect, gradient, shadow, picture[PICTURES], down, up, last, copy, turned, hdr;
} programs;

bool fx_draw_failed, fx_draw_hdr_failed;

/* --- programs */
#define USE_EXTERNAL "#extension GL_OES_EGL_image_external : require\n"
static GLuint compile(GLenum type, const char *const parts[], GLsizei count) {
	GLuint shader = glCreateShader(type);
	glShaderSource(shader, count, parts, NULL);
	glCompileShader(shader);
	GLint ok = GL_FALSE;
	glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
	if (ok == GL_FALSE) {
		char text[512] = "";
		glGetShaderInfoLog(shader, sizeof(text), NULL, text);
		shale_log_error("a shader does not compile: %s", text);
		glDeleteShader(shader);
		return 0;
	}
	return shader;
}

static bool link_program(struct program *program) {
	const char *vertex_parts[] = {vertex_source};
	const char *parts[] = {program->source.defines, common_source, program->source.first,
			       program->source.second};
	GLuint vertex = compile(GL_VERTEX_SHADER, vertex_parts, 1);
	GLuint fragment = compile(GL_FRAGMENT_SHADER, parts, 4);
	GLint ok = GL_FALSE;
	GLuint id = glCreateProgram();
	if (vertex != 0 && fragment != 0) {
		glAttachShader(id, vertex);
		glAttachShader(id, fragment);
		glLinkProgram(id);
		glGetProgramiv(id, GL_LINK_STATUS, &ok);
	}
	glDeleteShader(vertex);
	glDeleteShader(fragment);
	if (ok == GL_FALSE) {
		shale_log_error("a shader does not link");
		glDeleteProgram(id);
		return false;
	}
	program->id = id;
	program->at = glGetAttribLocation(id, "at");
	const struct {
		GLint *place;
		const char *name;
	} uniforms[] = {
	    {&program->target, "target"},   {&program->color, "color"},
	    {&program->box, "box"},	    {&program->radii, "radii"},
	    {&program->hole, "hole"},	    {&program->hole_radii, "hole_radii"},
	    {&program->sigma, "sigma"},	    {&program->radius, "radius"},
	    {&program->picture, "picture"}, {&program->mask, "mask"},
	    {&program->from_x, "from_x"},   {&program->from_y, "from_y"},
	    {&program->mask_x, "mask_x"},   {&program->mask_y, "mask_y"},
	    {&program->area, "area"},	    {&program->alpha, "alpha"},
	    {&program->solid, "solid"},	    {&program->framed, "framed"},
	    {&program->tint, "tint"},	    {&program->colors, "colors"},
	    {&program->along, "along"},	    {&program->white, "white"},
	    {&program->pq, "pq"},	    {&program->wide, "wide"},
	    {&program->table, "table"},	    {&program->steps, "steps"},
	};
	for (size_t i = 0; i < sizeof(uniforms) / sizeof(uniforms[0]); i++) {
		*uniforms[i].place = glGetUniformLocation(id, uniforms[i].name);
	}
	return true;
}

/* For a new context. A program is made when something first draws with it, or before that by
 * fx_draw_make_next: a driver takes about 5 ms for one. */
void fx_draw_reset(void) {
	fx_draw_failed = fx_draw_hdr_failed = false;
	memset(&programs, 0, sizeof(programs));
	programs.rect.source = (struct source){"", rect_source, ""};
	programs.gradient.source = (struct source){"#define GRADIENT\n", rect_source, ""};
	programs.shadow.source = (struct source){"", shadow_source, ""};
	programs.down.source = (struct source){"", blur_common_source, down_source};
	programs.up.source = (struct source){"", blur_common_source, up_source};
	programs.last.source = (struct source){"#define LAST\n", blur_common_source, up_source};
	programs.copy.source = (struct source){"", blur_common_source, copy_source};
	programs.turned.source = (struct source){"", blur_common_source, turned_source};
	programs.hdr.source = (struct source){"#define HDR\n", blur_common_source, turned_source};
	static const char *const pictures[PICTURES] = {
	    [PLAIN] = "",
	    [EXTERNAL] = USE_EXTERNAL "#define EXTERNAL\n",
	    [MASKED] = "#define MASK\n",
	    [MASKED_EXTERNAL] = USE_EXTERNAL "#define MASK\n#define MASK_EXTERNAL\n",
	    [LIGHT] = "#define LIGHT\n",
	    [LIGHT_EXTERNAL] = USE_EXTERNAL "#define EXTERNAL\n#define LIGHT\n",
	};
	for (int i = 0; i < PICTURES; i++) {
		programs.picture[i].source = (struct source){pictures[i], picture_source, ""};
	}
}

static bool is_made(struct program *program) {
	if (program->id == 0 && !program->failed) {
		program->failed = !link_program(program);
	}
	return program->id != 0;
}

/* Without one of the usual programs the next frame has none of our effects. */
static bool works(struct program *program) {
	if (!is_made(program) && !fx_draw_failed) {
		fx_draw_failed = true;
		shale_log_error("windows are drawn without rounded corners, borders, shadows "
				"or blur");
	}
	return program->id != 0;
}

bool fx_draw_make_next(void) {
	const char *extensions = (const char *)glGetString(GL_EXTENSIONS);
	const bool external =
	    extensions != NULL && strstr(extensions, "GL_OES_EGL_image_external") != NULL;
	struct program *const usual[] = {
	    &programs.rect,
	    &programs.picture[PLAIN],
	    &programs.shadow,
	    &programs.down,
	    &programs.up,
	    &programs.last,
	    &programs.copy,
	    &programs.gradient,
	    &programs.turned,
	    &programs.picture[MASKED],
	    external ? &programs.picture[EXTERNAL] : &programs.rect,
	    external ? &programs.picture[MASKED_EXTERNAL] : &programs.rect,
	};
	for (size_t i = 0; i < sizeof(usual) / sizeof(usual[0]); i++) {
		if (usual[i]->id == 0) {
			return works(usual[i]);
		}
	}
	return false;
}

/* --- regions */
#define MAX_RECTS 64

static void draw_region(const struct program *program, const pixman_region32_t *region) {
	int count;
	const pixman_box32_t *rects = pixman_region32_rectangles(region, &count);
	GLfloat at[MAX_RECTS * 6][2];
	glEnableVertexAttribArray((GLuint)program->at);
	glVertexAttribPointer((GLuint)program->at, 2, GL_FLOAT, GL_FALSE, 0, at);
	for (int i = 0, n = 0; i < count; i++) {
		const GLfloat x1 = (GLfloat)rects[i].x1, y1 = (GLfloat)rects[i].y1;
		const GLfloat x2 = (GLfloat)rects[i].x2, y2 = (GLfloat)rects[i].y2;
		const GLfloat quad[6][2] = {{x1, y1}, {x2, y1}, {x1, y2},
					    {x2, y1}, {x2, y2}, {x1, y2}};
		memcpy(at[n], quad, sizeof(quad));
		n += 6;
		if (n == MAX_RECTS * 6 || i == count - 1) {
			glDrawArrays(GL_TRIANGLES, 0, n);
			n = 0;
		}
	}
	glDisableVertexAttribArray((GLuint)program->at);
}

static void clip_to(pixman_region32_t *region, struct wlr_box box) {
	pixman_region32_intersect_rect(region, region, box.x, box.y,
				       (unsigned)positive_or_zero(box.width),
				       (unsigned)positive_or_zero(box.height));
}

static void take(pixman_region32_t *region, int x1, int y1, int x2, int y2) {
	if (x2 > x1 && y2 > y1) {
		pixman_region32_t part;
		pixman_region32_init_rect(&part, x1, y1, (unsigned)(x2 - x1), (unsigned)(y2 - y1));
		pixman_region32_subtract(region, region, &part);
		pixman_region32_fini(&part);
	}
}

/* Takes away all of the shape but the squares of its corners. */
static void take_middle(pixman_region32_t *region, const struct fx_shape *shape) {
	const struct wlr_box *box = &shape->box;
	int size[4];
	for (int i = 0; i < 4; i++) {
		size[i] = shape->radii[i] > 0 ? (int)ceilf(shape->radii[i]) + 1 : 0;
	}
	int right = box->x + box->width, bottom = box->y + box->height;
	int top_size = max_int(size[0], size[1]), bottom_size = max_int(size[2], size[3]);
	take(region, box->x, box->y + top_size, right, bottom - bottom_size);
	take(region, box->x + size[0], box->y, right - size[1], box->y + top_size);
	take(region, box->x + size[3], bottom - bottom_size, right - size[2], bottom);
}

/* The squares alone. */
static void corners_of(pixman_region32_t *out, const pixman_region32_t *clip,
		       const struct fx_shape *shape) {
	pixman_region32_copy(out, clip);
	clip_to(out, shape->part);
	take_middle(out, shape);
}

void fx_expand(pixman_region32_t *region, int distance) {
	if (distance > 0 && pixman_region32_not_empty(region)) {
		wlr_region_expand(region, region, distance);
	}
}

/* --- to the screen */
static void set_box(GLint place, const struct wlr_box *box) {
	glUniform4f(place, (GLfloat)box->x, (GLfloat)box->y, (GLfloat)(box->x + box->width),
		    (GLfloat)(box->y + box->height));
}

static bool use(struct program *program, struct wlr_box target) {
	if (!works(program)) {
		return false;
	}
	glUseProgram(program->id);
	glUniform4f(program->target, (GLfloat)target.x, (GLfloat)target.y, (GLfloat)target.width,
		    (GLfloat)target.height);
	return true;
}

static struct wlr_box target_of(const struct fx_pass *pass) {
	return (struct wlr_box){0, 0, pass->buffer->width, pass->buffer->height};
}

static void set_shape(const struct program *program, const struct fx_shape *shape) {
	set_box(program->box, &shape->box);
	glUniform4fv(program->radii, 1, shape->radii);
}

/* For a pixel of the screen, the place in a texture that lies on a box of it. */
struct from {
	float x[3], y[3];
};

/* size: of the texture. */
static struct from from_box(struct wlr_box to, struct wlr_fbox src, struct wlr_fbox size,
			    enum wl_output_transform transform) {
	static const float turns[8][4] = {
	    [WL_OUTPUT_TRANSFORM_NORMAL] = {1, 0, 0, 1},
	    [WL_OUTPUT_TRANSFORM_90] = {0, 1, -1, 0},
	    [WL_OUTPUT_TRANSFORM_180] = {-1, 0, 0, -1},
	    [WL_OUTPUT_TRANSFORM_270] = {0, -1, 1, 0},
	    [WL_OUTPUT_TRANSFORM_FLIPPED] = {-1, 0, 0, 1},
	    [WL_OUTPUT_TRANSFORM_FLIPPED_90] = {0, 1, 1, 0},
	    [WL_OUTPUT_TRANSFORM_FLIPPED_180] = {1, 0, 0, -1},
	    [WL_OUTPUT_TRANSFORM_FLIPPED_270] = {0, -1, -1, 0},
	};
	if ((transform & WL_OUTPUT_TRANSFORM_90) != 0) {
		transform = wlr_output_transform_invert(transform);
	}
	const float *turn = turns[transform];
	const float start[2] = {(float)(src.x / size.width), (float)(src.y / size.height)};
	const float part[2] = {(float)(src.width / size.width), (float)(src.height / size.height)};
	const float mid_x = (float)to.x + (float)to.width / 2;
	const float mid_y = (float)to.y + (float)to.height / 2;
	struct from from;
	float *rows[2] = {from.x, from.y};
	for (int i = 0; i < 2; i++, turn += 2) {
		float *row = rows[i];
		row[0] = part[i] * turn[0] / (float)to.width;
		row[1] = part[i] * turn[1] / (float)to.height;
		row[2] = start[i] + part[i] / 2 - row[0] * mid_x - row[1] * mid_y;
	}
	return from;
}

void fx_draw_keep_box(const struct fx_view *view, const struct fx_rect *fx,
		      pixman_region32_t *region) {
	struct fx_shape shape = fx_rect_shape(view, fx), hole;
	clip_to(region, shape.part);
	if (fx_rect_hole(view, fx, &hole)) {
		take_middle(region, &hole);
	}
}

/* The first and the last color are at the two corners that lie furthest that way, so the whole
 * gradient is seen at each angle. */
static void set_gradient(const struct program *program, const struct fx_paint *paint,
			 struct wlr_box box, enum wl_output_transform transform) {
	const struct wlr_fbox whole = {.width = 1, .height = 1};
	const struct from from = from_box(box, whole, whole, transform);
	const double angle = paint->degrees * M_PI / 180;
	bool turned = (transform & WL_OUTPUT_TRANSFORM_90) != 0;
	const double x = cos(angle) * (turned ? box.height : box.width);
	const double y = sin(angle) * (turned ? box.width : box.height);
	const double steps = paint->count - 1, length = fabs(x) + fabs(y);
	float along[3];
	for (int i = 0; i < 3; i++) {
		double middle = i == 2 ? 0.5 : 0;
		along[i] = (float)(steps *
				   ((x * (from.x[i] - middle) + y * (from.y[i] - middle)) / length +
				    middle));
	}
	glUniform3fv(program->along, 1, along);
	float colors[FX_MAX_COLORS][4];
	for (int i = 0; i < FX_MAX_COLORS; i++) {
		int from_paint = i < paint->count ? i : paint->count - 1;
		memcpy(colors[i], paint->colors[from_paint], sizeof(colors[i]));
	}
	glUniform4fv(program->colors, FX_MAX_COLORS, colors[0]);
}

static void draw_box(struct fx_pass *pass, const struct fx_rect *fx,
		     const pixman_region32_t *clip) {
	const struct fx_view *view = &pass->output->view;
	struct fx_shape shape = fx_rect_shape(view, fx), hole = {0};
	fx_rect_hole(view, fx, &hole);
	pixman_region32_t region;
	pixman_region32_init(&region);
	pixman_region32_copy(&region, clip);
	fx_draw_keep_box(view, fx, &region);
	if (!pixman_region32_not_empty(&region)) { /* a border: only the window in it is new */
		pixman_region32_fini(&region);
		return;
	}
	bool shadow = fx->kind == FX_SHADOW && fx->sigma > 0, gradient = fx->paint.count > 1;
	struct program *program = shadow     ? &programs.shadow
				  : gradient ? &programs.gradient
					     : &programs.rect;
	if (!use(program, target_of(pass))) {
		pixman_region32_fini(&region);
		return;
	}
	if (gradient) {
		set_gradient(program, &fx->paint, shape.box, view->transform);
	}
	set_shape(program, &shape);
	set_box(program->hole, &hole.box);
	glUniform4fv(program->hole_radii, 1, hole.radii);
	glUniform1f(program->framed, hole.framed);
	glUniform4fv(program->color, 1, fx->color);
	glUniform1f(program->sigma, fx->sigma);
	glUniform1f(program->radius, shape.radii[0]);
	glEnable(GL_BLEND);
	draw_region(program, &region);
	pixman_region32_fini(&region);
}

static struct wlr_fbox size_of(const struct wlr_texture *texture) {
	return (struct wlr_fbox){.width = texture->width, .height = texture->height};
}

float fx_white = FX_WHITE;

static bool is_pq(const struct wlr_render_texture_options *options) {
	return options->transfer_function == WLR_COLOR_TRANSFER_FUNCTION_ST2084_PQ;
}

/* shale offers only the primaries of sRGB, whose red is at 0.64, and those of BT.2020. */
static bool is_wide(const struct wlr_render_texture_options *options) {
	return options->primaries != NULL && options->primaries->red.x > 0.7f;
}

bool fx_has_light(const struct wlr_render_texture_options *options) {
	return is_pq(options) || is_wide(options);
}

/* The pixels of a window that is not opaque as a whole, but that its client calls so. Nothing is
 * drawn below them, so they go there as they are: one that the client has not drawn yet would show
 * the frame before. */
static void find_opaque(const struct fx_view *view, struct fx_buffer *fx,
			pixman_region32_t *opaque) {
	struct seen_place seen = {0};
	struct wlr_scene_node *node = &fx->buffer->node;
	wlr_scene_node_coords(node, &seen.place.x, &seen.place.y);
	fx_node_size(node, &seen.place.width, &seen.place.height);
	seen.box = fx_view_box(view, seen.place);
	fx_node_opaque(node, seen.place.x, seen.place.y, opaque);
	fx_view_covered(view, &seen, opaque);
}

void fx_draw_plain(struct fx_pass *pass, struct fx_buffer *fx,
		   const struct wlr_render_texture_options *options) {
	struct wlr_render_texture_options part = *options;
	pixman_region32_t opaque, rest;
	pixman_region32_init(&opaque);
	pixman_region32_init(&rest);
	if (fx != NULL && options->clip != NULL &&
	    options->blend_mode != WLR_RENDER_BLEND_MODE_NONE) {
		find_opaque(&pass->output->view, fx, &opaque);
		pixman_region32_intersect(&opaque, &opaque, options->clip);
	}
	if (pixman_region32_not_empty(&opaque)) {
		part.clip = &opaque;
		part.blend_mode = WLR_RENDER_BLEND_MODE_NONE;
		wlr_render_pass_add_texture(pass->inner, &part);
		pixman_region32_subtract(&rest, options->clip, &opaque);
		part.clip = &rest;
		part.blend_mode = options->blend_mode;
	}
	wlr_render_pass_add_texture(pass->inner, &part);
	pixman_region32_fini(&opaque);
	pixman_region32_fini(&rest);
}

void fx_draw_buffer(struct fx_pass *pass, struct fx_buffer *fx,
		    const struct wlr_render_texture_options *options) {
	struct wlr_gles2_texture_attribs texture;
	wlr_gles2_texture_get_attribs(options->texture, &texture);
	bool external = texture.target == GL_TEXTURE_EXTERNAL_OES;
	struct program *program = &programs.picture[external ? LIGHT_EXTERNAL : LIGHT];
	const bool light = fx_has_light(options) && is_made(program);
	if (!light) {
		program = &programs.picture[external ? EXTERNAL : PLAIN];
	}
	struct wlr_box to;
	wlr_render_texture_options_get_dst_box(options, &to);
	struct fx_shape shape = fx != NULL ? fx_buffer_shape(&pass->output->view, fx)
					   : (struct fx_shape){.box = to, .part = to};
	pixman_region32_t edges, middle;
	pixman_region32_init(&edges);
	pixman_region32_init_rect(&middle, 0, 0, (unsigned)pass->buffer->width,
				  (unsigned)pass->buffer->height);
	if (options->clip != NULL) {
		pixman_region32_copy(&middle, options->clip);
	}
	clip_to(&middle, shape.part);
	if (light) {
		pixman_region32_copy(&edges, &middle);
		pixman_region32_clear(&middle);
	} else {
		/* All else in the box goes to wlroots, which draws it. */
		corners_of(&edges, &middle, &shape);
		pixman_region32_subtract(&middle, &middle, &edges);
		pixman_region32_t strip;
		pixman_region32_init(&strip);
		pixman_region32_copy(&strip, &middle);
		clip_to(&middle, to);
		pixman_region32_subtract(&strip, &strip, &middle);
		pixman_region32_union(&edges, &edges, &strip);
		pixman_region32_fini(&strip);
		if (pixman_region32_not_empty(&edges) && !works(program)) {
			pixman_region32_union(&middle, &middle, &edges);
			pixman_region32_clear(&edges);
		}
	}
	struct wlr_render_texture_options inner = *options;
	inner.clip = &middle;
	float alpha = options->alpha != NULL ? *options->alpha : 1;
	bool all_opaque = fx != NULL && fx->all_opaque;
	if (all_opaque && alpha == 1) {
		inner.blend_mode = WLR_RENDER_BLEND_MODE_NONE;
	}
	/* It waits for the client too, so it comes first, also when it draws nothing. */
	fx_draw_plain(pass, fx, &inner);

	if (pixman_region32_not_empty(&edges) && use(program, target_of(pass))) {
		set_shape(program, &shape);
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(texture.target, texture.tex);
		GLint filter =
		    options->filter_mode == WLR_SCALE_FILTER_NEAREST ? GL_NEAREST : GL_LINEAR;
		glTexParameteri(texture.target, GL_TEXTURE_MIN_FILTER, filter);
		glTexParameteri(texture.target, GL_TEXTURE_MAG_FILTER, filter);
		struct wlr_fbox src;
		wlr_render_texture_options_get_src_box(options, &src);
		struct from from = from_box(to, src, size_of(options->texture), options->transform);
		glUniform1i(program->picture, 0);
		glUniform3fv(program->from_x, 1, from.x);
		glUniform3fv(program->from_y, 1, from.y);
		set_box(program->area, &to);
		glUniform1f(program->alpha, alpha);
		glUniform1f(program->solid, texture.has_alpha && !all_opaque ? 0 : 1);
		glUniform1f(program->framed, shape.framed);
		glUniform1f(program->white, fx_white / 10000);
		glUniform1i(program->pq, is_pq(options));
		glUniform1i(program->wide, is_wide(options));
		glEnable(GL_BLEND);
		if (fx != NULL && !all_opaque) {
			pixman_region32_t opaque;
			pixman_region32_init(&opaque);
			find_opaque(&pass->output->view, fx, &opaque);
			pixman_region32_intersect(&opaque, &opaque, &edges);
			pixman_region32_subtract(&edges, &edges, &opaque);
			draw_region(program, &edges);
			glUniform1f(program->solid, 1);
			pixman_region32_copy(&edges, &opaque);
			pixman_region32_fini(&opaque);
		}
		draw_region(program, &edges);
		glBindTexture(texture.target, 0);
	}
	pixman_region32_fini(&edges);
	pixman_region32_fini(&middle);
}

/* The scene loads a picture of ours only when it draws it, which is after the blur below it. Such a
 * texture is loaded here for this frame, and the caller destroys it. */
static struct wlr_texture *mask_texture(struct fx_pass *pass, const struct fx_rect *fx,
					struct wlr_texture **loaded) {
	const struct wlr_scene_buffer *buffer = fx->mask;
	if (buffer == NULL) {
		return NULL;
	}
	struct wlr_client_buffer *client =
	    buffer->buffer != NULL ? wlr_client_buffer_get(buffer->buffer) : NULL;
	struct wlr_texture *texture =
	    client != NULL ? client->texture : buffer->WLR_PRIVATE.texture;
	if (texture == NULL && client == NULL && buffer->buffer != NULL) {
		texture = *loaded = wlr_texture_from_buffer(pass->renderer->inner, buffer->buffer);
	}
	return texture != NULL && wlr_texture_is_gles2(texture) ? texture : NULL;
}

/* The second texture of the program: what of the window lets the blur be seen. */
static void bind_mask(struct fx_pass *pass, const struct fx_rect *fx, const struct program *program,
		      struct wlr_texture *mask) {
	struct wlr_gles2_texture_attribs attribs;
	wlr_gles2_texture_get_attribs(mask, &attribs);
	struct wlr_fbox src = fx->mask->src_box;
	if (wlr_fbox_empty(&src)) {
		src = size_of(mask);
	}
	enum wl_output_transform turn = wlr_output_transform_compose(
	    wlr_output_transform_invert(fx->mask->transform), pass->output->view.transform);
	struct from from =
	    from_box(fx_rect_shape(&pass->output->view, fx).part, src, size_of(mask), turn);
	glActiveTexture(GL_TEXTURE1);
	glBindTexture(attribs.target, attribs.tex);
	/* Nobody has drawn it yet, perhaps: without these it reads as opaque. */
	glTexParameteri(attribs.target, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(attribs.target, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(attribs.target, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glUniform1i(program->mask, 1);
	glUniform3fv(program->mask_x, 1, from.x);
	glUniform3fv(program->mask_y, 1, from.y);
}

static void draw_blurred(struct fx_pass *pass, const struct fx_rect *fx,
			 const pixman_region32_t *clip) {
	struct fx_kept *kept = fx_kept_draw(pass, fx);
	if (kept == NULL) {
		return;
	}
	struct wlr_texture *loaded = NULL;
	struct wlr_texture *mask = mask_texture(pass, fx, &loaded);
	if (mask != NULL && fx->mask->WLR_PRIVATE.wait_timeline != NULL) {
		/* Draws nothing, but waits until the client is done with it. */
		pixman_region32_t nothing;
		pixman_region32_init(&nothing);
		wlr_render_pass_add_texture(
		    pass->inner, &(struct wlr_render_texture_options){
				     .texture = mask,
				     .clip = &nothing,
				     .wait_timeline = fx->mask->WLR_PRIVATE.wait_timeline,
				     .wait_point = fx->mask->WLR_PRIVATE.wait_point,
				 });
		pixman_region32_fini(&nothing);
	}
	fx_pass_bind(pass);
	struct fx_shape shape = fx_blur_shape(&pass->output->view, fx);
	struct program *program = &programs.picture[PLAIN];
	struct wlr_gles2_texture_attribs mask_attribs = {0};
	if (mask != NULL) {
		wlr_gles2_texture_get_attribs(mask, &mask_attribs);
		bool external = mask_attribs.target == GL_TEXTURE_EXTERNAL_OES;
		program = &programs.picture[external ? MASKED_EXTERNAL : MASKED];
	}
	if (!use(program, target_of(pass))) {
		wlr_texture_destroy(loaded);
		return;
	}
	set_shape(program, &shape);
	if (mask != NULL) {
		bind_mask(pass, fx, program, mask);
	}
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, kept->blurred.texture);
	struct wlr_fbox all = {0, 0, kept->box.width, kept->box.height};
	struct from from = from_box(kept->box, all, all, WL_OUTPUT_TRANSFORM_NORMAL);
	glUniform1i(program->picture, 0);
	glUniform3fv(program->from_x, 1, from.x);
	glUniform3fv(program->from_y, 1, from.y);
	set_box(program->area, &kept->box);
	glUniform1f(program->alpha, fx->alpha);
	glUniform1f(program->solid, 0);
	glUniform1f(program->framed, shape.framed);
	pixman_region32_t region, corners;
	pixman_region32_init(&region);
	pixman_region32_init(&corners);
	pixman_region32_copy(&region, clip);
	clip_to(&region, shape.part);
	clip_to(&region, kept->box);
	if (fx->alpha == 1) {
		corners_of(&corners, &region, &shape);
		pixman_region32_subtract(&region, &region, &corners);
		glDisable(GL_BLEND);
		draw_region(program, &region);
		pixman_region32_copy(&region, &corners);
	}
	glEnable(GL_BLEND);
	draw_region(program, &region);
	pixman_region32_fini(&corners);
	pixman_region32_fini(&region);
	glBindTexture(GL_TEXTURE_2D, 0);
	if (mask != NULL) {
		glActiveTexture(GL_TEXTURE1);
		glBindTexture(mask_attribs.target, 0);
		glActiveTexture(GL_TEXTURE0);
	}
	wlr_texture_destroy(loaded);
}

void fx_draw_rect(struct fx_pass *pass, struct fx_rect *fx, const pixman_region32_t *clip) {
	switch (fx->kind) {
	case FX_BOX:
	case FX_SHADOW:
		draw_box(pass, fx, clip);
		break;
	case FX_BLUR:
		draw_blurred(pass, fx, clip);
		break;
	case FX_BACKGROUND:
		if (fx_kept_draw(pass, fx) != NULL) {
			fx_pass_bind(pass);
		}
		break;
	}
}

/* The table of a kernel can be longer than a texture: some have 262145 steps. Returns how many. */
static GLsizei load_table(const struct wlr_gamma_control_v1 *night, GLuint *texture) {
	enum { MOST = 1024 };
	uint16_t rows[3 * MOST];
	const size_t given = night->ramp_size, steps = given < MOST ? given : MOST;
	for (size_t i = 0; i < 3 * steps; i++) {
		size_t at = steps > 1 ? i % steps * (given - 1) / (steps - 1) : 0;
		rows[i] = night->table[i / steps * given + at];
	}
	glGenTextures(1, texture);
	glBindTexture(GL_TEXTURE_2D, *texture);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_LUMINANCE_ALPHA, (GLsizei)steps, 3, 0, GL_LUMINANCE_ALPHA,
		     GL_UNSIGNED_BYTE, rows);
	return (GLsizei)steps;
}

bool fx_draw_finished(struct fx_pass *pass, GLuint texture, const pixman_region32_t *clip,
		      double degrees, bool hdr, const struct wlr_gamma_control_v1 *night) {
	if (hdr && !is_made(&programs.hdr)) {
		fx_draw_hdr_failed = true;
		return false;
	}
	const struct wlr_box screen = target_of(pass);
	const double angle = degrees * M_PI / 180, c = cos(angle), s = sin(angle);
	const double x = screen.width / 2.0, y = screen.height / 2.0;
	const struct from from = {{(float)c, (float)s, (float)(x - x * c - y * s)},
				  {(float)-s, (float)c, (float)(y + x * s - y * c)}};
	struct program *program = hdr ? &programs.hdr : &programs.turned;
	if (!use(program, screen)) {
		return false;
	}
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, texture);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glUniform1i(program->picture, 0);
	glUniform3fv(program->from_x, 1, from.x);
	glUniform3fv(program->from_y, 1, from.y);
	set_box(program->area, &screen);
	glUniform1f(program->white, fx_white / 10000);
	GLuint table = 0;
	if (hdr) {
		glActiveTexture(GL_TEXTURE1);
		glUniform1i(program->table, 1);
		glUniform1f(program->steps, night != NULL ? (GLfloat)load_table(night, &table) : 0);
	}
	glDisable(GL_BLEND);
	draw_region(program, clip);
	glDeleteTextures(1, &table);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, 0);
	return true;
}

/* --- the blur */
static void draw_step(struct program *program, GLuint source, struct wlr_box source_box,
		      const struct fx_texture *target, struct wlr_box target_box, float radius,
		      const pixman_region32_t *region) {
	glBindFramebuffer(GL_FRAMEBUFFER, target->framebuffer);
	glViewport(0, 0, target->width, target->height);
	if (!use(program, target_box)) {
		return;
	}
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, source);
	GLint filter = program == &programs.copy ? GL_NEAREST : GL_LINEAR;
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
	glUniform1i(program->picture, 0);
	glUniform4f(program->area, (GLfloat)source_box.x, (GLfloat)source_box.y,
		    (GLfloat)source_box.width, (GLfloat)source_box.height);
	glUniform1f(program->radius, radius);
	draw_region(program, region);
}

void fx_draw_copy(const struct fx_blur_job *job) {
	glDisable(GL_BLEND);
	draw_step(&programs.copy, job->source, job->source_box, job->target, job->target_box, 0,
		  job->region);
	glBindTexture(GL_TEXTURE_2D, 0);
}

/* How far one step looks beside a pixel, in pixels of its source. */
static int down_reach(float radius) { return (int)ceilf(radius); }
static int up_reach(float radius) { return (int)ceilf(radius / 2 + 0.25f); }

int fx_blur_reach(const struct blur_data *kernel) {
	int reach = 0;
	for (int i = 0; i < kernel->num_passes; i++) {
		reach = (reach + 1) / 2 + up_reach(kernel->radius);
	}
	for (int i = 0; i < kernel->num_passes; i++) {
		reach = reach * 2 + down_reach(kernel->radius) + 1;
	}
	return reach;
}

bool fx_draw_blur(const struct fx_blur_job *job) {
	if (!works(&programs.last)) { /* it gets its tint before its step */
		return false;
	}
	const struct blur_data *kernel = &job->kernel;
	int passes = kernel->num_passes;
	struct wlr_box boxes[FX_MAX_PASSES];
	pixman_region32_t up[FX_MAX_PASSES + 1], down;
	int width = job->width, height = job->height;
	for (int i = 0; i < passes; i++) {
		width = (width + 1) / 2;
		height = (height + 1) / 2;
		boxes[i] = (struct wlr_box){0, 0, width, height};
		if (!fx_texture_resize(&job->levels[i], width, height)) {
			return false;
		}
	}
	/* up[i]: what the way up needs of level i; 0 is the screen. */
	pixman_region32_init(&up[0]);
	pixman_region32_copy(&up[0], job->region);
	for (int i = 1; i <= passes; i++) {
		pixman_region32_init(&up[i]);
		wlr_region_scale(&up[i], &up[i - 1], 0.5f);
		fx_expand(&up[i], up_reach(kernel->radius));
		clip_to(&up[i], boxes[i - 1]);
	}
	glDisable(GL_BLEND);
	for (int level = 1; level <= passes; level++) {
		/* What the levels below it need of this one. */
		pixman_region32_init(&down);
		pixman_region32_copy(&down, &up[passes]);
		for (int i = passes; i > level; i--) {
			wlr_region_scale(&down, &down, 2);
			fx_expand(&down, down_reach(kernel->radius));
		}
		clip_to(&down, boxes[level - 1]);
		bool first = level == 1;
		draw_step(&programs.down, first ? job->source : job->levels[level - 2].texture,
			  first ? job->source_box : boxes[level - 2], &job->levels[level - 1],
			  boxes[level - 1], kernel->radius, &down);
		pixman_region32_fini(&down);
	}
	for (int level = passes; level > 1; level--) {
		draw_step(&programs.up, job->levels[level - 1].texture, boxes[level - 1],
			  &job->levels[level - 2], boxes[level - 2], kernel->radius,
			  &up[level - 1]);
	}
	glUseProgram(programs.last.id);
	glUniform4f(programs.last.tint, kernel->brightness, kernel->contrast, kernel->saturation,
		    kernel->noise);
	draw_step(&programs.last, job->levels[0].texture, boxes[0], job->target, job->target_box,
		  kernel->radius, job->region);
	glBindTexture(GL_TEXTURE_2D, 0);
	for (int i = 0; i <= passes; i++) {
		pixman_region32_fini(&up[i]);
	}
	return true;
}
