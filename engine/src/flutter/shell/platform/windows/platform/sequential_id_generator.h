// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_PLATFORM_SEQUENTIAL_ID_GENERATOR_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_PLATFORM_SEQUENTIAL_ID_GENERATOR_H_

#include <cstdint>
#include <unordered_map>

#include "flutter/fml/macros.h"

namespace flutter {
namespace windows_embedder {

// Generates a series of sequential ID numbers in a way that a new ID is always
// the lowest possible ID in the sequence.
class SequentialIdGenerator {
 public:
  explicit SequentialIdGenerator(uint32_t min_id, uint32_t max_id);
  ~SequentialIdGenerator();

  uint32_t GetGeneratedId(uint32_t number);
  bool HasGeneratedIdFor(uint32_t number) const;
  void ReleaseNumber(uint32_t number);
  void ReleaseId(uint32_t id);

 private:
  using IdMap = std::unordered_map<uint32_t, uint32_t>;

  uint32_t GetNextAvailableId();
  void UpdateNextAvailableIdAfterRelease(uint32_t id);

  IdMap number_to_id_;
  IdMap id_to_number_;

  const uint32_t min_id_;
  uint32_t min_available_id_;
  const uint32_t max_id_;

  FML_DISALLOW_COPY_AND_ASSIGN(SequentialIdGenerator);
};

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_PLATFORM_SEQUENTIAL_ID_GENERATOR_H_
