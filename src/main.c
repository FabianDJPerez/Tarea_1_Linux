/**
 * @file main.c
 * @brief Embedded Linux Resource Monitor using ncurses
 *
 * Reads system information from /proc/stat, /proc/cpuinfo and /proc/meminfo
 * every 2 seconds and displays it in a text-based user interface (TUI).
 *
 * Features:
 *  - CPU model and number of logical cores
 *  - Per-core CPU usage percentage
 *  - Total, used and available physical memory
 *  - Total and used virtual memory (swap)
 *
 * @author Fabián De Jesús Pérez (Musiconauta24)
 * @course Embedded Systems on Linux – UNAL 2025-2
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <ctype.h>
#include <ncurses.h>

#define PROC_CPUINFO "/proc/cpuinfo"
#define PROC_MEMINFO "/proc/meminfo"
#define PROC_STAT    "/proc/stat"
#define REFRESH_INTERVAL 2

/** CPU time snapshot structure */
typedef struct {
    unsigned long long user, nice, system, idle, iowait, irq, softirq, steal;
} CpuTimes;

/** Format KiB to human-readable string */
static void format_kib(unsigned long long kib, char *out, size_t size)
{
    const char *units[] = {"KiB", "MiB", "GiB"};
    double val = (double)kib;
    int i = 0;
    while (val >= 1024.0 && i < 2) {
        val /= 1024.0;
        i++;
    }
    snprintf(out, size, "%.2f %s", val, units[i]);
}

/** Read CPU model and number of cores */
static void read_cpuinfo(char *model, size_t size, int *cores)
{
    FILE *f = fopen(PROC_CPUINFO, "r");
    char line[256];

    *cores = 0;
    model[0] = '\0';

    if (!f) return;

    while (fgets(line, sizeof(line), f)) {
        if (strncmp(line, "model name", 10) == 0 && model[0] == '\0') {
            char *colon = strchr(line, ':');
            if (colon) {
                snprintf(model, size, "%s", colon + 2);
                model[strcspn(model, "\n")] = '\0';
            }
        }
        else if (strncmp(line, "processor", 9) == 0) {
            (*cores)++;
        }
    }
    fclose(f);
}

/** Read physical and virtual memory info */
static void read_meminfo(unsigned long long *mem_total,
                         unsigned long long *mem_avail,
                         unsigned long long *swap_total,
                         unsigned long long *swap_free)
{
    FILE *f = fopen(PROC_MEMINFO, "r");
    char line[128];

    *mem_total = *mem_avail = *swap_total = *swap_free = 0;
    if (!f) return;

    while (fgets(line, sizeof(line), f)) {
        sscanf(line, "MemTotal: %llu kB", mem_total);
        sscanf(line, "MemAvailable: %llu kB", mem_avail);
        sscanf(line, "SwapTotal: %llu kB", swap_total);
        sscanf(line, "SwapFree: %llu kB", swap_free);
    }
    fclose(f);
}

/** Read per-core CPU times */
static int read_cpu_times(CpuTimes **times_out, size_t *count_out)
{
    FILE *f = fopen(PROC_STAT, "r");
    char line[512];
    CpuTimes *times = NULL;
    size_t count = 0, cap = 0;

    if (!f) return -1;

    while (fgets(line, sizeof(line), f)) {
        if (strncmp(line, "cpu", 3) != 0) break;
        if (!isdigit((unsigned char)line[3])) continue;

        if (count == cap) {
            size_t ncap = cap ? cap * 2 : 4;
            CpuTimes *tmp = realloc(times, ncap * sizeof(CpuTimes));
            if (!tmp) { free(times); fclose(f); return -1; }
            times = tmp;
            cap = ncap;
        }

        CpuTimes c = {0};
        sscanf(line, "cpu%*u %llu %llu %llu %llu %llu %llu %llu %llu",
               &c.user, &c.nice, &c.system, &c.idle,
               &c.iowait, &c.irq, &c.softirq, &c.steal);
        times[count++] = c;
    }

    fclose(f);
    *times_out = times;
    *count_out = count;
    return 0;
}

/** Compute CPU usage percentages */
static void compute_cpu_loads(const CpuTimes *prev,
                              const CpuTimes *curr,
                              size_t count,
                              double *loads)
{
    for (size_t i = 0; i < count; i++) {
        unsigned long long pidle = prev[i].idle + prev[i].iowait;
        unsigned long long idle  = curr[i].idle + curr[i].iowait;

        unsigned long long pnon = prev[i].user + prev[i].nice + prev[i].system +
                                  prev[i].irq + prev[i].softirq + prev[i].steal;
        unsigned long long non  = curr[i].user + curr[i].nice + curr[i].system +
                                  curr[i].irq + curr[i].softirq + curr[i].steal;

        unsigned long long ptotal = pidle + pnon;
        unsigned long long total  = idle + non;

        unsigned long long diff = total - ptotal;
        loads[i] = diff ? (double)(diff - (idle - pidle)) * 100.0 / diff : 0.0;
    }
}

int main(void)
{
    char cpu_model[128];
    int cores = 0;

    unsigned long long mem_total, mem_avail, swap_total, swap_free;

    CpuTimes *prev = NULL;
    size_t prev_count = 0;

    initscr();
    noecho();
    cbreak();
    curs_set(0);
    nodelay(stdscr, TRUE);
    start_color();

    init_pair(1, COLOR_BLUE, COLOR_BLACK);
    init_pair(2, COLOR_GREEN, COLOR_BLACK);
    init_pair(3, COLOR_YELLOW, COLOR_BLACK);

    while (1) {
        read_cpuinfo(cpu_model, sizeof(cpu_model), &cores);
        read_meminfo(&mem_total, &mem_avail, &swap_total, &swap_free);

        CpuTimes *curr = NULL;
        size_t curr_count = 0;
        if (read_cpu_times(&curr, &curr_count) != 0) break;

        double *loads = NULL;
        if (prev && prev_count == curr_count) {
            loads = calloc(curr_count, sizeof(double));
            if (loads)
                compute_cpu_loads(prev, curr, curr_count, loads);
        }

        erase();
        attron(COLOR_PAIR(2));
        mvprintw(0, 0, "Embedded Linux System Monitor");
        attroff(COLOR_PAIR(2));

        attron(COLOR_PAIR(3));
        mvprintw(2, 0, "CPU Model   : %s", cpu_model);
        mvprintw(3, 0, "CPU Cores   : %d", cores);
        attroff(COLOR_PAIR(3));

        char tmem[32], amem[32], tswap[32], fswap[32];
        format_kib(mem_total, tmem, sizeof(tmem));
        format_kib(mem_avail, amem, sizeof(amem));
        format_kib(swap_total, tswap, sizeof(tswap));
        format_kib(swap_free, fswap, sizeof(fswap));

        attron(COLOR_PAIR(1));
        mvprintw(5, 0, "Memory Total : %s", tmem);
        mvprintw(6, 0, "Memory Used  : %.2f %%",
                 100.0 * (1.0 - (double)mem_avail / mem_total));
        mvprintw(7, 0, "Swap Total   : %s", tswap);
        mvprintw(8, 0, "Swap Used    : %.2f %%",
                 swap_total ? 100.0 * (1.0 - (double)swap_free / swap_total) : 0.0);
        attroff(COLOR_PAIR(1));

        mvprintw(10, 0, "CPU Load per core:");
        if (loads) {
            for (size_t i = 0; i < curr_count; i++)
                mvprintw(11 + i, 2, "cpu%-2zu : %6.2f %%", i, loads[i]);
        } else {
            mvprintw(11, 2, "Collecting data...");
        }

        mvprintw(13 + curr_count, 0, "Press 'q' to quit");
        refresh();

        if (getch() == 'q') break;

        free(prev);
        free(loads);
        prev = curr;
        prev_count = curr_count;
        sleep(REFRESH_INTERVAL);
    }

    endwin();
    free(prev);
    return 0;
}
