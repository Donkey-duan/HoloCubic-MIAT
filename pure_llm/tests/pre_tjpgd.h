/* pre_tjpgd.h - forced include for compiling the reference tjpgd.c with MinGW:
 * load the C library headers first, then hide _WIN32 so tjpgd.h uses <stdint.h>. */
#include <string.h>
#include <stdint.h>
#undef _WIN32
