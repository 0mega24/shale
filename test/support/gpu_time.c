// SPDX-License-Identifier: BSD-2-Clause
/* LD_PRELOAD shim for make bench ARGS=--effects and make compare: for shale, sway and swayfx. Once
 * the file $GPU_TIME_FILE is there, it gets one line for each render pass: the GPU time in ns, and
 * the pixels that the pass drew, those of the blur steps too. A clear is not in the pixels. A line
 * comes with the next pass, when the GPU has the answer.
 *
 * A pass begins with glViewport and ends with glFlush, or with a fence for explicit sync. The blur
 * sets the viewport again in the middle of one. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>

/* The function of the driver that has this name. */
#define NEXT(name)                                                                                 \
	static __typeof__(name) *next;                                                             \
	if (next == NULL) {                                                                        \
		*(void **)&next = dlsym(RTLD_NEXT, #name);                                         \
	}

static PFNGLBEGINQUERYEXTPROC begin_query;
static PFNGLENDQUERYEXTPROC end_query;
static PFNGLGETQUERYOBJECTUI64VEXTPROC get_result;
static PFNEGLCREATESYNCKHRPROC create_sync;

static FILE *out;
static GLuint query;
static bool in_pass, has_box; /* has_box: this program has its matrix */
static double pixels;	      /* drawn in this pass */
static double box_pixels;     /* of the box that the next draw is a part of */
static double monitor_pixels;
static const GLfloat *corners;

static void start(void) {
	const char *extensions = (const char *)glGetString(GL_EXTENSIONS);
	out = fopen(getenv("GPU_TIME_FILE"), "w");
	if (out == NULL || extensions == NULL ||
	    strstr(extensions, "GL_EXT_disjoint_timer_query") == NULL) {
		fprintf(stderr, "gpu_time: no file, or no GL_EXT_disjoint_timer_query\n");
		abort();
	}
	setlinebuf(out);
	begin_query = (PFNGLBEGINQUERYEXTPROC)eglGetProcAddress("glBeginQueryEXT");
	end_query = (PFNGLENDQUERYEXTPROC)eglGetProcAddress("glEndQueryEXT");
	get_result = (PFNGLGETQUERYOBJECTUI64VEXTPROC)eglGetProcAddress("glGetQueryObjectui64vEXT");
	((PFNGLGENQUERIESEXTPROC)eglGetProcAddress("glGenQueriesEXT"))(1, &query);
}

static void pass_end(void) {
	if (in_pass) {
		in_pass = false;
		end_query(GL_TIME_ELAPSED_EXT);
	}
}

void glViewport(GLint x, GLint y, GLsizei width, GLsizei height) {
	NEXT(glViewport);
	next(x, y, width, height);
	const char *path = getenv("GPU_TIME_FILE");
	if (in_pass || (out == NULL && (path == NULL || access(path, F_OK) != 0))) {
		return;
	}
	if (out == NULL) {
		start();
	} else {
		GLuint64 ns = 0;
		GLint disjoint = 0;
		get_result(query, GL_QUERY_RESULT_EXT, &ns);
		glGetIntegerv(GL_GPU_DISJOINT_EXT, &disjoint);
		fprintf(out, "%llu %.0f\n", disjoint ? 0ULL : (unsigned long long)ns, pixels);
	}
	pixels = 0;
	monitor_pixels = (double)width * height;
	in_pass = true;
	begin_query(GL_TIME_ELAPSED_EXT, query);
}

void glFlush(void) {
	NEXT(glFlush);
	pass_end();
	next();
}

static EGLSyncKHR fence(EGLDisplay display, EGLenum type, const EGLint *attributes) {
	/* With an attribute it is the fence of a client, in the middle of a pass. */
	if (attributes == NULL || attributes[0] == EGL_NONE) {
		pass_end();
	}
	return create_sync(display, type, attributes);
}

__eglMustCastToProperFunctionPointerType eglGetProcAddress(const char *name) {
	NEXT(eglGetProcAddress);
	if (strcmp(name, "eglCreateSyncKHR") != 0) {
		return next(name);
	}
	create_sync = (PFNEGLCREATESYNCKHRPROC)next(name);
	return (__eglMustCastToProperFunctionPointerType)fence;
}

/* wlroots draws parts of a box from (0, 0) to (1, 1), and the first matrix after glUseProgram puts
 * it on the monitor. Our programs have no matrix, and draw in pixels. */
void glUseProgram(GLuint program) {
	NEXT(glUseProgram);
	next(program);
	has_box = false;
	box_pixels = 1;
}

void glUniformMatrix3fv(GLint location, GLsizei count, GLboolean transpose, const GLfloat *value) {
	NEXT(glUniformMatrix3fv);
	next(location, count, transpose, value);
	if (!has_box) {
		has_box = true;
		box_pixels = fabs(value[0] * value[4] - value[1] * value[3]) * monitor_pixels / 4;
	}
}

void glVertexAttribPointer(GLuint index, GLint size, GLenum type, GLboolean normalized,
			   GLsizei stride, const void *pointer) {
	NEXT(glVertexAttribPointer);
	next(index, size, type, normalized, stride, pointer);
	corners = pointer;
}

/* Two triangles for each rectangle: vertex 4 is opposite vertex 0. */
void glDrawArrays(GLenum mode, GLint first, GLsizei count) {
	NEXT(glDrawArrays);
	next(mode, first, count);
	for (const GLfloat *v = corners; in_pass && v < corners + (ptrdiff_t)count * 2; v += 12) {
		pixels += fabs((v[8] - v[0]) * (v[9] - v[1])) * box_pixels;
	}
}
