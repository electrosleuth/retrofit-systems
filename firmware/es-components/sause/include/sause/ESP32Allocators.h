//
//  ESPAllocators.h
//
//  Created by Jay Coggin on 5/2/23.
//  SPDX-FileCopyrightText: 2023 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include "esp_heap_caps.h"

#include <vector>
#include <map>
#include <memory>

// Forces allocation to come from internal RAM on an ESP32
template <typename T>
class ESP32InternalMemoryAllocator {
public:
    using value_type = T;

    ESP32InternalMemoryAllocator() = default;

    template <typename U>
    ESP32InternalMemoryAllocator(const ESP32InternalMemoryAllocator<U>&) {}

    T* allocate(std::size_t n) {
        return static_cast<T*>(doAllocate(n * sizeof(T)));
    }

    void deallocate(T* p, std::size_t n) {
        doFree(p, n * sizeof(T));
    }

private:
    // Define your custom allocate/free functions here
    void* doAllocate(std::size_t size) {
        return heap_caps_malloc(size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    }

    void doFree(void* ptr, std::size_t size) {
        heap_caps_free(ptr);
    }
};

// Define a new std::vector specialization that uses our custom allocator
template <typename T>
using intram_vector = std::vector<T, ESP32InternalMemoryAllocator<T>>;

// Define a new std::map specialization that uses our custom allocator
template <typename Key, typename T, typename Compare = std::less<Key>>
using intram_map = std::map<Key, T, Compare, ESP32InternalMemoryAllocator<std::pair<const Key, T>>>;

template <typename T, typename... Args>
std::unique_ptr<T> intram_make_unique(Args&&... args) {
    return std::unique_ptr<T>(new (ESP32InternalMemoryAllocator<T>().allocate(1)) T(std::forward<Args>(args)...));
}