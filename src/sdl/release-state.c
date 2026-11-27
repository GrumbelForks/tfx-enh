// SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: MIT

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <ucontext.h>
#include <sys/mman.h>

/* Allocation metadata is part of the checkpoint. Restoring it restores
 * the exact set of live blocks and their addresses. */
typedef union {
    max_align_t alignment;
    struct {
        size_t capacity, used;
        int free;
    } block;
} block_header;

static block_header *arena;
static size_t capacity;

void tfx_release_state_arena_init(void *memory, size_t size) {
    arena = memory;
    capacity = size;
    arena->block.used = sizeof *arena;
}

void *tfx_release_state_map(void *address, size_t length) {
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

size_t tfx_release_state_arena_size(void) {
    return arena->block.used;
}

void *tfx_release_state_malloc(size_t size) {
    size_t alignment = _Alignof(block_header);
    if (size > capacity)
        return NULL;
    size_t padded = ((size ? size : 1) + alignment - 1) / alignment * alignment;
    for (size_t offset = sizeof *arena; offset < arena->block.used;) {
        block_header *header = (block_header *)((char *)arena + offset);
        if (header->block.free && header->block.capacity >= padded) {
            header->block.free = 0;
            header->block.used = size;
            memset(header + 1, 0, padded);
            return header + 1;
        }
        offset += sizeof *header + header->block.capacity;
    }
    size_t total = sizeof(block_header) + padded;
    if (total > capacity - arena->block.used)
        return NULL;
    block_header *header = (block_header *)((char *)arena + arena->block.used);
    arena->block.used += total;
    /* Discard bytes left at this address by an abandoned replay. */
    memset(header, 0, total);
    header->block.capacity = padded;
    header->block.used = size;
    return header + 1;
}

void *tfx_release_state_calloc(size_t count, size_t size) {
    if (count && size > SIZE_MAX / count)
        return NULL;
    return tfx_release_state_malloc(count * size);
}

void tfx_release_state_free(void *ptr) {
    if (ptr)
        ((block_header *)ptr)[-1].block.free = 1;
}

void *tfx_release_state_realloc(void *ptr, size_t size) {
    if (!size) {
        tfx_release_state_free(ptr);
        return NULL;
    }
    void *next = tfx_release_state_malloc(size);
    if (ptr && next) {
        size_t old_size = ((block_header *)ptr)[-1].block.used;
        memcpy(next, ptr, old_size < size ? old_size : size);
        tfx_release_state_free(ptr);
    }
    return next;
}

typedef struct {
    ucontext_t caller, game;
    void (*entry)(void *);
    void *arg;
    int ended;
} release_fiber;

static release_fiber *running;
static release_fiber *game_fiber;

void tfx_release_state_reset(void) {
    if (arena)
        arena->block.used = sizeof *arena;
    game_fiber = NULL;
}

/* The SDL release owns one game fiber. Describe the regions that contain
 * suspended native frames and registers, relative to the fixed arena. */
int tfx_release_state_fiber_regions(size_t regions[4]) {
    if (!game_fiber)
        return 0;
    regions[0] = (char *)game_fiber - (char *)arena;
    regions[1] = sizeof *game_fiber;
    regions[2] = (char *)game_fiber->game.uc_stack.ss_sp - (char *)arena;
    regions[3] = game_fiber->game.uc_stack.ss_size;
    return 1;
}

static void enter_game(void) {
    release_fiber *fiber = running;
    fiber->entry(fiber->arg);
    fiber->ended = 1;
}

release_fiber *tfx_release_state_fiber_new(void (*entry)(void *), void *arg, size_t stack_size) {
    release_fiber *fiber = tfx_release_state_calloc(1, sizeof *fiber);
    if (!stack_size)
        stack_size = 2 * 1024 * 1024;
    void *stack = tfx_release_state_malloc(stack_size);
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

int tfx_release_state_fiber_resume(release_fiber *fiber) {
    if (fiber->ended)
        return 0;
    running = fiber;
    if (swapcontext(&fiber->caller, &fiber->game) != 0)
        abort();
    running = NULL;
    return !fiber->ended;
}

void tfx_release_state_fiber_yield(release_fiber *fiber) {
    if (swapcontext(&fiber->game, &fiber->caller) != 0)
        abort();
}

void tfx_release_state_fiber_free(release_fiber *fiber) {
    if (fiber)
        tfx_release_state_free(fiber->game.uc_stack.ss_sp);
    tfx_release_state_free(fiber);
}
