// Copyright 2014 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import 'package:flutter_tools_core/flutter_tools_core.dart';

import 'protocol_base/service.dart';

/// The service that declares the platform that an out-of-tree embedder provides.
///
/// Every extension that provides a platform must implement this service. When the
/// Flutter tool builds or runs an application with any of the extension's build
/// targets, assemble targets, or devices, the [runtimePlatform] is active, and the
/// application installs the [embedding] if there is one:
///
/// ```dart
/// final class TizenEmbeddingService extends EmbeddingService {
///   @override
///   String get runtimePlatform => 'tizen';
///
///   @override
///   ExtensionEmbedding get embedding => ExtensionEmbedding(
///     library: 'package:flutter_tizen/embedder.dart',
///     className: 'TizenEmbedding',
///   );
/// }
/// ```
///
/// An extension provides one platform. A package that supports several platforms
/// needs an extension, and so a package, for each of them.
///
/// Extensions that run `flutter assemble` in another process, directly or through
/// the `tool_backend` scripts, must forward
/// [ExtensionBuildContext.encodedDartDefines] to it. The tool uses one of these,
/// [kRuntimePlatformDefine], to select the platform in that process. If it is
/// missing, the application is built without the embedder's Dart code.
///
/// Dart plugins are not aware of out-of-tree platforms yet. The tool ignores a
/// platform such as `tizen:` in the pubspec of a plugin, and registers the plugins
/// of the in-tree platform that `dart:io` reports, such as Linux.
abstract base class EmbeddingService extends ToolExtensionService {
  /// Service namespace identifier for embeddings.
  static const String serviceNamespace = 'embedding';

  static const String _getPlatformRpcMethod = 'getPlatform';

  /// RPC method identifier to query the provided platform.
  static const String getPlatformMethod = '$serviceNamespace.$_getPlatformRpcMethod';

  @override
  String get namespace => serviceNamespace;

  /// The name of the platform, see [ExtensionPlatform.runtimePlatform].
  String get runtimePlatform;

  /// The Dart code of the embedder, or null if the embedder is only native code.
  ExtensionEmbedding? get embedding => null;

  @override
  Future<Map<String, ExtensionRpcHandler>> initialize() async => <String, ExtensionRpcHandler>{
    _getPlatformRpcMethod: (Map<String, Object?> _) =>
        ExtensionPlatform(runtimePlatform: runtimePlatform, embedding: embedding).toMap(),
  };
}
