// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/platform/sequential_id_generator.h"

namespace flutter {
namespace windows_embedder {

namespace {

template <typename T>
void Remove(uint32_t key, T* first, T* second) {
  auto iter = first->find(key);
  if (iter == first->end()) {
    return;
  }

  uint32_t second_key = iter->second;
  first->erase(iter);

  iter = second->find(second_key);
  if (iter != second->end()) {
    second->erase(iter);
  }
}

}  // namespace

SequentialIdGenerator::SequentialIdGenerator(uint32_t min_id, uint32_t max_id)
    : min_id_(min_id), min_available_id_(min_id), max_id_(max_id) {}

SequentialIdGenerator::~SequentialIdGenerator() = default;

uint32_t SequentialIdGenerator::GetGeneratedId(uint32_t number) {
  auto it = number_to_id_.find(number);
  if (it != number_to_id_.end()) {
    return it->second;
  }

  auto id = GetNextAvailableId();
  number_to_id_.emplace(number, id);
  id_to_number_.emplace(id, number);
  return id;
}

bool SequentialIdGenerator::HasGeneratedIdFor(uint32_t number) const {
  return number_to_id_.find(number) != number_to_id_.end();
}

void SequentialIdGenerator::ReleaseNumber(uint32_t number) {
  auto it = number_to_id_.find(number);
  if (it != number_to_id_.end()) {
    UpdateNextAvailableIdAfterRelease(it->second);
    Remove(number, &number_to_id_, &id_to_number_);
  }
}

void SequentialIdGenerator::ReleaseId(uint32_t id) {
  auto it = id_to_number_.find(id);
  if (it != id_to_number_.end()) {
    UpdateNextAvailableIdAfterRelease(id);
    Remove(it->second, &number_to_id_, &id_to_number_);
  }
}

uint32_t SequentialIdGenerator::GetNextAvailableId() {
  while (id_to_number_.count(min_available_id_) > 0 &&
         min_available_id_ < max_id_) {
    ++min_available_id_;
  }
  if (min_available_id_ >= max_id_) {
    min_available_id_ = min_id_;
  }
  return min_available_id_;
}

void SequentialIdGenerator::UpdateNextAvailableIdAfterRelease(uint32_t id) {
  if (id < min_available_id_) {
    min_available_id_ = id;
  }
}

}  // namespace windows_embedder
}  // namespace flutter
