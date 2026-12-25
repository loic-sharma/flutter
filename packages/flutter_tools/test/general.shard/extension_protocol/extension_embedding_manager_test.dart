// Copyright 2014 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import 'dart:isolate';

import 'package:file/memory.dart';
import 'package:flutter_tools/src/artifacts.dart';
import 'package:flutter_tools/src/base/logger.dart';
import 'package:flutter_tools/src/build_info.dart';
import 'package:flutter_tools/src/experimental/extension_build_manager.dart';
import 'package:flutter_tools/src/experimental/extension_device_manager.dart';
import 'package:flutter_tools/src/experimental/extension_discovery.dart';
import 'package:flutter_tools/src/experimental/extension_manager.dart';
import 'package:flutter_tools/src/project.dart';
import 'package:flutter_tools/src/resident_runner.dart';
import 'package:flutter_tools_core/flutter_tools_core.dart' hide BuildMode;
import 'package:flutter_tools_extension/flutter_tools_extension.dart';

import '../../src/common.dart';
import '../../src/fake_process_manager.dart';
import '../../src/fakes.dart';
import '../resident_runner_helpers.dart' show TestFlutterDeviceFactoryContext;

final class _BuildTarget extends BuildTarget {
  const _BuildTarget(this.name, String? targetPlatform)
    : super(description: '', outputDir: '{OUTPUT_DIR}', targetPlatform: targetPlatform);

  @override
  final String name;

  /// Returns the Dart defines that the tool passed, as an executable URI.
  @override
  Future<ExtensionBuildResult> build(ExtensionBuildContext context) async => ExtensionBuildResult(
    executableUri: Uri(
      scheme: 'file',
      host: '',
      pathSegments: <String>[
        for (final MapEntry(:String key, :String value) in context.dartDefines.entries)
          '$key=$value',
      ],
    ),
  );
}

final class _AssembleTarget extends AssembleTarget {
  const _AssembleTarget(this.name, String targetPlatform)
    : super(description: '', targetPlatform: targetPlatform);

  @override
  final String name;

  @override
  Future<void> build(ExtensionAssembleContext context) async {}
}

final class _BuildService extends BuildService {
  _BuildService(this.platform);

  final String platform;

  @override
  List<BuildTarget> get buildTargets => <BuildTarget>[
    _BuildTarget('$platform-build', 'linux-x64'),
    _BuildTarget('$platform-agnostic-build', null),
  ];

  @override
  List<AssembleTarget> get assembleTargets => <AssembleTarget>[
    _AssembleTarget('$platform-assemble', 'linux-x64'),
  ];
}

final class _EmbeddingService extends EmbeddingService {
  _EmbeddingService(this._platform);

  final String _platform;

  @override
  String get runtimePlatform => _platform;
}

// Entry points must be top-level functions, because they run in an isolate.
Future<void> _run(SendPort port, String name, List<ToolExtensionService> services) =>
    ToolExtensionEntryPoint.run(port, services, extensionName: name);

void _acme(SendPort port) => _run(port, 'flutter_acme', <ToolExtensionService>[
  _BuildService('acme'),
  _EmbeddingService('acme'),
]);

void _beta(SendPort port) => _run(port, 'flutter_beta', <ToolExtensionService>[
  _BuildService('beta'),
  _EmbeddingService('beta'),
]);

void _acmeFork(SendPort port) =>
    _run(port, 'flutter_acme_fork', <ToolExtensionService>[_EmbeddingService('acme')]);

void _invalid(SendPort port) => _run(port, 'flutter_invalid', <ToolExtensionService>[
  _BuildService('invalid'),
  _EmbeddingService('linux'),
]);

void _native(SendPort port) =>
    _run(port, 'flutter_native', <ToolExtensionService>[_BuildService('native')]);

void main() {
  late ExtensionManager extensionManager;

  ExtensionBuildManager createManager(List<ExtensionEntryPoint> entryPoints) {
    final logger = BufferLogger.test();
    final featureFlags = TestFeatureFlags(isToolExtensionsEnabled: true);
    extensionManager = ExtensionManager(
      entryPoints: entryPoints,
      featureFlags: featureFlags,
      toolContext: FakeToolContext(logger: logger),
    );
    addTearDown(extensionManager.dispose);
    return ExtensionBuildManager(
      extensionManager: extensionManager,
      featureFlags: featureFlags,
      logger: logger,
    );
  }

  Matcher throwsExtensionError(Object message) => throwsA(
    isA<ToolExtensionException>().having(
      (ToolExtensionException e) => e.message,
      'message',
      message,
    ),
  );

  Matcher isPlatform(String platform) => isA<ExtensionPlatform>().having(
    (ExtensionPlatform e) => e.runtimePlatform,
    'runtimePlatform',
    platform,
  );

  /// Builds [target] and returns the Dart defines that the extension received.
  Future<List<String>> buildDefines(ExtensionBuildManager manager, String target) async {
    final ExtensionBuildResult result = await manager.build(
      targetName: target,
      context: ExtensionBuildContext(
        buildMode: BuildMode.debug,
        dartDefines: const <String, String>{'USER': '1'},
        flutterRoot: Uri.parse('file:///flutter/'),
        mainPath: '/app/lib/main.dart',
        outputDir: Uri.parse('file:///app/build/'),
        projectRoot: Uri.parse('file:///app/'),
        resolvedArtifacts: const <String, String>{},
        targetPlatform: 'linux-x64',
        trackWidgetCreation: true,
        treeShakeIcons: false,
      ),
    );
    return result.executableUri!.pathSegments;
  }

  Matcher isBuiltFor(String platform) =>
      equals(<String>['USER=1', 'flutter.runtime_platform=$platform']);

  group('build', () {
    test('uses the extension that owns the target', () async {
      // Both extensions have the same target platform.
      final ExtensionBuildManager manager = createManager(<ExtensionEntryPoint>[_acme, _beta]);
      for (final platform in <String>['acme', 'beta']) {
        expect(await buildDefines(manager, '$platform-build'), isBuiltFor(platform));
      }
    });

    test('throws if another package provides the same platform', () async {
      final ExtensionBuildManager manager = createManager(<ExtensionEntryPoint>[
        _acmeFork,
        _acme,
        _beta,
      ]);
      await expectLater(
        buildDefines(manager, 'acme-build'),
        throwsExtensionError(
          'The platform "acme" is provided by more than one package:\n'
          '  flutter_acme\n'
          '  flutter_acme_fork\n'
          'To fix this issue, remove all but one of these dependencies from pubspec.yaml.',
        ),
      );
      // The conflict does not affect other platforms.
      expect(await buildDefines(manager, 'beta-build'), isBuiltFor('beta'));
    });

    test('throws only if the embedding that the build needs is invalid', () async {
      final ExtensionBuildManager manager = createManager(<ExtensionEntryPoint>[_acme, _invalid]);
      await expectLater(
        buildDefines(manager, 'invalid-build'),
        throwsExtensionError(
          startsWith('Failed to get the platform of the extension "flutter_invalid"'),
        ),
      );
      expect(await buildDefines(manager, 'acme-build'), isBuiltFor('acme'));
      // The platform of the invalid embedding is not known.
      await expectLater(
        manager.resolveAssemblePlatform(targetNames: const <String>[], runtimePlatform: 'gamma'),
        throwsExtensionError(
          allOf(contains('no tool extension provides'), contains('"flutter_invalid"')),
        ),
      );
    });
  });

  group('resolveAssemblePlatform', () {
    test('uses the define of the outer build for built-in targets', () async {
      final ExtensionBuildManager manager = createManager(<ExtensionEntryPoint>[_acme, _beta]);
      expect(
        await manager.resolveAssemblePlatform(
          targetNames: const <String>[],
          runtimePlatform: 'beta',
        ),
        isPlatform('beta'),
      );
    });

    test('throws if no extension provides the platform', () async {
      final ExtensionBuildManager manager = createManager(<ExtensionEntryPoint>[_acme]);
      await expectLater(
        manager.resolveAssemblePlatform(targetNames: const <String>[], runtimePlatform: 'gamma'),
        throwsExtensionError(contains('no tool extension provides this platform')),
      );
    });

    test('uses the extension that owns the target', () async {
      final ExtensionBuildManager manager = createManager(<ExtensionEntryPoint>[_acme, _beta]);
      expect(
        await manager.resolveAssemblePlatform(
          targetNames: <String>['acme-assemble'],
          runtimePlatform: null,
        ),
        isPlatform('acme'),
      );
      expect(
        await manager.resolveAssemblePlatform(
          targetNames: <String>['acme-assemble'],
          runtimePlatform: 'acme',
        ),
        isPlatform('acme'),
      );
    });

    test('throws if a build is for more than one embedder', () async {
      final ExtensionBuildManager manager = createManager(<ExtensionEntryPoint>[_acme, _beta]);
      final Matcher throwsConflict = throwsExtensionError(
        'A build can only be for one platform, but this one is for "acme" and "beta". '
        'Build each platform separately.',
      );
      await expectLater(
        manager.resolveAssemblePlatform(
          targetNames: <String>['beta-assemble', 'acme-assemble'],
          runtimePlatform: null,
        ),
        throwsConflict,
      );
      await expectLater(
        manager.resolveAssemblePlatform(
          targetNames: <String>['acme-assemble'],
          runtimePlatform: 'beta',
        ),
        throwsConflict,
      );
    });
  });

  test('devices use the platform of the extension that owns them', () async {
    final ExtensionBuildManager manager = createManager(<ExtensionEntryPoint>[_acme, _beta]);
    await manager.getBuildTargets();
    final fileSystem = MemoryFileSystem.test();
    final logger = BufferLogger.test();
    final ExtensionConnection connection = extensionManager.connections.firstWhere(
      (ExtensionConnection connection) => connection.extensionName == 'flutter_beta',
    );
    final device = ExtensionBackedDevice(
      artifactManager: FakeExtensionArtifactManager(),
      buildManager: manager,
      connection: connection,
      deviceService: ExtensionDeviceClient(connection, logger: logger),
      fileSystem: fileSystem,
      logger: logger,
      // The build target is optional. `flutter attach` does not use it.
      targetDevice: const TargetDevice(category: Category.desktop, id: 'beta', name: 'beta'),
    );
    addTearDown(device.dispose);

    final FlutterDevice flutterDevice = await device.createFlutterDevice(
      buildInfo: BuildInfo.debug,
      context: TestFlutterDeviceFactoryContext(
        toolContext: FakeToolContext(
          artifacts: Artifacts.test(fileSystem: fileSystem),
          fs: fileSystem,
          logger: logger,
          processManager: FakeProcessManager.any(),
        ),
      ),
      flutterProject: FlutterProject.fromDirectoryTest(fileSystem.currentDirectory),
    );
    expect(flutterDevice.buildInfo.dartDefines, <String>['flutter.runtime_platform=beta']);
    expect(flutterDevice.installedPlatforms, <Matcher>[isPlatform('acme'), isPlatform('beta')]);
  });

  test('getInstalledPlatforms leaves out invalid and duplicate embeddings', () async {
    Future<List<String>> installed(List<ExtensionEntryPoint> entryPoints) async => <String>[
      for (final ExtensionPlatform embedding in await createManager(
        entryPoints,
      ).getInstalledPlatforms())
        embedding.runtimePlatform,
    ];
    expect(await installed(<ExtensionEntryPoint>[]), isEmpty);
    // The order does not depend on the order of the extensions.
    expect(await installed(<ExtensionEntryPoint>[_beta, _acme]), <String>['acme', 'beta']);
    expect(
      await installed(<ExtensionEntryPoint>[_acme, _beta, _invalid, _native, _acmeFork]),
      <String>['beta'],
    );
  });

  test('build passes the runtime platform to the extension', () async {
    final ExtensionBuildManager manager = createManager(<ExtensionEntryPoint>[_acme, _native]);
    expect(await buildDefines(manager, 'acme-build'), <String>[
      'USER=1',
      'flutter.runtime_platform=acme',
    ]);
    expect(await buildDefines(manager, 'acme-agnostic-build'), <String>[
      'USER=1',
      'flutter.runtime_platform=acme',
    ]);
    expect(await buildDefines(manager, 'native-build'), <String>['USER=1']);
  });
}
