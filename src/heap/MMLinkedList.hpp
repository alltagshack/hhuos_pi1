#pragma once

#include <stdint.h>

#include "heap/MM.hpp"

/*
 * Heap with a linked list of chunks (ported from the Pi4 project).
 * Every allocation is preceded by a Chunk header.
 */
class MMLinkedList : public MM {
public:
    enum ChType {
        Free = 0,
        Used = 1,
        Rest = 2,   ///< free remainder of a split chunk
        Recyc = 3,  ///< used chunk that was a remainder before
        Joined = 4, ///< free chunk created by joining
        Reused = 5  ///< used chunk that was not split
    };

    struct Chunk {
        uint32_t _id;
        uint32_t _size;
        uint32_t _dif;
        ChType _type;
        Chunk* _prev;
        Chunk* _next;
    };

    void free(void* ptr) override;
    void* alloc(uint32_t reqSize) override;
    void freeById(uint32_t id) override;
    void dump() override;
    uint32_t unused() override;

    /// Join a node with its free neighbours.
    void join(Chunk* node);

    /// The memory manager is a singleton.
    static MMLinkedList& me()
    {
        static MMLinkedList mm;
        return mm;
    }

private:
    /// Dump one chunk.
    void dump(Chunk* node);

    MMLinkedList();
    MMLinkedList(const MMLinkedList&) = delete;
    void operator=(MMLinkedList const&) = delete;

    Chunk* CNULL;

    Chunk* _head;

    /// Every chunk gets a new id.
    uint32_t _ids;

    /// Bytes used plus free.
    uint32_t _total;

    /// Number of used bytes.
    int32_t _used;

    /// Number of requested bytes.
    uint32_t _requested;
};
