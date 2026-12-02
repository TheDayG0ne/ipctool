#include "x86_report.h"
#include "cjson/cYAML.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void file(const char *root, const char *path, const char *data) {
    char name[1024]; snprintf(name, sizeof(name), "%s/%s", root, path);
    FILE *f = fopen(name, "w"); assert(f); fputs(data, f); fclose(f);
}
int main(void) {
    char root[] = "/tmp/ipctool-x86-XXXXXX", path[1024]; assert(mkdtemp(root));
    snprintf(path, sizeof(path), "%s/proc", root); assert(!mkdir(path, 0700));
    file(root, "proc/cpuinfo", "processor : 0\nmodel name : Test: \"CPU\"\nvendor_id : GenuineIntel\nflags : fpu hypervisor\nprocessor : 1\n");
    file(root, "proc/meminfo", "MemTotal: 12345 kB\n");
    cJSON *r = x86_report(root);
    cJSON *board = cJSON_GetObjectItem(r, "board");
    assert(!strcmp(cJSON_GetObjectItem(board, "type")->valuestring, "virtual"));
    assert(cJSON_GetObjectItem(cJSON_GetObjectItem(r, "chip"), "logical_cpus")->valueint == 2);
    char *yaml = cYAML_Print(r); assert(yaml && strstr(yaml, "CPU")); free(yaml); cJSON_Delete(r);
    file(root, "proc/cpuinfo", "processor : 0\nflags : fpu\n");
    r = x86_report(root); board = cJSON_GetObjectItem(r, "board");
    assert(!strcmp(cJSON_GetObjectItem(board, "type")->valuestring, "unknown"));
    assert(!strcmp(cJSON_GetObjectItem(cJSON_GetObjectItem(r, "usb"), "status")->valuestring, "unknown"));
    cJSON_Delete(r);
    snprintf(path, sizeof(path), "mkdir -p %s/sys/bus/usb/devices/1-1 %s/sys/bus/usb/devices/1-1:1.0 %s/usr/lib", root, root, root); assert(system(path) == 0);
    file(root, "sys/bus/usb/devices/1-1:1.0/bInterfaceClass", "0e\n");
    file(root, "sys/bus/usb/devices/1-1:1.0/bInterfaceSubClass", "01\n");
    file(root, "sys/bus/usb/devices/1-1/idVendor", "1234\n");
    file(root, "sys/bus/usb/devices/1-1/product", "Camera: \"test\"\n");
    file(root, "usr/lib/os-release", "OPENIPC_VERSION=1.2\nBUILD_ID=\"build-1\"\n");
    r = x86_report(root);
    cJSON *usb = cJSON_GetObjectItem(r, "usb");
    assert(cJSON_GetArraySize(cJSON_GetObjectItem(usb, "uvc")) == 1);
    assert(!strcmp(cJSON_GetObjectItem(cJSON_GetObjectItem(r, "firmware"), "build_id")->valuestring, "build-1"));
    yaml = cYAML_Print(r); assert(yaml && strstr(yaml, "Camera")); free(yaml); cJSON_Delete(r);
    snprintf(path, sizeof(path), "rm -rf %s/sys %s/usr", root, root); assert(system(path) == 0);
    snprintf(path, sizeof(path), "%s/proc/cpuinfo", root); unlink(path);
    snprintf(path, sizeof(path), "%s/proc/meminfo", root); unlink(path);
    snprintf(path, sizeof(path), "%s/proc", root); rmdir(path); rmdir(root);
    puts("x86 report fixtures passed"); return 0;
}
