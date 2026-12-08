#include "../syscall.h"
#include "../lib/stdio.h"
#include "../lib/string.h"
#include "../lib/app.h"

OSLET_APP("Shell", OSLET_KIND_AGIX, "C:/OSLET/ICONS/AGIX.ICO", OSLET_APP_FLAG_NONE);

#define COLOR_PROMPT_BG    COLOR_BLACK
#define COLOR_PROMPT_FG    COLOR_LIGHT_GREEN
#define COLOR_NORMAL_BG    COLOR_BLACK
#define COLOR_NORMAL_FG    COLOR_LIGHT_GRAY
#define COLOR_ERROR_BG     COLOR_BLACK
#define COLOR_ERROR_FG     COLOR_LIGHT_RED
#define COLOR_INFO_BG      COLOR_BLACK
#define COLOR_INFO_FG      COLOR_LIGHT_CYAN
#define COLOR_DIR_FG       COLOR_YELLOW 

#define MAX_ARGS 16
#define FAT32_MAX_PATH 256

#define COMMAND_COUNT (sizeof(commands) / sizeof((commands)[0]))

#define printf paged_printf

const char *shell_version = "0.7.1";

static int pager_enabled = 0;
static int pager_line_count = 0;
static int pager_cancelled = 0;
static int pager_column = 0;

static void paged_write(const char *str) {
    if (pager_cancelled) return;
    if (!pager_enabled) {
        sys_write(str);
        return;
    }

    sys_console_info_t console;
    if (sys_console_info(&console) != 0 || !console.cols || !console.rows) {
        sys_write("Error: cannot determine console size\n");
        pager_cancelled = 1;
        return;
    }
    int cols = (int)console.cols;
    int lines = console.rows > 1 ? (int)console.rows - 1 : 1;
    char buf[512];
    int used = 0;
    while (*str) {
        char c = *str++;
        if (c == '\r') {
            pager_column = 0;
        } else if (c == '\n') {
            pager_column = 0;
            pager_line_count++;
        } else if (c == '\b') {
            if (pager_column > 0) pager_column--;
        } else {
            if (pager_column >= cols) {
                pager_column = 0;
                pager_line_count++;
            }
            if (c == '\t') {
                pager_column = (pager_column + 4) & ~3;
                if (pager_column > cols) pager_column = cols;
            } else {
                pager_column++;
            }
        }
        buf[used++] = c;
        if (used == (int)sizeof(buf) - 1 || pager_line_count >= lines || !*str) {
            buf[used] = '\0';
            sys_write(buf);
            used = 0;
        }
        if (pager_line_count >= lines) {
            sys_write("\nPress any key to continue");
            int key = sys_getchar();
            sys_write("\r                      \r");
            pager_line_count = 0;
            pager_column = 0;
            if (key == 27 || key == 'q' || key == 'Q' || key == 255) {
                pager_cancelled = 1;
                return;
            }
        }
    }
}

static int paged_printf(const char *fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    int len = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    buf[sizeof(buf) - 1] = '\0';
    size_t slen = strlen(buf);
    utf8_to_cp437_string(buf, slen);
    paged_write(buf);
    return len;
}

static int compare_entries(const void *a, const void *b) {
    const sys_dirent_t *ea = (const sys_dirent_t*)a;
    const sys_dirent_t *eb = (const sys_dirent_t*)b;

    if (ea->is_directory && !eb->is_directory) return -1;
    if (!ea->is_directory && eb->is_directory) return 1;

    return strcasecmp(ea->name, eb->name);
}

static int match_filename(const char *pattern, const char *name) {
    if (!strcmp(pattern, "*.*")) return 1;
    return str_match_wildcard(pattern, name);
}

typedef void (*CommandFunc)(int argc, char *argv[]);

typedef struct {
    const char* comm;
    const char* name;
    const char* desc;
    CommandFunc func;
} Command;

static void cmd_help(int argc, char *argv[]);
static void cmd_exit(int argc, char *argv[]);
static void cmd_mem(int argc, char *argv[]);
static void cmd_rtc(int argc, char *argv[]);
static void cmd_heap(int argc, char *argv[]);
static void cmd_cat(int argc, char *argv[]);
static void cmd_cd(int argc, char *argv[]);
static void cmd_echo(int argc, char *argv[]);
static void cmd_ls(int argc, char *argv[]);
static void cmd_mkdir(int argc, char *argv[]);
static void cmd_rm(int argc, char *argv[]);
static void cmd_rmdir(int argc, char *argv[]);
static void cmd_ps(int argc, char *argv[]);
static void cmd_kill(int argc, char *argv[]);
static void cmd_uptime(int argc, char *argv[]);
static void cmd_cls(int argc, char *argv[]);
static void cmd_shutdown(int argc, char *argv[]);
static void cmd_reboot(int argc, char *argv[]);
static void cmd_cp(int argc, char *argv[]);
static void cmd_mv(int argc, char *argv[]);
static void cmd_ren(int argc, char *argv[]);
static void cmd_find(int argc, char *argv[]);
static void cmd_ver(int argc, char *argv[]);

static const Command commands[] = {
    { "cat",    "cat <file>",          "Display file contents",      cmd_cat },
    { "cd",     "cd <dir>",            "Change directory",           cmd_cd },
    { "cls",    "cls",                 "Clear screen",               cmd_cls },
    { "cp",     "cp <src> <dst>",      "Alias of 'copy'",            cmd_cp },
    { "copy",   "copy <src> <dst>",    "Copy file",                  cmd_cp },
    { "echo",   "echo <text> <file>",  "Write text to a new file",   cmd_echo },
    { "heap",   "heap",                "Show heap statistics",       cmd_heap },
    { "help",   "help",                "Show this command list",     cmd_help },
    { "dir",    "dir <path>",          "List directory",             cmd_ls },
    { "ls",     "ls <path>",           "Alias of 'dir'",             cmd_ls },
    { "mem",    "mem",                 "Show memory statistics",     cmd_mem },
    { "mkdir",  "mkdir <dir>",         "Create directory",           cmd_mkdir },
    { "mv",     "mv <src> <dst>",      "Alias of 'move'",            cmd_mv },
    { "move",   "move <src> <dst>",    "Move file",                  cmd_mv },
    { "ps",     "ps",                  "List running tasks",         cmd_ps },
    { "kill",   "kill <tid|name>",     "Kill a process",             cmd_kill },
    { "ren",    "ren <old> <new>",     "Rename file",                cmd_ren },
    { "rm",     "rm <file>",           "Alias of 'del'",             cmd_rm },
    { "del",    "del <file>",          "Delete file",                cmd_rm },
    { "find",   "find <pattern>",      "Find files corresponding to pattern", cmd_find },
    { "rmdir",  "rmdir <dir>",         "Remove directory",           cmd_rmdir },
    { "ver",    "ver",                 "Display system version",     cmd_ver },
    { "time",   "time",                "Show current time and date", cmd_rtc },
    { "uptime", "uptime",              "Show system uptime",         cmd_uptime },
    { "shutdown", "shutdown",          "Power off computer",         cmd_shutdown },
    { "reboot",   "reboot",            "Restart computer",           cmd_reboot },
    { "exit",   "exit",                "Exit shell",                 cmd_exit }
};

static char current_path[FAT32_MAX_PATH];
static int return_to_desktop_on_exit = 0;
static int terminal_mode = 0;
static int parse_args(char *line, char *argv[], int max_args);

static int find_program(const char *cmd, char *out, size_t size) {
    const char *base = cmd;
    int has_path = 0;
    for (const char *p = cmd; *p; p++) {
        if (*p == '/' || *p == ':') {
            has_path = 1;
            base = p + 1;
        }
    }
    if (!*base) return -1;
    int has_ext = strchr(base, '.') != NULL;
    const char *prefixes[] = { "", "C:/OSLET/", "C:/OSLET/START/", "C:/PROGRAMS/" };
    for (int i = 0; i < (has_path ? 1 : (int)(sizeof(prefixes) / sizeof(prefixes[0]))); i++) {
        for (int extension = 0; extension <= !has_ext; extension++) {
            int len = snprintf(out, size, "%s%s%s", prefixes[i], cmd,
                               extension ? ".elf" : "");
            if (len < 0 || (size_t)len >= size) return -1;
            sys_dirent_t entry;
            int status = sys_stat(out, &entry);
            if (status == 0 && !entry.is_directory) return 1;
            if (status != 0 && status != SYS_STAT_NOT_FOUND) return -1;
        }
    }
    return 0;
}

static void sort_commands(Command* arr, int count) {
    for (int i = 0; i < count - 1; i++) {
        for (int j = 0; j < count - i - 1; j++) {
            if (strcmp(arr[j].name, arr[j+1].name) > 0) {
                Command tmp = arr[j];
                arr[j] = arr[j+1];
                arr[j+1] = tmp;
            }
        }
    }
}

static void print_prompt(void) {
    memset(current_path, 0, sizeof(current_path));
    char *result = sys_getcwd(current_path, sizeof(current_path));
    
    if (!result || current_path[0] == '\0') strcpy(current_path, "?");
    
    str_toupper(current_path);
    sys_setcolor(COLOR_PROMPT_BG, COLOR_PROMPT_FG);
    printf("%s>", current_path);
    sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
}

__attribute__((section(".entry"), used))
void _start(void) {
    char start_args[256] = "";

    sys_shell_set(shell_version);
    if (sys_getargs(start_args, sizeof(start_args))) {
        if (!strcasecmp(start_args, "/d")) return_to_desktop_on_exit = 1;
        if (!strcasecmp(start_args, "/terminal")) terminal_mode = 1;
    }

    sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
    char line[128];
    char original[sizeof(line)];
    char *argv[MAX_ARGS];
    memset(argv, 0, sizeof(argv));
    int argc;

    printf("osLET %s, EinarTheSad 2025-2026\n\n", (const char *)(uintptr_t)sys_version());

    for (;;) {
        pager_enabled = 0;
        pager_cancelled = 0;
        print_prompt();
        int n = sys_readline(line, sizeof(line));
        if (n < 0) sys_exit();
        if (n == 0) continue;
        if (n >= 126) {
            printf("Command line too long\n");
            continue;
        }
        
        /* Trim newlines */
        while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r'))
            line[--n] = '\0';
        
        if (line[0] == '\0') continue;

        strcpy(original, line);
        argc = parse_args(line, argv, MAX_ARGS);

        if (argc < 0) {
            printf("Invalid command line (quotes or too many arguments)\n");
            continue;
        }
        if (argc == 0)
            continue;

        pager_enabled = 0;
        pager_line_count = 0;
        pager_cancelled = 0;
        pager_column = 0;

        char *cmd = argv[0];

        if (((cmd[0] | 32) >= 'a' && (cmd[0] | 32) <= 'z') && cmd[1] == ':' &&
            (!cmd[2] || (cmd[2] == '/' && !cmd[3]))) {
            char root[4] = { (char)toupper(cmd[0]), ':', '/', '\0' };
            if (sys_chdir(root) != 0) {
                sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
                printf("Error: drive %c: is not ready\n", root[0]);
                sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
            }
            continue;
        }

        int found = 0;

        for (size_t i = 0; i < sizeof(commands) / sizeof(commands[0]); i++) {
            if (!strcasecmp(cmd, commands[i].comm)) {
                found = 1;
                if (commands[i].func) {
                    if (commands[i].func == cmd_help || commands[i].func == cmd_cat ||
                        commands[i].func == cmd_ls || commands[i].func == cmd_find ||
                        commands[i].func == cmd_ps) {
                        for (int j = 1; j < argc; j++) {
                            if (!strcasecmp(argv[j], "/p")) {
                                pager_enabled = 1;
                                for (int k = j; k < argc - 1; k++) argv[k] = argv[k + 1];
                                argv[--argc] = NULL;
                                break;
                            }
                        }
                    }
                    int min_args = 1, max_args = 1;
                    if (commands[i].func == cmd_cd || commands[i].func == cmd_ls) {
                        max_args = 2;
                    } else if (commands[i].func == cmd_cp || commands[i].func == cmd_mv ||
                               commands[i].func == cmd_ren || commands[i].func == cmd_echo) {
                        min_args = max_args = 3;
                    } else if (commands[i].func == cmd_cat || commands[i].func == cmd_mkdir ||
                               commands[i].func == cmd_rm || commands[i].func == cmd_rmdir ||
                               commands[i].func == cmd_find || commands[i].func == cmd_kill) {
                        min_args = max_args = 2;
                    }
                    if (argc < min_args || argc > max_args) {
                        printf("Usage: %s\n", commands[i].name);
                        break;
                    }
                    commands[i].func(argc, argv);
                }
                break;
            }
        }

        pager_enabled = 0;

        if (!found) {
            char bin_path[FAT32_MAX_PATH];
            int bin_found = find_program(cmd, bin_path, sizeof(bin_path));
            if (bin_found < 0) {
                printf("Error: cannot search for '%s'\n", cmd);
                continue;
            }
            
            if (bin_found) {
                const char *args = original;
                int quoted = 0;
                while (*args == ' ' || *args == '\t') args++;
                while (*args && (quoted || (*args != ' ' && *args != '\t'))) {
                    if (*args == '"') quoted = !quoted;
                    args++;
                }
                while (*args == ' ' || *args == '\t') args++;
                
                oslet_launch_context_t launch_context =
                    terminal_mode ? OSLET_LAUNCH_FROM_TERMINAL : OSLET_LAUNCH_FROM_AGIX;
                int launch_result = oslet_launch_program_wait(bin_path, args, launch_context, NULL);

                if (launch_result == OSLET_LAUNCH_WRONG_MODE) {
                    printf("This program cannot be run in AGIX mode\n");
                } else if (launch_result != OSLET_LAUNCH_OK) {
                    sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
                    printf("Could not execute %s\n", bin_path);
                    sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
                }
                continue;
            }
            
            sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
            printf("Unknown command: ");
            sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
            printf("'%s'\n", cmd);
        }
    }
}

static int parse_args(char *line, char *argv[], int max_args) {
    int argc = 0;
    char *src = line;
    char *dst = line;
    while (*src) {
        while (*src == ' ' || *src == '\t') src++;
        if (!*src) break;
        if (argc >= max_args - 1) return -1;
        argv[argc++] = dst;
        int quoted = 0;
        while (*src && (quoted || (*src != ' ' && *src != '\t'))) {
            if (*src == '"') {
                quoted = !quoted;
                src++;
            } else {
                *dst++ = *src++;
            }
        }
        if (quoted) return -1;
        while (*src == ' ' || *src == '\t') src++;
        *dst++ = '\0';
    }
    argv[argc] = NULL;
    return argc;
}

static void cmd_help(int argc, char *argv[]) {
    (void)argc; (void)argv;
    Command sorted[sizeof(commands) / sizeof(commands[0])];
    for (size_t i = 0; i < COMMAND_COUNT; i++)
        sorted[i] = commands[i];

    sort_commands(sorted, COMMAND_COUNT);

    sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
    printf("\nAvailable commands:\n\n");

    for (size_t i = 0; i < COMMAND_COUNT && !pager_cancelled; i++) {
        sys_setcolor(COLOR_INFO_BG, COLOR_INFO_FG);
        printf("  %-22s", sorted[i].name);

        sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
        printf("%s\n", sorted[i].desc);
    }
}

static void cmd_kill(int argc, char *argv[]) {
    if (argc < 2) {
        sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
        printf("Usage: kill <tid|name>\n");
        sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
        return;
    }

    const char *target = argv[1];

    /* Determine if target is numeric TID */
    int is_num = 1;
    for (const char *p = target; *p; p++) {
        if (*p < '0' || *p > '9') { is_num = 0; break; }
    }

    if (is_num) {
        int tid = 0;
        for (const char *p = target; *p; p++) {
            int digit = *p - '0';
            if (tid > (2147483647 - digit) / 10) {
                printf("Invalid TID: %s\n", target);
                return;
            }
            tid = tid * 10 + digit;
        }
        if (tid <= 0) {
            sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
            printf("Invalid TID: %s\n", target);
            sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
            return;
        }

        int r = sys_kill(tid);
        if (r == 0) {
            printf("Killed %d\n", tid);
        } else {
            sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
            printf("Failed to kill %d\n", tid);
            sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
        }
        return;
    }

    /* Kill by name (case-insensitive exact match) */
    sys_taskinfo_t tasks[64];
    int count = sys_get_tasks(tasks, 64);
    if (count <= 0) {
        sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
        printf("No tasks available\n");
        sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
        return;
    }

    int killed = 0;
    int matched = 0;
    for (int i = 0; i < count; i++) {
        if (!strcasecmp(tasks[i].name, target)) {
            matched++;
            int r = sys_kill(tasks[i].tid);
            if (r == 0) {
                printf("Killed %u (%s)\n", tasks[i].tid, tasks[i].name);
                killed++;
            } else {
                sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
                printf("Failed to kill %u (%s)\n", tasks[i].tid, tasks[i].name);
                sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
            }
        }
    }

    if (matched == 0) {
        sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
        printf("No matching process '%s'\n", target);
        sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
    } else {
        printf("Killed %d process(es)\n", killed);
    }
    if (count == 64) printf("Task list may be incomplete\n");
}

static void cmd_exit(int argc, char *argv[]) {
    (void)argc; (void)argv;
    printf("This action will result in exiting the shell program.\nMake sure you know what you are doing! Proceed? (Y/N) ");
    char conf[80] = "";
    if (sys_readline(conf, sizeof(conf)) < 0) return;
    if (!strcmp(conf,"Y") || !strcmp(conf,"y")) {
        if (return_to_desktop_on_exit) {
            int tid = sys_spawn_async_args("C:/DESKTOP.ELF", "/text");
            if (tid <= 0) {
                sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
                printf("\nCould not return to desktop.\n");
                sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
                return;
            }
        }
        sys_exit();
    }
}

static void cmd_mem(int argc, char *argv[]) {
    (void)argc; (void)argv;
    sys_meminfo_t meminfo = {0};
    if (sys_get_meminfo(&meminfo) != 0 || !meminfo.total_kb) {
        printf("Error getting memory information\n");
        return;
    }
    double total = (double)meminfo.total_kb;
    double free = (double)meminfo.free_kb;
    printf("\nMemory statistics:\n\n");
    printf("  Total installed:");
    sys_setcolor(COLOR_INFO_BG,COLOR_INFO_FG);
                    printf(" %.2f MB", (total * 1024 / 1000000));
    sys_setcolor(COLOR_NORMAL_BG,COLOR_NORMAL_FG);
    printf("\n  Free:");
    sys_setcolor(COLOR_INFO_BG,COLOR_INFO_FG);
                    printf(" %.2f MB (%.1f%%)", (free * 1024 / 1000000), (free / total)*100);
    sys_setcolor(COLOR_NORMAL_BG,COLOR_NORMAL_FG); printf("\n\n");
}

static void cmd_rtc(int argc, char *argv[]) {
    (void)argc; (void)argv;
    sys_time_t current;
    if (sys_get_time(&current) != 0) {
        printf("Error getting time\n");
        return;
    }

    printf("\nCurrent time: ");
    sys_setcolor(COLOR_INFO_BG,COLOR_INFO_FG);
    printf("%02u/%02u/%04u %02u:%02u:%02u",
       current.day, current.month, current.year,
       current.hour, current.minute, current.second);
    sys_setcolor(COLOR_NORMAL_BG,COLOR_NORMAL_FG); printf("\n\n");
}

static void cmd_heap(int argc, char *argv[]) {
    (void)argc; (void)argv;
    sys_heapinfo_t info;
    if (sys_get_heapinfo(&info) != 0) {
        printf("Error getting heap info\n");
        return;
    }
    printf("\nHeap statistics:\n\n");
    printf("  Total heap size: ");
    sys_setcolor(COLOR_INFO_BG,COLOR_INFO_FG);
                        printf("%u kB\n", info.total_kb * 1024u / 1000u);
    sys_setcolor(COLOR_NORMAL_BG,COLOR_NORMAL_FG);
    printf("  Used: ");
    sys_setcolor(COLOR_INFO_BG,COLOR_INFO_FG);
                        printf("%u kB\n", info.used_bytes / 1000);
    sys_setcolor(COLOR_NORMAL_BG,COLOR_NORMAL_FG);
    printf("  Free: ");
    sys_setcolor(COLOR_INFO_BG,COLOR_INFO_FG);
                        printf("%u kB\n", info.free_bytes / 1000);
    sys_setcolor(COLOR_NORMAL_BG,COLOR_NORMAL_FG);                    
    printf("  Total allocated: ");
    sys_setcolor(COLOR_INFO_BG,COLOR_INFO_FG);
                        printf("%u kB\n", info.total_allocated / 1000);
    sys_setcolor(COLOR_NORMAL_BG,COLOR_NORMAL_FG);                    
    printf("  Total freed: ");
    sys_setcolor(COLOR_INFO_BG,COLOR_INFO_FG);
                        printf("%u kB\n", info.total_freed / 1000);
    sys_setcolor(COLOR_NORMAL_BG,COLOR_NORMAL_FG); printf("\n");
}

static void cmd_cls(int argc, char *argv[]) {
    (void)argc; (void)argv;
    sys_clear();
}

static int copy_file(const char *src, const char *dst) {
    sys_dirent_t source;
    if (sys_stat(src, &source) != 0 || source.is_directory ||
        source.size > 2147483647u) return -1;
    int fd_src = sys_open(src, "r");
    if (fd_src < 0) return -1;

    int fd_dst = sys_open(dst, "x");
    if (fd_dst < 0) {
        sys_close(fd_src);
        return -2;
    }

    char buf[512];
    int n;
    uint32_t total = 0;
    int error = 0;

    while ((n = sys_read(fd_src, buf, sizeof(buf))) > 0) {
        int written = 0;
        while (written < n) {
            int amount = sys_write_file(fd_dst, buf + written, n - written);
            if (amount <= 0 || amount > n - written) {
                error = -3;
                break;
            }
            written += amount;
        }
        if (error) break;
        if (total > 2147483647u - (uint32_t)n) {
            error = -3;
            break;
        }
        total += n;
    }

    if (n < 0 || total != source.size) error = -3;
    if (sys_close(fd_src) != 0) error = -3;
    if (sys_close(fd_dst) != 0) error = -3;
    if (error) {
        printf("Warning: incomplete file may remain at '%s'\n", dst);
        return error;
    }
    return (int)total;
}

/* Helper: split a path into directory (with trailing '/') and pattern/filename */
static int split_path_pattern(const char *path, char *dir_out, size_t dir_out_size, const char **pattern_out) {
    char *last_slash = strrchr(path, '/');
    if (last_slash) {
        size_t dir_len = last_slash - path + 1;
        if (dir_len >= dir_out_size) {
            return -1;
        }
        memcpy(dir_out, path, dir_len);
        dir_out[dir_len] = '\0';
        *pattern_out = last_slash + 1;
    } else {
        if (!sys_getcwd(dir_out, dir_out_size) || !dir_out[0]) return -1;
        if (path[0] && path[1] == ':') {
            if (toupper(path[0]) != toupper(dir_out[0])) {
                if (dir_out_size < 4) return -1;
                dir_out[0] = toupper(path[0]);
                dir_out[1] = ':';
                dir_out[2] = '/';
                dir_out[3] = '\0';
            }
            *pattern_out = path + 2;
        } else {
            *pattern_out = path;
        }
    }
    return 0;
}

/* Expand wildcard pattern into full paths (dir + filename). Returns number of matches or -1 on error */
static int expand_pattern(const char *pattern, char matches[][FAT32_MAX_PATH], int max_matches) {
    char dir[FAT32_MAX_PATH];
    const char *pat;
    if (split_path_pattern(pattern, dir, sizeof(dir), &pat) != 0 || !*pat) return -1;

    sys_dirent_t entries[16];
    uint32_t offset = 0;
    int found = 0;
    for (;;) {
        int count = sys_readdir_at(dir, entries, 16, offset);
        if (count < 0) return -1;
        if (count == 0) break;
        offset += count;
        for (int i = 0; i < count; i++) {
            if (entries[i].is_directory) continue;
            if (match_filename(pat, entries[i].name)) {
                if (found == max_matches) {
                    printf("Error: too many matching files (limit %d)\n", max_matches);
                    return -1;
                }
                int len = snprintf(matches[found], FAT32_MAX_PATH, "%s%s", dir, entries[i].name);
                if (len < 0 || len >= FAT32_MAX_PATH) {
                    printf("Error: matching path is too long\n");
                    return -1;
                }
                found++;
            }
        }
    }
    return found;
}

static int join_path(char *out, size_t out_size, const char *dir, const char *name) {
    size_t dlen = strlen(dir);
    int len;
    if (dlen > 0 && dir[dlen - 1] == '/') {
        len = snprintf(out, out_size, "%s%s", dir, name);
    } else {
        len = snprintf(out, out_size, "%s/%s", dir, name);
    }
    return len < 0 || (size_t)len >= out_size ? -1 : 0;
}

static void cmd_cp(int argc, char *argv[]) {
    if (argc < 3) {
        sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
        printf("Usage: cp <source> <destination>\n");
        sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
        return;
    }

    const char *src = argv[1];
    const char *dst = argv[2];

    int src_has_wild = (strchr(src, '*') != NULL || strchr(src, '?') != NULL);

    /* Single source (no wildcard) -- support copying into directories */
    if (!src_has_wild) {
        sys_dirent_t entry;
        if (sys_stat(src, &entry) != 0) {
            sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
            printf("Error: cannot access source '%s'\n", src);
            sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
            return;
        }

        if (entry.is_directory) {
            sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
            printf("Error: cannot copy directory '%s'\n", src);
            sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
            return;
        }

        /* If destination is an existing directory or ends with '/', copy into that directory */
        sys_dirent_t dst_entry;
        int dst_is_dir = 0;
        size_t dst_len = strlen(dst);
        if ((dst_len > 0 && dst[dst_len - 1] == '/') || (sys_stat(dst, &dst_entry) == 0 && dst_entry.is_directory)) {
            dst_is_dir = 1;
        }

        if (dst_is_dir) {
            char dst_dir[FAT32_MAX_PATH];
            if (dst[dst_len - 1] == '/') strcpy(dst_dir, dst);
            else snprintf(dst_dir, sizeof(dst_dir), "%s/", dst);

            const char *base = strrchr(src, '/');
            if (!base) base = src; else base++;

            char dst_path[FAT32_MAX_PATH];
            if (join_path(dst_path, sizeof(dst_path), dst_dir, base) != 0) {
                printf("Error: destination path too long\n");
                return;
            }

            int result = copy_file(src, dst_path);
            if (result < 0) {
                sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
                switch (result) {
                    case -1:
                        printf("Error: cannot open source file '%s'\n", src);
                        break;
                    case -2:
                        printf("Error: cannot create destination file '%s'\n", dst_path);
                        break;
                    case -3:
                        printf("Error: read, write or close failed during copy\n");
                        break;
                }
                sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
            } else {
                printf("Copied %d bytes\n", result);
            }

            return;
        }

        /* Regular single-file copy (dst is a file path) */
        int result = copy_file(src, dst);
        if (result < 0) {
            sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
            switch (result) {
                case -1:
                    printf("Error: cannot open source file '%s'\n", src);
                    break;
                case -2:
                    printf("Error: cannot create destination file '%s'\n", dst);
                    break;
                case -3:
                    printf("Error: read, write or close failed during copy\n");
                    break;
            }
            sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
        } else {
            printf("Copied %d bytes\n", result);
        }

        return;
    }

    /* Wildcard source - expand and copy multiple files */
    static char matches[128][FAT32_MAX_PATH];
    int found = expand_pattern(src, matches, 128);
    if (found < 0) {
        sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
        printf("Error: cannot read source directory or pattern invalid\n");
        sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
        return;
    }

    if (found == 0) {
        sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
        printf("No files match pattern '%s'\n", src);
        sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
        return;
    }

    /* Verify destination is (or will be treated as) a directory for multiple files */
    sys_dirent_t dst_entry;
    int dst_is_dir = 0;
    size_t dst_len = strlen(dst);
    if ((dst_len > 0 && dst[dst_len - 1] == '/') || (sys_stat(dst, &dst_entry) == 0 && dst_entry.is_directory)) {
        dst_is_dir = 1;
    }

    if (!dst_is_dir && found > 1) {
        sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
        printf("Error: destination must be a directory when copying multiple files\n");
        sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
        return;
    }

    /* Safety: refuse to copy into the same directory (avoids accidental destructive operations) */
    char src_dir[FAT32_MAX_PATH]; const char *pat;
    if (split_path_pattern(src, src_dir, sizeof(src_dir), &pat) != 0) {
        printf("Error: cannot resolve source directory\n");
        return;
    }

    char dst_dir_norm[FAT32_MAX_PATH];
    if (dst_is_dir) {
        if (dst[dst_len - 1] == '/') strcpy(dst_dir_norm, dst);
        else snprintf(dst_dir_norm, sizeof(dst_dir_norm), "%s/", dst);

        char a[FAT32_MAX_PATH]; char b[FAT32_MAX_PATH];
        strncpy(a, dst_dir_norm, sizeof(a)-1); a[sizeof(a)-1] = '\0';
        strncpy(b, src_dir, sizeof(b)-1); b[sizeof(b)-1] = '\0';
        str_toupper(a); str_toupper(b);

        if (!strcmp(a, b)) {
            sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
            printf("Error: cannot copy into the same directory '%s'\n", dst_dir_norm);
            sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
            return;
        }
    }

    uint32_t total_bytes = 0;
    int total_overflow = 0;
    int success_count = 0;

    for (int i = 0; i < found; i++) {
        const char *fullsrc = matches[i];
        const char *base = strrchr(fullsrc, '/');
        if (!base) base = fullsrc; else base++;

        char dst_path[FAT32_MAX_PATH];
        if (dst_is_dir) {
            if (join_path(dst_path, sizeof(dst_path), dst, base) != 0) {
                printf("Error: destination path too long\n");
                continue;
            }
        } else {
            /* Single file destination: use provided destination path */
            snprintf(dst_path, sizeof(dst_path), "%s", dst);
        }

        int res = copy_file(fullsrc, dst_path);
        if (res < 0) {
            sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
            printf("Error copying '%s' to '%s'\n", fullsrc, dst_path);
            sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
        } else {
            if (total_bytes > UINT32_MAX - (uint32_t)res) total_overflow = 1;
            else total_bytes += (uint32_t)res;
            success_count++;
        }
    }
    if (total_overflow) printf("Copied %d files\n", success_count);
    else printf("Copied %d files (%u bytes)\n", success_count, total_bytes);
}

static void cmd_mv(int argc, char *argv[]) {
    if (argc < 3) {
        sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
        printf("Usage: mv <source> <destination>\n");
        sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
        return;
    }

    const char *src = argv[1];
    const char *dst = argv[2];

    int src_has_wild = (strchr(src, '*') != NULL || strchr(src, '?') != NULL);

    /* Single source (no wildcard) */
    if (!src_has_wild) {
        sys_dirent_t entry;
        if (sys_stat(src, &entry) != 0) {
            sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
            printf("Error: cannot access source '%s'\n", src);
            sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
            return;
        }

        if (entry.is_directory) {
            sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
            printf("Error: cannot move directory '%s'\n", src);
            sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
            return;
        }

        /* If destination is a directory, move into that directory */
        sys_dirent_t dst_entry;
        int dst_is_dir = 0;
        size_t dst_len = strlen(dst);
        if ((dst_len > 0 && dst[dst_len - 1] == '/') || (sys_stat(dst, &dst_entry) == 0 && dst_entry.is_directory)) {
            dst_is_dir = 1;
        }

        char dst_path[FAT32_MAX_PATH];
        if (dst_is_dir) {
            const char *base = strrchr(src, '/');
            if (!base) base = src; else base++;
            if (join_path(dst_path, sizeof(dst_path), dst, base) != 0) {
                printf("Error: destination path too long\n");
                return;
            }
        } else {
            snprintf(dst_path, sizeof(dst_path), "%s", dst);
        }

        int result = copy_file(src, dst_path);
        if (result < 0) {
            sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
            switch (result) {
                case -1:
                    printf("Error: cannot open source file '%s'\n", src);
                    break;
                case -2:
                    printf("Error: cannot create destination file '%s'\n", dst_path);
                    break;
                case -3:
                    printf("Error: read, write or close failed during move\n");
                    break;
            }
            sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
            return;
        }

        if (sys_unlink(src) != 0) {
            sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
            printf("Warning: copied but failed to delete source '%s'\n", src);
            sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
            return;
        }

        printf("Moved %d bytes\n", result);
        return;
    }

    /* Wildcard source - expand and move multiple files */
    static char matches[128][FAT32_MAX_PATH];
    int found = expand_pattern(src, matches, 128);
    if (found < 0) {
        sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
        printf("Error: cannot read source directory or pattern invalid\n");
        sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
        return;
    }

    if (found == 0) {
        sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
        printf("No files match pattern '%s'\n", src);
        sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
        return;
    }

    /* Destination must be a directory for multiple files */
    sys_dirent_t dst_entry;
    int dst_is_dir = 0;
    size_t dst_len = strlen(dst);
    if ((dst_len > 0 && dst[dst_len - 1] == '/') || (sys_stat(dst, &dst_entry) == 0 && dst_entry.is_directory)) {
        dst_is_dir = 1;
    }

    if (!dst_is_dir) {
        sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
        printf("Error: destination must be a directory when moving multiple files\n");
        sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
        return;
    }

    /* Safety: refuse to move into the same directory */
    char src_dir[FAT32_MAX_PATH]; const char *pat;
    if (split_path_pattern(src, src_dir, sizeof(src_dir), &pat) != 0) {
        printf("Error: cannot resolve source directory\n");
        return;
    }

    char dst_dir_norm[FAT32_MAX_PATH];
    if (dst[dst_len - 1] == '/') strcpy(dst_dir_norm, dst);
    else snprintf(dst_dir_norm, sizeof(dst_dir_norm), "%s/", dst);

    char a[FAT32_MAX_PATH]; char b[FAT32_MAX_PATH];
    strncpy(a, dst_dir_norm, sizeof(a)-1); a[sizeof(a)-1] = '\0';
    strncpy(b, src_dir, sizeof(b)-1); b[sizeof(b)-1] = '\0';
    str_toupper(a); str_toupper(b);

    if (!strcmp(a, b)) {
        sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
        printf("Error: cannot move into the same directory '%s'\n", dst_dir_norm);
        sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
        return;
    }

    uint32_t total_bytes = 0;
    int total_overflow = 0;
    int success_count = 0;

    for (int i = 0; i < found; i++) {
        const char *fullsrc = matches[i];
        const char *base = strrchr(fullsrc, '/');
        if (!base) base = fullsrc; else base++;

        char dst_path[FAT32_MAX_PATH];
        if (join_path(dst_path, sizeof(dst_path), dst, base) != 0) {
            printf("Error: destination path too long\n");
            continue;
        }

        int res = copy_file(fullsrc, dst_path);
        if (res < 0) {
            sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
            printf("Error moving '%s' to '%s'\n", fullsrc, dst_path);
            sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
            continue;
        }

        if (sys_unlink(fullsrc) != 0) {
            sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
            printf("Warning: moved but failed to delete source '%s'\n", fullsrc);
            sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
            continue;
        }

        if (total_bytes > UINT32_MAX - (uint32_t)res) total_overflow = 1;
        else total_bytes += (uint32_t)res;
        success_count++;
    }

    if (total_overflow) printf("Moved %d files\n", success_count);
    else printf("Moved %d files, %u bytes\n", success_count, total_bytes);
}

static void cmd_ren(int argc, char *argv[]) {
    if (argc < 3) {
        sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
        printf("Usage: ren <oldname> <newname>\n");
        sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
        return;
    }

    const char *oldname = argv[1];
    const char *newname = argv[2];

    /* Check if source exists */
    sys_dirent_t entry;
    if (sys_stat(oldname, &entry) != 0) {
        sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
        printf("Error: cannot access '%s'\n", oldname);
        sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
        return;
    }

    /* Check if destination already exists */
    sys_dirent_t destination;
    int status = sys_stat(newname, &destination);
    if (status == 0) {
        sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
        printf("Error: '%s' already exists\n", newname);
        sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
        return;
    }
    if (status != SYS_STAT_NOT_FOUND) {
        printf("Error: cannot check destination '%s'\n", newname);
        return;
    }

    /* Use sys_rename syscall */
    if (sys_rename(oldname, newname) == 0) {
        printf("Renamed '%s' to '%s'\n", oldname, newname);
    } else {
        sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
        printf("Error: rename failed\n");
        sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
    }
}

static void cat_file(const char *path) {
    int fd = sys_open(path, "r");
    if (fd < 0) {
        printf("Error: cannot open '%s'\n", path);
        return;
    }
    char buf[512];
    int n = 0;
    while (!pager_cancelled && (n = sys_read(fd, buf, sizeof(buf) - 1)) > 0) {
        for (int i = 0; i < n; i++) if (!buf[i]) buf[i] = '?';
        buf[n] = '\0';
        paged_write(buf);
    }
    if (n < 0) printf("Error reading '%s'\n", path);
    if (sys_close(fd) != 0) printf("Error closing '%s'\n", path);
}

static void cmd_cat(int argc, char *argv[]) {
    (void)argc;
    const char *pattern = argv[1];
    if (!strchr(pattern, '*') && !strchr(pattern, '?')) {
        cat_file(pattern);
        return;
    }
    static char matches[128][FAT32_MAX_PATH];
    int found = expand_pattern(pattern, matches, 128);
    if (found < 0) {
        printf("Error: cannot expand '%s'\n", pattern);
        return;
    }
    if (!found) {
        printf("No files match pattern '%s'\n", pattern);
        return;
    }
    for (int i = 0; i < found && !pager_cancelled; i++) {
        if (found > 1) printf("\n==> %s <==\n", matches[i]);
        cat_file(matches[i]);
    }
}

static int normalise_directory(const char *path, char *out, size_t size) {
    char cwd[FAT32_MAX_PATH] = "";
    char combined[FAT32_MAX_PATH];
    if (!sys_getcwd(cwd, sizeof(cwd)) || strlen(cwd) < 3) return -1;
    char drive = cwd[0];
    int explicit_drive = path[0] && path[1] == ':';
    if (explicit_drive) {
        drive = toupper(path[0]);
        path += 2;
    }
    const char *base = cwd + 3;
    if (*path == '/' || (explicit_drive && toupper(drive) != toupper(cwd[0]))) base = "";
    while (*path == '/') path++;
    int len = snprintf(combined, sizeof(combined), "%s%s%s", base,
                       *base && base[strlen(base) - 1] != '/' && *path ? "/" : "", path);
    if (len < 0 || len >= (int)sizeof(combined) || size < 4) return -1;
    out[0] = drive;
    out[1] = ':';
    out[2] = '/';
    out[3] = '\0';
    size_t used = 3;
    char *p = combined;
    while (*p) {
        while (*p == '/') p++;
        if (!*p) break;
        char *start = p;
        while (*p && *p != '/') p++;
        size_t part = p - start;
        if (part == 1 && start[0] == '.') continue;
        if (part == 2 && start[0] == '.' && start[1] == '.') {
            if (used > 3) {
                used--;
                while (used > 3 && out[used - 1] != '/') used--;
                out[used] = '\0';
            }
            continue;
        }
        if (used + part + 1 >= size) return -1;
        memcpy(out + used, start, part);
        used += part;
        out[used++] = '/';
        out[used] = '\0';
    }
    return 0;
}

static void cmd_cd(int argc, char *argv[]) {
    const char *path = argc < 2 ? "/" : argv[1];
    sys_dirent_t entry;
    char resolved[FAT32_MAX_PATH];
    if (sys_stat(path, &entry) != 0 || !entry.is_directory ||
        normalise_directory(path, resolved, sizeof(resolved)) != 0 ||
        sys_chdir(resolved) != 0) {
        sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
        printf("Error: cannot change directory to '%s'\n", path);
        sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
    }
}

static void cmd_echo(int argc, char *argv[]) {
    if (argc < 3) {
        sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
        printf("Usage: echo <text> <file>\n");
        sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
        return;
    }

    int fd = sys_open(argv[2], "x");
    if (fd < 0) {
        sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
        printf("Error: cannot create file '%s'\n", argv[2]);
        sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
        return;
    }

    int len = strlen(argv[1]);
    if (sys_write_file(fd, argv[1], len) != len) {
        sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
        printf("Error writing to file\n");
        sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
    }

    if (sys_close(fd) != 0) printf("Error closing '%s'\n", argv[2]);
}

static void cmd_ls(int argc, char *argv[]) {
    char path_buf[FAT32_MAX_PATH] = {0};
    const char *path = NULL;

    if (argc < 2 || !strcmp(argv[1], ".") || !strcmp(argv[1], "..")) {
        if (!sys_getcwd(path_buf, sizeof(path_buf)) || !path_buf[0]) {
            printf("Error: cannot read current directory\n");
            return;
        }
    }
    if (argc < 2) {
        size_t len = strlen(path_buf);
        if (len > 3 && path_buf[len - 1] == '/')
            path_buf[len - 1] = '\0';
        path = path_buf;
    } 
    else if (!strcmp(argv[1], ".")) {
        size_t len = strlen(path_buf);
        if (len > 3 && path_buf[len - 1] == '/')
            path_buf[len - 1] = '\0';
        path = path_buf;
    }
    else if (!strcmp(argv[1], "..")) {
        size_t len = strlen(path_buf);
        if (len > 3 && path_buf[len - 1] == '/') 
            path_buf[len - 1] = '\0';
        
        char *last = strrchr(path_buf, '/');
        if (last && last > path_buf + 2) 
            *(last + 1) = '\0';
        else
            path_buf[3] = '\0';
        
        path = path_buf;
    }
    else {
        path = argv[1];
    }
    
    int capacity = 64;
    int count = 0;
    sys_dirent_t *entries = sys_malloc(sizeof(*entries) * capacity);
    if (!entries) {
        printf("Error: not enough memory to list '%s'\n", path);
        return;
    }
    for (;;) {
        if (count == capacity) {
            if (capacity == 1024) {
                sys_dirent_t extra;
                int more = sys_readdir_at(path, &extra, 1, count);
                if (more != 0)
                    printf("Error: directory is too large or could not be read\n");
                if (more != 0) {
                    sys_free(entries);
                    return;
                }
                break;
            }
            int next = capacity * 2;
            sys_dirent_t *larger = sys_malloc(sizeof(*larger) * next);
            if (!larger) {
                printf("Error: not enough memory to list '%s'\n", path);
                sys_free(entries);
                return;
            }
            memcpy(larger, entries, sizeof(*entries) * count);
            sys_free(entries);
            entries = larger;
            capacity = next;
        }
        int batch = capacity - count;
        if (batch > 256) batch = 256;
        int n = sys_readdir_at(path, entries + count, batch, count);
        if (n < 0) {
            printf("Error: cannot list '%s'\n", path);
            sys_free(entries);
            return;
        }
        if (!n) break;
        count += n;
    }

    if (count == 0) {
        sys_setcolor(COLOR_NORMAL_BG, COLOR_INFO_FG);
        printf("(empty)\n");
        sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
        sys_free(entries);
        return;
    }

    if (count > 1) {
        for (int i = 0; i < count - 1; i++) {
            for (int j = 0; j < count - i - 1; j++) {
                if (compare_entries(&entries[j], &entries[j + 1]) > 0) {
                    sys_dirent_t tmp = entries[j];
                    entries[j] = entries[j + 1];
                    entries[j + 1] = tmp;
                }
            }
        }
    }
    
    printf("\n");
    int dirs = 0;
    for (int i = 0; i < count && !pager_cancelled; i++) {
        /* Decode FAT date/time */
        int day = entries[i].mdate & 0x1F;
        int month = (entries[i].mdate >> 5) & 0x0F;
        int year = ((entries[i].mdate >> 9) & 0x7F) + 1980;
        int hour = (entries[i].mtime >> 11) & 0x1F;
        int min = (entries[i].mtime >> 5) & 0x3F;

        if (entries[i].is_directory) {
            sys_setcolor(COLOR_NORMAL_BG, COLOR_DIR_FG);
            printf("  %-32s ", entries[i].name);
            sys_setcolor(COLOR_NORMAL_BG, COLOR_INFO_FG);
            printf("<DIR>");
            sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
            printf("     %02d/%02d/%04d %02d:%02d\n", day, month, year, hour, min);
            dirs++;
        } else {
            sys_setcolor(COLOR_NORMAL_BG, 15);
            printf("  %-28s ", entries[i].name);
            sys_setcolor(COLOR_NORMAL_BG, COLOR_INFO_FG);
            if (entries[i].size >= 1000000000u) {
                printf("%6u GB", entries[i].size / 1000000000u);
            } else if (entries[i].size >= 1000000u) {
                printf("%6u MB", entries[i].size / 1000000u);
            } else if (entries[i].size >= 1000u) {
                printf("%6u kB", entries[i].size / 1000u);
            } else {
                printf("%6u B ", entries[i].size);
            }
            sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
            printf("     %02d/%02d/%04d %02d:%02d\n", day, month, year, hour, min);
        }
    }
    
    printf("\n");
    sys_setcolor(COLOR_NORMAL_BG, COLOR_INFO_FG);
    printf("  %d files, %d catalogues\n  %d items in total\n\n", count - dirs, dirs, count);
    sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
    sys_free(entries);
}

static void cmd_mkdir(int argc, char *argv[]) {
    if (argc < 2) {
        sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
        printf("Usage: mkdir <dir>\n");
        sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
        return;
    }

    if (sys_mkdir(argv[1]) != 0) {
        sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
        printf("Error: cannot create directory '%s'\n", argv[1]);
        sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
    }
}

static void cmd_rm(int argc, char *argv[]) {
    if (argc < 2) {
        sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
        printf("Usage: rm <file>\n");
        sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
        return;
    }

    const char *pattern = argv[1];
    int has_wildcard = (strchr(pattern, '*') != NULL || strchr(pattern, '?') != NULL);

    if (!has_wildcard) {
        /* Make sure the target exists and is not a directory */
        sys_dirent_t e;
        if (sys_stat(pattern, &e) != 0) {
            sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
            printf("Error: cannot access '%s'\n", pattern);
            sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
            return;
        }

        if (e.is_directory) {
            sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
            printf("Error: cannot delete directory '%s', use rmdir\n", pattern);
            sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
            return;
        }

        if (sys_unlink(pattern) != 0) {
            sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
            printf("Error: cannot delete file '%s'\n", pattern);
            sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
        } else {
            printf("Deleted '%s'\n", pattern);
        }
        return;
    }

    /* Wildcard path - expand pattern (supports directory in pattern) */
    static char matches[128][FAT32_MAX_PATH];
    int found = expand_pattern(pattern, matches, 128);
    if (found < 0) {
        sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
        printf("Error: cannot read directory for pattern '%s'\n", pattern);
        sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
        return;
    }

    if (found == 0) {
        sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
        printf("No files match pattern '%s'\n", pattern);
        sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
        return;
    }

    int deleted = 0;
    int failed = 0;

    for (int i = 0; i < found; i++) {
        sys_dirent_t e;
        if (sys_stat(matches[i], &e) != 0 || e.is_directory) {
            failed++;
            printf("Cannot access file: %s\n", matches[i]);
            continue;
        }

        if (sys_unlink(matches[i]) == 0) {
            deleted++;
            printf("Deleted: %s\n", matches[i]);
        } else {
            failed++;
            sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
            printf("Failed: %s\n", matches[i]);
            sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
        }
    }

    if (deleted == 0 && failed == 0) {
        sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
        printf("No files match pattern '%s'\n", pattern);
        sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
    } else {
        printf("\nDeleted %d file(s)", deleted);
        if (failed > 0) {
            printf(", %d failed", failed);
        }
        printf("\n");
    }
}

static void find_recursive(const char *dir, const char *pattern, int depth) {
    if (depth > 32) {
        printf("Error: search depth exceeded at '%s'\n", dir);
        return;
    }

    sys_dirent_t *entries = sys_malloc(sizeof(*entries) * 16);
    if (!entries) {
        printf("Error: not enough memory to search '%s'\n", dir);
        return;
    }
    uint32_t offset = 0;
    while (!pager_cancelled) {
        int count = sys_readdir_at(dir, entries, 16, offset);
        if (count < 0) {
            printf("Error: cannot read '%s'\n", dir);
            break;
        }
        if (!count) break;
        offset += count;
        for (int i = 0; i < count && !pager_cancelled; i++) {
            const char *name = entries[i].name;
            if (!strcmp(name, ".") || !strcmp(name, "..")) continue;

            char full[FAT32_MAX_PATH];
            if (join_path(full, sizeof(full), dir, name) != 0) {
                printf("Error: path too long in '%s'\n", dir);
                continue;
            }

            if (entries[i].is_directory) {
                if (strlen(full) + 2 > sizeof(full)) {
                    printf("Error: path too long in '%s'\n", dir);
                    continue;
                }
                strcat(full, "/");
                find_recursive(full, pattern, depth + 1);
            } else if (match_filename(pattern, name)) {
                str_toupper(full);
                printf("%s found in %s\n", pattern, full);
            }
        }
    }
    sys_free(entries);
}

static void cmd_find(int argc, char *argv[]) {
    if (argc < 2) {
        sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
        printf("Usage: find <pattern>\n");
        sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
        return;
    }

    char start_dir[FAT32_MAX_PATH] = {0};
    if (!sys_getcwd(start_dir, sizeof(start_dir)) || !start_dir[0]) {
        printf("Error: cannot read current directory\n");
        return;
    }

    /* Ensure directory has trailing slash */
    size_t len = strlen(start_dir);
    if (len > 0 && start_dir[len - 1] != '/') {
        if (len + 2 < sizeof(start_dir)) strcat(start_dir, "/");
    }

    find_recursive(start_dir, argv[1], 0);
}

static void cmd_rmdir(int argc, char *argv[]) {
    if (argc < 2) {
        sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
        printf("Usage: rmdir <dir>\n");
        sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
        return;
    }

    if (sys_rmdir(argv[1]) != 0) {
        sys_setcolor(COLOR_ERROR_BG, COLOR_ERROR_FG);
        printf("Error: cannot remove directory '%s'\n", argv[1]);
        sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
    } else {
        printf("Deleted: %s\n", argv[1]);
    }
}

static void cmd_ps(int argc, char *argv[]) {
    (void)argc; (void)argv;
    sys_taskstats_t before[64];
    sys_taskstats_t tasks[64];
    int previous = sys_get_task_stats(before, 64);
    if (previous < 0) {
        printf("Error getting task list\n");
        return;
    }
    if (previous == 0) {
        printf("No tasks running\n");
        return;
    }

    sys_sleep(500);
    int count = sys_get_task_stats(tasks, 64);
    if (count < 0) {
        printf("Error getting task list\n");
        return;
    }
    if (!count) {
        printf("No tasks running\n");
        return;
    }
    uint32_t elapsed = tasks[0].sample_ticks - before[0].sample_ticks;
    printf("\n");
    sys_setcolor(COLOR_NORMAL_BG, COLOR_INFO_FG);
    printf("TID  NAME               STATE      PRIORITY  CPU   TRACKED RAM\n");
    printf("---  -----------------  ---------  --------  ----  -----------\n");
    sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
    
    for (int i = 0; i < count && !pager_cancelled; i++) {
        const char *state_str;
        uint8_t state_color;
        
        switch (tasks[i].state) {
            case 0:
                state_str = "READY";
                state_color = 14;
                break;
            case 1:
                state_str = "RUNNING";
                state_color = 10;
                break;
            case 2:
                state_str = "SLEEPING";
                state_color = 11;
                break;
            case 3:
                state_str = "BLOCKED";
                state_color = 12;
                break;
            default:
                state_str = "UNKNOWN";
                state_color = 8;
                break;
        }
        const char *prio_str;
        switch (tasks[i].priority) {
            case 0: prio_str = "HIGH"; break;
            case 1: prio_str = "NORMAL"; break;
            case 2: prio_str = "LOW"; break;
            case 3: prio_str = "IDLE"; break;
            default: prio_str = "UNKNOWN"; break;
        }
        
        sys_setcolor(COLOR_NORMAL_BG, 15);
        printf("%-4u ", tasks[i].tid);
        sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
        printf("%-17.17s  ", tasks[i].name);
        
        sys_setcolor(COLOR_NORMAL_BG, state_color);
        printf("%-9s  ", state_str);
        
        sys_setcolor(COLOR_NORMAL_BG, COLOR_INFO_FG);
        printf("%-8s  ", prio_str);
        sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
        int match = -1;
        for (int j = 0; j < previous; j++) {
            if (before[j].tid == tasks[i].tid) {
                match = j;
                break;
            }
        }
        if (tasks[i].tid == 0 || match < 0 || !elapsed) {
            printf("  --  ");
        } else {
            uint32_t used = tasks[i].cpu_ticks - before[match].cpu_ticks;
            uint32_t period = elapsed;
            uint32_t percent;
            if (used >= period) {
                percent = 100;
            } else {
                while (used > UINT32_MAX / 100u) {
                    used >>= 1;
                    period >>= 1;
                }
                percent = used * 100u / period;
            }
            printf("%3u%%  ", percent);
        }
        if (tasks[i].tid == 0) printf("         --\n");
        else printf("%8u kB\n", tasks[i].tracked_bytes / 1000u);
    }
    if (previous == 64 || count == 64) printf("Task list may be incomplete\n");
    printf("\n");
}

static void cmd_uptime(int argc, char *argv[]) {
    (void)argc; (void)argv;
    uint32_t ticks = sys_uptime();
    uint32_t seconds = ticks / 100;
    uint32_t minutes = seconds / 60;
    uint32_t hours = minutes / 60;
    uint32_t days = hours / 24;

    printf("\nSystem uptime: ");
    sys_setcolor(COLOR_INFO_BG, COLOR_INFO_FG);
    
    if (days > 0) {
        printf("%u day%s, ", days, days == 1 ? "" : "s");
    }
    printf("%02u:%02u:%02u", hours % 24, minutes % 60, seconds % 60);
    
    sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
    printf("\n\n");
}

static void cmd_ver(int argc, char *argv[]) {
    (void)argc; (void)argv;
    
    printf("\nosLET ");
    sys_setcolor(COLOR_INFO_BG, COLOR_INFO_FG);
    printf("%s", (const char *)(uintptr_t)sys_version());
    sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
    printf("\nShell version ");
    sys_setcolor(COLOR_INFO_BG, COLOR_INFO_FG);
    printf("%s", (const char *)(uintptr_t)sys_info_shell());
    sys_setcolor(COLOR_NORMAL_BG, COLOR_DARK_GRAY);
    printf("\n\nThis project is currently under development. The author provides this software\n\"as is\" under no warranty of any kind. "
           "Any damages resulting from using osLET\non valuable data or real hardware will be your fault.");
    sys_setcolor(COLOR_NORMAL_BG, COLOR_NORMAL_FG);
    printf("\n\n");
}

static void cmd_reboot(int argc, char *argv[]) {
    (void)argc; (void)argv;

    printf("Rebooting...\n");
    sys_reboot();
}

static void cmd_shutdown(int argc, char *argv[]) {
    (void)argc; (void)argv;

    printf("Shutting down...\n");
    sys_shutdown();
}
