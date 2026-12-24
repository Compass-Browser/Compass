// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_IOS_FUZZ_FUZZER_DRIVER_H_
#define COMPASS_IOS_FUZZ_FUZZER_DRIVER_H_

#include <stddef.h>
#include <stdint.h>

// libFuzzer's entry point for programs with a main() of their own.
int LLVMFuzzerRunDriver(int* argc,
                        char*** argv,
                        int (*callback)(const uint8_t* data, size_t size));

#endif  // COMPASS_IOS_FUZZ_FUZZER_DRIVER_H_
