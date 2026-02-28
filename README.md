# Memory Allocator (C)

A custom dynamic memory allocator implemented in C, replicating the behavior 
of standard `malloc`, `calloc`, `realloc`, and `free` using low-level memory 
management system calls. This project demonstrates heap management 
fundamentals, fragmentation control, and block reuse strategies.

---

## Overview

This project implements a simplified heap memory manager that provides:

- `os_malloc`
- `os_calloc`
- `os_realloc`
- `os_free`

The allocator manages memory manually using system calls such as `brk`, `sbrk`, and `mmap`, while maintaining internal metadata to efficiently track allocated and free blocks.

---

## Technologies & Concepts

**System Interfaces**
- `brk` / `sbrk`
- `mmap` / `munmap`

**Core Concepts**
- Heap memory management
- Pointer arithmetic
- Memory alignment (8-byte alignment)
- Fragmentation control (splitting & coalescing)
- Doubly linked lists
- Block metadata layout design

## Features

- Custom implementation of dynamic memory allocation functions
- Uses `brk/sbrk` for heap extension and `mmap` for large allocations
- Block splitting when a larger free block is available
- Block coalescing to reduce external fragmentation
- Best-fit (or efficient search-based) free block reuse strategy
- 8-byte memory alignment for correct pointer behavior
- Proper handling of edge cases in `realloc`
- Avoids unnecessary system calls by reusing freed memory

---

## Memory Block Design

Each allocated region is preceded by metadata that contains:

- Block size
- Allocation status (allocated / free / mapped)
- Pointers to neighboring blocks (doubly linked list)

The pointer returned to the user references only the usable payload region, hiding internal metadata.

---

## Allocation Strategy

1. Search for a suitable free block.
2. If found and large enough:
   - Split the block if possible.
3. If no suitable block exists:
   - Extend the heap using `sbrk`, or
   - Use `mmap` for large allocations.
4. Maintain a linked structure of memory blocks for efficient traversal.

---

## Free and Reuse

- Freed blocks are marked as available.
- Adjacent free blocks are coalesced to reduce fragmentation.
- Future allocations reuse freed blocks before expanding the heap.

This design minimizes memory waste and system call overhead.

---


## How to run

For running the program, see `README.checker.md`

