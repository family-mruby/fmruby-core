/* Prism's memory from the pool of paot_make, as on the board (test/make.c) */
#include <stddef.h>
void *make_prism_realloc(void *p, size_t n);
void *make_prism_calloc(size_t k, size_t n);
#define xmalloc(n) make_prism_realloc(NULL, (n))
#define xrealloc(p, n) make_prism_realloc((p), (n))
#define xcalloc(k, n) make_prism_calloc((k), (n))
#define xfree(p) ((void)make_prism_realloc((p), 0))
