// Copyright 2014 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

/// @docImport 'package:flutter/services.dart';
/// @docImport 'package:flutter/widgets.dart';
library;

import 'package:meta/meta.dart';

import 'assertions.dart';
import 'binding.dart';
import 'constants.dart';
import 'platform.dart';

/// How an embedder supports entering text by writing with a stylus.
enum StylusHandwritingSupport {
  /// The embedder does not support stylus handwriting.
  none,

  /// The framework asks the platform to start handwriting when a stylus touches
  /// a text field.
  ///
  /// The embedder must implement the platform channel used by [Scribe]. Android
  /// works this way.
  frameworkInitiated,

  /// The platform starts handwriting by itself, using the text geometry that
  /// the framework reports to it.
  ///
  /// iOS works this way.
  platformInitiated,
}

/// The part of a [PlatformEmbedding] that the foundation library can express.
///
/// This currently describes the embedder's capabilities: what the embedder
/// supports, which the framework uses to decide which features to turn on.
/// Capabilities are unsupported unless an embedder overrides them.
///
/// Embedders must not extend this class. They must extend [PlatformEmbedding],
/// which adds the services that an embedder can provide. This class is separate
/// only so that libraries below the widgets library can read capabilities.
///
/// See also:
///
///  * [PlatformEmbedding], the only class that embedders extend.
//
// Rules for adding a capability:
//
//  * It must default to unsupported here, so that existing embedders do not
//    claim to support a feature that they have never heard of.
//  * It must not change for the life of the process. State that can change, such
//    as whether a stylus is connected, belongs in the API for that feature.
//  * It must only use types that are available in the foundation library.
//  * The value for in-tree embedders goes in [_DefaultEmbedding]. It should be
//    a top-level getter with a `vm:platform-const-if` annotation, like
//    [_defaultStylusHandwritingSupport], so that release builds don't include
//    code for features that the target platform doesn't support. Features that
//    only some platforms support should also be added to
//    runEmbeddingTreeShakingTests in dev/bots.
//
// Anything that needs types from a higher layer is a service, and belongs in
// [PlatformEmbedding].
abstract base class EmbeddingBase {
  /// Abstract const constructor. This constructor enables subclasses to provide
  /// const constructors so that they can be used in const expressions.
  const EmbeddingBase();

  static EmbeddingBase? _installed;

  /// Sets the embedding for the current isolate.
  ///
  /// This implements [PlatformEmbedding.install], which is the public API, and
  /// describes when this throws.
  @internal
  static void installInstance(EmbeddingBase embedding) {
    final EmbeddingBase? installed = _installed;
    if (installed != null) {
      // The code that installs the embedding can run again at any time, so this
      // must be allowed even after the binding is initialized.
      if (installed.runtimeType == embedding.runtimeType) {
        return;
      }
      throw StateError(
        'Cannot install ${embedding.runtimeType} because ${installed.runtimeType} is already '
        'installed. An application can only have one active embedding.',
      );
    }
    // This is not an assert because the binding would otherwise silently keep
    // using the services of the wrong embedding in release builds.
    if (BindingBase.initializationStarted) {
      throw StateError(
        'Cannot install ${embedding.runtimeType} because the binding is already initialized. '
        'An embedding must be installed before the application runs.',
      );
    }
    _installed = embedding;
  }

  /// The embedding for the current isolate.
  ///
  /// If no embedding was installed, the application is running on an embedder
  /// that is part of the Flutter SDK, and this describes the capabilities of the
  /// [defaultTargetPlatform].
  ///
  /// Capabilities must only be read from here.
  @internal
  static EmbeddingBase get instance {
    if (kDebugMode && _debugEmbeddingOverride != null) {
      return _debugEmbeddingOverride!;
    }
    return _installed ?? const _DefaultEmbedding();
  }

  /// Forgets the installed embedding.
  @visibleForTesting
  static void debugReset() {
    assert(() {
      _installed = null;
      return true;
    }());
  }

  /// How the embedder supports stylus handwriting.
  ///
  /// This describes what the embedder implements, and must not change while the
  /// application is running. Whether handwriting can be used right now can
  /// additionally depend on the device and its settings. See
  /// [Scribe.isFeatureAvailable].
  StylusHandwritingSupport get stylusHandwritingSupport => StylusHandwritingSupport.none;
}

/// The capabilities of the embedders that are part of the Flutter SDK.
final class _DefaultEmbedding extends EmbeddingBase {
  const _DefaultEmbedding();

  @override
  StylusHandwritingSupport get stylusHandwritingSupport => _defaultStylusHandwritingSupport;
}

// The compiler must be able to evaluate this for the target platform, so that
// code for capabilities that the platform doesn't have is removed from release
// builds. That works for switch statements, but not for exhaustive switch
// expressions. The annotation makes it a compile-time error in release builds,
// rather than a silent size regression, if this can't be evaluated.
@pragma('vm:platform-const-if', !kDebugMode)
StylusHandwritingSupport get _defaultStylusHandwritingSupport {
  switch (defaultTargetPlatform) {
    case TargetPlatform.android:
      return StylusHandwritingSupport.frameworkInitiated;
    case TargetPlatform.iOS:
      return StylusHandwritingSupport.platformInitiated;
    case TargetPlatform.fuchsia:
    case TargetPlatform.linux:
    case TargetPlatform.macOS:
    case TargetPlatform.windows:
      return StylusHandwritingSupport.none;
  }
}

/// Overrides the current embedding in debug builds.
///
/// This is only useful for tests. Setting this to null restores the original
/// embedding.
///
/// Services that the framework creates when the binding is initialized, such as
/// [WidgetsBinding.platformMenuDelegate], are not affected by changing this
/// after that point.
///
/// Attempting to override this property in non-debug builds causes an error.
EmbeddingBase? get debugEmbeddingOverride => _debugEmbeddingOverride;

set debugEmbeddingOverride(EmbeddingBase? value) {
  if (!kDebugMode) {
    throw FlutterError('Cannot modify debugEmbeddingOverride in non-debug builds.');
  }
  _debugEmbeddingOverride = value;
}

EmbeddingBase? _debugEmbeddingOverride;
