// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_TESTING_MOCK_DIRECT_MANIPULATION_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_TESTING_MOCK_DIRECT_MANIPULATION_H_

#include <memory>
#include <utility>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/windows/input/direct_manipulation_controller.h"
#include "gmock/gmock.h"

namespace flutter {
namespace windows_embedder {
namespace testing {

/// Mock for the |DirectManipulationDelegate| interface.
class MockDirectManipulationDelegate : public DirectManipulationDelegate {
 public:
  MockDirectManipulationDelegate() = default;
  ~MockDirectManipulationDelegate() override = default;

  MOCK_METHOD(void, OnPointerPanZoomStart, (int32_t device_id), (override));
  MOCK_METHOD(void,
              OnPointerPanZoomUpdate,
              (int32_t device_id,
               double pan_x,
               double pan_y,
               double scale,
               double rotation),
              (override));
  MOCK_METHOD(void, OnPointerPanZoomEnd, (int32_t device_id), (override));
  MOCK_METHOD(void, OnScrollInertiaCancel, (int32_t device_id), (override));

 private:
  FML_DISALLOW_COPY_AND_ASSIGN(MockDirectManipulationDelegate);
};

/// Mock for the |DirectManipulationController| class.
class MockDirectManipulationController : public DirectManipulationController {
 public:
  explicit MockDirectManipulationController(
      DirectManipulationDelegate* delegate = nullptr,
      std::shared_ptr<WindowsProcTable> windows_proc_table = nullptr)
      : DirectManipulationController(delegate, std::move(windows_proc_table)) {}
  ~MockDirectManipulationController() override = default;

  using DirectManipulationController::set_window_handle;

  MOCK_METHOD(void, SetContact, (UINT contact_id), (override));
  MOCK_METHOD(void, Update, (), (override));

 private:
  FML_DISALLOW_COPY_AND_ASSIGN(MockDirectManipulationController);
};

}  // namespace testing
}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_TESTING_MOCK_DIRECT_MANIPULATION_H_
