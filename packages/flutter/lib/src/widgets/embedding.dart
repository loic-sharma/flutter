// Copyright 2014 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

/// @docImport 'package:flutter/services.dart';
library;

import 'package:flutter/foundation.dart';

import 'binding.dart';
import 'platform_menu_bar.dart';

/// The Dart half of a Flutter embedder that is not part of the Flutter SDK.
///
/// Embedders extend this class to describe what they support and to provide
/// their own implementations of framework services. Every member has a default,
/// so that members can be added without breaking existing embedders.
///
/// {@tool snippet}
///
/// This example shows an embedder that renders menus natively, and that
/// supports stylus handwriting.
///
/// ```dart
/// final class ExampleEmbedding extends PlatformEmbedding {
///   const ExampleEmbedding();
///
///   @override
///   StylusHandwritingSupport get stylusHandwritingSupport =>
///       StylusHandwritingSupport.frameworkInitiated;
///
///   @override
///   PlatformMenuDelegate createPlatformMenuDelegate() => ExampleMenuDelegate();
/// }
///
/// class ExampleMenuDelegate extends DefaultPlatformMenuDelegate {}
/// ```
/// {@end-tool}
///
/// See also:
///
///  * [PlatformEmbedding.install], which makes an embedding active.
//
// Rules for adding a service:
//
//  * It must be a method that creates the service, and must have a default
//    implementation that works for every embedder, including in-tree ones.
//  * Its signature must only use public types that are stable. Embedders are
//    released separately from Flutter, so changing these types breaks them.
//  * The framework must call it through [PlatformEmbedding.hooks].
//
// A description of what the embedder supports is a capability, and belongs in
// [EmbeddingBase].
abstract base class PlatformEmbedding extends EmbeddingBase {
  /// Abstract const constructor. This constructor enables subclasses to provide
  /// const constructors so that they can be used in const expressions.
  const PlatformEmbedding();

  /// Makes `embedding` the embedding for the current isolate.
  ///
  /// This is intended to be called by code that the Flutter tool generates, and
  /// that runs before the application's `main` function. It does not initialize
  /// the binding, so that applications remain free to choose their own binding
  /// and zone.
  ///
  /// The generated code can run more than once in an isolate. Installing an
  /// embedding of the same type again has no effect, even after the binding is
  /// initialized.
  ///
  /// Throws a [StateError], including in release builds, if:
  ///
  ///  * An embedding of a different type is already installed, as an application
  ///    has exactly one embedder.
  ///  * No embedding is installed and the binding is already initialized, as the
  ///    binding would not use the services of the new embedding.
  static void install(PlatformEmbedding embedding) => EmbeddingBase.installInstance(embedding);

  /// The embedding that the framework uses to create services.
  ///
  /// This must not be used to read capabilities, which must be read from
  /// [EmbeddingBase.instance] instead. If the application is running on an
  /// embedder that is part of the Flutter SDK, this only has the default
  /// services, and doesn't describe that embedder's capabilities.
  @internal
  static PlatformEmbedding get hooks => switch (EmbeddingBase.instance) {
    final PlatformEmbedding embedding => embedding,
    _ => const _InTreePlatformEmbedding(),
  };

  /// Creates the initial value of [WidgetsBinding.platformMenuDelegate].
  ///
  /// This is called once, before the binding has finished initializing. The
  /// [ServicesBinding] is available, so the delegate can use platform channels.
  ///
  /// Applications and custom bindings can still replace the delegate by setting
  /// [WidgetsBinding.platformMenuDelegate].
  PlatformMenuDelegate createPlatformMenuDelegate() => DefaultPlatformMenuDelegate();
}

/// Creates the default services for embedders that are part of the Flutter SDK.
///
/// See [PlatformEmbedding.hooks].
final class _InTreePlatformEmbedding extends PlatformEmbedding {
  const _InTreePlatformEmbedding();
}
