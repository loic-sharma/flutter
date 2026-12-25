// Copyright 2014 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import 'package:flutter_tools_core/flutter_tools_core.dart';
import 'package:flutter_tools_extension/flutter_tools_extension.dart';

import '../base/logger.dart';
import 'extension_discovery.dart';
import 'extension_manager.dart';

/// The platform that an extension declares, or the reason why it is not valid.
typedef _Declaration = ({ExtensionPlatform? platform, String? error});

/// Finds the out-of-tree platform that a build is for.
///
/// All methods throw a [ToolExtensionException] if the platform is ambiguous or
/// cannot be determined.
base class ExtensionEmbeddingManager {
  ExtensionEmbeddingManager({required this._extensionManager, required this._logger});

  final ExtensionManager _extensionManager;
  final Logger _logger;

  Map<ExtensionConnection, _Declaration>? _cachedDeclarations;
  int _cachedGeneration = -1;

  /// Returns the valid platforms of all extensions, sorted by name.
  ///
  /// This leaves out platforms that more than one extension provides. Builds for
  /// these fail in the other methods.
  Future<List<ExtensionPlatform>> installedPlatforms() async {
    final byName = <String, List<ExtensionPlatform>>{};
    for (final _Declaration declaration in (await _loadDeclarations()).values) {
      if (declaration.platform case final platform?) {
        (byName[platform.runtimePlatform] ??= <ExtensionPlatform>[]).add(platform);
      }
    }
    return <ExtensionPlatform>[
      for (final List<ExtensionPlatform> platforms in byName.values)
        if (platforms.length == 1) platforms.single,
    ]..sort(
      (ExtensionPlatform a, ExtensionPlatform b) => a.runtimePlatform.compareTo(b.runtimePlatform),
    );
  }

  /// Returns the platform that the extension behind [connection] provides, or null
  /// if it provides none.
  Future<ExtensionPlatform?> platformForExtension(ExtensionConnection connection) async {
    if (!connection.capabilities.services.contains(EmbeddingService.serviceNamespace)) {
      return null;
    }
    final Map<ExtensionConnection, _Declaration> declarations = await _loadDeclarations();
    final _Declaration? declaration = declarations[connection];
    final ExtensionPlatform? platform = declaration?.platform;
    if (platform == null) {
      // Fail instead of ignoring this. The application would build, but it would
      // run without the Dart code of its embedder.
      throw ToolExtensionException(
        declaration?.error ??
            'The extension "${connection.extensionName}" stopped before it declared its platform.',
      );
    }
    _checkUnique(platform.runtimePlatform, declarations);
    return platform;
  }

  /// Returns the platform with the name [runtimePlatform].
  ///
  /// Throws if no extension provides it. This includes the platforms that Flutter
  /// provides.
  Future<ExtensionPlatform> platformForName(String runtimePlatform) async {
    final Map<ExtensionConnection, _Declaration> declarations = await _loadDeclarations();
    _checkUnique(runtimePlatform, declarations);
    for (final _Declaration declaration in declarations.values) {
      if (declaration.platform case final platform?
          when platform.runtimePlatform == runtimePlatform) {
        return platform;
      }
    }
    // One of the invalid declarations can be the one for this platform.
    final errors = <String>[
      for (final _Declaration declaration in declarations.values) ?declaration.error,
    ];
    throw ToolExtensionException(
      'The Dart define "$kRuntimePlatformDefine" is set to "$runtimePlatform", but no tool '
      'extension provides this platform. Check that the package that provides it is a dependency '
      'in pubspec.yaml, and that tool extensions are enabled.'
      '${errors.map((String error) => '\n$error').join()}',
    );
  }

  void _checkUnique(String runtimePlatform, Map<ExtensionConnection, _Declaration> declarations) {
    final owners = <String>[
      for (final MapEntry(key: connection, value: declaration) in declarations.entries)
        if (declaration.platform?.runtimePlatform == runtimePlatform) connection.extensionName,
    ]..sort();
    if (owners.length > 1) {
      throw ToolExtensionException(
        'The platform "$runtimePlatform" is provided by more than one package:\n'
        '${owners.map((String name) => '  $name\n').join()}'
        'To fix this issue, remove all but one of these dependencies from pubspec.yaml.',
      );
    }
  }

  /// Asks all extensions for their platforms.
  ///
  /// An invalid declaration only matters if the build needs it, so that it doesn't
  /// affect builds for other platforms.
  Future<Map<ExtensionConnection, _Declaration>> _loadDeclarations() async {
    await _extensionManager.ensureInitialized(
      requiredServices: const <String>{EmbeddingService.serviceNamespace},
    );
    final int generation = _extensionManager.connectionGeneration;
    if (_cachedDeclarations case final cached? when _cachedGeneration == generation) {
      return cached;
    }
    final declarations = <ExtensionConnection, _Declaration>{};
    for (final ExtensionConnection connection in _extensionManager.connections) {
      if (!connection.capabilities.services.contains(EmbeddingService.serviceNamespace)) {
        continue;
      }
      try {
        final Object? result = await connection.sendRequest(EmbeddingService.getPlatformMethod);
        final ExtensionPlatform platform = switch (result) {
          final Map<String, Object?> map => ExtensionPlatform.fromJson(map),
          _ => throw FormatException('Expected a platform map, got ${result.runtimeType}.'),
        };
        declarations[connection] = (platform: platform, error: null);
      } on Object catch (error) {
        final String message = switch (error) {
          ToolExtensionException(:final String message) => message,
          FormatException(:final String message) => message,
          _ => '$error',
        };
        final fullMessage =
            'Failed to get the platform of the extension "${connection.extensionName}": $message';
        _logger.printTrace(fullMessage);
        declarations[connection] = (platform: null, error: fullMessage);
      }
    }
    _cachedDeclarations = declarations;
    _cachedGeneration = generation;
    return declarations;
  }
}
