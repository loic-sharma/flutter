// Copyright 2014 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import 'package:meta/meta.dart';

import 'json_utils.dart';

/// The Dart define that holds the [ExtensionPlatform.runtimePlatform] that an
/// application is built for.
///
/// This is only set for out-of-tree platforms. The Flutter tool owns it.
const kRuntimePlatformDefine = 'flutter.runtime_platform';

/// Describes an out-of-tree platform.
///
/// When a build uses a build target, assemble target, or device of the extension
/// that provides this platform, the Flutter tool sets [kRuntimePlatformDefine] to
/// [runtimePlatform], and the application uses the [embedding], if there is one.
///
/// An application can depend on several platforms, but each build is for one.
@immutable
class ExtensionPlatform {
  /// Creates a description of an out-of-tree platform.
  ///
  /// Throws an [ArgumentError] if [runtimePlatform] is not valid.
  ExtensionPlatform({required this.runtimePlatform, this.embedding}) {
    if (!_runtimePlatformPattern.hasMatch(runtimePlatform)) {
      throw ArgumentError.value(
        runtimePlatform,
        runtimePlatformKey,
        'Must start with a lowercase ASCII letter and contain only lowercase ASCII letters, '
        'digits, and underscores',
      );
    }
    if (builtInRuntimePlatforms.contains(runtimePlatform)) {
      throw ArgumentError.value(
        runtimePlatform,
        runtimePlatformKey,
        'This name is reserved for the platform that Flutter provides',
      );
    }
  }

  /// Deserializes an [ExtensionPlatform] from a JSON-serializable map.
  ///
  /// Throws an [ArgumentError] or a [FormatException] if [json] is not valid.
  factory ExtensionPlatform.fromJson(Map<String, Object?> json) => ExtensionPlatform(
    runtimePlatform: json.requiredField<String>(runtimePlatformKey),
    embedding: switch (json.nullableField<Map<String, Object?>>(embeddingKey)) {
      null => null,
      final Map<String, Object?> embedding => ExtensionEmbedding.fromJson(embedding),
    },
  );

  // This is written into generated Dart code.
  static final _runtimePlatformPattern = RegExp(r'^[a-z][a-z0-9_]*$');

  /// The platforms that Flutter itself provides. Extensions cannot use these
  /// names.
  static const Set<String> builtInRuntimePlatforms = <String>{
    'android',
    'fuchsia',
    'ios',
    'linux',
    'macos',
    'web',
    'windows',
  };

  /// Map key for [embedding].
  static const String embeddingKey = 'embedding';

  /// Map key for [runtimePlatform].
  static const String runtimePlatformKey = 'runtimePlatform';

  /// The name of the platform that the application runs on, for example
  /// `'tizen'` or `'tvos'`.
  ///
  /// This is the same for every CPU architecture. It must match
  /// `^[a-z][a-z0-9_]*$`, like the platform keys in `pubspec.yaml`. It must not be
  /// one of the [builtInRuntimePlatforms], and it must be unique among the
  /// platforms that an application depends on.
  final String runtimePlatform;

  /// The Dart code of the embedder, or null if the embedder is only native code.
  final ExtensionEmbedding? embedding;

  /// Serializes this platform to a JSON-serializable map.
  Map<String, Object?> toMap() => <String, Object?>{
    embeddingKey: ?embedding?.toMap(),
    runtimePlatformKey: runtimePlatform,
  };

  @override
  bool operator ==(Object other) =>
      identical(this, other) ||
      (other is ExtensionPlatform &&
          other.embedding == embedding &&
          other.runtimePlatform == runtimePlatform);

  @override
  int get hashCode => Object.hash(embedding, runtimePlatform);

  @override
  String toString() => 'ExtensionPlatform($runtimePlatform, $embedding)';
}

/// Describes the Dart code that an out-of-tree embedder adds to an application.
///
/// If the platform of the embedder is active, the application calls
/// `PlatformEmbedding.install(const ClassName())` before Dart plugins are
/// registered and before the application's `main` function.
///
/// The generated Dart plugin registrant imports [library] even if another
/// platform is active. Release builds do not contain the code in that case, but
/// it must compile for every platform except the web.
@immutable
class ExtensionEmbedding {
  /// Creates a description of an embedder's Dart code.
  ///
  /// Throws an [ArgumentError] if any value is not valid.
  ExtensionEmbedding({required this.className, required this.library}) {
    if (!_classNamePattern.hasMatch(className)) {
      throw ArgumentError.value(className, classNameKey, 'Must be the name of a public Dart class');
    }
    if (!_libraryPattern.hasMatch(library)) {
      throw ArgumentError.value(library, libraryKey, 'Must be a "package:" URI of a Dart library');
    }
  }

  /// Deserializes an [ExtensionEmbedding] from a JSON-serializable map.
  ///
  /// Throws an [ArgumentError] or a [FormatException] if [json] is not valid.
  factory ExtensionEmbedding.fromJson(Map<String, Object?> json) => ExtensionEmbedding(
    className: json.requiredField<String>(classNameKey),
    library: json.requiredField<String>(libraryKey),
  );

  // These values are written into generated Dart code.
  static final _classNamePattern = RegExp(r'^[A-Za-z$][A-Za-z0-9_$]*$');
  static final _libraryPattern = RegExp(r'^package:[A-Za-z0-9_]+(/[A-Za-z0-9_.\-]+)+\.dart$');

  /// Map key for [className].
  static const String classNameKey = 'className';

  /// Map key for [library].
  static const String libraryKey = 'library';

  /// The name of a public subclass of `PlatformEmbedding` in [library].
  ///
  /// The class must have an unnamed `const` constructor that has no required
  /// parameters.
  final String className;

  /// The `package:` URI of the library that declares [className], for example
  /// `'package:flutter_tizen/embedder.dart'`.
  final String library;

  /// Serializes this embedding to a JSON-serializable map.
  Map<String, Object?> toMap() => <String, Object?>{classNameKey: className, libraryKey: library};

  @override
  bool operator ==(Object other) =>
      identical(this, other) ||
      (other is ExtensionEmbedding && other.className == className && other.library == library);

  @override
  int get hashCode => Object.hash(className, library);

  @override
  String toString() => 'ExtensionEmbedding($library, $className)';
}
