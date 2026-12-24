// Copyright 2014 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

/// @docImport 'selectable_region.dart';
library;

import 'dart:ui' as ui;

import 'package:flutter/foundation.dart';
import 'package:flutter/rendering.dart';

import 'actions.dart';
import 'default_text_editing_shortcuts.dart';
import 'editable_text.dart';
import 'framework.dart';
import 'media_query.dart';
import 'shortcuts.dart';

/// Describes when the "Select All" action is shown in a text selection toolbar.
enum TextToolbarSelectAllPolicy {
  /// Show "Select All" whenever text is non-empty and not already fully
  /// selected (Android, Fuchsia, Linux, Windows convention).
  whenNotFullySelected,

  /// Show "Select All" only when text is non-empty and the selection is
  /// collapsed (iOS convention).
  whenCollapsed,

  /// Never show "Select All" in the context menu (macOS convention).
  never,
}

/// Describes what happens to the selection and toolbar after copying (or
/// sharing) selected text from a toolbar action.
enum TextToolbarPostCopyBehavior {
  /// Collapse or clear the selection and hide the toolbar and handles
  /// (Android, Fuchsia convention).
  collapseSelection,

  /// Hide the toolbar while preserving the selection and handles
  /// (iOS convention).
  hideToolbarKeepHandles,

  /// Hide the toolbar and handles while preserving the selection
  /// (desktop convention).
  hideToolbar,
}

/// Describes how the toolbar and viewport respond after triggering "Select All"
/// from a toolbar action.
enum TextToolbarPostSelectAllBehavior {
  /// Keep the toolbar visible and scroll the selection extent into view
  /// (Android, Fuchsia convention).
  keepToolbarAndBringIntoView,

  /// Keep the toolbar visible without scrolling (iOS convention).
  keepToolbar,

  /// Hide the toolbar and scroll the selection extent into view
  /// (Linux, Windows convention).
  hideToolbarAndBringIntoView,

  /// Hide the toolbar without scrolling (macOS convention).
  hideToolbar,
}

/// Describes how the text selection toolbar responds when the viewport
/// orientation changes.
enum TextOrientationChangeBehavior {
  /// Do not subscribe to or dismiss on orientation changes (desktop, Fuchsia).
  none,

  /// Hide the toolbar and handles on orientation change (Android).
  hideToolbar,

  /// Hide the toolbar while keeping selection handles on orientation change
  /// (iOS).
  hideToolbarKeepHandles,
}

/// High-level tap and drag selection convention for text fields and selectable
/// regions.
enum TextSelectionTapBehavior {
  /// Desktop selection model (Linux, Windows): selection is placed on tap down,
  /// Shift+click extends, drag selects.
  desktop,

  /// Darwin desktop selection model (macOS): selection is placed on tap down,
  /// Shift+click expands (from 0 when unfocused), right-click selects word.
  darwinDesktop,

  /// Android touch selection model: selection is placed on tap up, spell check
  /// suggestions shown on tap, long-press shows handles on release, touch drag
  /// moves cursor when focused.
  android,

  /// Fuchsia touch selection model: similar to [android] without spell check
  /// toolbar on tap or magnifier.
  fuchsia,

  /// Darwin touch selection model (iOS): single touch tap selects closest word
  /// edge and toggles toolbar on active selection, long-press starts floating
  /// cursor when focused, tap on active selection toggles toolbar.
  darwinTouch,
}

/// Describes how secondary (right-click) taps adjust selection and toolbar
/// visibility in a [SelectableRegion].
enum TextRightClickBehavior {
  /// Preserve the current selection if the right-click falls within it;
  /// otherwise collapse the selection at the click location (Android, Fuchsia,
  /// Windows).
  keepSelectionOrCollapse,

  /// Select the word at the right-click location (iOS).
  selectWord,

  /// Toggle the toolbar off if right-clicking the exact same location while the
  /// toolbar is visible; otherwise select the word at the click location
  /// (macOS).
  selectWordOrToggleToolbarAtSamePosition,

  /// Hide the toolbar if already visible; otherwise keep the active selection
  /// if clicked within it or collapse at the click location (Linux).
  hideToolbarOrKeepSelection,
}

/// Describes the text granularity selected on a triple-tap (and triple-tap +
/// drag) gesture.
enum TextTripleTapGranularity {
  /// Select the paragraph (Android, Fuchsia, iOS, macOS, Windows).
  paragraph,

  /// Select the visual line (Linux).
  line,
}

/// Describes how consecutive tap counts beyond 3 behave.
enum TextConsecutiveTapCycle {
  /// Cycle back to 1, 2, 3 (Android, Fuchsia, Linux).
  reset,

  /// Clamp at the maximum tap count (iOS, macOS).
  clamp,

  /// Alternate between double-tap and triple-tap in editable text (Windows).
  alternate,
}

/// Describes platform and UX conventions for text editing, text selection,
/// selection toolbars, caret/handle geometry, and text editing shortcuts.
///
/// Provide a custom [TextEditingBehavior] to a subtree using
/// [TextEditingConfiguration], or choose one of the built-in presets such as
/// [TextEditingBehavior.android], [TextEditingBehavior.iOS],
/// [TextEditingBehavior.macOS], [TextEditingBehavior.windows],
/// [TextEditingBehavior.linux], or [TextEditingBehavior.fuchsia].
///
/// The default `const TextEditingBehavior()` resolves conventions dynamically
/// from [defaultRuntimePlatform] and [FormFactor] (via [MediaQuery] or
/// [defaultFormFactor]), including sensible defaults for out-of-tree Darwin
/// and non-Darwin platforms.
@immutable
class TextEditingBehavior {
  /// Creates a [TextEditingBehavior] that adapts automatically to the current
  /// [defaultRuntimePlatform] and [FormFactor].
  const TextEditingBehavior();

  /// Built-in preset matching Android text editing and selection conventions.
  static const TextEditingBehavior android = _AndroidTextEditingBehavior();

  /// Built-in preset matching iOS text editing and selection conventions.
  static const TextEditingBehavior iOS = _IOSTextEditingBehavior();

  /// Built-in preset matching macOS text editing and selection conventions.
  static const TextEditingBehavior macOS = _MacOSTextEditingBehavior();

  /// Built-in preset matching Windows text editing and selection conventions.
  static const TextEditingBehavior windows = _WindowsTextEditingBehavior();

  /// Built-in preset matching Linux text editing and selection conventions.
  static const TextEditingBehavior linux = _LinuxTextEditingBehavior();

  /// Built-in preset matching Fuchsia text editing and selection conventions.
  static const TextEditingBehavior fuchsia = _FuchsiaTextEditingBehavior();

  TextEditingBehavior _resolvePreset(BuildContext context) {
    final RuntimePlatform platform = defaultRuntimePlatform;
    if (platform == RuntimePlatform.android) {
      return android;
    }
    if (platform == RuntimePlatform.iOS) {
      return iOS;
    }
    if (platform == RuntimePlatform.macOS) {
      return macOS;
    }
    if (platform == RuntimePlatform.windows) {
      return windows;
    }
    if (platform == RuntimePlatform.linux) {
      return linux;
    }
    if (platform == RuntimePlatform.fuchsia) {
      return fuchsia;
    }
    final FormFactor formFactor =
        context.getInheritedWidgetOfExactType<MediaQuery>()?.data.formFactor ?? defaultFormFactor;
    if (platform.isDarwin) {
      return formFactor == FormFactor.desktop ? macOS : iOS;
    }
    return formFactor == FormFactor.desktop ? linux : android;
  }

  /// The default [ui.BoxHeightStyle] for selection highlights when not
  /// explicitly specified on [EditableText].
  ui.BoxHeightStyle getSelectionHeightStyle(BuildContext context) =>
      EditableText.defaultSelectionHeightStyle;

  /// The default [ui.BoxWidthStyle] for selection highlights when not
  /// explicitly specified on [EditableText].
  ui.BoxWidthStyle getSelectionWidthStyle(BuildContext context) =>
      EditableText.defaultSelectionWidthStyle;

  /// Whether to use Darwin-style caret geometry (iOS/macOS: taller caret
  /// centered vertically along the glyph).
  bool useDarwinCaretGeometry(BuildContext context) =>
      _resolvePreset(context).useDarwinCaretGeometry(context);

  /// Whether selection handles can cross each other to invert selection (and
  /// whether dragging is restricted to one handle at a time, and Shift+drag
  /// expands/inverts using Apple semantics).
  bool handlesCanCross(BuildContext context) => _resolvePreset(context).handlesCanCross(context);

  /// Whether non-collapsed selection handles align with the field's
  /// [TextDirection] rather than individual endpoint directions.
  bool alignSelectionHandlesWithFieldDirection(BuildContext context) =>
      _resolvePreset(context).alignSelectionHandlesWithFieldDirection(context);

  /// Whether dragging a selection handle triggers haptic feedback when the
  /// selection endpoints change.
  bool selectionHandleHapticFeedback(BuildContext context) =>
      _resolvePreset(context).selectionHandleHapticFeedback(context);

  /// How word selection behaves when triggered on whitespace.
  TextSelectionWhitespaceBehavior getWhitespaceSelectionBehavior(
    BuildContext context, {
    required bool readOnly,
  }) => _resolvePreset(context).getWhitespaceSelectionBehavior(context, readOnly: readOnly);

  /// When "Select All" is enabled in the context menu toolbar.
  TextToolbarSelectAllPolicy getSelectAllToolbarPolicy(BuildContext context) =>
      _resolvePreset(context).getSelectAllToolbarPolicy(context);

  /// Whether the "Share" action appears before "Select All" in the toolbar.
  bool showShareBeforeSelectAll(BuildContext context) =>
      _resolvePreset(context).showShareBeforeSelectAll(context);

  /// How selection and toolbar respond after copying or sharing from the
  /// toolbar.
  TextToolbarPostCopyBehavior getPostCopyBehavior(BuildContext context) =>
      _resolvePreset(context).getPostCopyBehavior(context);

  /// How the toolbar and viewport respond after triggering "Select All" from
  /// the toolbar.
  TextToolbarPostSelectAllBehavior getPostSelectAllBehavior(BuildContext context) =>
      _resolvePreset(context).getPostSelectAllBehavior(context);

  /// Whether the selection toolbar fades out while the user scrolls.
  bool fadeToolbarOnScroll(BuildContext context) =>
      _resolvePreset(context).fadeToolbarOnScroll(context);

  /// How the selection toolbar responds to viewport orientation changes.
  TextOrientationChangeBehavior getOrientationChangeBehavior(BuildContext context) =>
      _resolvePreset(context).getOrientationChangeBehavior(context);

  /// The high-level tap and drag selection convention.
  TextSelectionTapBehavior getTapSelectionBehavior(BuildContext context) =>
      _resolvePreset(context).getTapSelectionBehavior(context);

  /// How secondary (right-click) taps behave in a [SelectableRegion].
  TextRightClickBehavior getRightClickSelectionBehavior(BuildContext context) =>
      _resolvePreset(context).getRightClickSelectionBehavior(context);

  /// The granularity selected by triple-tapping multiline text.
  TextTripleTapGranularity getTripleTapGranularity(BuildContext context) =>
      _resolvePreset(context).getTripleTapGranularity(context);

  /// How consecutive tap counts beyond 3 behave.
  TextConsecutiveTapCycle getConsecutiveTapCycle(BuildContext context) =>
      _resolvePreset(context).getConsecutiveTapCycle(context);

  /// Whether focusing an [EditableText] selects all text by default.
  bool getSelectAllOnFocus(BuildContext context) =>
      _resolvePreset(context).getSelectAllOnFocus(context);

  /// Whether single-line [EditableText] widgets allow user-initiated scrolling.
  bool allowsSingleLineUserScroll(BuildContext context) =>
      _resolvePreset(context).allowsSingleLineUserScroll(context);

  /// Whether the text magnifier is shown during touch selection gestures.
  bool supportsMagnifier(BuildContext context) =>
      _resolvePreset(context).supportsMagnifier(context);

  /// Whether long-pressing a focused editable text field initiates a floating
  /// cursor drag.
  bool supportsFloatingCursor(BuildContext context) =>
      _resolvePreset(context).supportsFloatingCursor(context);

  /// The default text editing keyboard shortcuts for this behavior.
  Map<ShortcutActivator, Intent> getShortcuts(BuildContext context) =>
      _resolvePreset(context).getShortcuts(context);

  /// Shortcuts that should be disabled when an [EditableText] is focused (e.g.
  /// to forward IME-handled keys to the platform or browser), or null if none.
  Map<ShortcutActivator, Intent>? getDisablingShortcuts(BuildContext context) =>
      _resolvePreset(context).getDisablingShortcuts(context);

  /// Called whenever a [TextEditingConfiguration] is rebuilt with a new
  /// [TextEditingBehavior] of the same [runtimeType].
  bool shouldNotify(covariant TextEditingBehavior oldBehavior) => false;

  @override
  String toString() => objectRuntimeType(this, 'TextEditingBehavior');
}

class _AndroidTextEditingBehavior extends TextEditingBehavior {
  const _AndroidTextEditingBehavior();

  @override
  bool useDarwinCaretGeometry(BuildContext context) => false;

  @override
  bool handlesCanCross(BuildContext context) => false;

  @override
  bool alignSelectionHandlesWithFieldDirection(BuildContext context) => false;

  @override
  bool selectionHandleHapticFeedback(BuildContext context) => true;

  @override
  TextSelectionWhitespaceBehavior getWhitespaceSelectionBehavior(
    BuildContext context, {
    required bool readOnly,
  }) => readOnly
      ? TextSelectionWhitespaceBehavior.selectPreviousWordOrSingleWhitespace
      : TextSelectionWhitespaceBehavior.selectWhitespace;

  @override
  TextToolbarSelectAllPolicy getSelectAllToolbarPolicy(BuildContext context) =>
      TextToolbarSelectAllPolicy.whenNotFullySelected;

  @override
  bool showShareBeforeSelectAll(BuildContext context) => true;

  @override
  TextToolbarPostCopyBehavior getPostCopyBehavior(BuildContext context) =>
      TextToolbarPostCopyBehavior.collapseSelection;

  @override
  TextToolbarPostSelectAllBehavior getPostSelectAllBehavior(BuildContext context) =>
      TextToolbarPostSelectAllBehavior.keepToolbarAndBringIntoView;

  @override
  bool fadeToolbarOnScroll(BuildContext context) => true;

  @override
  TextOrientationChangeBehavior getOrientationChangeBehavior(BuildContext context) =>
      TextOrientationChangeBehavior.hideToolbar;

  @override
  TextSelectionTapBehavior getTapSelectionBehavior(BuildContext context) =>
      TextSelectionTapBehavior.android;

  @override
  TextRightClickBehavior getRightClickSelectionBehavior(BuildContext context) =>
      TextRightClickBehavior.keepSelectionOrCollapse;

  @override
  TextTripleTapGranularity getTripleTapGranularity(BuildContext context) =>
      TextTripleTapGranularity.paragraph;

  @override
  TextConsecutiveTapCycle getConsecutiveTapCycle(BuildContext context) =>
      TextConsecutiveTapCycle.reset;

  @override
  bool getSelectAllOnFocus(BuildContext context) => kIsWeb;

  @override
  bool allowsSingleLineUserScroll(BuildContext context) => true;

  @override
  bool supportsMagnifier(BuildContext context) => true;

  @override
  bool supportsFloatingCursor(BuildContext context) => false;

  @override
  Map<ShortcutActivator, Intent> getShortcuts(BuildContext context) =>
      DefaultTextEditingShortcuts.androidShortcuts;

  @override
  Map<ShortcutActivator, Intent>? getDisablingShortcuts(BuildContext context) =>
      kIsWeb ? DefaultTextEditingShortcuts.webDisablingShortcuts : null;
}

class _FuchsiaTextEditingBehavior extends _AndroidTextEditingBehavior {
  const _FuchsiaTextEditingBehavior();

  @override
  bool selectionHandleHapticFeedback(BuildContext context) => false;

  @override
  TextSelectionWhitespaceBehavior getWhitespaceSelectionBehavior(
    BuildContext context, {
    required bool readOnly,
  }) => TextSelectionWhitespaceBehavior.selectWhitespace;

  @override
  bool showShareBeforeSelectAll(BuildContext context) => false;

  @override
  bool fadeToolbarOnScroll(BuildContext context) => false;

  @override
  TextOrientationChangeBehavior getOrientationChangeBehavior(BuildContext context) =>
      TextOrientationChangeBehavior.none;

  @override
  TextSelectionTapBehavior getTapSelectionBehavior(BuildContext context) =>
      TextSelectionTapBehavior.fuchsia;

  @override
  bool supportsMagnifier(BuildContext context) => false;

  @override
  Map<ShortcutActivator, Intent> getShortcuts(BuildContext context) =>
      DefaultTextEditingShortcuts.fuchsiaShortcuts;
}

class _IOSTextEditingBehavior extends TextEditingBehavior {
  const _IOSTextEditingBehavior();

  @override
  bool useDarwinCaretGeometry(BuildContext context) => true;

  @override
  bool handlesCanCross(BuildContext context) => true;

  @override
  bool alignSelectionHandlesWithFieldDirection(BuildContext context) => true;

  @override
  bool selectionHandleHapticFeedback(BuildContext context) => false;

  @override
  TextSelectionWhitespaceBehavior getWhitespaceSelectionBehavior(
    BuildContext context, {
    required bool readOnly,
  }) => TextSelectionWhitespaceBehavior.selectAdjacentWord;

  @override
  TextToolbarSelectAllPolicy getSelectAllToolbarPolicy(BuildContext context) =>
      TextToolbarSelectAllPolicy.whenCollapsed;

  @override
  bool showShareBeforeSelectAll(BuildContext context) => false;

  @override
  TextToolbarPostCopyBehavior getPostCopyBehavior(BuildContext context) =>
      TextToolbarPostCopyBehavior.hideToolbarKeepHandles;

  @override
  TextToolbarPostSelectAllBehavior getPostSelectAllBehavior(BuildContext context) =>
      TextToolbarPostSelectAllBehavior.keepToolbar;

  @override
  bool fadeToolbarOnScroll(BuildContext context) => true;

  @override
  TextOrientationChangeBehavior getOrientationChangeBehavior(BuildContext context) =>
      TextOrientationChangeBehavior.hideToolbarKeepHandles;

  @override
  TextSelectionTapBehavior getTapSelectionBehavior(BuildContext context) =>
      TextSelectionTapBehavior.darwinTouch;

  @override
  TextRightClickBehavior getRightClickSelectionBehavior(BuildContext context) =>
      TextRightClickBehavior.selectWord;

  @override
  TextTripleTapGranularity getTripleTapGranularity(BuildContext context) =>
      TextTripleTapGranularity.paragraph;

  @override
  TextConsecutiveTapCycle getConsecutiveTapCycle(BuildContext context) =>
      TextConsecutiveTapCycle.clamp;

  @override
  bool getSelectAllOnFocus(BuildContext context) => kIsWeb;

  @override
  bool allowsSingleLineUserScroll(BuildContext context) => false;

  @override
  bool supportsMagnifier(BuildContext context) => true;

  @override
  bool supportsFloatingCursor(BuildContext context) => true;

  @override
  Map<ShortcutActivator, Intent> getShortcuts(BuildContext context) =>
      DefaultTextEditingShortcuts.iOSShortcuts;

  @override
  Map<ShortcutActivator, Intent>? getDisablingShortcuts(BuildContext context) => kIsWeb
      ? DefaultTextEditingShortcuts.webDisablingShortcuts
      : DefaultTextEditingShortcuts.iOSDisablingShortcuts;
}

class _MacOSTextEditingBehavior extends TextEditingBehavior {
  const _MacOSTextEditingBehavior();

  @override
  bool useDarwinCaretGeometry(BuildContext context) => true;

  @override
  bool handlesCanCross(BuildContext context) => true;

  @override
  bool alignSelectionHandlesWithFieldDirection(BuildContext context) => false;

  @override
  bool selectionHandleHapticFeedback(BuildContext context) => false;

  @override
  TextSelectionWhitespaceBehavior getWhitespaceSelectionBehavior(
    BuildContext context, {
    required bool readOnly,
  }) => TextSelectionWhitespaceBehavior.selectWhitespace;

  @override
  TextToolbarSelectAllPolicy getSelectAllToolbarPolicy(BuildContext context) =>
      TextToolbarSelectAllPolicy.never;

  @override
  bool showShareBeforeSelectAll(BuildContext context) => false;

  @override
  TextToolbarPostCopyBehavior getPostCopyBehavior(BuildContext context) =>
      TextToolbarPostCopyBehavior.hideToolbar;

  @override
  TextToolbarPostSelectAllBehavior getPostSelectAllBehavior(BuildContext context) =>
      TextToolbarPostSelectAllBehavior.hideToolbar;

  @override
  bool fadeToolbarOnScroll(BuildContext context) => false;

  @override
  TextOrientationChangeBehavior getOrientationChangeBehavior(BuildContext context) =>
      TextOrientationChangeBehavior.none;

  @override
  TextSelectionTapBehavior getTapSelectionBehavior(BuildContext context) =>
      TextSelectionTapBehavior.darwinDesktop;

  @override
  TextRightClickBehavior getRightClickSelectionBehavior(BuildContext context) =>
      TextRightClickBehavior.selectWordOrToggleToolbarAtSamePosition;

  @override
  TextTripleTapGranularity getTripleTapGranularity(BuildContext context) =>
      TextTripleTapGranularity.paragraph;

  @override
  TextConsecutiveTapCycle getConsecutiveTapCycle(BuildContext context) =>
      TextConsecutiveTapCycle.clamp;

  @override
  bool getSelectAllOnFocus(BuildContext context) => true;

  @override
  bool allowsSingleLineUserScroll(BuildContext context) => true;

  @override
  bool supportsMagnifier(BuildContext context) => false;

  @override
  bool supportsFloatingCursor(BuildContext context) => true;

  @override
  Map<ShortcutActivator, Intent> getShortcuts(BuildContext context) =>
      DefaultTextEditingShortcuts.macOSShortcuts;

  @override
  Map<ShortcutActivator, Intent>? getDisablingShortcuts(BuildContext context) => kIsWeb
      ? DefaultTextEditingShortcuts.webDisablingShortcuts
      : DefaultTextEditingShortcuts.macOSDisablingShortcuts;
}

class _WindowsTextEditingBehavior extends TextEditingBehavior {
  const _WindowsTextEditingBehavior();

  @override
  bool useDarwinCaretGeometry(BuildContext context) => false;

  @override
  bool handlesCanCross(BuildContext context) => false;

  @override
  bool alignSelectionHandlesWithFieldDirection(BuildContext context) => false;

  @override
  bool selectionHandleHapticFeedback(BuildContext context) => false;

  @override
  TextSelectionWhitespaceBehavior getWhitespaceSelectionBehavior(
    BuildContext context, {
    required bool readOnly,
  }) => TextSelectionWhitespaceBehavior.selectWhitespace;

  @override
  TextToolbarSelectAllPolicy getSelectAllToolbarPolicy(BuildContext context) =>
      TextToolbarSelectAllPolicy.whenNotFullySelected;

  @override
  bool showShareBeforeSelectAll(BuildContext context) => false;

  @override
  TextToolbarPostCopyBehavior getPostCopyBehavior(BuildContext context) =>
      TextToolbarPostCopyBehavior.hideToolbar;

  @override
  TextToolbarPostSelectAllBehavior getPostSelectAllBehavior(BuildContext context) =>
      TextToolbarPostSelectAllBehavior.hideToolbarAndBringIntoView;

  @override
  bool fadeToolbarOnScroll(BuildContext context) => false;

  @override
  TextOrientationChangeBehavior getOrientationChangeBehavior(BuildContext context) =>
      TextOrientationChangeBehavior.none;

  @override
  TextSelectionTapBehavior getTapSelectionBehavior(BuildContext context) =>
      TextSelectionTapBehavior.desktop;

  @override
  TextRightClickBehavior getRightClickSelectionBehavior(BuildContext context) =>
      TextRightClickBehavior.keepSelectionOrCollapse;

  @override
  TextTripleTapGranularity getTripleTapGranularity(BuildContext context) =>
      TextTripleTapGranularity.paragraph;

  @override
  TextConsecutiveTapCycle getConsecutiveTapCycle(BuildContext context) =>
      TextConsecutiveTapCycle.alternate;

  @override
  bool getSelectAllOnFocus(BuildContext context) => true;

  @override
  bool allowsSingleLineUserScroll(BuildContext context) => true;

  @override
  bool supportsMagnifier(BuildContext context) => false;

  @override
  bool supportsFloatingCursor(BuildContext context) => false;

  @override
  Map<ShortcutActivator, Intent> getShortcuts(BuildContext context) =>
      DefaultTextEditingShortcuts.windowsShortcuts;

  @override
  Map<ShortcutActivator, Intent>? getDisablingShortcuts(BuildContext context) =>
      kIsWeb ? DefaultTextEditingShortcuts.webDisablingShortcuts : null;
}

class _LinuxTextEditingBehavior extends _WindowsTextEditingBehavior {
  const _LinuxTextEditingBehavior();

  @override
  TextRightClickBehavior getRightClickSelectionBehavior(BuildContext context) =>
      TextRightClickBehavior.hideToolbarOrKeepSelection;

  @override
  TextTripleTapGranularity getTripleTapGranularity(BuildContext context) =>
      TextTripleTapGranularity.line;

  @override
  TextConsecutiveTapCycle getConsecutiveTapCycle(BuildContext context) =>
      TextConsecutiveTapCycle.reset;

  @override
  Map<ShortcutActivator, Intent> getShortcuts(BuildContext context) =>
      DefaultTextEditingShortcuts.linuxShortcuts;

  @override
  Map<ShortcutActivator, Intent>? getDisablingShortcuts(BuildContext context) =>
      kIsWeb ? DefaultTextEditingShortcuts.linuxWebDisablingShortcuts : null;
}

/// Controls how text editing, text selection, selection toolbars, and default
/// text editing shortcuts behave in a subtree.
///
/// Wrap a subtree in [TextEditingConfiguration] with a built-in preset (such as
/// [TextEditingBehavior.iOS] or [TextEditingBehavior.macOS]) or a custom
/// [TextEditingBehavior] subclass to adapt text UX for out-of-tree platforms or
/// custom app conventions.
class TextEditingConfiguration extends InheritedWidget {
  /// Creates a widget that configures text editing and selection behavior for
  /// its descendants.
  const TextEditingConfiguration({super.key, required this.behavior, required super.child});

  /// The [TextEditingBehavior] for descendants of [child].
  final TextEditingBehavior behavior;

  /// Returns the [TextEditingBehavior] from the closest
  /// [TextEditingConfiguration] ancestor and registers a rebuild dependency, or
  /// returns a default [TextEditingBehavior] if none is in scope.
  ///
  /// Use this method inside `build` or `didChangeDependencies`. In pointer,
  /// gesture, action, or scroll callbacks, use [maybeOf] instead to avoid
  /// registering spurious rebuild dependencies.
  static TextEditingBehavior of(BuildContext context) {
    final TextEditingConfiguration? configuration = context
        .dependOnInheritedWidgetOfExactType<TextEditingConfiguration>();
    return configuration?.behavior ?? const TextEditingBehavior();
  }

  /// Returns the [TextEditingBehavior] from the closest
  /// [TextEditingConfiguration] ancestor without registering a rebuild
  /// dependency, or null if none is in scope.
  static TextEditingBehavior? maybeOf(BuildContext context) {
    final TextEditingConfiguration? configuration = context
        .getInheritedWidgetOfExactType<TextEditingConfiguration>();
    return configuration?.behavior;
  }

  @override
  bool updateShouldNotify(TextEditingConfiguration oldWidget) {
    return behavior.runtimeType != oldWidget.behavior.runtimeType ||
        (behavior != oldWidget.behavior && behavior.shouldNotify(oldWidget.behavior));
  }

  @override
  void debugFillProperties(DiagnosticPropertiesBuilder properties) {
    super.debugFillProperties(properties);
    properties.add(DiagnosticsProperty<TextEditingBehavior>('behavior', behavior));
  }
}
