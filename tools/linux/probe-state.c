// SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: MIT

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <ucontext.h>
#include <sys/mman.h>

/* The headless probe owns this arena for one run. Keeping freed blocks
 * lets a checkpoint resurrect them at the same addresses. */
typedef union {
    max_align_t alignment;
    size_t size;
} block_header;

static block_header *arena;
static size_t capacity;

void tfx_probe_arena_init(void *memory, size_t size) {
    arena = memory;
    capacity = size;
    arena->size = sizeof *arena;
}

void *tfx_probe_map(void *address, size_t length) {
    void *memory = mmap(address, length, PROT_READ | PROT_WRITE,
                        MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (memory == MAP_FAILED)
        return NULL;
    if (memory != address) {
        munmap(memory, length);
        return NULL;
    }
    return memory;
}

size_t tfx_probe_arena_size(void) {
    return arena->size;
}

void *tfx_probe_malloc(size_t size) {
    size_t alignment = _Alignof(block_header);
    if (size > capacity)
        return NULL;
    size_t padded = ((size ? size : 1) + alignment - 1) / alignment * alignment;
    size_t total = sizeof(block_header) + padded;
    if (total > capacity - arena->size)
        return NULL;
    block_header *header = (block_header *)((char *)arena + arena->size);
    arena->size += total;
    /* Discard bytes left at this address by an abandoned replay. */
    memset(header, 0, total);
    header->size = size;
    return header + 1;
}

void *tfx_probe_calloc(size_t count, size_t size) {
    if (count && size > SIZE_MAX / count)
        return NULL;
    return tfx_probe_malloc(count * size);
}

void tfx_probe_free(void *ptr) {
    (void)ptr;
}

void *tfx_probe_realloc(void *ptr, size_t size) {
    if (!size)
        return NULL;
    void *next = tfx_probe_malloc(size);
    if (ptr && next) {
        size_t old_size = ((block_header *)ptr)[-1].size;
        memcpy(next, ptr, old_size < size ? old_size : size);
    }
    return next;
}

typedef struct {
    ucontext_t caller, game;
    void (*entry)(void *);
    void *arg;
    int ended;
} probe_fiber;

static probe_fiber *running;
static probe_fiber *game_fiber;

/* The restart probe owns one fiber. Describe the regions that contain
 * suspended native frames and registers, relative to the fixed arena. */
int tfx_probe_fiber_regions(size_t regions[4]) {
    if (!game_fiber)
        return 0;
    regions[0] = (char *)game_fiber - (char *)arena;
    regions[1] = sizeof *game_fiber;
    regions[2] = (char *)game_fiber->game.uc_stack.ss_sp - (char *)arena;
    regions[3] = game_fiber->game.uc_stack.ss_size;
    return 1;
}

static void enter_game(void) {
    probe_fiber *fiber = running;
    fiber->entry(fiber->arg);
    fiber->ended = 1;
}

probe_fiber *tfx_probe_fiber_new(void (*entry)(void *), void *arg, size_t stack_size) {
    probe_fiber *fiber = tfx_probe_calloc(1, sizeof *fiber);
    if (!stack_size)
        stack_size = 2 * 1024 * 1024;
    void *stack = tfx_probe_malloc(stack_size);
    if (!fiber || !stack || getcontext(&fiber->game) != 0)
        return NULL;
    fiber->entry = entry;
    fiber->arg = arg;
    fiber->game.uc_stack.ss_sp = stack;
    fiber->game.uc_stack.ss_size = stack_size;
    fiber->game.uc_link = &fiber->caller;
    makecontext(&fiber->game, enter_game, 0);
    game_fiber = fiber;
    return fiber;
}

int tfx_probe_fiber_resume(probe_fiber *fiber) {
    if (fiber->ended)
        return 0;
    running = fiber;
    if (swapcontext(&fiber->caller, &fiber->game) != 0)
        abort();
    running = NULL;
    return !fiber->ended;
}

void tfx_probe_fiber_yield(probe_fiber *fiber) {
    if (swapcontext(&fiber->game, &fiber->caller) != 0)
        abort();
}

void tfx_probe_fiber_free(probe_fiber *fiber) {
    tfx_probe_free(fiber);
}
