// SPDX-License-Identifier: BSD-2-Clause
/* LD_PRELOAD shim: gl_FragCoord has 16 bits in the shaders of GLSL ES 1.00, which declares it
 * mediump. Some GPUs do that (RTX 5060), the software renderer has 32 bits. A 16-bit float has
 * whole pixels only from 1024 on and every second one from 2048 on; the GPU rounds a half up. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <string.h>

#include <GLES2/gl2.h>

static const char half_position[] =
    "\n#ifdef GL_FRAGMENT_PRECISION_HIGH\n"
    "highp float half_float(highp float v) {\n"
    "	highp float ulp = v < 1024.0 ? 0.5 : v < 2048.0 ? 1.0 : v < 4096.0 ? 2.0 : 4.0;\n"
    "	return floor(v / ulp + 0.5) * ulp;\n"
    "}\n"
    "#define gl_FragCoord vec4(half_float(gl_FragCoord.x), half_float(gl_FragCoord.y), "
    "gl_FragCoord.zw)\n"
    "#endif\n";

void glShaderSource(GLuint shader, GLsizei count, const GLchar *const *string,
		    const GLint *length) {
	static __typeof__(glShaderSource) *next;
	if (next == NULL) {
		*(void **)&next = dlsym(RTLD_NEXT, "glShaderSource");
	}
	/* Before the first function, so after the #extension lines and the precision. */
	const char *body = count == 1 && length == NULL ? strstr(string[0], "varying ") : NULL;
	GLint type = 0;
	glGetShaderiv(shader, GL_SHADER_TYPE, &type);
	if (type != GL_FRAGMENT_SHADER || body == NULL || strstr(string[0], "#version") != NULL) {
		next(shader, count, string, length);
		return;
	}
	const char *parts[] = {string[0], half_position, body};
	const GLint lengths[] = {(GLint)(body - string[0]), -1, -1};
	next(shader, 3, parts, lengths);
}
