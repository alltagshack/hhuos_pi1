#include "heap/MMLinkedList.hpp"

#include "devices/VESA.hpp"

/* Provided by the linker script. */
extern "C" uint8_t __heap_start[];
extern "C" uint8_t __heap_end[];

MMLinkedList::MMLinkedList()
{
    MM::areas[0].startAddr = reinterpret_cast<uint32_t>(__heap_start);
    MM::areas[0].endAddr = reinterpret_cast<uint32_t>(__heap_end);
    MM::areas[1].startAddr = 0;
    MM::areas[1].endAddr = 0;

    CNULL = nullptr;
    _used = sizeof(Chunk);
    _head = reinterpret_cast<Chunk*>(MM::areas[0].startAddr);
    _ids = 2;

    _total = (MM::areas[0].endAddr - MM::areas[0].startAddr)
        + (MM::areas[1].endAddr - MM::areas[1].startAddr);
    _requested = 0;

    /* First initial free chunk. */
    _head->_id = 0;
    _head->_prev = _head;
    _head->_next = CNULL;
    _head->_size = (MM::areas[0].endAddr - MM::areas[0].startAddr)
        - sizeof(Chunk);
    _head->_dif = 0;
    _head->_type = ChType::Free;

    /* Optional second area after a reserved hole. */
    if (MM::areas[1].endAddr > MM::areas[1].startAddr) {
        Chunk* head2 = reinterpret_cast<Chunk*>(MM::areas[1].startAddr);

        _head->_next = head2;

        head2->_id = 1;
        head2->_prev = _head;
        head2->_next = CNULL;
        head2->_size = (MM::areas[1].endAddr - MM::areas[1].startAddr)
            - sizeof(Chunk);
        head2->_dif = 0;
        head2->_type = ChType::Free;
    }
}

void* MMLinkedList::alloc(uint32_t reqSize)
{
    void* ptr = nullptr;
    Chunk* node = _head;

    if (reqSize % PTR_ALLIGN > 0) {
        reqSize += PTR_ALLIGN - (reqSize % PTR_ALLIGN);
    }

    if ((reqSize + sizeof(Chunk)) > (_total - _used)) {
        return nullptr;
    }

    while (node != CNULL) {
        if (((node->_type == ChType::Free) || (node->_type == ChType::Rest)
                || (node->_type == ChType::Joined))
            && (node->_size >= reqSize)) {

            ptr = reinterpret_cast<void*>(
                reinterpret_cast<uint32_t>(node) + sizeof(Chunk));

            if (node->_size > (reqSize + sizeof(Chunk))) {
                /* Split the chunk: the remainder stays free. */
                Chunk* cutted = reinterpret_cast<Chunk*>(
                    reinterpret_cast<uint32_t>(ptr) + reqSize);

                cutted->_id = node->_id;
                cutted->_size = node->_size - (reqSize + sizeof(Chunk));
                cutted->_prev = node;
                cutted->_next = node->_next;
                cutted->_dif = 0;
                if (cutted->_next != CNULL) {
                    cutted->_next->_prev = cutted;
                }

                if (node->_type == ChType::Free) {
                    node->_type = ChType::Used;
                    /* Remainders of the initial chunks stay "free". */
                    if (cutted->_id == 0 || cutted->_id == 1) {
                        cutted->_type = ChType::Free;
                    } else {
                        cutted->_type = ChType::Rest;
                    }
                } else if (node->_type == ChType::Rest) {
                    node->_type = ChType::Recyc;
                    cutted->_type = ChType::Rest;
                } else if (node->_type == ChType::Joined) {
                    node->_type = ChType::Recyc;
                    cutted->_type = ChType::Joined;
                }

                node->_id = _ids;
                node->_size = reqSize;
                node->_next = cutted;
                node->_dif = 0;
                _used += node->_size + sizeof(Chunk);
                _ids++;
            } else {
                /* Reuse the chunk completely. */
                node->_type = ChType::Reused;
                node->_dif = node->_size - reqSize;
                node->_size = reqSize;
                _used += node->_size + node->_dif;
            }
            break;
        }
        node = node->_next;
    }

    if (ptr != nullptr) {
        _requested += node->_size;
    }
    return ptr;
}

void MMLinkedList::free(void* ptr)
{
    if (ptr == nullptr) {
        return;
    }

    Chunk* node = reinterpret_cast<Chunk*>(
        reinterpret_cast<uint32_t>(ptr) - sizeof(Chunk));

    node->_type = ChType::Free;
    _requested -= node->_size;
    node->_size += node->_dif;
    node->_dif = 0;
    _used -= node->_size;

    join(node);
}

void MMLinkedList::join(Chunk* node)
{
    if (node->_prev != CNULL) {
        if (node->_prev->_id != 0) {
            /* Do not join across the reserved hole. */
            if ((node->_prev->_type == ChType::Free)
                || (node->_prev->_type == ChType::Rest)
                || (node->_prev->_type == ChType::Joined)) {

                if (node->_prev->_id > node->_id) {
                    node->_prev->_id = node->_id;
                }
                node->_prev->_type = ChType::Joined;
                node->_prev->_size += node->_size + sizeof(Chunk);
                _used -= sizeof(Chunk);
                if (node->_next != CNULL) {
                    node->_next->_prev = node->_prev;
                }
                node->_prev->_next = node->_next;
                node = node->_prev;
            }
        }
    }

    if (node->_next != CNULL) {
        if (node->_id != 0) {
            /* Do not join across the reserved hole. */
            if ((node->_next->_type == ChType::Free)
                || (node->_next->_type == ChType::Rest)
                || (node->_next->_type == ChType::Joined)) {

                if (node->_id > node->_next->_id) {
                    node->_id = node->_next->_id;
                }
                node->_type = ChType::Joined;
                node->_size += node->_next->_size + sizeof(Chunk);
                _used -= sizeof(Chunk);
                if (node->_next->_next != CNULL) {
                    node->_next->_next->_prev = node;
                }
                node->_next = node->_next->_next;
            }
        }
    }
}

void MMLinkedList::freeById(uint32_t id)
{
    Chunk* node = _head;
    void* ptr = nullptr;

    while (node != CNULL) {
        if (node->_id == id) {
            ptr = reinterpret_cast<void*>(
                reinterpret_cast<uint32_t>(node) + sizeof(Chunk));
            break;
        }
        node = node->_next;
    }

    if (ptr != nullptr) {
        free(ptr);
    }
}

uint32_t MMLinkedList::unused()
{
    return _total - _used;
}

void MMLinkedList::dump(Chunk* node)
{
    VESA::me().print("  id ");
    VESA::me().print(node->_id, 10);
    VESA::me().print(" size ");
    VESA::me().print(node->_size, 10);
    VESA::me().print(" +");
    VESA::me().print(node->_dif, 10);
    VESA::me().print(" type ");

    switch (node->_type) {
    case ChType::Used:
        VESA::me().print("used");
        break;
    case ChType::Recyc:
        VESA::me().print("recyc");
        break;
    case ChType::Reused:
        VESA::me().print("reused");
        break;
    case ChType::Rest:
        VESA::me().print("rest");
        break;
    case ChType::Joined:
        VESA::me().print("joined");
        break;
    default:
        VESA::me().print("free");
        break;
    }

    VESA::me().print(" ptr ");
    VESA::me().print(
        static_cast<uint32_t>(reinterpret_cast<uint32_t>(node) + sizeof(Chunk)),
        16);
    VESA::me().print("\n");
}

void MMLinkedList::dump()
{
    VESA::me().print("heap total: ");
    VESA::me().print(_total, 10);
    VESA::me().print(" used: ");
    VESA::me().print(static_cast<uint32_t>(_used), 10);
    VESA::me().print(" requested: ");
    VESA::me().print(_requested, 10);
    VESA::me().print("\n");

    for (Chunk* node = _head; node != CNULL; node = node->_next) {
        dump(node);
    }
}
