// SPDX-License-Identifier: BSD-3-Clause

#include "osmem.h"
#include <sys/mman.h>
#include <unistd.h>
#include <string.h>
#include "block_meta.h"

#define MMAP_TRESHOLD (128 * 1024)
#define MIN_PAYLOAD_SIZE 8

#define ALIGNMENT 8
#define ALIGN(size) (((size) + (ALIGNMENT - 1)) & ~(ALIGNMENT - 1))

#define PROT_READ 0x1
#define PROT_WRITE 0x2
#define MAP_PRIVATE 0x02
#define MAP_ANONYMOUS 0x20

#define MAP_FAILED ((void *) -1)

struct block_meta *block_header;
int prealloc;

void init_block_meta(struct block_meta *block, size_t size)
{
	(*block).size = ALIGN(size);
	(*block).status = STATUS_FREE;
	(*block).prev = NULL;
	(*block).next = NULL;
}

void add_block_meta(struct block_meta *block)
{
	struct block_meta *iter = block_header;

	while (iter && iter->next)
		iter = iter->next;

	iter->next = block;
	block->prev = iter;
}

void delete_block_meta(struct block_meta *block)
{
	if (!block_header || !block)
		return;
	if (block == block_header)
		block_header = block->next;
	if (block->next)
		block->next->prev = block->prev;
	if (block->prev)
		block->prev->next = block->next;
	block->prev = block->next = NULL;
}

void split_block(struct block_meta *block, size_t size)
{
	// Initialize the new block after getting its size
	size_t new_size = block->size - ALIGN(size) - ALIGN(sizeof(struct block_meta));
	struct block_meta *new_block = (struct block_meta *)((char *) block + ALIGN(sizeof(struct block_meta)) + ALIGN(size));

	init_block_meta(new_block, new_size);

	// Split the memory block and adjust its size
	new_block->next = block->next;
	new_block->prev = block;
	block->next = new_block;
	if (new_block->next)
		new_block->next->prev = new_block;
	block->size -= new_block->size + ALIGN(sizeof(struct block_meta));
}

void coalesce_blocks(void)
{
	if (!block_header)
		return;

	struct block_meta *iter = block_header;

	while (iter && iter->next) {
		if (iter->status == STATUS_FREE && iter->next->status == STATUS_FREE) {
			iter->size += iter->next->size + ALIGN(sizeof(struct block_meta));
			iter->next = iter->next->next;
			if (iter->next)
				iter->next->prev = iter;
		} else {
			iter = iter->next;
		}
	}
}

struct block_meta *find_free_block(size_t size)
{
	if (!block_header)
		return NULL;

	struct block_meta *last = block_header;
	struct block_meta *iter = block_header->next;
	struct block_meta *best_block = NULL;

	// Search for a free block of size bigger than the current size
	if (block_header->status == STATUS_FREE && block_header->size >= size)
		best_block = block_header;

	// If a block with closer size to the current size is found,
	// update the best block found
	while (iter) {
		if (iter->status == STATUS_FREE && iter->size >= size) {
			if (!best_block || iter->size < best_block->size)
				best_block = iter;
		}
		iter = iter->next;
		last = last->next;
	}

	// Split the block if possible
	if (best_block) {
		if (best_block->size >=  ALIGN(size) + ALIGN(sizeof(struct block_meta)) + MIN_PAYLOAD_SIZE)
			split_block(best_block, size);

		return best_block;
	}

	// If no block was found, but the last block is free,
	// expand it to the wanted size
	if (last->status == STATUS_FREE) {
		sbrk(ALIGN(size - last->size));
		last->size = size;
		last->status = STATUS_ALLOC;
		return last;
	}

	// No block was found
	return NULL;
}

struct block_meta *find_block(void *ptr)
{
	if (!ptr)
		return NULL;
	return (struct block_meta *)((char *)ptr - ALIGN(sizeof(struct block_meta)));
}

void *os_malloc(size_t size)
{
	if (size == 0)
		return NULL;

	// If memory hasn't been allocated yet, preallocate 128 KB
	if (!prealloc && size < MMAP_TRESHOLD) {
		block_header = (struct block_meta *) sbrk(MMAP_TRESHOLD);
		if (block_header == MAP_FAILED)
			return NULL;
		init_block_meta(block_header, MMAP_TRESHOLD - ALIGN(sizeof(struct block_meta)));
		prealloc = 1;
	}

	// Coalesce the free blocks, if possible
	coalesce_blocks();

	// Calculate the size of the payload
	size_t payload_size =  ALIGN(size);
	struct block_meta *block_ptr = NULL;

	// Depending on the size of the block, allocate the memory
	// using either sbrk() or mmap()
	if (payload_size < MMAP_TRESHOLD) {
		block_ptr = find_free_block(payload_size);

		if (block_ptr) {
			block_ptr->status = STATUS_ALLOC;
			return (char *) block_ptr + ALIGN(sizeof(struct block_meta));
		}

		block_ptr = (struct block_meta *) sbrk(ALIGN(sizeof(struct block_meta)) + payload_size);
	} else {
		block_ptr = (struct block_meta *) mmap(NULL, ALIGN(sizeof(struct block_meta))
											  + payload_size, PROT_READ | PROT_WRITE,
											  MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	}

	if (block_ptr == MAP_FAILED)
		return NULL;

	// Create a list node and add it to the block_meta list
	// if the block was allocated on the heap
	init_block_meta(block_ptr, payload_size);
	block_ptr->status = (block_ptr->size < MMAP_TRESHOLD) ? STATUS_ALLOC : STATUS_MAPPED;

	if (block_ptr->status == STATUS_MAPPED)
		return block_ptr + 1;

	if (!block_header)
		block_header = block_ptr;
	else
		add_block_meta(block_ptr);


	// Return the addres of the payload
	return (char *)block_ptr + ALIGN(sizeof(struct block_meta));
}

void os_free(void *ptr)
{
	if (!ptr)
		return;

	// Find the block
	struct block_meta *block = find_block(ptr);

	if (!block)
		return;

	// If the block was allocated with brk(),
	// set the status to STATUS_FREE
	if (block->status == STATUS_ALLOC)
		block->status = STATUS_FREE;

	// If the block was allocated with mmap(), unmap it
	if (block->status == STATUS_MAPPED)
		munmap(block, ALIGN(sizeof(struct block_meta)) + block->size);
}

void *os_calloc(size_t nmemb, size_t size)
{
	// Return NULL if size is zero
	if (nmemb * size == 0)
		return NULL;

	// Try to coalesce blocks
	coalesce_blocks();

	// Calculate the total size of the payload
	void *ptr = NULL;
	size_t total_size = ALIGN(nmemb * size);

	// Preallocate memory if necessary
	if (!prealloc && total_size + ALIGN(sizeof(struct block_meta)) < (unsigned int) getpagesize()) {
		block_header = (struct block_meta *) sbrk(MMAP_TRESHOLD);
		if (block_header == MAP_FAILED)
			return NULL;
		init_block_meta(block_header, MMAP_TRESHOLD - ALIGN(sizeof(struct block_meta)));
		prealloc = 1;
	}

	// If the total size of the block is smaller than a page,
	// call os_malloc to allocate memory using sbrk(),
	// then set the bytes to 0 and return the address
	if (total_size + ALIGN(sizeof(struct block_meta)) < (unsigned int) getpagesize()) {
		ptr = os_malloc(total_size);
		memset(ptr, 0, total_size);
		return ptr;
	}

	struct block_meta *block = (struct block_meta *) mmap(NULL, ALIGN(sizeof(struct block_meta))
														 + total_size, PROT_READ | PROT_WRITE,
														 MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

	if (block == MAP_FAILED)
		return NULL;

	// Create the block_meta and set its status to STATUS_MAPPED
	init_block_meta(block, total_size);
	block->status = STATUS_MAPPED;

	// Set the bytes to 0 and return the address
	ptr = (void *)((char *)block + ALIGN(sizeof(struct block_meta)));
	memset(ptr, 0, total_size);
	return ptr;
}

void *os_realloc(void *ptr, size_t size)
{
	if (!ptr)
		return os_malloc(size);

	if (size == 0) {
		os_free(ptr);
		return NULL;
	}

	// Find the block
	struct block_meta *block = find_block(ptr);

	if (!block)
		return NULL;

	// If the block is free, return NULL
	if (block->status == STATUS_FREE)
		return NULL;

	// If the block was mapped or the size is bigger than the treshold,
	// allocate the new block and free the current one
	if (block->status == STATUS_MAPPED || ALIGN(size) >= MMAP_TRESHOLD) {
		void *new_ptr = os_malloc(ALIGN(size));
		size_t new_size = (block->size < size) ? block->size : size;

		memcpy(new_ptr, ptr, new_size);
		os_free(ptr);
		return new_ptr;
	}

	// Truncate the block if needed and possible
	if (size < block->size) {
		if (block->size - ALIGN(size) >= ALIGN(sizeof(struct block_meta)) + MIN_PAYLOAD_SIZE)
			split_block(block, ALIGN(size));

		return ptr;
	}

	// If the block is the last node in the list, expand the heap
	if (block && !block->next) {
		sbrk(ALIGN(size - block->size));
		block->size = ALIGN(size);
		return ptr;
	}

	// Try to expand the block
	while (block->next && block->next->status == STATUS_FREE && block->size < size) {
		block->size += ALIGN(sizeof(struct block_meta)) + block->next->size;
		delete_block_meta(block->next);
	}

	// If the block is big enough, return the pointer
	if (block->size >= size)
		return ptr;

	// If the block couldn't be expanded, reallocate it
	void *new_ptr = os_malloc(size);

	memcpy(new_ptr, ptr, block->size);
	os_free(ptr);
	return new_ptr;
}
