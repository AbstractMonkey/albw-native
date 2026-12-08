/* An executable linked like build/albw (-rdynamic, -no-pie) that defines native/platform/gl.h's GL
 * function pointers with the very GL_DEFINE line of native/platform/platform.c (tools/run_host_tests.sh
 * cuts it into gl_define.inc). The runner checks its .dynsym for gl* symbols and preloads
 * gl_interpose_probe.c into it, as Steam preloads its overlay (GitHub #82). Built with -DGL_HIDDEN= it is
 * the v0.4.0 binary: the control that must be caught. */
#include "gl.h"
#include <stdio.h>

#include "gl_define.inc"

int main(void) {
    /* nothing resolved them: the pointers are still NULL, and the probe has not changed that */
    printf("gl_export_test: main reached (glGetString pointer %s)\n", glGetString ? "set" : "NULL");
    return glGetString != NULL;
}
