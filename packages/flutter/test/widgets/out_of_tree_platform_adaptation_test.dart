// Copyright 2014 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import 'dart:ui' as ui;

import 'package:flutter/foundation.dart';
import 'package:flutter/rendering.dart';
import 'package:flutter/services.dart';
import 'package:flutter/widgets.dart';
import 'package:flutter_test/flutter_test.dart';

import 'semantics_tester.dart';

const RuntimePlatform _kTvOS = RuntimePlatform('tvOS', isDarwin: true);
const FormFactor _kTvFormFactor = FormFactor('tv');

const RuntimePlatform _kHarmonyOS = RuntimePlatform('harmonyOS');

class _RecordingFeedbackBehavior extends FeedbackBehavior {
  const _RecordingFeedbackBehavior(this.events);

  final List<String> events;

  @override
  Future<void> tap(BuildContext context) async {
    events.add('tap');
  }

  @override
  Future<void> longPress(BuildContext context) async {
    events.add('longPress');
  }

  @override
  bool shouldNotify(_RecordingFeedbackBehavior oldBehavior) => events != oldBehavior.events;
}

class _CustomTvTextEditingBehavior extends TextEditingBehavior {
  const _CustomTvTextEditingBehavior({required this.customShortcutKey});

  final LogicalKeyboardKey customShortcutKey;

  @override
  bool useDarwinCaretGeometry(BuildContext context) => true;

  @override
  bool allowsSingleLineUserScroll(BuildContext context) => true;

  @override
  TextToolbarSelectAllPolicy getSelectAllToolbarPolicy(BuildContext context) =>
      TextToolbarSelectAllPolicy.whenNotFullySelected;

  @override
  TextToolbarPostCopyBehavior getPostCopyBehavior(BuildContext context) =>
      TextToolbarPostCopyBehavior.hideToolbarKeepHandles;

  @override
  Map<ShortcutActivator, Intent> getShortcuts(BuildContext context) => <ShortcutActivator, Intent>{
    ...DefaultTextEditingShortcuts.iOSShortcuts,
    SingleActivator(customShortcutKey): const SelectAllTextIntent(SelectionChangedCause.keyboard),
  };

  @override
  bool shouldNotify(_CustomTvTextEditingBehavior oldBehavior) =>
      customShortcutKey != oldBehavior.customShortcutKey;
}

class _CustomHarmonyTextEditingBehavior extends TextEditingBehavior {
  const _CustomHarmonyTextEditingBehavior();

  @override
  bool useDarwinCaretGeometry(BuildContext context) => false;

  @override
  bool showShareBeforeSelectAll(BuildContext context) => true;

  @override
  TextToolbarPostCopyBehavior getPostCopyBehavior(BuildContext context) =>
      TextToolbarPostCopyBehavior.collapseSelection;

  @override
  Map<ShortcutActivator, Intent> getShortcuts(BuildContext context) => <ShortcutActivator, Intent>{
    ...DefaultTextEditingShortcuts.androidShortcuts,
    const SingleActivator(LogicalKeyboardKey.f2): const SelectAllTextIntent(
      SelectionChangedCause.keyboard,
    ),
  };
}

class _TestToggleSelectionControls extends TextSelectionControls with TextSelectionHandleControls {
  @override
  Widget buildHandle(
    BuildContext context,
    TextSelectionHandleType type,
    double textLineHeight, [
    VoidCallback? onTap,
  ]) {
    return const SizedBox(width: 10, height: 10);
  }

  @override
  Offset getHandleAnchor(TextSelectionHandleType type, double textLineHeight) => Offset.zero;

  @override
  Size getHandleSize(double textLineHeight) => const Size(10, 10);
}

void main() {
  group('Foundation RuntimePlatform & FormFactor', () {
    test('open enum value equality and precedence', () {
      expect(const RuntimePlatform('tvOS', isDarwin: true), equals(_kTvOS));
      expect(const RuntimePlatform('tvOS', isDarwin: true).hashCode, equals(_kTvOS.hashCode));
      expect(const RuntimePlatform('tvOS'), isNot(equals(_kTvOS)));
      expect(const FormFactor('tv'), equals(_kTvFormFactor));
      expect(const FormFactor('tv').hashCode, equals(_kTvFormFactor.hashCode));

      // Default in FLUTTER_TEST is android / mobile.
      expect(defaultRuntimePlatform, RuntimePlatform.android);
      expect(defaultFormFactor, FormFactor.mobile);

      // Legacy TargetPlatform override maps to RuntimePlatform and FormFactor.
      debugDefaultTargetPlatformOverride = TargetPlatform.macOS;
      try {
        expect(defaultRuntimePlatform, RuntimePlatform.macOS);
        expect(defaultRuntimePlatform.isDarwin, isTrue);
        expect(defaultFormFactor, FormFactor.desktop);

        // Explicit overrides take precedence over legacy TargetPlatform override.
        debugDefaultRuntimePlatformOverride = _kTvOS;
        debugDefaultFormFactorOverride = _kTvFormFactor;
        expect(defaultRuntimePlatform, _kTvOS);
        expect(defaultFormFactor, _kTvFormFactor);
      } finally {
        debugDefaultRuntimePlatformOverride = null;
        debugDefaultFormFactorOverride = null;
        debugDefaultTargetPlatformOverride = null;
      }

      expect(
        debugAssertAllFoundationVarsUnset('should be unset', debugPrintOverride: debugPrint),
        isTrue,
      );
    });

    test('debugAssertAllFoundationVarsUnset detects new overrides', () {
      debugDefaultRuntimePlatformOverride = _kHarmonyOS;
      try {
        expect(
          () =>
              debugAssertAllFoundationVarsUnset('runtime override', debugPrintOverride: debugPrint),
          throwsFlutterError,
        );
      } finally {
        debugDefaultRuntimePlatformOverride = null;
      }

      debugDefaultFormFactorOverride = _kTvFormFactor;
      try {
        expect(
          () => debugAssertAllFoundationVarsUnset(
            'device kind override',
            debugPrintOverride: debugPrint,
          ),
          throwsFlutterError,
        );
      } finally {
        debugDefaultFormFactorOverride = null;
      }
    });

    test('TargetPlatformVariant preserves independent overrides across setUp/tearDown', () async {
      debugDefaultRuntimePlatformOverride = _kTvOS;
      debugDefaultFormFactorOverride = _kTvFormFactor;
      try {
        final variant = TargetPlatformVariant.only(TargetPlatform.linux);
        final (TargetPlatform?, RuntimePlatform?, FormFactor?) memento = await variant.setUp(
          TargetPlatform.linux,
        );
        expect(defaultTargetPlatform, TargetPlatform.linux);
        expect(defaultRuntimePlatform, RuntimePlatform.linux);
        expect(defaultFormFactor, FormFactor.desktop);

        await variant.tearDown(TargetPlatform.linux, memento);
        expect(debugDefaultRuntimePlatformOverride, _kTvOS);
        expect(debugDefaultFormFactorOverride, _kTvFormFactor);
        expect(defaultRuntimePlatform, _kTvOS);
        expect(defaultFormFactor, _kTvFormFactor);
      } finally {
        debugDefaultRuntimePlatformOverride = null;
        debugDefaultFormFactorOverride = null;
        debugDefaultTargetPlatformOverride = null;
      }
    });
  });

  group('Mock Darwin out-of-tree platform (tvOS + FormFactor.tv)', () {
    testWidgets('adapts MediaQuery, capabilities, ModalBarrier, PrimaryScrollController, Feedback, '
        'WidgetsApp shortcuts, EditableText, and SelectableRegion', (WidgetTester tester) async {
      debugDefaultRuntimePlatformOverride = _kTvOS;
      debugDefaultFormFactorOverride = _kTvFormFactor;
      try {
        // Configure engine capabilities and accessibility features for tvOS.
        tester.platformDispatcher.capabilities = const ui.PlatformCapabilities(
          supportsLookUp: true,
          supportsSearchWeb: true,
          supportsStylusHandwriting: true,
        );
        tester.platformDispatcher.accessibilityFeaturesTestValue =
            const FakeAccessibilityFeatures();
        tester.platformDispatcher.brieflyShowPasswordTestValue = false;

        // Capture iOS/Darwin Scribble setSelectionRects channel calls.
        final textInputMethods = <String>[];
        tester.binding.defaultBinaryMessenger.setMockMethodCallHandler(SystemChannels.textInput, (
          MethodCall call,
        ) async {
          textInputMethods.add(call.method);
          return null;
        });
        addTearDown(
          () => tester.binding.defaultBinaryMessenger.setMockMethodCallHandler(
            SystemChannels.textInput,
            null,
          ),
        );

        final feedbackEvents = <String>[];
        var feedbackConsumerBuilds = 0;
        late FormFactor observedFormFactor;
        late ui.PlatformCapabilities observedCapabilities;
        late bool automaticShouldInherit;
        late bool alwaysShouldInherit;
        late bool explicitOptOutShouldInherit;
        final autoScrollController = ScrollController();
        final alwaysScrollController = ScrollController();
        final optOutScrollController = ScrollController();
        addTearDown(autoScrollController.dispose);
        addTearDown(alwaysScrollController.dispose);
        addTearDown(optOutScrollController.dispose);

        final textController = TextEditingController(text: 'Hello tvOS');
        final focusNode = FocusNode();
        final editableKey = GlobalKey<EditableTextState>();
        final selectableKey = GlobalKey<SelectableRegionState>();
        final GlobalKey feedbackTargetKey = GlobalKey();
        addTearDown(textController.dispose);
        addTearDown(focusNode.dispose);

        const tvBehavior = _CustomTvTextEditingBehavior(customShortcutKey: LogicalKeyboardKey.f6);

        // Verify WidgetsApp.defaultShortcuts selects Apple shortcuts for Darwin out-of-tree OS.
        expect(
          WidgetsApp.defaultShortcuts.containsKey(
            const SingleActivator(LogicalKeyboardKey.arrowDown, meta: true),
          ),
          isTrue,
        );

        final semantics = SemanticsTester(tester);

        await tester.pumpWidget(
          FeedbackConfiguration(
            behavior: _RecordingFeedbackBehavior(feedbackEvents),
            child: WidgetsApp(
              color: const Color(0xFFFFFFFF),
              textEditingBehavior: tvBehavior,
              builder: (BuildContext context, Widget? child) => child!,
              pageRouteBuilder: <T>(RouteSettings settings, WidgetBuilder builder) =>
                  PageRouteBuilder<T>(
                    settings: settings,
                    pageBuilder: (BuildContext context, Animation<double> a, Animation<double> b) =>
                        builder(context),
                  ),
              home: Column(
                children: <Widget>[
                  Builder(
                    builder: (BuildContext context) {
                      observedFormFactor = MediaQuery.formFactorOf(context);
                      observedCapabilities = View.of(context).platformDispatcher.capabilities;
                      return const SizedBox.shrink();
                    },
                  ),
                  PrimaryScrollController(
                    controller: autoScrollController,
                    child: Builder(
                      builder: (BuildContext context) {
                        automaticShouldInherit = PrimaryScrollController.shouldInherit(
                          context,
                          Axis.vertical,
                        );
                        return const SizedBox.shrink();
                      },
                    ),
                  ),
                  PrimaryScrollController(
                    controller: alwaysScrollController,
                    inheritanceBehavior: PrimaryScrollControllerInheritanceBehavior.always,
                    child: Builder(
                      builder: (BuildContext context) {
                        alwaysShouldInherit = PrimaryScrollController.shouldInherit(
                          context,
                          Axis.vertical,
                        );
                        return const SizedBox.shrink();
                      },
                    ),
                  ),
                  PrimaryScrollController(
                    controller: optOutScrollController,
                    automaticallyInheritForPlatforms: const <TargetPlatform>{},
                    child: Builder(
                      builder: (BuildContext context) {
                        explicitOptOutShouldInherit = PrimaryScrollController.shouldInherit(
                          context,
                          Axis.vertical,
                        );
                        return const SizedBox.shrink();
                      },
                    ),
                  ),
                  Builder(
                    key: feedbackTargetKey,
                    builder: (BuildContext context) {
                      feedbackConsumerBuilds += 1;
                      return const SizedBox(width: 20, height: 20);
                    },
                  ),
                  const SizedBox(
                    width: 50,
                    height: 50,
                    child: ModalBarrier(semanticsLabel: 'Dismiss'),
                  ),
                  EditableText(
                    key: editableKey,
                    controller: textController,
                    focusNode: focusNode,
                    style: const TextStyle(fontSize: 16),
                    cursorColor: const Color(0xFF000000),
                    backgroundCursorColor: const Color(0xFF888888),
                    selectionControls: _TestToggleSelectionControls(),
                    autofocus: true,
                  ),
                  SelectableRegion(
                    key: selectableKey,
                    selectionControls: _TestToggleSelectionControls(),
                    child: const Text('Selectable tvOS text'),
                  ),
                ],
              ),
            ),
          ),
        );
        await tester.pump();

        // 1. MediaQuery.formFactorOf and View.of(context).platformDispatcher.capabilities
        expect(observedFormFactor, _kTvFormFactor);
        expect(observedCapabilities.supportsLookUp, isTrue);
        expect(observedCapabilities.supportsSearchWeb, isTrue);
        expect(observedCapabilities.supportsShare, isFalse);
        expect(observedCapabilities.supportsStylusHandwriting, isTrue);

        // 2. PrimaryScrollController
        expect(automaticShouldInherit, isFalse);
        expect(alwaysShouldInherit, isTrue);
        expect(explicitOptOutShouldInherit, isFalse);

        // 3. FeedbackConfiguration (non-dependent lookup inside event handlers)
        final buildsBeforeFeedback = feedbackConsumerBuilds;
        await Feedback.forTap(feedbackTargetKey.currentContext!);
        await Feedback.forLongPress(feedbackTargetKey.currentContext!);
        expect(feedbackEvents, <String>['tap', 'longPress']);
        expect(feedbackConsumerBuilds, buildsBeforeFeedback);

        // 4. ModalBarrier respects AccessibilityFeatures.supportsModalBarrierDismissal = false.
        expect(
          semantics,
          isNot(
            includesNodeWith(label: 'Dismiss', actions: <SemanticsAction>[SemanticsAction.dismiss]),
          ),
        );

        // 5. EditableText capabilities & RenderEditable Apple caret geometry.
        final EditableTextState editableState = editableKey.currentState!;
        expect(editableState.renderEditable.useDarwinCaretGeometry, isTrue);
        expect(textInputMethods, contains('TextInput.setSelectionRects'));

        // Select "Hello" and verify LookUp/SearchWeb/Share capabilities and SelectAll policy.
        textController.selection = const TextSelection(baseOffset: 0, extentOffset: 5);
        await tester.pump();
        expect(editableState.lookUpEnabled, isTrue);
        expect(editableState.searchWebEnabled, isTrue);
        expect(editableState.shareEnabled, isFalse);
        // Custom tvOS behavior overrides SelectAll policy to whenNotFullySelected.
        expect(editableState.selectAllEnabled, isTrue);

        // 6. Custom WidgetsApp textEditingBehavior shortcut (F6 selects all).
        await tester.sendKeyEvent(LogicalKeyboardKey.f6);
        await tester.pump();
        expect(
          textController.selection,
          TextSelection(baseOffset: 0, extentOffset: textController.text.length),
        );

        // 7. SelectableRegion respects supportsShare = false.
        final SelectableRegionState selectableState = selectableKey.currentState!;
        selectableState.selectAll();
        await tester.pump();
        final List<ContextMenuButtonType> selectableTypes = selectableState.contextMenuButtonItems
            .map((ContextMenuButtonItem item) => item.type)
            .toList();
        expect(selectableTypes, contains(ContextMenuButtonType.copy));
        expect(selectableTypes, isNot(contains(ContextMenuButtonType.share)));

        semantics.dispose();
      } finally {
        debugDefaultRuntimePlatformOverride = null;
        debugDefaultFormFactorOverride = null;
      }
    });
  });

  group('Mock non-Darwin out-of-tree platform (harmonyOS + FormFactor.mobile)', () {
    testWidgets('adapts MediaQuery, capabilities, ModalBarrier, PrimaryScrollController, Feedback, '
        'WidgetsApp shortcuts, EditableText, and SelectableRegion', (WidgetTester tester) async {
      debugDefaultRuntimePlatformOverride = _kHarmonyOS;
      debugDefaultFormFactorOverride = FormFactor.mobile;
      try {
        // Configure engine capabilities and accessibility features for HarmonyOS.
        tester.platformDispatcher.capabilities = const ui.PlatformCapabilities(
          supportsShare: true,
          supportsStylusHandwriting: true,
        );
        tester.platformDispatcher.accessibilityFeaturesTestValue = const FakeAccessibilityFeatures(
          supportsModalBarrierDismissal: true,
        );

        final scribeMethods = <String>[];
        tester.binding.defaultBinaryMessenger.setMockMethodCallHandler(SystemChannels.scribe, (
          MethodCall call,
        ) async {
          scribeMethods.add(call.method);
          if (call.method == 'Scribe.isFeatureAvailable') {
            return true;
          }
          return null;
        });
        addTearDown(
          () => tester.binding.defaultBinaryMessenger.setMockMethodCallHandler(
            SystemChannels.scribe,
            null,
          ),
        );

        final feedbackEvents = <String>[];
        late FormFactor observedFormFactor;
        late ui.PlatformCapabilities observedCapabilities;
        late bool automaticShouldInherit;
        late bool neverShouldInherit;
        late bool explicitOptOutShouldInherit;
        final autoScrollController = ScrollController();
        final neverScrollController = ScrollController();
        final optOutScrollController = ScrollController();
        addTearDown(autoScrollController.dispose);
        addTearDown(neverScrollController.dispose);
        addTearDown(optOutScrollController.dispose);

        final textController = TextEditingController(text: 'Hello HarmonyOS');
        final focusNode = FocusNode();
        final editableKey = GlobalKey<EditableTextState>();
        final selectableKey = GlobalKey<SelectableRegionState>();
        final GlobalKey feedbackTargetKey = GlobalKey();
        addTearDown(textController.dispose);
        addTearDown(focusNode.dispose);

        // Verify WidgetsApp.defaultShortcuts selects non-Apple shortcuts.
        expect(
          WidgetsApp.defaultShortcuts.containsKey(
            const SingleActivator(LogicalKeyboardKey.arrowDown, meta: true),
          ),
          isFalse,
        );

        final semantics = SemanticsTester(tester);

        final gestureDelegate = _FakeGestureDelegate(editableKey);
        final gestureBuilder = TextSelectionGestureDetectorBuilder(delegate: gestureDelegate);

        await tester.pumpWidget(
          FeedbackConfiguration(
            behavior: _RecordingFeedbackBehavior(feedbackEvents),
            child: WidgetsApp(
              color: const Color(0xFFFFFFFF),
              textEditingBehavior: const _CustomHarmonyTextEditingBehavior(),
              builder: (BuildContext context, Widget? child) => child!,
              pageRouteBuilder: <T>(RouteSettings settings, WidgetBuilder builder) =>
                  PageRouteBuilder<T>(
                    settings: settings,
                    pageBuilder: (BuildContext context, Animation<double> a, Animation<double> b) =>
                        builder(context),
                  ),
              home: Column(
                children: <Widget>[
                  Builder(
                    builder: (BuildContext context) {
                      observedFormFactor = MediaQuery.formFactorOf(context);
                      observedCapabilities = View.of(context).platformDispatcher.capabilities;
                      return const SizedBox.shrink();
                    },
                  ),
                  PrimaryScrollController(
                    controller: autoScrollController,
                    child: Builder(
                      builder: (BuildContext context) {
                        automaticShouldInherit = PrimaryScrollController.shouldInherit(
                          context,
                          Axis.vertical,
                        );
                        return const SizedBox.shrink();
                      },
                    ),
                  ),
                  PrimaryScrollController(
                    controller: neverScrollController,
                    inheritanceBehavior: PrimaryScrollControllerInheritanceBehavior.never,
                    child: Builder(
                      builder: (BuildContext context) {
                        neverShouldInherit = PrimaryScrollController.shouldInherit(
                          context,
                          Axis.vertical,
                        );
                        return const SizedBox.shrink();
                      },
                    ),
                  ),
                  PrimaryScrollController(
                    controller: optOutScrollController,
                    automaticallyInheritForPlatforms: const <TargetPlatform>{},
                    child: Builder(
                      builder: (BuildContext context) {
                        explicitOptOutShouldInherit = PrimaryScrollController.shouldInherit(
                          context,
                          Axis.vertical,
                        );
                        return const SizedBox.shrink();
                      },
                    ),
                  ),
                  Builder(
                    key: feedbackTargetKey,
                    builder: (BuildContext context) => const SizedBox(width: 20, height: 20),
                  ),
                  const SizedBox(
                    width: 50,
                    height: 50,
                    child: ModalBarrier(semanticsLabel: 'Dismiss'),
                  ),
                  gestureBuilder.buildGestureDetector(
                    child: EditableText(
                      key: editableKey,
                      controller: textController,
                      focusNode: focusNode,
                      style: const TextStyle(fontSize: 16),
                      cursorColor: const Color(0xFF000000),
                      backgroundCursorColor: const Color(0xFF888888),
                      selectionControls: _TestToggleSelectionControls(),
                      autofocus: true,
                    ),
                  ),
                  SelectableRegion(
                    key: selectableKey,
                    selectionControls: _TestToggleSelectionControls(),
                    child: const Text('Selectable HarmonyOS text'),
                  ),
                ],
              ),
            ),
          ),
        );
        await tester.pump();

        // 1. MediaQuery.formFactorOf and View.of(context).platformDispatcher.capabilities
        expect(observedFormFactor, FormFactor.mobile);
        expect(observedCapabilities.supportsShare, isTrue);
        expect(observedCapabilities.supportsStylusHandwriting, isTrue);

        // 2. PrimaryScrollController: automatic=true on mobile, never=false, explicit opt-out=false.
        expect(automaticShouldInherit, isTrue);
        expect(neverShouldInherit, isFalse);
        expect(explicitOptOutShouldInherit, isFalse);

        // 3. FeedbackConfiguration
        await Feedback.forTap(feedbackTargetKey.currentContext!);
        expect(feedbackEvents, <String>['tap']);

        // 4. ModalBarrier exposes dismiss semantics when supportsModalBarrierDismissal = true.
        expect(
          semantics,
          includesNodeWith(
            label: 'Dismiss',
            actions: <SemanticsAction>[SemanticsAction.tap, SemanticsAction.dismiss],
          ),
        );

        // 5. EditableText capabilities, non-Apple caret geometry, and Scribe stylus handwriting.
        final EditableTextState editableState = editableKey.currentState!;
        expect(editableState.renderEditable.useDarwinCaretGeometry, isFalse);
        textController.selection = const TextSelection(baseOffset: 0, extentOffset: 5);
        await tester.pump();
        expect(editableState.shareEnabled, isTrue);
        expect(editableState.lookUpEnabled, isFalse);
        expect(editableState.searchWebEnabled, isFalse);

        // Custom HarmonyOS shortcut (F2 selects all).
        await tester.sendKeyEvent(LogicalKeyboardKey.f2);
        await tester.pump();
        expect(
          textController.selection,
          TextSelection(baseOffset: 0, extentOffset: textController.text.length),
        );

        // Stylus tap invokes Scribe channel on non-Darwin platform with supportsStylusHandwriting.
        final TestGesture stylus = await tester.createGesture(
          kind: ui.PointerDeviceKind.stylus,
          pointer: 10,
        );
        await stylus.down(tester.getCenter(find.byKey(editableKey)));
        await tester.pumpAndSettle();
        await stylus.up();
        expect(
          scribeMethods,
          containsAllInOrder(<String>[
            'Scribe.isFeatureAvailable',
            'Scribe.startStylusHandwriting',
          ]),
        );

        // 6. SelectableRegion includes Share before SelectAll via TextEditingBehavior + PlatformDispatcher.
        final SelectableRegionState selectableState = selectableKey.currentState!;
        selectableState.selectAll();
        await tester.pump();
        final List<ContextMenuButtonType> selectableTypes = selectableState.contextMenuButtonItems
            .map((ContextMenuButtonItem item) => item.type)
            .toList();
        expect(selectableTypes, <ContextMenuButtonType>[
          ContextMenuButtonType.copy,
          ContextMenuButtonType.share,
          ContextMenuButtonType.selectAll,
        ]);

        semantics.dispose();
      } finally {
        debugDefaultRuntimePlatformOverride = null;
        debugDefaultFormFactorOverride = null;
      }
    });
  });

  group('Custom ScrollBehavior scrollbar thumb hooks on out-of-tree platform', () {
    testWidgets(
      'allows overriding thumb overscroll independently from thumb fling and copyWith(overscroll: false)',
      (WidgetTester tester) async {
        debugDefaultRuntimePlatformOverride = _kTvOS;
        debugDefaultFormFactorOverride = _kTvFormFactor;
        try {
          final scrollController = ScrollController();
          addTearDown(scrollController.dispose);

          Future<void> pumpScrollbar(ScrollBehavior behavior) async {
            await tester.pumpWidget(
              Directionality(
                textDirection: TextDirection.ltr,
                child: ScrollConfiguration(
                  behavior: behavior,
                  child: RawScrollbar(
                    thumbVisibility: true,
                    controller: scrollController,
                    child: SingleChildScrollView(
                      controller: scrollController,
                      physics: const BouncingScrollPhysics(parent: AlwaysScrollableScrollPhysics()),
                      child: const SizedBox(width: 800, height: 4000),
                    ),
                  ),
                ),
              ),
            );
            await tester.pumpAndSettle();
          }

          // 1. Default ScrollBehavior on FormFactor('tv') clamps thumb drag (no overscroll).
          await pumpScrollbar(const ScrollBehavior().copyWith(scrollbars: false));
          expect(scrollController.offset, 0.0);
          final TestGesture clampedDrag = await tester.startGesture(const Offset(797.0, 45.0));
          await tester.pumpAndSettle();
          await clampedDrag.moveBy(const Offset(0.0, -15.0));
          await tester.pumpAndSettle();
          expect(scrollController.offset, 0.0);
          await clampedDrag.up();
          await tester.pumpAndSettle();

          // 2. Custom ScrollBehavior enables thumb overscroll (even when wrapped via
          // copyWith(overscroll: false)), while keeping thumb fling disabled.
          final ScrollBehavior overscrollOnlyBehavior = const _CustomThumbScrollBehavior(
            allowOverscroll: true,
            allowFling: false,
          ).copyWith(scrollbars: false, overscroll: false);
          await pumpScrollbar(overscrollOnlyBehavior);

          final TestGesture overscrollDrag = await tester.startGesture(const Offset(797.0, 45.0));
          await tester.pumpAndSettle();
          await overscrollDrag.moveBy(const Offset(0.0, -15.0));
          await tester.pump();
          expect(scrollController.offset, lessThan(0.0));
          await overscrollDrag.up();
          await tester.pumpAndSettle();

          // Flinging downward should NOT impart ballistic velocity when allowFling is false.
          scrollController.jumpTo(200.0);
          await tester.pumpAndSettle();
          await tester.flingFrom(const Offset(797.0, 60.0), const Offset(0.0, 50.0), 1000.0);
          final double offsetAfterNoFlingRelease = scrollController.offset;
          await tester.pumpAndSettle();
          expect(scrollController.offset, offsetAfterNoFlingRelease);

          // 3. Custom ScrollBehavior enables thumb fling (while keeping overscroll disabled).
          final ScrollBehavior flingOnlyBehavior = const _CustomThumbScrollBehavior(
            allowOverscroll: false,
            allowFling: true,
          ).copyWith(scrollbars: false, overscroll: false);
          await pumpScrollbar(flingOnlyBehavior);

          scrollController.jumpTo(200.0);
          await tester.pumpAndSettle();
          await tester.flingFrom(const Offset(797.0, 60.0), const Offset(0.0, 50.0), 1000.0);
          final double offsetAtFlingRelease = scrollController.offset;
          await tester.pumpAndSettle();
          expect(scrollController.offset, greaterThan(offsetAtFlingRelease));

          // 4. Legacy copyWith(platform: ...) override still controls default hooks.
          final BuildContext context = tester.element(find.byType(RawScrollbar));
          expect(
            const ScrollBehavior()
                .copyWith(platform: TargetPlatform.iOS)
                .allowsScrollbarThumbOverscroll(context),
            isTrue,
          );
          expect(
            const ScrollBehavior()
                .copyWith(platform: TargetPlatform.iOS)
                .allowsScrollbarThumbFling(context),
            isTrue,
          );
          expect(
            const ScrollBehavior()
                .copyWith(platform: TargetPlatform.macOS)
                .allowsScrollbarThumbOverscroll(context),
            isFalse,
          );
          expect(
            const ScrollBehavior()
                .copyWith(platform: TargetPlatform.fuchsia)
                .allowsScrollbarThumbFling(context),
            isFalse,
          );
        } finally {
          debugDefaultRuntimePlatformOverride = null;
          debugDefaultFormFactorOverride = null;
        }
      },
    );
  });
}

class _CustomThumbScrollBehavior extends ScrollBehavior {
  const _CustomThumbScrollBehavior({required this.allowOverscroll, required this.allowFling});

  final bool allowOverscroll;
  final bool allowFling;

  @override
  bool allowsScrollbarThumbOverscroll(BuildContext context) => allowOverscroll;

  @override
  bool allowsScrollbarThumbFling(BuildContext context) => allowFling;

  @override
  bool shouldNotify(_CustomThumbScrollBehavior oldDelegate) =>
      allowOverscroll != oldDelegate.allowOverscroll || allowFling != oldDelegate.allowFling;
}

class _FakeGestureDelegate implements TextSelectionGestureDetectorBuilderDelegate {
  _FakeGestureDelegate(this.editableTextKey);

  @override
  final GlobalKey<EditableTextState> editableTextKey;

  @override
  bool get forcePressEnabled => false;

  @override
  bool get selectionEnabled => true;
}
