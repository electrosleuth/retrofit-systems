//
//  CRLog.cpp
//
//  Created by Jay Coggin on 2/28/22.
//  SPDX-FileCopyrightText: 2023 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#include "platform/CRLog.h"
#include "esp_vfs_fat.h"
#include <stdio.h>
#include <stdint.h>
#include <assert.h>
#include <memory>
#include <vector>
#include <esp_log.h>

namespace es {
namespace log {

using namespace std;

#ifndef CRLOG_HIST_BUFFER_SIZE
#define CRLOG_HIST_BUFFER_SIZE      (16 * 1024)
#endif

// These variables must be in some NOINIT memory to be useful. Since they are not cleared after reset, we can
// read the pre-crash logs after a panic reset for crash reporting purposes
EXT_RAM_NOINIT_ATTR char sBuffer[CRLOG_HIST_BUFFER_SIZE];
EXT_RAM_NOINIT_ATTR uint32_t sWriteHead;
EXT_RAM_NOINIT_ATTR bool sWriteHeadWrapped;

// intentionally NOT in NOINIT, this should be reset on every boot
bool sInitialized = false;
vprintf_like_t sOrigESPIDFLogFunc = nullptr;

string readBuffer()
{
    if (sWriteHead > CRLOG_HIST_BUFFER_SIZE) {
        return "* * * CORRUPT LOG * * *";
    }

    // local copies to make this thread safe
    bool wrapped = sWriteHeadWrapped;
    uint32_t head = sWriteHead;

    uint32_t bufferSz = wrapped ? CRLOG_HIST_BUFFER_SIZE : head;
    vector<char> logVec(bufferSz);

    if (!wrapped) {
        std::copy(sBuffer, sBuffer + head, logVec.data());
        return string(logVec.begin(), logVec.end());
    }

    uint32_t numToWrite1 = CRLOG_HIST_BUFFER_SIZE - head;
    std::copy(sBuffer + head, sBuffer + head + numToWrite1, logVec.data());
    std::copy(sBuffer, sBuffer + head, logVec.data() + numToWrite1);

    return string(logVec.begin(), logVec.end());
}

void init()
{
    sWriteHead = 0;
    sWriteHeadWrapped = false;
    sInitialized = true;
}

void registerESPIDFRedirect()
{
    sOrigESPIDFLogFunc = esp_log_set_vprintf([](const char* fmtStr, va_list args) -> int {

        va_list argsCopy;
        va_copy(argsCopy, args);

        // Determine the length of the formatted string
        int size = vsnprintf(nullptr, 0, fmtStr, argsCopy);
        va_end(argsCopy);

        if (size < 0) {
            // Error occurred while formatting the string
            return -1;
        }

        // Allocate a buffer to hold the formatted string
        std::string logMessage(size + 1, '\0');

        // Format the string into the buffer
        vsnprintf(&logMessage[0], logMessage.size(), fmtStr, argsCopy);

        // Remove the null-terminator from the end (optional)
        logMessage.pop_back();

        // write it to our RAM circular buffer
        writeToBuffer(logMessage);

        if (sOrigESPIDFLogFunc) {
            return sOrigESPIDFLogFunc(fmtStr, args);
        }
        return 0;
    });
}

void writeToBuffer(std::string const& logStr)
{
    if (!sInitialized) {
        return;
    }

    assert(sWriteHead < CRLOG_HIST_BUFFER_SIZE);
    uint32_t numToWrite1 = std::min<uint32_t>(logStr.size(), CRLOG_HIST_BUFFER_SIZE - sWriteHead);
    std::copy(logStr.c_str(), logStr.c_str() + numToWrite1, sBuffer + sWriteHead);

    sWriteHead += numToWrite1;
    if (sWriteHead >= CRLOG_HIST_BUFFER_SIZE) {
        sWriteHead = 0;
        sWriteHeadWrapped = true;
    }

    // single write was sufficient, done
    if (numToWrite1 == logStr.size()) {
        return;
    }

    // wrapped write, write the rest
    uint32_t numToWrite2 = std::min((uint32_t)CRLOG_HIST_BUFFER_SIZE, logStr.size() - numToWrite1);
    std::copy(logStr.c_str() + numToWrite1, logStr.c_str() + numToWrite1 + numToWrite2, sBuffer + sWriteHead);

    sWriteHead += numToWrite2;
    if (sWriteHead >= CRLOG_HIST_BUFFER_SIZE) {
        sWriteHead = 0;
        sWriteHeadWrapped = true;
    }
}

}
}