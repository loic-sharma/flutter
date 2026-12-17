// Copyright 2014 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// TODO(loic-sharma): Remove this ignore when the windowing APIs are stable.
// ignore_for_file: invalid_use_of_internal_member

import 'dart:ui' show FlutterView;

import 'package:flutter/rendering.dart';
import 'package:flutter/src/foundation/_features.dart' show isWindowingEnabled;
import 'package:flutter/src/widgets/_window.dart'
    show BaseWindowController, TooltipWindow, TooltipWindowController;
import 'package:flutter/src/widgets/_window_positioner.dart';
import 'package:flutter/src/widgets/view.dart'
    show ViewAnchorLayoutBuilder, ViewAnchorLayoutInfo, ViewAnchorLayoutWidgetBuilder;
import 'package:flutter/widgets.dart';
import 'package:flutter_test/flutter_test.dart';

import 'multi_view_testing.dart';

void main() {
  // TooltipWindow throws if windowing is disabled.
  isWindowingEnabled = true;

  Widget buildAnchor({
    bool enabled = true,
    required ViewAnchorLayoutWidgetBuilder viewBuilder,
    EdgeInsets padding = const EdgeInsets.only(left: 10, top: 20),
    Size anchorSize = const Size(30, 40),
    Widget? child,
  }) {
    return Align(
      alignment: Alignment.topLeft,
      child: Padding(
        padding: padding,
        child: ViewAnchorLayoutBuilder(
          enabled: enabled,
          viewBuilder: viewBuilder,
          child: child ?? SizedBox.fromSize(size: anchorSize),
        ),
      ),
    );
  }

  testWidgets('viewBuilder receives the child layout in the first frame', (
    WidgetTester tester,
  ) async {
    final sideView = FakeView(tester.view);
    final infos = <ViewAnchorLayoutInfo>[];

    await tester.pumpWidget(
      buildAnchor(
        viewBuilder: (BuildContext context, ViewAnchorLayoutInfo info) {
          infos.add(info);
          return View(view: sideView, child: const SizedBox.shrink());
        },
      ),
    );

    expect(infos, hasLength(1));
    expect(infos.single.childSize, const Size(30, 40));
    expect(infos.single.childRect, const Rect.fromLTWH(10, 20, 30, 40));
  });

  testWidgets('side views are laid out in the same frame as the viewBuilder', (
    WidgetTester tester,
  ) async {
    final sideView = FakeView(tester.view);
    final GlobalKey key = GlobalKey();

    await tester.pumpWidget(
      buildAnchor(
        viewBuilder: (BuildContext context, ViewAnchorLayoutInfo info) {
          return View(
            view: sideView,
            child: Align(
              alignment: Alignment.topLeft,
              child: SizedBox(key: key, width: info.childRect.right, height: 5),
            ),
          );
        },
      ),
    );

    final RenderBox box = tester.renderObject(find.byKey(key));
    expect(box.debugNeedsLayout, isFalse);
    expect(box.size, const Size(40, 5));
  });

  testWidgets('child layout is in logical pixels', (WidgetTester tester) async {
    tester.view.devicePixelRatio = 3.0;
    addTearDown(tester.view.reset);
    final sideView = FakeView(tester.view);
    final infos = <ViewAnchorLayoutInfo>[];

    await tester.pumpWidget(
      buildAnchor(
        viewBuilder: (BuildContext context, ViewAnchorLayoutInfo info) {
          infos.add(info);
          return View(view: sideView, child: const SizedBox.shrink());
        },
      ),
    );

    expect(infos.single.childRect, const Rect.fromLTWH(10, 20, 30, 40));
  });

  testWidgets('viewBuilder is called in the same frame when the child is laid out again', (
    WidgetTester tester,
  ) async {
    final sideView = FakeView(tester.view);
    final infos = <ViewAnchorLayoutInfo>[];
    Widget build({required EdgeInsets padding}) {
      return buildAnchor(
        padding: padding,
        viewBuilder: (BuildContext context, ViewAnchorLayoutInfo info) {
          infos.add(info);
          return View(view: sideView, child: const SizedBox.shrink());
        },
      );
    }

    await tester.pumpWidget(build(padding: const EdgeInsets.only(left: 10, top: 20)));
    expect(infos.last.childRect, const Rect.fromLTWH(10, 20, 30, 40));

    await tester.pumpWidget(build(padding: const EdgeInsets.only(left: 50, top: 60)));
    expect(infos.last.childRect, const Rect.fromLTWH(50, 60, 30, 40));
  });

  testWidgets('viewBuilder is called in the same frame for paint-only changes', (
    WidgetTester tester,
  ) async {
    final sideView = FakeView(tester.view);
    final infos = <ViewAnchorLayoutInfo>[];
    final translation = ValueNotifier<Offset>(Offset.zero);
    addTearDown(translation.dispose);

    // The ViewAnchorLayoutBuilder is not rebuilt when the translation changes.
    await tester.pumpWidget(
      Align(
        alignment: Alignment.topLeft,
        child: ValueListenableBuilder<Offset>(
          valueListenable: translation,
          builder: (BuildContext context, Offset value, Widget? child) {
            return Transform.translate(offset: value, child: child);
          },
          child: Padding(
            padding: const EdgeInsets.only(left: 10, top: 20),
            child: ViewAnchorLayoutBuilder(
              viewBuilder: (BuildContext context, ViewAnchorLayoutInfo info) {
                infos.add(info);
                return View(view: sideView, child: const SizedBox.shrink());
              },
              child: const SizedBox(width: 30, height: 40),
            ),
          ),
        ),
      ),
    );
    expect(infos, hasLength(1));
    expect(infos.last.childRect, const Rect.fromLTWH(10, 20, 30, 40));

    // Changing a Transform's transform only marks it as needing paint, so no
    // render object in the surrounding view is laid out again.
    translation.value = const Offset(100, 200);
    await tester.pump();

    expect(infos, hasLength(2));
    expect(infos.last.childRect, const Rect.fromLTWH(110, 220, 30, 40));
  });

  testWidgets('viewBuilder is not called if the child layout does not change', (
    WidgetTester tester,
  ) async {
    final sideView = FakeView(tester.view);
    var buildCount = 0;

    await tester.pumpWidget(
      buildAnchor(
        viewBuilder: (BuildContext context, ViewAnchorLayoutInfo info) {
          buildCount += 1;
          return View(view: sideView, child: const SizedBox.shrink());
        },
      ),
    );
    expect(buildCount, 1);

    await tester.pump();
    await tester.pump();
    expect(buildCount, 1);
    expect(tester.binding.hasScheduledFrame, isFalse);
  });

  testWidgets('viewBuilder is called when the widget is updated', (WidgetTester tester) async {
    final sideView = FakeView(tester.view);
    final labels = <String>[];
    Widget build(String label) {
      return buildAnchor(
        viewBuilder: (BuildContext context, ViewAnchorLayoutInfo info) {
          labels.add(label);
          return View(view: sideView, child: const SizedBox.shrink());
        },
      );
    }

    await tester.pumpWidget(build('a'));
    await tester.pumpWidget(build('b'));
    expect(labels, <String>['a', 'b']);
  });

  testWidgets('side views are removed with the widget', (WidgetTester tester) async {
    final sideView = FakeView(tester.view);

    await tester.pumpWidget(
      buildAnchor(
        viewBuilder: (BuildContext context, ViewAnchorLayoutInfo info) {
          return View(view: sideView, child: const SizedBox.shrink());
        },
      ),
    );
    expect(
      tester.binding.renderViews.map((RenderView view) => view.flutterView),
      contains(sideView),
    );

    await tester.pumpWidget(const SizedBox.shrink());
    expect(
      tester.binding.renderViews.map((RenderView view) => view.flutterView),
      isNot(contains(sideView)),
    );
  });

  testWidgets('disabled ViewAnchorLayoutBuilder builds no side views and preserves child state', (
    WidgetTester tester,
  ) async {
    final sideView = FakeView(tester.view);
    var buildCount = 0;
    Iterable<FlutterView> renderedViews() =>
        tester.binding.renderViews.map((RenderView view) => view.flutterView);
    Widget build({required bool enabled}) {
      return buildAnchor(
        enabled: enabled,
        viewBuilder: (BuildContext context, ViewAnchorLayoutInfo info) {
          buildCount += 1;
          return View(view: sideView, child: const SizedBox.shrink());
        },
        child: const _Counter(),
      );
    }

    await tester.pumpWidget(build(enabled: false));
    expect(tester.takeException(), isNull);
    expect(buildCount, 0);
    expect(renderedViews(), isNot(contains(sideView)));
    final _CounterState state = tester.state<_CounterState>(find.byType(_Counter));

    await tester.pumpWidget(build(enabled: true));
    expect(buildCount, 1);
    expect(renderedViews(), contains(sideView));
    expect(tester.state<_CounterState>(find.byType(_Counter)), same(state));

    await tester.pumpWidget(build(enabled: false));
    expect(buildCount, 1);
    expect(renderedViews(), isNot(contains(sideView)));
    expect(tester.state<_CounterState>(find.byType(_Counter)), same(state));
  });

  testWidgets(
    'disabled ViewAnchorLayoutBuilder attaches no child PipelineOwner or frame callbacks',
    (WidgetTester tester) async {
      final translation = ValueNotifier<Offset>(Offset.zero);
      addTearDown(translation.dispose);
      final unrelated = ValueNotifier<int>(0);
      addTearDown(unrelated.dispose);
      var buildCount = 0;

      List<PipelineOwner> childPipelineOwners(PipelineOwner owner) {
        final children = <PipelineOwner>[];
        owner.visitChildren(children.add);
        return children;
      }

      await tester.pumpWidget(
        Align(
          alignment: Alignment.topLeft,
          child: Column(
            mainAxisSize: MainAxisSize.min,
            children: <Widget>[
              ValueListenableBuilder<int>(
                valueListenable: unrelated,
                builder: (BuildContext context, int value, Widget? child) {
                  return SizedBox(width: 10 + value.toDouble(), height: 10);
                },
              ),
              ValueListenableBuilder<Offset>(
                valueListenable: translation,
                builder: (BuildContext context, Offset value, Widget? child) {
                  return Transform.translate(offset: value, child: child);
                },
                child: Padding(
                  padding: const EdgeInsets.only(left: 10, top: 20),
                  child: ViewAnchorLayoutBuilder(
                    enabled: false,
                    viewBuilder: (BuildContext context, ViewAnchorLayoutInfo info) {
                      buildCount += 1;
                      return const ViewCollection(views: <Widget>[]);
                    },
                    child: const SizedBox(width: 30, height: 40),
                  ),
                ),
              ),
            ],
          ),
        ),
      );

      final PipelineOwner surroundingOwner = tester
          .renderObject(find.byType(ViewAnchorLayoutBuilder))
          .owner!;
      expect(buildCount, 0);
      expect(childPipelineOwners(surroundingOwner), isEmpty);
      expect(tester.binding.transientCallbackCount, 0);

      // Unrelated frame produces no deferred layout work or frame callbacks.
      unrelated.value += 1;
      await tester.pump();
      expect(buildCount, 0);
      expect(childPipelineOwners(surroundingOwner), isEmpty);
      expect(tester.binding.transientCallbackCount, 0);

      // Paint-only ancestor transform produces no deferred layout work or frame callbacks.
      translation.value = const Offset(100, 200);
      await tester.pump();
      expect(buildCount, 0);
      expect(childPipelineOwners(surroundingOwner), isEmpty);
      expect(tester.binding.transientCallbackCount, 0);
      expect(tester.binding.hasScheduledFrame, isFalse);
    },
  );

  testWidgets('toggling enabled lays out in the same frame and detaches cleanly', (
    WidgetTester tester,
  ) async {
    final sideView = FakeView(tester.view);
    final GlobalKey sideViewChildKey = GlobalKey();
    final infos = <ViewAnchorLayoutInfo>[];
    final translation = ValueNotifier<Offset>(Offset.zero);
    addTearDown(translation.dispose);
    final enabled = ValueNotifier<bool>(false);
    addTearDown(enabled.dispose);

    Iterable<FlutterView> renderedViews() =>
        tester.binding.renderViews.map((RenderView view) => view.flutterView);
    List<PipelineOwner> childPipelineOwners(PipelineOwner owner) {
      final children = <PipelineOwner>[];
      owner.visitChildren(children.add);
      return children;
    }

    await tester.pumpWidget(
      Align(
        alignment: Alignment.topLeft,
        child: ValueListenableBuilder<Offset>(
          valueListenable: translation,
          builder: (BuildContext context, Offset offset, Widget? child) {
            return Transform.translate(offset: offset, child: child);
          },
          child: Padding(
            padding: const EdgeInsets.only(left: 10, top: 20),
            child: ValueListenableBuilder<bool>(
              valueListenable: enabled,
              builder: (BuildContext context, bool isEnabled, Widget? child) {
                return ViewAnchorLayoutBuilder(
                  enabled: isEnabled,
                  viewBuilder: (BuildContext context, ViewAnchorLayoutInfo info) {
                    infos.add(info);
                    return View(
                      view: sideView,
                      child: Align(
                        alignment: Alignment.topLeft,
                        child: SizedBox(
                          key: sideViewChildKey,
                          width: info.childRect.right,
                          height: 5,
                        ),
                      ),
                    );
                  },
                  child: child!,
                );
              },
              child: const SizedBox(width: 30, height: 40),
            ),
          ),
        ),
      ),
    );

    final PipelineOwner surroundingOwner = tester
        .renderObject(find.byType(ViewAnchorLayoutBuilder))
        .owner!;
    expect(infos, isEmpty);
    expect(renderedViews(), isNot(contains(sideView)));
    expect(childPipelineOwners(surroundingOwner), isEmpty);
    expect(tester.binding.transientCallbackCount, 0);

    // Move the anchor while disabled.
    translation.value = const Offset(100, 200);
    await tester.pump();
    expect(infos, isEmpty);
    expect(childPipelineOwners(surroundingOwner), isEmpty);
    expect(tester.binding.transientCallbackCount, 0);

    // Enable: builds and lays out in the same frame with the up-to-date childRect.
    enabled.value = true;
    await tester.pump();
    expect(infos, hasLength(1));
    expect(infos.single.childRect, const Rect.fromLTWH(110, 220, 30, 40));
    expect(renderedViews(), contains(sideView));
    final RenderBox sideBox = tester.renderObject(find.byKey(sideViewChildKey));
    expect(sideBox.debugNeedsLayout, isFalse);
    expect(sideBox.size, const Size(140, 5));
    expect(childPipelineOwners(surroundingOwner), hasLength(1));
    expect(tester.binding.transientCallbackCount, 1);

    // Disable: removes the side view and detaches its PipelineOwner and frame callback.
    enabled.value = false;
    await tester.pump();
    expect(renderedViews(), isNot(contains(sideView)));
    expect(childPipelineOwners(surroundingOwner), isEmpty);
    expect(tester.binding.transientCallbackCount, 0);
  });

  testWidgets('reparenting via GlobalKey preserves paint-transform tracking', (
    WidgetTester tester,
  ) async {
    final sideView = FakeView(tester.view);
    final GlobalKey anchorKey = GlobalKey();
    final infos = <ViewAnchorLayoutInfo>[];
    final translation = ValueNotifier<Offset>(Offset.zero);
    addTearDown(translation.dispose);

    Widget build({required bool firstSlot}) {
      final anchor = ViewAnchorLayoutBuilder(
        key: anchorKey,
        viewBuilder: (BuildContext context, ViewAnchorLayoutInfo info) {
          infos.add(info);
          return View(view: sideView, child: const SizedBox.shrink());
        },
        child: const SizedBox(width: 30, height: 40),
      );
      return Align(
        alignment: Alignment.topLeft,
        child: ValueListenableBuilder<Offset>(
          valueListenable: translation,
          builder: (BuildContext context, Offset offset, Widget? child) {
            return Transform.translate(offset: offset, child: child);
          },
          child: firstSlot
              ? Padding(padding: const EdgeInsets.only(left: 10, top: 20), child: anchor)
              : DecoratedBox(
                  decoration: const BoxDecoration(),
                  child: Padding(padding: const EdgeInsets.only(left: 50, top: 60), child: anchor),
                ),
        ),
      );
    }

    await tester.pumpWidget(build(firstSlot: true));
    expect(infos.last.childRect, const Rect.fromLTWH(10, 20, 30, 40));

    // Reparent the ViewAnchorLayoutBuilder via GlobalKey, triggering deactivate/activate.
    await tester.pumpWidget(build(firstSlot: false));
    expect(infos.last.childRect, const Rect.fromLTWH(50, 60, 30, 40));

    // Paint-only ancestor transforms must continue to trigger updates.
    translation.value = const Offset(100, 200);
    await tester.pump();
    expect(infos.last.childRect, const Rect.fromLTWH(150, 260, 30, 40));
  });

  testWidgets('works with semantics enabled', (WidgetTester tester) async {
    final SemanticsHandle handle = tester.ensureSemantics();
    final sideView = FakeView(tester.view);

    await tester.pumpWidget(
      buildAnchor(
        viewBuilder: (BuildContext context, ViewAnchorLayoutInfo info) {
          return View(
            view: sideView,
            child: const Directionality(textDirection: TextDirection.ltr, child: Text('Tooltip')),
          );
        },
      ),
    );

    expect(tester.takeException(), isNull);
    expect(find.semantics.byLabel('Tooltip'), findsOne);
    handle.dispose();
  });

  testWidgets('can create a tooltip window controller with the anchor rect', (
    WidgetTester tester,
  ) async {
    final controllers = <_RecordingTooltipWindowController>[];
    Widget build({required EdgeInsets padding}) {
      return buildAnchor(
        padding: padding,
        viewBuilder: (BuildContext context, ViewAnchorLayoutInfo info) {
          final Rect anchorRect = info.childRect;
          if (controllers.isEmpty) {
            controllers.add(
              _RecordingTooltipWindowController(
                rootView: FakeView(tester.view),
                anchorRect: anchorRect,
              ),
            );
          } else {
            controllers.single.updatePosition(anchorRect: anchorRect);
          }
          return TooltipWindow(
            controller: controllers.single,
            child: const Directionality(textDirection: TextDirection.ltr, child: Text('Tooltip')),
          );
        },
      );
    }

    await tester.pumpWidget(build(padding: const EdgeInsets.only(left: 10, top: 20)));
    expect(controllers, hasLength(1));
    expect(controllers.single.anchorRects, <Rect>[const Rect.fromLTWH(10, 20, 30, 40)]);
    expect(find.text('Tooltip'), findsOne);

    await tester.pumpWidget(build(padding: const EdgeInsets.only(left: 50, top: 60)));
    expect(controllers, hasLength(1));
    expect(controllers.single.anchorRects, <Rect>[
      const Rect.fromLTWH(10, 20, 30, 40),
      const Rect.fromLTWH(50, 60, 30, 40),
    ]);
  });
}

class _RecordingTooltipWindowController extends TooltipWindowController {
  _RecordingTooltipWindowController({required FlutterView rootView, required Rect anchorRect})
    : anchorRects = <Rect>[anchorRect],
      super.empty() {
    this.rootView = rootView;
  }

  final List<Rect> anchorRects;

  @override
  BaseWindowController get parent => throw UnimplementedError();

  @override
  Size get contentSize => Size.zero;

  @override
  void setConstraints(BoxConstraints constraints) {}

  @override
  void updatePosition({Rect? anchorRect, WindowPositioner? positioner}) {
    if (anchorRect != null) {
      anchorRects.add(anchorRect);
    }
  }

  @override
  bool get isDestroyed => _destroyed;
  bool _destroyed = false;

  @override
  void destroy() {
    _destroyed = true;
  }
}

class _Counter extends StatefulWidget {
  const _Counter();

  @override
  State<_Counter> createState() => _CounterState();
}

class _CounterState extends State<_Counter> {
  @override
  Widget build(BuildContext context) => const SizedBox(width: 30, height: 40);
}
