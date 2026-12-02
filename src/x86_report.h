#ifndef X86_REPORT_H
#define X86_REPORT_H
#include "cjson/cJSON.h"
/* root is empty on a live system; a directory prefix permits offline tests. */
cJSON *x86_report(const char *root);
#endif
