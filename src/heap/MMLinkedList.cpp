#include "heap/MMLinkedList.hpp"

#include "devices/Serial.hpp"
#include "devices/VESA.hpp"
#include "libs/CharTool.hpp"
#include "OS.hpp"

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

/*
 * The structure of the linked list is serial only, like in the Pi4
 * project: the screen shows the colored line of dump() below.
 */
void MMLinkedList::dump(Chunk* node)
{
    if (OS::serial == nullptr) {
        return;
    }

    char str[20] = "                   ";
    int pos;

    if (node->_prev == CNULL) {
        OS::serial->write("CNULL     ");
    } else {
        pos = CharTool::bit64ToStr(
            static_cast<unsigned long long>(
                reinterpret_cast<uintptr_t>(node->_prev)),
            str);
        str[pos] = '\0';
        OS::serial->write(str);
    }
    OS::serial->write(" <- ");

    pos = CharTool::bit64ToStr(
        static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(node)),
        str);
    str[pos] = '\0';
    OS::serial->write(str);
    OS::serial->write(" -> ");

    if (node->_next == CNULL) {
        OS::serial->write("CNULL");
    } else {
        pos = CharTool::bit64ToStr(
            static_cast<unsigned long long>(
                reinterpret_cast<uintptr_t>(node->_next)),
            str);
        str[pos] = '\0';
        OS::serial->write(str);
    }

    pos = CharTool::intToStr(node->_id, str);
    str[pos] = '\0';
    OS::serial->write("\n id ");
    OS::serial->write(str);
    OS::serial->write(": ");

    pos = CharTool::intToStr(node->_size, str);
    str[pos] = '\0';
    OS::serial->write(str);
    OS::serial->write(" + ");

    pos = CharTool::intToStr(node->_dif, str);
    str[pos] = '\0';
    OS::serial->write(str);
    OS::serial->write(" bytes ");

    switch (node->_type) {
    case ChType::Used:
        OS::serial->write("used.\n");
        break;
    case ChType::Recyc:
        OS::serial->write("recyc.\n");
        break;
    case ChType::Reused:
        OS::serial->write("reused.\n");
        break;
    case ChType::Rest:
        OS::serial->write("rest.\n");
        break;
    case ChType::Joined:
        OS::serial->write("joined.\n");
        break;
    default:
        OS::serial->write("free.\n");
        break;
    }
}

void MMLinkedList::dump()
{
    VESA::me().setColor(VESA::RGB::lightgray, VESA::RGB::black);

    VESA::me()
        .print("total:     ").print(_total, 10).print("\n")
        .print("used:      ").print(_used, 10).print("\n")
        .print("requested: ").print(_requested, 10).print("\n");

    for (Chunk* node = _head; node != CNULL; node = node->_next) {
        /* structure on the serial port */
        dump(node);

        /* colored line on the screen (mirrored to the serial port) */
        switch (node->_type) {
        case ChType::Used:
            /* primary red (=used) */
            VESA::me().setColor(VESA::RGB::white, RGB_24(180, 0, 0));
            VESA::me().print("used\t").print(node->_id, 10).print("\tsize: ");
            break;
        case ChType::Recyc:
            VESA::me().setColor(VESA::RGB::white, RGB_24(250, 0, 0));
            VESA::me().print("recyc\t").print(node->_id, 10).print("\tsize: ");
            break;
        case ChType::Reused:
            VESA::me().setColor(VESA::RGB::white, RGB_24(250, 131, 0));
            VESA::me().print("reused\t").print(node->_id, 10).print("\tsize: ");
            break;
        case ChType::Rest:
            /* primary green (=free) */
            VESA::me().setColor(VESA::RGB::white, RGB_24(80, 120, 80));
            VESA::me().print("rest\t").print(node->_id, 10).print("\tsize: ");
            break;
        case ChType::Joined:
            VESA::me().setColor(VESA::RGB::white, RGB_24(0, 170, 150));
            VESA::me().print("joined\t").print(node->_id, 10).print("\tsize: ");
            break;
        default:
            VESA::me().setColor(VESA::RGB::white, RGB_24(0, 180, 0));
            VESA::me().print("free\t").print(node->_id, 10).print("\tsize: ");
            break;
        }

        if (node->_size > 1048576) {
            VESA::me().print(node->_size / 1048576, 10).print("M");
        } else if (node->_size > 1024) {
            VESA::me().print(node->_size / 1024, 10).print("k");
        } else {
            VESA::me().print(node->_size, 10);
        }

        VESA::me().print(" +").print(node->_dif, 10).print("\t ptr: ")
            .print(static_cast<unsigned long long>(
                       reinterpret_cast<uintptr_t>(node) + sizeof(Chunk)),
                16)
            .print("\n");
    }

    VESA::me().setColor(VESA::RGB::lightgray, VESA::RGB::black);
}
