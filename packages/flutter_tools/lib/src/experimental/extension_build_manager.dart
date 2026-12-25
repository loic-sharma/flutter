// Copyright 2014 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import 'dart:async';

import 'package:flutter_tools_core/flutter_tools_core.dart';
import 'package:flutter_tools_core/json.dart';
import 'package:flutter_tools_extension/flutter_tools_extension.dart';
import 'package:meta/meta.dart';

import '../base/logger.dart';
import '../features.dart';
import 'extension_discovery.dart';
import 'extension_embedding_manager.dart';
import 'extension_manager.dart';

/// Parses a list of `KEY=VALUE` [dartDefines] strings into a map, splitting
/// on the first `=` character and ignoring empty entries or empty keys.
Map<String, String> parseExtensionDartDefines(List<String> dartDefines) {
  final result = <String, String>{};
  for (final define in dartDefines) {
    if (define.isEmpty) {
      continue;
    }
    final int separatorIndex = define.indexOf('=');
    if (separatorIndex == -1) {
      result[define] = '';
    } else if (separatorIndex > 0) {
      result[define.substring(0, separatorIndex)] = define.substring(separatorIndex + 1);
    }
  }
  return result;
}

/// Manages querying build and assemble targets and running custom builds from extension isolates.
base class ExtensionBuildManager {
  ExtensionBuildManager({
    required this._extensionManager,
    required this._featureFlags,
    required this._logger,
  });

  final ExtensionManager _extensionManager;
  final FeatureFlags _featureFlags;
  final Logger _logger;

  late final _embeddingManager = ExtensionEmbeddingManager(
    extensionManager: _extensionManager,
    logger: _logger,
  );

  List<ExtensionBuildTarget>? _cachedBuildTargets;
  List<ExtensionAssembleTarget>? _cachedAssembleTargets;
  int _cachedBuildGeneration = -1;
  int _cachedAssembleGeneration = -1;
  final _buildTargetToConnection = <String, ExtensionConnection>{};
  final _assembleTargetToConnection = <String, ExtensionConnection>{};

  /// Retrieve the cached `flutter build` targets synchronously.
  List<ExtensionBuildTarget> get cachedTargets =>
      _cachedBuildTargets ?? const <ExtensionBuildTarget>[];

  /// Retrieve the cached `flutter assemble` targets synchronously.
  @visibleForTesting
  List<ExtensionAssembleTarget> get cachedAssembleTargets =>
      _cachedAssembleTargets ?? const <ExtensionAssembleTarget>[];

  /// Returns the name of the extension that registered the custom `flutter build`
  /// target [targetName], or [ExtensionConnection.defaultExtensionName] if no
  /// extension registered it.
  String extensionNameForBuildTarget(String targetName) =>
      _buildTargetToConnection[targetName]?.extensionName ??
      ExtensionConnection.defaultExtensionName;

  /// Returns the name of the extension that registered the custom `flutter assemble`
  /// target [targetName], or [ExtensionConnection.defaultExtensionName] if no
  /// extension registered it.
  String extensionNameForAssembleTarget(String targetName) =>
      _assembleTargetToConnection[targetName]?.extensionName ??
      ExtensionConnection.defaultExtensionName;

  bool _isStale(List<Object>? cachedTargets, int cachedGeneration) =>
      cachedTargets == null || cachedGeneration != _extensionManager.connectionGeneration;

  Future<bool> _ensureInitialized() async {
    try {
      await _extensionManager.ensureInitialized(
        requiredServices: const <String>{BuildService.serviceNamespace},
      );
      return true;
    } on Object catch (e) {
      _logger.printTrace('Failed to initialize extension manager: $e');
      return false;
    }
  }

  /// Retrieve `flutter build` targets by routing `build.getBuildTargets` to active tool extensions.
  Future<List<ExtensionBuildTarget>> getBuildTargets() async {
    if (!_featureFlags.isToolExtensionsEnabled || !await _ensureInitialized()) {
      return const <ExtensionBuildTarget>[];
    }
    return _loadBuildTargets();
  }

  Future<List<ExtensionBuildTarget>> _loadBuildTargets() async {
    if (!_isStale(_cachedBuildTargets, _cachedBuildGeneration)) {
      return _cachedBuildTargets!;
    }
    final int generation = _extensionManager.connectionGeneration;
    final List<ExtensionBuildTarget> targets = await _queryTargets<ExtensionBuildTarget>(
      connectionMap: _buildTargetToConnection,
      listFromJson: ExtensionBuildTarget.listFromJson,
      nameOf: (ExtensionBuildTarget target) => target.name,
      rpcMethod: BuildService.getBuildTargetsMethod,
      targetKind: 'build',
    );
    _cachedBuildTargets = targets;
    _cachedBuildGeneration = generation;
    return targets;
  }

  /// Retrieve `flutter assemble` targets by routing `build.getAssembleTargets` to active tool extensions.
  Future<List<ExtensionAssembleTarget>> getAssembleTargets() async {
    if (!_featureFlags.isToolExtensionsEnabled || !await _ensureInitialized()) {
      return const <ExtensionAssembleTarget>[];
    }
    return _loadAssembleTargets();
  }

  Future<List<ExtensionAssembleTarget>> _loadAssembleTargets() async {
    if (!_isStale(_cachedAssembleTargets, _cachedAssembleGeneration)) {
      return _cachedAssembleTargets!;
    }
    final int generation = _extensionManager.connectionGeneration;
    final List<ExtensionAssembleTarget> targets = await _queryTargets<ExtensionAssembleTarget>(
      connectionMap: _assembleTargetToConnection,
      listFromJson: ExtensionAssembleTarget.listFromJson,
      nameOf: (ExtensionAssembleTarget target) => target.name,
      rpcMethod: BuildService.getAssembleTargetsMethod,
      targetKind: 'assemble',
    );
    _cachedAssembleTargets = targets;
    _cachedAssembleGeneration = generation;
    return targets;
  }

  Future<List<T>> _queryTargets<T extends Object>({
    required Map<String, ExtensionConnection> connectionMap,
    required List<T> Function(Object? result) listFromJson,
    required String Function(T target) nameOf,
    required String rpcMethod,
    required String targetKind,
  }) async {
    final connections = <ExtensionConnection>[
      for (final connection in _extensionManager.connections)
        if (connection.capabilities.services.contains(BuildService.serviceNamespace)) connection,
    ];

    final List<(ExtensionConnection, List<T>)> connectionTargets = await Future.wait(
      connections.map((ExtensionConnection connection) async {
        try {
          final Object? result = await connection.sendRequest(rpcMethod);
          return (connection, listFromJson(result));
        } on ToolExtensionException catch (e) {
          _logger.printWarning('Extension "${connection.extensionName}": ${e.message}');
          return (connection, <T>[]);
        } on Object catch (e) {
          _logger.printWarning(
            'Failed to query $targetKind targets from extension "${connection.extensionName}": $e',
          );
          return (connection, <T>[]);
        }
      }),
    );

    final targets = <T>[];
    final updatedConnections = <String, ExtensionConnection>{};
    for (final (ExtensionConnection connection, List<T> targetList) in connectionTargets) {
      for (final target in targetList) {
        final String name = nameOf(target);
        if (name.isEmpty) {
          continue;
        }
        if (updatedConnections[name] case final ExtensionConnection existingConnection) {
          _logger.printWarning(
            'Skipping duplicate $targetKind target "$name" from extension "${connection.extensionName}" '
            '(already registered by extension "${existingConnection.extensionName}").',
          );
          continue;
        }
        targets.add(target);
        updatedConnections[name] = connection;
      }
    }

    connectionMap
      ..clear()
      ..addAll(updatedConnections);
    return targets;
  }

  /// Returns the extensions that own [targetNames] or their transitive extension
  /// target dependencies.
  Future<Set<ExtensionConnection>> _reachableExtensions(Iterable<String> targetNames) async {
    final List<ExtensionAssembleTarget> targets = await getAssembleTargets();
    final targetsByName = <String, ExtensionAssembleTarget>{
      for (final target in targets) target.name: target,
    };
    final visitedTargets = <String>{};
    final reachable = <ExtensionConnection>{};
    void visit(String targetName) {
      if (!visitedTargets.add(targetName)) {
        return;
      }
      final ExtensionAssembleTarget? target = targetsByName[targetName];
      if (target == null) {
        return;
      }
      if (_assembleTargetToConnection[targetName] case final connection?) {
        reachable.add(connection);
      }
      target.dependencies.forEach(visit);
    }

    targetNames.forEach(visit);
    return reachable;
  }

  /// Returns the out-of-tree platforms that the application depends on.
  ///
  /// `flutter assemble` adds these to the Dart plugin registrant even if it builds
  /// for an in-tree platform. All platforms share that file, and `flutter run -d
  /// all` builds for several of them at the same time.
  Future<List<ExtensionPlatform>> getInstalledPlatforms() async {
    if (!_featureFlags.isToolExtensionsEnabled) {
      return const <ExtensionPlatform>[];
    }
    try {
      return await _embeddingManager.installedPlatforms();
    } on Object catch (error) {
      // This must not break builds for in-tree platforms. Builds that need an
      // out-of-tree platform report the error when they look it up.
      _logger.printTrace('Failed to get the installed platforms: $error');
      return const <ExtensionPlatform>[];
    }
  }

  /// Returns the out-of-tree platform of a `flutter assemble` build, or null if the
  /// build is for an in-tree platform.
  ///
  /// The platform comes from the extensions that own [targetNames] and their
  /// dependencies, and from [runtimePlatform]. The latter is the value of
  /// [kRuntimePlatformDefine] if this build was started by another build, for
  /// example when an extension runs a native build that runs `flutter assemble`
  /// with a built-in target.
  ///
  /// Throws a [ToolExtensionException] if these do not agree on one platform.
  Future<ExtensionPlatform?> resolveAssemblePlatform({
    required Iterable<String> targetNames,
    required String? runtimePlatform,
  }) async {
    final platforms = <ExtensionPlatform>{};
    if (runtimePlatform != null) {
      platforms.add(await _embeddingManager.platformForName(runtimePlatform));
    }
    if (targetNames.isNotEmpty) {
      for (final ExtensionConnection connection in await _reachableExtensions(targetNames)) {
        if (await platformForExtension(connection) case final platform?) {
          platforms.add(platform);
        }
      }
    }
    if (platforms.length > 1) {
      final names = <String>[
        for (final ExtensionPlatform platform in platforms) '"${platform.runtimePlatform}"',
      ]..sort();
      throw ToolExtensionException(
        'A build can only be for one platform, but this one is for ${names.join(' and ')}. '
        'Build each platform separately.',
      );
    }
    return platforms.firstOrNull;
  }

  /// Returns the out-of-tree platform that the extension behind [connection]
  /// provides, or null if it provides none.
  Future<ExtensionPlatform?> platformForExtension(ExtensionConnection connection) =>
      _embeddingManager.platformForExtension(connection);

  /// Resolves extension-owned `flutter config` values for all extensions owning
  /// [targetNames] or their transitive extension target dependencies, keyed by
  /// extension name.
  Future<Map<String, Map<String, Object?>>> getAssembleConfigurations(
    Iterable<String> targetNames,
  ) async {
    final connectionsByName = <String, ExtensionConnection>{
      for (final ExtensionConnection connection in await _reachableExtensions(targetNames))
        connection.extensionName: connection,
    };
    final configs = <String, Map<String, Object?>>{};
    for (final MapEntry(key: String extensionName, value: ExtensionConnection connection)
        in connectionsByName.entries) {
      final Map<String, Object?> config = await _extensionManager.resolveConfigurationValues(
        connection,
      );
      if (config.isNotEmpty) {
        configs[extensionName] = config;
      }
    }
    return configs;
  }

  /// Triggers a custom `flutter build` target for [targetName] by routing to the
  /// owning extension, throwing a [ToolExtensionException] if the build fails.
  ///
  /// The owning extension's live `flutter config` snapshot is resolved by this
  /// manager and populated on the outgoing RPC payload; callers must leave
  /// [ExtensionBuildContext.configuration] empty. If the extension provides a
  /// platform, [kRuntimePlatformDefine] is added as well.
  Future<ExtensionBuildResult> build({
    required ExtensionBuildContext context,
    required String targetName,
  }) async {
    assert(
      context.configuration.isEmpty,
      'ExtensionBuildManager.build populates configuration from the owning extension.',
    );
    final ExtensionConnection connection = await _resolveTargetConnection(
      codeSizeDirectory: context.codeSizeDirectory,
      connectionMap: _buildTargetToConnection,
      ensureTargetsLoaded: _loadBuildTargets,
      flutterRoot: context.flutterRoot,
      outputDir: context.outputDir,
      projectRoot: context.projectRoot,
      splitDebugInfo: context.splitDebugInfo,
      targetKind: 'build',
      targetName: targetName,
    );
    final Map<String, Object?> resolvedConfiguration = await _extensionManager
        .resolveConfigurationValues(connection);
    final Map<String, Object?> contextParams = context.toMap();
    if (resolvedConfiguration.isNotEmpty) {
      contextParams[ExtensionBuildContext.configurationKey] = resolvedConfiguration;
    }
    // The extension forwards the Dart defines to the builds that it starts, which
    // use this one to select the same platform.
    if (await platformForExtension(connection) case final platform?) {
      contextParams[ExtensionBuildContext.dartDefinesKey] = <String, String>{
        ...context.dartDefines,
        kRuntimePlatformDefine: platform.runtimePlatform,
      };
    }
    final Object? result = await _sendTargetRpc(
      connection: connection,
      contextParams: contextParams,
      rpcMethod: BuildService.buildMethod,
      targetKind: 'build',
      targetName: targetName,
    );
    if (result case final Map<String, Object?> resultMap) {
      try {
        return ExtensionBuildResult.fromJson(resultMap);
      } on FormatException catch (e) {
        throw ToolExtensionException(
          'Invalid build result from extension "${connection.extensionName}": ${e.message}',
        );
      }
    }
    throw ToolExtensionException(
      'Invalid build result from extension "${connection.extensionName}".',
    );
  }

  /// Triggers a custom `flutter assemble` target for [targetName] by routing to
  /// the owning extension, throwing a [ToolExtensionException] if the step fails.
  Future<void> assemble({
    required ExtensionAssembleContext context,
    required String targetName,
  }) async {
    final ExtensionConnection connection = await _resolveTargetConnection(
      buildDir: context.buildDir,
      codeSizeDirectory: context.codeSizeDirectory,
      connectionMap: _assembleTargetToConnection,
      ensureTargetsLoaded: _loadAssembleTargets,
      flutterRoot: context.flutterRoot,
      outputDir: context.outputDir,
      projectRoot: context.projectRoot,
      splitDebugInfo: context.splitDebugInfo,
      targetKind: 'assemble',
      targetName: targetName,
    );
    await _sendTargetRpc(
      connection: connection,
      contextParams: context.toMap(),
      rpcMethod: BuildService.assembleMethod,
      targetKind: 'assemble',
      targetName: targetName,
    );
  }

  static void _validateDirectoryUri(Uri uri, String name) {
    if (!uri.isValidDirectoryUri) {
      throw ArgumentError.value(
        uri,
        name,
        'Must be an absolute file:// directory URI ending with "/".',
      );
    }
  }

  Future<ExtensionConnection> _resolveTargetConnection({
    required Map<String, ExtensionConnection> connectionMap,
    required Future<void> Function() ensureTargetsLoaded,
    required Uri flutterRoot,
    required Uri outputDir,
    required Uri projectRoot,
    required String targetKind,
    required String targetName,
    Uri? buildDir,
    Uri? codeSizeDirectory,
    Uri? splitDebugInfo,
  }) async {
    if (buildDir != null) {
      _validateDirectoryUri(buildDir, 'buildDir');
    }
    _validateDirectoryUri(projectRoot, 'projectRoot');
    _validateDirectoryUri(outputDir, 'outputDir');
    _validateDirectoryUri(flutterRoot, 'flutterRoot');
    if (codeSizeDirectory != null) {
      _validateDirectoryUri(codeSizeDirectory, 'codeSizeDirectory');
    }
    if (splitDebugInfo != null) {
      _validateDirectoryUri(splitDebugInfo, 'splitDebugInfo');
    }
    if (!_featureFlags.isToolExtensionsEnabled) {
      throw const ToolExtensionException('Tool extensions are disabled.');
    }

    try {
      await _extensionManager.ensureInitialized(
        requiredServices: const <String>{BuildService.serviceNamespace},
      );
    } on ToolExtensionException {
      rethrow;
    } on Object catch (e) {
      _logger.printTrace('Failed to initialize extension manager: $e');
      throw ToolExtensionException('Failed to initialize extension manager: $e');
    }

    await ensureTargetsLoaded();

    final ExtensionConnection? connection = connectionMap[targetName];
    if (connection == null) {
      throw ToolExtensionException('No extension found to handle $targetKind target $targetName.');
    }
    return connection;
  }

  Future<Object?> _sendTargetRpc({
    required ExtensionConnection connection,
    required Map<String, Object?> contextParams,
    required String rpcMethod,
    required String targetKind,
    required String targetName,
  }) async {
    try {
      return await connection.sendRequest(
        rpcMethod,
        params: <String, Object?>{BuildService.targetNameParam: targetName, ...contextParams},
        // TODO(bkonyi): Support heartbeat / liveness monitoring for long-running
        // RPCs, https://github.com/flutter/flutter/issues/193955.
        timeout: null,
      );
    } on ToolExtensionException {
      rethrow;
    } on Object catch (e) {
      _logger.printTrace('Failed to run $targetKind from extension: $e');
      throw ToolExtensionException(e.toString());
    }
  }
}

/// Provides access to [ExtensionBuildManager].
abstract interface class ExtensionBuildManagerProvider {
  ExtensionBuildManager get extensionBuildManager;
}
