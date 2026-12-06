#pragma once
#include <stdint.h>
#include "../syscall.h"

struct vconsole;

#define TASK_STACK_SIZE 65536
#define TASK_CWD_SIZE 256

typedef enum {
    TASK_READY,
    TASK_RUNNING,
    TASK_SLEEPING,
    TASK_BLOCKED,
    TASK_TERMINATED
} task_state_t;

typedef enum {
    PRIORITY_HIGH   = 0,
    PRIORITY_NORMAL = 1,
    PRIORITY_LOW    = 2,
    PRIORITY_IDLE   = 3
} task_priority_t;

typedef struct task {
    uint32_t tid;
    char name[32];
    uint32_t esp;
    void *stack;
    task_state_t state;
    task_state_t suspended_state;
    uint8_t suspended;
    task_priority_t priority;
    uint32_t sleep_until_ticks;
    uint32_t quantum_remaining;
    uint32_t cpu_ticks;
    msg_queue_t msg_queue;
    uint32_t parent_tid;
    uint32_t child_tid;
    int exit_code;
    uint32_t exec_base;
    uint32_t exec_end;
    int exec_slot;
    char icon_path[64];
    char args[256];
    char cwd[TASK_CWD_SIZE];
    struct vconsole *vconsole;
    /* A blocked read may still use the previous console after reattachment. */
    struct vconsole *vc_reading;
    struct task *next;
} task_t;

void tasking_init(void);
uint32_t task_create(void (*entry)(void), const char *name, task_priority_t priority);
void task_yield(void);
void task_sleep(uint32_t milliseconds);
void task_exit(void);
void task_suspend_except(uint32_t tid);
void task_resume_suspended(void);
task_t *task_get_current(void);
int task_spawn_and_wait(const char *path, const char *args);
int task_spawn(const char *path, const char *args);  /* Spawn without waiting */
void wakeup_sleeping_tasks(void);

void schedule(void);
void task_tick(void);

task_t *task_find_by_tid(uint32_t tid);