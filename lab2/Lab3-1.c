#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>

typedef struct {
    long pid;
    long ppid;
    char state;
    long threads;
    unsigned long vsize_kb;
    unsigned long rss_kb;
    unsigned long uid;
    char user[32];
    char name[64];
    char cmd[256];
} ProcInfo;

static void trim_newline(char *s) {
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == '\n' || s[n - 1] == '\r')) {
        s[n - 1] = '\0';
        n--;
    }
}

static int is_all_digits(const char *s) {
    if (!s || !*s) return 0;
    for (const unsigned char *p = (const unsigned char *)s; *p; ++p) {
        if (!isdigit(*p)) return 0;
    }
    return 1;
}

static void uid_to_user(unsigned long uid, char *out, size_t outsz) {
    struct passwd *pw = getpwuid((uid_t)uid);
    if (pw && pw->pw_name) {
        snprintf(out, outsz, "%s", pw->pw_name);
    } else {
        snprintf(out, outsz, "%lu", uid);
    }
}

static void sanitize_cmd(char *s) {
    for (char *p = s; *p; ++p) {
        if (*p == '\n' || *p == '\r' || *p == '\t') *p = ' ';
        if ((unsigned char)*p < 0x20) *p = ' ';
    }
}

static int read_cmdline(long pid, char *out, size_t outsz) {
    char path[64];
    snprintf(path, sizeof(path), "/proc/%ld/cmdline", pid);
    FILE *f = fopen(path, "rb");
    if (!f) return 0;

    size_t n = fread(out, 1, outsz - 1, f);
    fclose(f);
    if (n == 0) {
        out[0] = '\0';
        return 0;
    }
    out[n] = '\0';

    /* cmdline arguments are separated by '\0' */
    for (size_t i = 0; i + 1 < n; ++i) {
        if (out[i] == '\0') out[i] = ' ';
    }
    /* ensure final terminator */
    out[n] = '\0';
    /* trim trailing spaces/null artifacts */
    while (n > 0 && (out[n - 1] == ' ' || out[n - 1] == '\0')) {
        out[n - 1] = '\0';
        n--;
    }
    sanitize_cmd(out);
    return out[0] != '\0';
}

static int read_status(long pid, ProcInfo *p) {
    char path[64];
    snprintf(path, sizeof(path), "/proc/%ld/status", pid);
    FILE *f = fopen(path, "r");
    if (!f) return 0;

    char line[512];
    int have_name = 0, have_state = 0, have_ppid = 0, have_uid = 0;
    int have_threads = 0, have_vmsize = 0, have_vmrss = 0;

    while (fgets(line, sizeof(line), f)) {
        if (strncmp(line, "Name:", 5) == 0) {
            char *v = line + 5;
            while (*v == ' ' || *v == '\t') v++;
            trim_newline(v);
            snprintf(p->name, sizeof(p->name), "%s", v);
            have_name = 1;
        } else if (strncmp(line, "State:", 6) == 0) {
            char *v = line + 6;
            while (*v == ' ' || *v == '\t') v++;
            p->state = *v ? *v : '?';
            have_state = 1;
        } else if (strncmp(line, "PPid:", 5) == 0) {
            p->ppid = strtol(line + 5, NULL, 10);
            have_ppid = 1;
        } else if (strncmp(line, "Uid:", 4) == 0) {
            unsigned long uid = 0;
            sscanf(line + 4, "%lu", &uid);
            p->uid = uid;
            have_uid = 1;
        } else if (strncmp(line, "Threads:", 8) == 0) {
            p->threads = strtol(line + 8, NULL, 10);
            have_threads = 1;
        } else if (strncmp(line, "VmSize:", 7) == 0) {
            unsigned long kb = 0;
            sscanf(line + 7, "%lu", &kb);
            p->vsize_kb = kb;
            have_vmsize = 1;
        } else if (strncmp(line, "VmRSS:", 6) == 0) {
            unsigned long kb = 0;
            sscanf(line + 6, "%lu", &kb);
            p->rss_kb = kb;
            have_vmrss = 1;
        }

        if (have_name && have_state && have_ppid && have_uid &&
            have_threads && have_vmsize && have_vmrss) {
            /* got everything we care about */
            break;
        }
    }

    fclose(f);

    if (!have_name) snprintf(p->name, sizeof(p->name), "(unknown)");
    if (!have_state) p->state = '?';
    if (!have_uid) p->uid = 0;
    if (!have_threads) p->threads = 0;
    if (!have_ppid) p->ppid = 0;
    (void)have_vmsize;
    (void)have_vmrss;
    return have_name || have_state || have_ppid;
}

static int cmp_pid(const void *a, const void *b) {
    const ProcInfo *pa = (const ProcInfo *)a;
    const ProcInfo *pb = (const ProcInfo *)b;
    if (pa->pid < pb->pid) return -1;
    if (pa->pid > pb->pid) return 1;
    return 0;
}

static void print_ellipsis(const char *s, int maxw) {
    int len = (int)strlen(s);
    if (len <= maxw) {
        printf("%-*s", maxw, s);
        return;
    }
    if (maxw <= 3) {
        for (int i = 0; i < maxw; ++i) putchar('.');
        return;
    }
    for (int i = 0; i < maxw - 3; ++i) putchar(s[i]);
    printf("...");
}

int main(void) {
    DIR *dir = opendir("/proc");
    if (!dir) {
        perror("opendir /proc");
        return 1;
    }

    size_t cap = 256;
    size_t count = 0;
    ProcInfo *procs = (ProcInfo *)calloc(cap, sizeof(ProcInfo));
    if (!procs) {
        perror("calloc");
        closedir(dir);
        return 1;
    }

    struct dirent *ent;
    while ((ent = readdir(dir)) != NULL) {
        if (!is_all_digits(ent->d_name)) continue;

        long pid = strtol(ent->d_name, NULL, 10);
        if (pid <= 0) continue;

        ProcInfo p;
        memset(&p, 0, sizeof(p));
        p.pid = pid;

        if (!read_status(pid, &p)) {
            /* process may have exited or be unreadable */
            continue;
        }

        uid_to_user(p.uid, p.user, sizeof(p.user));

        if (!read_cmdline(pid, p.cmd, sizeof(p.cmd))) {
            /* kernel thread or no cmdline: show [name] */
            snprintf(p.cmd, sizeof(p.cmd), "[%s]", p.name);
        }

        if (count == cap) {
            size_t newcap = cap * 2;
            ProcInfo *tmp = (ProcInfo *)realloc(procs, newcap * sizeof(ProcInfo));
            if (!tmp) {
                perror("realloc");
                free(procs);
                closedir(dir);
                return 1;
            }
            /* zero new area */
            memset(tmp + cap, 0, (newcap - cap) * sizeof(ProcInfo));
            procs = tmp;
            cap = newcap;
        }
        procs[count++] = p;
    }
    closedir(dir);

    qsort(procs, count, sizeof(ProcInfo), cmp_pid);

    printf("Process Status Table (from /proc)\n");
    printf("Total processes: %zu\n\n", count);

    printf("%-7s %-7s %-5s %-12s %-7s %-10s %-10s %-24s %-s\n",
           "PID", "PPID", "STATE", "USER", "THR", "VSZ(KB)", "RSS(KB)", "NAME", "COMMAND");
    printf("%-7s %-7s %-5s %-12s %-7s %-10s %-10s %-24s %-s\n",
           "-------", "-------", "-----", "------------", "-------",
           "----------", "----------", "------------------------",
           "----------------------------------------");

    for (size_t i = 0; i < count; ++i) {
        const ProcInfo *p = &procs[i];
        char namebuf[25];
        char cmdbuf[61];

        snprintf(namebuf, sizeof(namebuf), "%s", p->name);
        snprintf(cmdbuf, sizeof(cmdbuf), "%s", p->cmd);

        printf("%-7ld %-7ld %-5c %-12s %-7ld %-10lu %-10lu ",
               p->pid, p->ppid, p->state, p->user, p->threads, p->vsize_kb, p->rss_kb);
        print_ellipsis(namebuf, 24);
        printf(" ");
        print_ellipsis(cmdbuf, 60);
        printf("\n");
    }

    printf("\nState legend: R=Running, S=Sleeping, D=Disk sleep, Z=Zombie, T=Stopped, t=Tracing stop, I=Idle, X=Dead\n");

    free(procs);
    return 0;
}
