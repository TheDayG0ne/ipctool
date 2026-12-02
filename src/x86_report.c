/* Read-only x86 survey. Never probe camera SoC registers on a PC. */
#include "x86_report.h"
#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/utsname.h>

static int read_value(const char *root, const char *path, char *out, size_t n) {
    char name[4096];
    if (snprintf(name, sizeof(name), "%s%s", root, path) >= (int)sizeof(name)) return 0;
    FILE *f = fopen(name, "r");
    if (!f) return 0;
    int ok = fgets(out, n, f) != NULL;
    fclose(f);
    if (!ok) return 0;
    out[strcspn(out, "\r\n")] = 0;
    return *out != 0;
}
static void field(cJSON *obj, const char *key, const char *root, const char *path) {
    char value[1024];
    if (read_value(root, path, value, sizeof(value))) cJSON_AddStringToObject(obj, key, value);
}
static int has_word(const char *s, const char *word) {
    size_t n = strlen(word);
    const char *start = s;
    while ((s = strstr(s, word))) {
        if ((s == start || isspace((unsigned char)s[-1])) &&
            (!s[n] || isspace((unsigned char)s[n]))) return 1;
        s += n;
    }
    return 0;
}
static void release(cJSON *firmware, const char *root) {
    char path[4096], line[2048];
    snprintf(path, sizeof(path), "%s/etc/os-release", root);
    FILE *f = fopen(path, "r");
    if (!f) { snprintf(path, sizeof(path), "%s/usr/lib/os-release", root); f = fopen(path, "r"); }
    if (!f) return;
    const char *keys[] = {"OPENIPC_VERSION", "BUILD_ID", "BUILD_SHA", "BUILD_PLATFORM", "GITHUB_VERSION"};
    const char *names[] = {"version", "build_id", "build_sha", "build_platform", "github_version"};
    while (fgets(line, sizeof(line), f)) {
        for (size_t i = 0; i < sizeof(keys)/sizeof(keys[0]); i++) {
            size_t len = strlen(keys[i]);
            if (strncmp(line, keys[i], len) || line[len] != '=') continue;
            char *v = line + len + 1; v[strcspn(v, "\r\n")] = 0;
            size_t l = strlen(v);
            if (l >= 2 && (v[0] == '"' || v[0] == '\'') && v[l-1] == v[0]) {
                char quote = *v++; v[l-2] = 0;
                if (quote == '"') {
                    char *r = v, *w = v;
                    while (*r) { if (*r == '\\' && r[1] && strchr("\\\"$`", r[1])) r++; *w++ = *r++; }
                    *w = 0;
                }
            }
            if (*v) cJSON_AddStringToObject(firmware, names[i], v);
        }
    }
    fclose(f);
}
cJSON *x86_report(const char *root) {
    cJSON *report = cJSON_CreateObject(), *cpu = cJSON_CreateObject();
    cJSON *machine = cJSON_CreateObject(), *firmware = cJSON_CreateObject();
    cJSON_AddItemToObject(report, "chip", cpu);
    cJSON_AddItemToObject(report, "board", machine);
    char path[4096], line[4096], flags[4096] = "", vendor[1024] = "", product[1024] = "";
    snprintf(path, sizeof(path), "%s/proc/cpuinfo", root);
    FILE *f = fopen(path, "r"); int count = 0, model = 0, cpuvendor = 0, mhz = 0;
    if (f) {
        while (fgets(line, sizeof(line), f)) {
            char *colon = strchr(line, ':'); if (!colon) continue;
            *colon++ = 0; char *end = line + strlen(line);
            while (end > line && isspace((unsigned char)end[-1])) *--end = 0;
            while (isspace((unsigned char)*colon)) colon++;
            colon[strcspn(colon, "\r\n")] = 0;
            if (!strcmp(line, "processor")) count++;
            else if (!strcmp(line, "model name") && !model++) cJSON_AddStringToObject(cpu, "model", colon);
            else if (!strcmp(line, "vendor_id") && !cpuvendor++) cJSON_AddStringToObject(cpu, "vendor", colon);
            else if (!strcmp(line, "cpu MHz") && !mhz++) cJSON_AddStringToObject(cpu, "mhz", colon);
            else if (!strcmp(line, "flags") && !*flags) snprintf(flags, sizeof(flags), " %s", colon);
        }
        fclose(f);
    }
    if (count) cJSON_AddNumberToObject(cpu, "logical_cpus", count);
    read_value(root, "/sys/class/dmi/id/sys_vendor", vendor, sizeof(vendor));
    read_value(root, "/sys/class/dmi/id/product_name", product, sizeof(product));
    if (*vendor) cJSON_AddStringToObject(machine, "vendor", vendor);
    if (*product) cJSON_AddStringToObject(machine, "model", product);
    const char *type = "unknown", *evidence = "no conclusive virtualization evidence";
    if (has_word(flags, "hypervisor")) { type = "virtual"; evidence = "CPU hypervisor flag"; }
    else {
        char dmi[2100]; snprintf(dmi, sizeof(dmi), "%s %s", vendor, product);
        for (char *p = dmi; *p; p++) *p = (char)tolower((unsigned char)*p);
        if (strstr(dmi, "qemu") || strstr(dmi, "kvm") || strstr(dmi, "vmware") || strstr(dmi, "virtualbox") || strstr(dmi, "virtual machine") || strstr(dmi, "xen") || strstr(dmi, "bochs")) {
            type = "virtual"; evidence = "DMI virtualization identifier";
        }
    }
    cJSON_AddStringToObject(machine, "type", type);
    cJSON_AddStringToObject(machine, "evidence", evidence);
    cJSON *ram = cJSON_CreateObject();
    snprintf(path, sizeof(path), "%s/proc/meminfo", root); f = fopen(path, "r");
    if (f) { while (fgets(line, sizeof(line), f)) { unsigned long kb; if (sscanf(line, "MemTotal: %lu kB", &kb) == 1) { cJSON_AddNumberToObject(ram, "total_kb", (double)kb); break; } } fclose(f); }
    if (ram->child) cJSON_AddItemToObject(report, "ram", ram); else cJSON_Delete(ram);
    release(firmware, root);
    if (firmware->child) cJSON_AddItemToObject(report, "firmware", firmware); else cJSON_Delete(firmware);
    cJSON *usb = cJSON_CreateObject(), *devices = cJSON_CreateArray();
    cJSON_AddItemToObject(report, "usb", usb);
    snprintf(path, sizeof(path), "%s/sys/bus/usb/devices", root); DIR *dir = opendir(path);
    cJSON_AddStringToObject(usb, "status", dir ? "available" : "unknown");
    cJSON_AddItemToObject(usb, "uvc", devices);
    if (dir) {
        struct dirent *de;
        while ((de = readdir(dir))) {
            char *sep = strchr(de->d_name, ':'); if (!sep || de->d_name[0] == '.') continue;
            char iface[4096], value[1024];
            snprintf(iface, sizeof(iface), "/sys/bus/usb/devices/%s/bInterfaceClass", de->d_name);
            if (!read_value(root, iface, value, sizeof(value)) || strtol(value, NULL, 16) != 14) continue;
            snprintf(iface, sizeof(iface), "/sys/bus/usb/devices/%s/bInterfaceSubClass", de->d_name);
            if (!read_value(root, iface, value, sizeof(value)) || strtol(value, NULL, 16) != 1) continue;
            char device[256]; size_t n = (size_t)(sep - de->d_name); if (n >= sizeof(device)) continue;
            memcpy(device, de->d_name, n); device[n] = 0;
            int seen = 0; cJSON *item;
            cJSON_ArrayForEach(item, devices) { cJSON *id = cJSON_GetObjectItemCaseSensitive(item, "device"); if (id && !strcmp(id->valuestring, device)) seen = 1; }
            if (seen) continue;
            item = cJSON_CreateObject(); cJSON_AddItemToArray(devices, item);
            cJSON_AddStringToObject(item, "device", device);
            const char *files[] = {"idVendor", "idProduct", "manufacturer", "product"};
            const char *names[] = {"vendor_id", "product_id", "manufacturer", "product"};
            for (size_t i = 0; i < 4; i++) { snprintf(iface, sizeof(iface), "/sys/bus/usb/devices/%s/%s", device, files[i]); field(item, names[i], root, iface); }
        }
        closedir(dir);
    }
    return report;
}
