#pragma once

/*
 * Queue (ported from the Pi4 project).
 * A circular singly linked list optimized for FIFO use.
 */
template <class T>
class Queue {
public:
    Queue()
    {
        _first = nullptr;
        _last = nullptr;
        _size = 0;
    }

    /// Add an element at the end.
    Queue& push(T* thing)
    {
        Node* node = new Node(thing);

        if (_size == 0) {
            _last = node;
            _first = node;
            node->_next = node;
        } else {
            node->_next = _last->_next;
            _last->_next = node;
            _last = node;
        }
        ++_size;
        return *this;
    }

    /// Remove and return the first element.
    T* pop()
    {
        Node* node = _first;
        T* value = node->_value;

        if (_size == 1) {
            _first = nullptr;
            _last = nullptr;
        } else {
            _last->_next = _first->_next;
            _first = _first->_next;
        }

        delete node;
        --_size;
        return value;
    }

    /// Move the first element to the end and return it.
    T* warp()
    {
        Node* node = _first;
        T* value = _first->_value;

        if (_size == 1) {
            return value;
        }

        _last->_next = _first->_next;
        _first = _last->_next;

        node->_value = value;
        node->_next = _last->_next;
        _last->_next = node;
        _last = node;

        return value;
    }

    /// First element without removing it.
    T* first()
    {
        return _first->_value;
    }

    /// Last element without removing it.
    T* last()
    {
        return _last->_value;
    }

    /**
     * Value at the given position without changing the order.
     * index 0 is the first element, nullptr if it is out of range.
     *
     * The scheduler searches with this instead of warp(): a search
     * that warps rotates the round robin order, and a join loop that
     * calls exists() on every turn pushes its own threads behind the
     * point where switchover() would pick them - they never run again.
     */
    T* at(unsigned long index) const
    {
        const Node* node = _first;
        for (unsigned long i = 0; i < index && node != nullptr; ++i) {
            node = node->_next;
        }
        return node == nullptr ? nullptr : node->_value;
    }

    unsigned long& size()
    {
        return _size;
    }

    bool isEmpty()
    {
        return _size == 0;
    }

private:
    struct Node {
        Node* _next;
        T* _value;

        Node() = default;

        explicit Node(T* value)
            : _next(nullptr)
            , _value(value)
        {
        }
    };

    Node* _first;
    Node* _last;
    unsigned long _size;
};
