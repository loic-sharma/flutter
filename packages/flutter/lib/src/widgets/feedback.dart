// Copyright 2014 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import 'package:flutter/foundation.dart';
import 'package:flutter/rendering.dart';
import 'package:flutter/services.dart';

import 'framework.dart';
import 'gesture_detector.dart';

/// Describes how [Feedback] provides platform-specific acoustic and/or haptic
/// feedback for user interactions.
///
/// Subclass this class and provide it via [FeedbackConfiguration] to customize
/// feedback conventions for a subtree or an out-of-tree platform.
@immutable
class FeedbackBehavior {
  /// Creates a default [FeedbackBehavior].
  const FeedbackBehavior();

  /// Provides platform-specific feedback for a tap.
  ///
  /// On Android and Fuchsia, plays [SystemSoundType.click]. On other platforms,
  /// this is a no-op.
  Future<void> tap(BuildContext context) {
    final RuntimePlatform platform = defaultRuntimePlatform;
    if (platform == RuntimePlatform.android || platform == RuntimePlatform.fuchsia) {
      return SystemSound.play(SystemSoundType.click);
    }
    return Future<void>.value();
  }

  /// Provides platform-specific feedback for a long press.
  ///
  /// On Android and Fuchsia, triggers [HapticFeedback.vibrate]. On iOS, plays
  /// [SystemSoundType.click] alongside [HapticFeedback.heavyImpact]. On other
  /// platforms, this is a no-op.
  Future<void> longPress(BuildContext context) {
    final RuntimePlatform platform = defaultRuntimePlatform;
    if (platform == RuntimePlatform.android || platform == RuntimePlatform.fuchsia) {
      return HapticFeedback.vibrate();
    }
    if (platform == RuntimePlatform.iOS) {
      return Future.wait(<Future<void>>[
        SystemSound.play(SystemSoundType.click),
        HapticFeedback.heavyImpact(),
      ]);
    }
    return Future<void>.value();
  }

  /// Called whenever a [FeedbackConfiguration] is rebuilt with a new
  /// [FeedbackBehavior] of the same [runtimeType].
  ///
  /// If the new instance represents different behavior than the old instance,
  /// return true so widgets that depend on [FeedbackConfiguration.of] rebuild.
  bool shouldNotify(covariant FeedbackBehavior oldBehavior) => false;

  @override
  String toString() => objectRuntimeType(this, 'FeedbackBehavior');
}

/// Controls how [Feedback] behaves for descendants in a subtree.
///
/// Wrap a subtree in [FeedbackConfiguration] with a custom [FeedbackBehavior]
/// to override tap and long-press acoustic/haptic feedback conventions.
class FeedbackConfiguration extends InheritedWidget {
  /// Creates a widget that configures [Feedback] behavior for its descendants.
  const FeedbackConfiguration({super.key, required this.behavior, required super.child});

  /// The [FeedbackBehavior] used by [Feedback] in this subtree.
  final FeedbackBehavior behavior;

  /// Returns the [FeedbackBehavior] for the closest [FeedbackConfiguration]
  /// ancestor and registers a rebuild dependency, or returns a default
  /// [FeedbackBehavior] if none is in scope.
  static FeedbackBehavior of(BuildContext context) {
    final FeedbackConfiguration? configuration = context
        .dependOnInheritedWidgetOfExactType<FeedbackConfiguration>();
    return configuration?.behavior ?? const FeedbackBehavior();
  }

  /// Returns the [FeedbackBehavior] for the closest [FeedbackConfiguration]
  /// ancestor without registering a rebuild dependency, or null if none is in
  /// scope.
  static FeedbackBehavior? maybeOf(BuildContext context) {
    final FeedbackConfiguration? configuration = context
        .getInheritedWidgetOfExactType<FeedbackConfiguration>();
    return configuration?.behavior;
  }

  @override
  bool updateShouldNotify(FeedbackConfiguration oldWidget) {
    return behavior.runtimeType != oldWidget.behavior.runtimeType ||
        (behavior != oldWidget.behavior && behavior.shouldNotify(oldWidget.behavior));
  }

  @override
  void debugFillProperties(DiagnosticPropertiesBuilder properties) {
    super.debugFillProperties(properties);
    properties.add(DiagnosticsProperty<FeedbackBehavior>('behavior', behavior));
  }
}

/// Provides platform-specific acoustic and/or haptic feedback for certain
/// actions.
///
/// For example, to play the Android-typically click sound when a button is
/// tapped, call [forTap]. For the Android-specific vibration when long pressing
/// an element, call [forLongPress]. Alternatively, you can also wrap your
/// [GestureDetector.onTap] or [GestureDetector.onLongPress] callback in
/// [wrapForTap] or [wrapForLongPress] to achieve the same (see example code
/// below).
///
/// All methods in this class are usually called from within a
/// [StatelessWidget.build] method or from a [State]'s methods as you have to
/// provide a [BuildContext].
///
/// {@tool snippet}
///
/// To trigger platform-specific feedback before executing the actual callback:
///
/// ```dart
/// class WidgetWithWrappedHandler extends StatelessWidget {
///   const WidgetWithWrappedHandler({super.key});
///
///   @override
///   Widget build(BuildContext context) {
///     return GestureDetector(
///       onTap: Feedback.wrapForTap(_onTapHandler, context),
///       onLongPress: Feedback.wrapForLongPress(_onLongPressHandler, context),
///       child: const Text('X'),
///     );
///   }
///
///   void _onTapHandler() {
///     // Respond to tap.
///   }
///
///   void _onLongPressHandler() {
///     // Respond to long press.
///   }
/// }
/// ```
/// {@end-tool}
/// {@tool snippet}
///
/// Alternatively, you can also call [forTap] or [forLongPress] directly within
/// your tap or long press handler:
///
/// ```dart
/// class WidgetWithExplicitCall extends StatelessWidget {
///   const WidgetWithExplicitCall({super.key});
///
///   @override
///   Widget build(BuildContext context) {
///     return GestureDetector(
///       onTap: () {
///         // Do some work (e.g. check if the tap is valid)
///         Feedback.forTap(context);
///         // Do more work (e.g. respond to the tap)
///       },
///       onLongPress: () {
///         // Do some work (e.g. check if the long press is valid)
///         Feedback.forLongPress(context);
///         // Do more work (e.g. respond to the long press)
///       },
///       child: const Text('X'),
///     );
///   }
/// }
/// ```
/// {@end-tool}
abstract final class Feedback {
  /// Provides platform-specific feedback for a tap.
  ///
  /// On Android the click system sound is played. On iOS this is a no-op.
  ///
  /// See also:
  ///
  ///  * [wrapForTap] to trigger platform-specific feedback before executing a
  ///    [GestureTapCallback].
  static Future<void> forTap(BuildContext context) async {
    context.findRenderObject()!.sendSemanticsEvent(const TapSemanticEvent());
    final FeedbackBehavior behavior =
        FeedbackConfiguration.maybeOf(context) ?? const FeedbackBehavior();
    return behavior.tap(context);
  }

  /// Wraps a [GestureTapCallback] to provide platform specific feedback for a
  /// tap before the provided callback is executed.
  ///
  /// On Android the platform-typical click system sound is played. On iOS this
  /// is a no-op as that platform usually doesn't provide feedback for a tap.
  ///
  /// See also:
  ///
  ///  * [forTap] to just trigger the platform-specific feedback without wrapping
  ///    a [GestureTapCallback].
  static GestureTapCallback? wrapForTap(GestureTapCallback? callback, BuildContext context) {
    if (callback == null) {
      return null;
    }
    return () {
      forTap(context);
      callback();
    };
  }

  /// Provides platform-specific feedback for a long press.
  ///
  /// On Android the platform-typical vibration is triggered. On iOS a
  /// heavy-impact haptic feedback is triggered alongside the click system
  /// sound, which was observed to be the default behavior on a physical iPhone
  /// 15 Pro running iOS version 17.5.
  ///
  /// See also:
  ///
  ///  * [wrapForLongPress] to trigger platform-specific feedback before
  ///    executing a [GestureLongPressCallback].
  static Future<void> forLongPress(BuildContext context) {
    context.findRenderObject()!.sendSemanticsEvent(const LongPressSemanticsEvent());
    final FeedbackBehavior behavior =
        FeedbackConfiguration.maybeOf(context) ?? const FeedbackBehavior();
    return behavior.longPress(context);
  }

  /// Wraps a [GestureLongPressCallback] to provide platform specific feedback
  /// for a long press before the provided callback is executed.
  ///
  /// On Android the platform-typical vibration is triggered. On iOS a
  /// heavy-impact haptic feedback is triggered alongside the click system
  /// sound, which was observed to be the default behavior on a physical iPhone
  /// 15 Pro running iOS version 17.5.
  ///
  /// See also:
  ///
  ///  * [forLongPress] to just trigger the platform-specific feedback without
  ///    wrapping a [GestureLongPressCallback].
  static GestureLongPressCallback? wrapForLongPress(
    GestureLongPressCallback? callback,
    BuildContext context,
  ) {
    if (callback == null) {
      return null;
    }
    return () {
      Feedback.forLongPress(context);
      callback();
    };
  }
}
