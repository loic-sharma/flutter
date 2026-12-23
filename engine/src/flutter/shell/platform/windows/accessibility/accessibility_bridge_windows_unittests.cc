// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/accessibility/accessibility_bridge_windows.h"

#include <oleacc.h>
#include <uiautomation.h>

#include <algorithm>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/windows/accessibility/accessibility_host.h"
#include "flutter/shell/platform/windows/accessibility/platform_node_delegate_windows.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"

// Include after windows_embedder headers so FLUTTER_EXPORT matches
// common/public/flutter_export.h.
#include "flutter/shell/platform/embedder/embedder.h"

namespace flutter {
namespace windows_embedder {
namespace testing {

namespace {

struct MsaaEvent {
  std::shared_ptr<PlatformNodeDelegateWindows> node_delegate;
  ax::mojom::Event event_type;
};

struct DispatchedActionRecord {
  AccessibilityNodeId target;
  FlutterSemanticsAction action;
};

class FakeBridgeDelegate : public AccessibilityBridgeWindows::Delegate {
 public:
  HWND GetWindowHandle() const override { return hwnd_; }
  bool IsIAccessibleExEnabled() const override {
    return iaccessibleex_enabled_;
  }
  void DispatchSemanticsAction(AccessibilityNodeId target,
                               FlutterSemanticsAction action,
                               fml::MallocMapping data) override {
    actions_.push_back({target, action});
  }

  HWND hwnd_ = nullptr;
  bool iaccessibleex_enabled_ = false;
  std::vector<DispatchedActionRecord> actions_;
};

class AccessibilityBridgeWindowsSpy : public AccessibilityBridgeWindows {
 public:
  using AccessibilityBridgeWindows::OnAccessibilityEvent;

  explicit AccessibilityBridgeWindowsSpy(Delegate* delegate)
      : AccessibilityBridgeWindows(delegate) {}

  void DispatchWinAccessibilityEvent(
      std::shared_ptr<PlatformNodeDelegateWindows> node_delegate,
      ax::mojom::Event event_type) override {
    dispatched_events_.push_back({node_delegate, event_type});
  }

  void SetFocus(
      std::shared_ptr<PlatformNodeDelegateWindows> node_delegate) override {
    focused_nodes_.push_back(std::move(node_delegate));
  }

  void ResetRecords() {
    dispatched_events_.clear();
    focused_nodes_.clear();
  }

  const std::vector<MsaaEvent>& dispatched_events() const {
    return dispatched_events_;
  }

  std::vector<int32_t> focused_nodes() const {
    std::vector<int32_t> ids;
    std::transform(
        focused_nodes_.begin(), focused_nodes_.end(), std::back_inserter(ids),
        [](const std::shared_ptr<FlutterPlatformNodeDelegate>& node) {
          return node->GetAXNode()->id();
        });
    return ids;
  }

 protected:
  std::weak_ptr<FlutterPlatformNodeDelegate> GetFocusedNode() override {
    return focused_nodes_.back();
  }

 private:
  std::vector<MsaaEvent> dispatched_events_;
  std::vector<std::shared_ptr<FlutterPlatformNodeDelegate>> focused_nodes_;

  FML_DISALLOW_COPY_AND_ASSIGN(AccessibilityBridgeWindowsSpy);
};

// Populates the AXTree associated with |bridge|:
//        node0
//        /   \
//    node1    node2
//             /   \
//         node3   node4
void PopulateAXTree(const std::shared_ptr<AccessibilityBridge>& bridge) {
  FlutterSemanticsFlags empty_flags{};

  FlutterSemanticsNode2 node0{sizeof(FlutterSemanticsNode2), 0};
  std::vector<int32_t> node0_children{1, 2};
  node0.child_count = node0_children.size();
  node0.children_in_traversal_order = node0_children.data();
  node0.children_in_hit_test_order = node0_children.data();
  node0.flags2 = &empty_flags;

  FlutterSemanticsNode2 node1{sizeof(FlutterSemanticsNode2), 1};
  node1.label = "prefecture";
  node1.value = "Kyoto";
  node1.flags2 = &empty_flags;

  FlutterSemanticsNode2 node2{sizeof(FlutterSemanticsNode2), 2};
  std::vector<int32_t> node2_children{3, 4};
  node2.child_count = node2_children.size();
  node2.children_in_traversal_order = node2_children.data();
  node2.children_in_hit_test_order = node2_children.data();
  node2.flags2 = &empty_flags;

  FlutterSemanticsNode2 node3{sizeof(FlutterSemanticsNode2), 3};
  node3.label = "city";
  node3.value = "Uji";
  node3.flags2 = &empty_flags;

  FlutterSemanticsNode2 node4{sizeof(FlutterSemanticsNode2), 4};
  node4.flags2 = &empty_flags;

  bridge->AddFlutterSemanticsNodeUpdate(node0);
  bridge->AddFlutterSemanticsNodeUpdate(node1);
  bridge->AddFlutterSemanticsNodeUpdate(node2);
  bridge->AddFlutterSemanticsNodeUpdate(node3);
  bridge->AddFlutterSemanticsNodeUpdate(node4);
  bridge->CommitUpdates();
}

ui::AXNode* AXNodeFromID(const std::shared_ptr<AccessibilityBridge>& bridge,
                         int32_t id) {
  auto node_delegate = bridge->GetFlutterPlatformNodeDelegateFromID(id).lock();
  return node_delegate ? node_delegate->GetAXNode() : nullptr;
}

void ExpectWinEventFromAXEvent(int32_t node_id,
                               ui::AXEventGenerator::Event ax_event,
                               ax::mojom::Event expected_event) {
  FakeBridgeDelegate delegate;
  auto bridge = std::make_shared<AccessibilityBridgeWindowsSpy>(&delegate);
  PopulateAXTree(bridge);

  bridge->ResetRecords();
  bridge->OnAccessibilityEvent({AXNodeFromID(bridge, node_id),
                                {ax_event, ax::mojom::EventFrom::kNone, {}}});
  ASSERT_EQ(bridge->dispatched_events().size(), 1u);
  EXPECT_EQ(bridge->dispatched_events()[0].event_type, expected_event);
}

void ExpectWinEventFromAXEventOnFocusNode(int32_t node_id,
                                          ui::AXEventGenerator::Event ax_event,
                                          ax::mojom::Event expected_event,
                                          int32_t focus_id) {
  FakeBridgeDelegate delegate;
  auto bridge = std::make_shared<AccessibilityBridgeWindowsSpy>(&delegate);
  PopulateAXTree(bridge);

  bridge->ResetRecords();
  auto focus_delegate =
      bridge->GetFlutterPlatformNodeDelegateFromID(focus_id).lock();
  bridge->SetFocus(
      std::static_pointer_cast<PlatformNodeDelegateWindows>(focus_delegate));
  bridge->OnAccessibilityEvent({AXNodeFromID(bridge, node_id),
                                {ax_event, ax::mojom::EventFrom::kNone, {}}});
  ASSERT_EQ(bridge->dispatched_events().size(), 1u);
  EXPECT_EQ(bridge->dispatched_events()[0].event_type, expected_event);
  EXPECT_EQ(bridge->dispatched_events()[0].node_delegate->GetAXNode()->id(),
            focus_id);
}

class FakeHostDelegate : public AccessibilityHost::Delegate {
 public:
  void OnUpdateSemanticsEnabled(bool enabled) override {
    semantics_enabled_calls_.push_back(enabled);
  }
  ui::AXFragmentRootDelegateWin* GetAxFragmentRootDelegate() override {
    return bridge_.get();
  }
  gfx::NativeViewAccessible GetNativeViewAccessible() override {
    return bridge_ ? bridge_->GetChildOfAXFragmentRoot() : nullptr;
  }

  std::vector<bool> semantics_enabled_calls_;
  std::shared_ptr<AccessibilityBridgeWindows> bridge_;
};

class SpyAccessibilityHost : public AccessibilityHost {
 public:
  explicit SpyAccessibilityHost(Delegate* delegate)
      : AccessibilityHost(delegate) {}

  std::vector<ax::mojom::Event> notified_events_;

 protected:
  void NotifyWinEvent(ui::AXPlatformNodeWin* node,
                      ax::mojom::Event event) override {
    if (node) {
      notified_events_.push_back(event);
    }
  }
};

}  // namespace

TEST(AccessibilityBridgeWindowsTest, GetParent) {
  FakeBridgeDelegate delegate;
  auto bridge = std::make_shared<AccessibilityBridgeWindowsSpy>(&delegate);
  PopulateAXTree(bridge);

  auto node0_delegate = bridge->GetFlutterPlatformNodeDelegateFromID(0).lock();
  auto node1_delegate = bridge->GetFlutterPlatformNodeDelegateFromID(1).lock();
  EXPECT_EQ(node0_delegate->GetNativeViewAccessible(),
            node1_delegate->GetParent());
}

TEST(AccessibilityBridgeWindowsTest, ChildLookupAfterSemanticsChildRemoval) {
  FakeBridgeDelegate delegate;
  auto bridge = std::make_shared<AccessibilityBridgeWindowsSpy>(&delegate);
  PopulateAXTree(bridge);

  auto root = bridge->GetFlutterPlatformNodeDelegateFromID(0).lock();
  ASSERT_NE(root, nullptr);
  ASSERT_EQ(root->GetChildCount(), 2);
  ASSERT_NE(root->ChildAtIndex(1), nullptr);

  FlutterSemanticsFlags flags{};
  FlutterSemanticsNode2 update{sizeof(FlutterSemanticsNode2), 0};
  int32_t children[] = {1};
  update.flags2 = &flags;
  update.child_count = 1;
  update.children_in_traversal_order = children;
  update.children_in_hit_test_order = children;
  bridge->AddFlutterSemanticsNodeUpdate(update);
  bridge->CommitUpdates();

  ASSERT_EQ(root->GetChildCount(), 1);
  auto remaining = bridge->GetFlutterPlatformNodeDelegateFromID(1).lock();
  ASSERT_NE(remaining, nullptr);
  ASSERT_NE(remaining->GetNativeViewAccessible(), nullptr);
  EXPECT_EQ(root->ChildAtIndex(0), remaining->GetNativeViewAccessible());
  EXPECT_EQ(root->ChildAtIndex(1), nullptr);
}

TEST(AccessibilityBridgeWindowsTest, GetParentOnRootReturnsNullptr) {
  FakeBridgeDelegate delegate;
  auto bridge = std::make_shared<AccessibilityBridgeWindowsSpy>(&delegate);
  PopulateAXTree(bridge);

  auto node0_delegate = bridge->GetFlutterPlatformNodeDelegateFromID(0).lock();
  EXPECT_EQ(node0_delegate->GetParent(), nullptr);
}

TEST(AccessibilityBridgeWindowsTest, DispatchAccessibilityAction) {
  FakeBridgeDelegate delegate;
  auto bridge = std::make_shared<AccessibilityBridgeWindows>(&delegate);
  PopulateAXTree(bridge);

  bridge->DispatchAccessibilityAction(1, kFlutterSemanticsActionCopy, {});
  ASSERT_EQ(delegate.actions_.size(), 1u);
  EXPECT_EQ(delegate.actions_[0].target, 1);
  EXPECT_EQ(delegate.actions_[0].action, kFlutterSemanticsActionCopy);
}

TEST(AccessibilityBridgeWindowsTest, IsIAccessibleExEnabledPropagates) {
  FakeBridgeDelegate delegate;
  delegate.iaccessibleex_enabled_ = false;
  auto bridge = std::make_shared<AccessibilityBridgeWindows>(&delegate);
  PopulateAXTree(bridge);

  auto node0 = std::static_pointer_cast<PlatformNodeDelegateWindows>(
      bridge->GetFlutterPlatformNodeDelegateFromID(0).lock());
  ASSERT_NE(node0, nullptr);
  EXPECT_FALSE(node0->IsIAccessibleExEnabled());

  delegate.iaccessibleex_enabled_ = true;
  EXPECT_TRUE(node0->IsIAccessibleExEnabled());
}

TEST(AccessibilityBridgeWindowsTest, OnAccessibilityEventAlert) {
  ExpectWinEventFromAXEvent(0, ui::AXEventGenerator::Event::ALERT,
                            ax::mojom::Event::kAlert);
}

TEST(AccessibilityBridgeWindowsTest, OnAccessibilityEventChildrenChanged) {
  ExpectWinEventFromAXEvent(0, ui::AXEventGenerator::Event::CHILDREN_CHANGED,
                            ax::mojom::Event::kChildrenChanged);
}

TEST(AccessibilityBridgeWindowsTest, OnAccessibilityEventFocusChanged) {
  FakeBridgeDelegate delegate;
  auto bridge = std::make_shared<AccessibilityBridgeWindowsSpy>(&delegate);
  PopulateAXTree(bridge);

  bridge->ResetRecords();
  bridge->OnAccessibilityEvent({AXNodeFromID(bridge, 1),
                                {ui::AXEventGenerator::Event::FOCUS_CHANGED,
                                 ax::mojom::EventFrom::kNone,
                                 {}}});
  ASSERT_EQ(bridge->dispatched_events().size(), 1u);
  EXPECT_EQ(bridge->dispatched_events()[0].event_type,
            ax::mojom::Event::kFocus);

  ASSERT_EQ(bridge->focused_nodes().size(), 1u);
  EXPECT_EQ(bridge->focused_nodes()[0], 1);
}

TEST(AccessibilityBridgeWindowsTest, OnAccessibilityEventIgnoredChanged) {
  ExpectWinEventFromAXEvent(4, ui::AXEventGenerator::Event::IGNORED_CHANGED,
                            ax::mojom::Event::kHide);
}

TEST(AccessibilityBridgeWindowsTest, OnAccessibilityImageAnnotationChanged) {
  ExpectWinEventFromAXEvent(
      1, ui::AXEventGenerator::Event::IMAGE_ANNOTATION_CHANGED,
      ax::mojom::Event::kTextChanged);
}

TEST(AccessibilityBridgeWindowsTest, OnAccessibilityLiveRegionChanged) {
  ExpectWinEventFromAXEvent(1, ui::AXEventGenerator::Event::LIVE_REGION_CHANGED,
                            ax::mojom::Event::kLiveRegionChanged);
}

TEST(AccessibilityBridgeWindowsTest, OnAccessibilityNameChanged) {
  ExpectWinEventFromAXEvent(1, ui::AXEventGenerator::Event::NAME_CHANGED,
                            ax::mojom::Event::kTextChanged);
}

TEST(AccessibilityBridgeWindowsTest, OnAccessibilityHScrollPosChanged) {
  ExpectWinEventFromAXEvent(
      1, ui::AXEventGenerator::Event::SCROLL_HORIZONTAL_POSITION_CHANGED,
      ax::mojom::Event::kScrollPositionChanged);
}

TEST(AccessibilityBridgeWindowsTest, OnAccessibilityVScrollPosChanged) {
  ExpectWinEventFromAXEvent(
      1, ui::AXEventGenerator::Event::SCROLL_VERTICAL_POSITION_CHANGED,
      ax::mojom::Event::kScrollPositionChanged);
}

TEST(AccessibilityBridgeWindowsTest, OnAccessibilitySelectedChanged) {
  ExpectWinEventFromAXEvent(1, ui::AXEventGenerator::Event::SELECTED_CHANGED,
                            ax::mojom::Event::kValueChanged);
}

TEST(AccessibilityBridgeWindowsTest, OnAccessibilitySelectedChildrenChanged) {
  ExpectWinEventFromAXEvent(
      2, ui::AXEventGenerator::Event::SELECTED_CHILDREN_CHANGED,
      ax::mojom::Event::kSelectedChildrenChanged);
}

TEST(AccessibilityBridgeWindowsTest, OnAccessibilitySubtreeCreated) {
  ExpectWinEventFromAXEvent(0, ui::AXEventGenerator::Event::SUBTREE_CREATED,
                            ax::mojom::Event::kShow);
}

TEST(AccessibilityBridgeWindowsTest, OnAccessibilityValueChanged) {
  ExpectWinEventFromAXEvent(1, ui::AXEventGenerator::Event::VALUE_CHANGED,
                            ax::mojom::Event::kValueChanged);
}

TEST(AccessibilityBridgeWindowsTest, OnAccessibilityStateChanged) {
  ExpectWinEventFromAXEvent(
      1, ui::AXEventGenerator::Event::WIN_IACCESSIBLE_STATE_CHANGED,
      ax::mojom::Event::kStateChanged);
}

TEST(AccessibilityBridgeWindowsTest, OnDocumentSelectionChanged) {
  ExpectWinEventFromAXEventOnFocusNode(
      1, ui::AXEventGenerator::Event::DOCUMENT_SELECTION_CHANGED,
      ax::mojom::Event::kDocumentSelectionChanged, 2);
}

TEST(AccessibilityBridgeWindowsTest, OnAccessibilityEnabledChanged) {
  ExpectWinEventFromAXEvent(1, ui::AXEventGenerator::Event::ENABLED_CHANGED,
                            ax::mojom::Event::kStateChanged);
}

TEST(AccessibilityBridgeWindowsTest, OnAccessibilityReadOnlyChanged) {
  ExpectWinEventFromAXEvent(1, ui::AXEventGenerator::Event::READONLY_CHANGED,
                            ax::mojom::Event::kStateChanged);
}

TEST(AccessibilityHostTest, WmGetObjectEnablesSemanticsAndCreatesFragmentRoot) {
  FakeBridgeDelegate bridge_delegate;
  auto bridge = std::make_shared<AccessibilityBridgeWindows>(&bridge_delegate);
  PopulateAXTree(bridge);

  FakeHostDelegate host_delegate;
  host_delegate.bridge_ = bridge;
  SpyAccessibilityHost host(&host_delegate);

  auto result = host.HandleWindowMessage(nullptr, WM_GETOBJECT, 0,
                                         static_cast<LPARAM>(OBJID_CLIENT));
  ASSERT_TRUE(result.has_value());
  EXPECT_NE(*result, 0);
  ASSERT_EQ(host_delegate.semantics_enabled_calls_.size(), 1u);
  EXPECT_TRUE(host_delegate.semantics_enabled_calls_[0]);
  EXPECT_NE(host.ax_fragment_root(), nullptr);
  EXPECT_NE(host.alert_node(), nullptr);

  host.AnnounceAlert(L"Announcement text");
  ASSERT_EQ(host.notified_events_.size(), 1u);
  EXPECT_EQ(host.notified_events_[0], ax::mojom::Event::kAlert);
}

TEST(AccessibilityHostTest, WmGetObjectUiaRootObjectIdMatchesBuildFlag) {
  FakeBridgeDelegate bridge_delegate;
  auto bridge = std::make_shared<AccessibilityBridgeWindows>(&bridge_delegate);
  PopulateAXTree(bridge);

  FakeHostDelegate host_delegate;
  host_delegate.bridge_ = bridge;
  SpyAccessibilityHost host(&host_delegate);

  auto result = host.HandleWindowMessage(nullptr, WM_GETOBJECT, 0,
                                         static_cast<LPARAM>(UiaRootObjectId));
  ASSERT_EQ(host_delegate.semantics_enabled_calls_.size(), 1u);
  EXPECT_TRUE(host_delegate.semantics_enabled_calls_[0]);
#ifdef FLUTTER_ENGINE_USE_UIA
  EXPECT_TRUE(result.has_value());
#else
  EXPECT_FALSE(result.has_value());
#endif
}

TEST(AccessibilityHostTest, AlertNodePropertiesAndLiveText) {
  FakeBridgeDelegate bridge_delegate;
  auto bridge = std::make_shared<AccessibilityBridgeWindows>(&bridge_delegate);
  PopulateAXTree(bridge);

  FakeHostDelegate host_delegate;
  host_delegate.bridge_ = bridge;
  SpyAccessibilityHost host(&host_delegate);
  host.CreateAxFragmentRoot(nullptr);

  const std::wstring message = L"Test alert";
  host.AnnounceAlert(message);
  ASSERT_EQ(host.notified_events_.size(), 1u);
  EXPECT_EQ(host.notified_events_[0], ax::mojom::Event::kAlert);

  IAccessible* alert = host.alert_node();
  ASSERT_NE(alert, nullptr);
  VARIANT self{.vt = VT_I4, .lVal = CHILDID_SELF};
  BSTR bstr = nullptr;
  ASSERT_EQ(alert->get_accName(self, &bstr), S_OK);
  EXPECT_EQ(message, bstr);
  ::SysFreeString(bstr);

  bstr = nullptr;
  ASSERT_EQ(alert->get_accDescription(self, &bstr), S_OK);
  EXPECT_EQ(message, bstr);
  ::SysFreeString(bstr);

  bstr = nullptr;
  ASSERT_EQ(alert->get_accValue(self, &bstr), S_OK);
  EXPECT_EQ(message, bstr);
  ::SysFreeString(bstr);

  VARIANT role = {};
  ASSERT_EQ(alert->get_accRole(self, &role), S_OK);
  EXPECT_EQ(role.vt, VT_I4);
  EXPECT_EQ(role.lVal, ROLE_SYSTEM_ALERT);
}

TEST(AccessibilityHostTest,
     WmGetObjectBeforeSemanticsTreeRootDoesNotCreateFragmentRoot) {
  FakeHostDelegate host_delegate;
  SpyAccessibilityHost host(&host_delegate);

  auto result = host.HandleWindowMessage(nullptr, WM_GETOBJECT, 0,
                                         static_cast<LPARAM>(OBJID_CLIENT));
  EXPECT_FALSE(result.has_value());
  ASSERT_EQ(host_delegate.semantics_enabled_calls_.size(), 1u);
  EXPECT_TRUE(host_delegate.semantics_enabled_calls_[0]);
  EXPECT_EQ(host.ax_fragment_root(), nullptr);
  EXPECT_EQ(host.GetNativeViewAccessible(), nullptr);
}

TEST(AccessibilityHostTest,
     GetNativeViewAccessibleClearedWhenSemanticsDisabled) {
  FakeBridgeDelegate bridge_delegate;
  auto bridge = std::make_shared<AccessibilityBridgeWindows>(&bridge_delegate);
  PopulateAXTree(bridge);

  FakeHostDelegate host_delegate;
  host_delegate.bridge_ = bridge;
  SpyAccessibilityHost host(&host_delegate);

  auto result = host.HandleWindowMessage(nullptr, WM_GETOBJECT, 0,
                                         static_cast<LPARAM>(OBJID_CLIENT));
  ASSERT_TRUE(result.has_value());
  ASSERT_NE(host.ax_fragment_root(), nullptr);

  // Disable semantics (destroying AccessibilityBridgeWindows).
  host_delegate.bridge_.reset();
  EXPECT_EQ(host.GetNativeViewAccessible(), nullptr);
}

}  // namespace testing
}  // namespace windows_embedder
}  // namespace flutter
