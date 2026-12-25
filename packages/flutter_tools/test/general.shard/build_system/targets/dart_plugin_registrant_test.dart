// Copyright 2014 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import 'package:file/memory.dart';
import 'package:flutter_tools/src/artifacts.dart';
import 'package:flutter_tools/src/base/file_system.dart';
import 'package:flutter_tools/src/base/logger.dart';
import 'package:flutter_tools/src/build_info.dart';
import 'package:flutter_tools/src/build_system/build_system.dart';
import 'package:flutter_tools/src/build_system/embedding.dart';
import 'package:flutter_tools/src/build_system/targets/dart_plugin_registrant.dart';
import 'package:flutter_tools/src/project.dart';
import 'package:flutter_tools_core/flutter_tools_core.dart'
    show ExtensionEmbedding, ExtensionPlatform;

import '../../../src/common.dart';
import '../../../src/fake_process_manager.dart';
import '../../../src/fakes.dart';
import '../../../src/package_config.dart';

const _kEmptyPubspecFile = '''
name: path_provider_example

dependencies:
  flutter:
    sdk: flutter
''';

const _kSamplePubspecFile = '''
name: path_provider_example
description: Demonstrates how to use the path_provider plugin.

dependencies:
  flutter:
    sdk: flutter
  path_provider_linux: 1.0.0
''';

const _kSamplePluginPubspec = '''
name: path_provider_linux
description: linux implementation of the path_provider plugin
// version: 2.0.1
// homepage: https://github.com/flutter/plugins/tree/main/packages/path_provider/path_provider_linux

flutter:
  plugin:
    implements: path_provider
    platforms:
      linux:
        dartPluginClass: PathProviderLinux
        pluginClass: none

environment:
  sdk: ^3.7.0-0
  flutter: ">=1.20.0"
''';

void main() {
  group('Dart plugin registrant', () {
    late FileSystem fileSystem;

    setUp(() {
      fileSystem = MemoryFileSystem.test();
    });

    test('skipped based on environment.generateDartPluginRegistry', () async {
      final environment = Environment.test(
        fileSystem.currentDirectory,
        artifacts: Artifacts.test(),
        featureFlags: TestFeatureFlags(),
        fileSystem: fileSystem,
        logger: BufferLogger.test(),
        processManager: FakeProcessManager.any(),
      );

      expect(await const DartPluginRegistrantTarget().canSkip(environment), isTrue);

      final environment2 = Environment.test(
        fileSystem.currentDirectory,
        artifacts: Artifacts.test(),
        featureFlags: TestFeatureFlags(),
        fileSystem: fileSystem,
        logger: BufferLogger.test(),
        processManager: FakeProcessManager.any(),
        generateDartPluginRegistry: true,
      );

      expect(await const DartPluginRegistrantTarget().canSkip(environment2), isFalse);
    });

    test('skipped based on platform', () async {
      const canSkip = <String, bool>{
        'darwin-x64': false,
        'linux-x64': false,
        'linux-arm64': false,
        'linux-riscv64': false,
        'windows-x64': false,
        'web-javascript': true,
        'ios': false,
        'android': false,
        'fuchsia-arm64': true,
        'fuchsia-x64': true,
      };

      for (final String targetPlatform in canSkip.keys) {
        expect(
          await const DartPluginRegistrantTarget().canSkip(
            Environment.test(
              fileSystem.currentDirectory,
              artifacts: Artifacts.test(),
              featureFlags: TestFeatureFlags(),
              fileSystem: fileSystem,
              logger: BufferLogger.test(),
              processManager: FakeProcessManager.any(),
              generateDartPluginRegistry: true,
              defines: <String, String>{kTargetPlatform: targetPlatform},
            ),
          ),
          canSkip[targetPlatform],
        );
      }
    });

    test("doesn't generate dart_plugin_registrant.dart if there aren't Dart plugins", () async {
      final Directory projectDir = fileSystem.directory('project')..createSync();
      final environment = Environment.test(
        fileSystem.currentDirectory,
        projectDir: projectDir,
        artifacts: Artifacts.test(),
        featureFlags: TestFeatureFlags(),
        fileSystem: fileSystem,
        logger: BufferLogger.test(),
        processManager: FakeProcessManager.any(),
        defines: <String, String>{
          kTargetFile: projectDir.childDirectory('lib').childFile('main.dart').absolute.path,
        },
        generateDartPluginRegistry: true,
      );

      writePackageConfigFiles(
        directory: projectDir,
        mainLibName: 'path_provider_example',
        packages: <String, String>{'path_provider_linux': '/path_provider_linux'},
      );

      projectDir.childFile('pubspec.yaml').writeAsStringSync('''
name: path_provider_example
''');

      final FlutterProject testProject = FlutterProject.fromDirectoryTest(projectDir);
      await DartPluginRegistrantTarget.test(testProject).build(environment);

      final File generatedMain = projectDir
          .childDirectory('.dart_tool')
          .childDirectory('flutter_build')
          .childFile('dart_plugin_registrant.dart');
      expect(generatedMain.existsSync(), isFalse);
    });

    group('with out-of-tree embedders', () {
      late Directory projectDir;
      final tizen = ExtensionPlatform(
        runtimePlatform: 'tizen',
        embedding: ExtensionEmbedding(
          className: 'TizenEmbedding',
          library: 'package:flutter_tizen/embedder.dart',
        ),
      );
      final webos = ExtensionPlatform(
        runtimePlatform: 'webos',
        embedding: ExtensionEmbedding(
          className: 'WebosEmbedding',
          library: 'package:flutter_webos/embedder.dart',
        ),
      );

      Environment createEnvironment({
        ExtensionPlatform? active,
        required List<ExtensionPlatform> installed,
      }) => Environment.test(
        fileSystem.currentDirectory,
        projectDir: projectDir,
        artifacts: Artifacts.test(),
        featureFlags: TestFeatureFlags(),
        fileSystem: fileSystem,
        logger: BufferLogger.test(),
        processManager: FakeProcessManager.any(),
        defines: addPlatformsToDefines(
          <String, String>{
            kTargetFile: projectDir.childDirectory('lib').childFile('main.dart').absolute.path,
          },
          active: active,
          installed: installed,
        ),
        generateDartPluginRegistry: true,
      );

      void writeProject(Map<String, String> packages, {String pubspec = _kSamplePubspecFile}) {
        projectDir = fileSystem.directory('project')..createSync();
        writePackageConfigFiles(
          directory: projectDir,
          mainLibName: 'path_provider_example',
          packages: packages,
          languageVersions: <String, String>{'path_provider_example': '2.12'},
        );
        projectDir.childFile('pubspec.yaml').writeAsStringSync(pubspec);
        projectDir.childDirectory('lib').childFile('main.dart').createSync(recursive: true);
        fileSystem.currentDirectory.childDirectory('path_provider_linux').childFile('pubspec.yaml')
          ..createSync(recursive: true)
          ..writeAsStringSync(_kSamplePluginPubspec);
      }

      File registrant() => projectDir
          .childDirectory('.dart_tool')
          .childDirectory('flutter_build')
          .childFile('dart_plugin_registrant.dart');

      test('installs the active embedding before it registers plugins', () async {
        writeProject(<String, String>{
          'path_provider_linux': '/path_provider_linux',
          'flutter_tizen': '/flutter_tizen',
          'flutter_webos': '/flutter_webos',
        });
        final target = DartPluginRegistrantTarget.test(
          FlutterProject.fromDirectoryTest(projectDir),
        );
        final installed = <ExtensionPlatform>[
          // This one has no Dart code.
          ExtensionPlatform(runtimePlatform: 'steamos'),
          tizen,
          webos,
        ];

        await target.build(createEnvironment(active: tizen, installed: installed));
        final String content = registrant().readAsStringSync();
        expect(
          content,
          contains(
            "import 'package:flutter/widgets.dart' as flutter_widgets show PlatformEmbedding;\n"
            "import 'package:flutter_tizen/embedder.dart' as tizen_embedding show TizenEmbedding;\n"
            "import 'package:flutter_webos/embedder.dart' as webos_embedding show WebosEmbedding;\n",
          ),
        );
        expect(
          content,
          contains('''
  static void register() {
    // This must be a constant, so that the compiler can remove other embedders.
    const bool is_tizen =
        String.fromEnvironment('flutter.runtime_platform') == 'tizen';
    if (is_tizen) {
      flutter_widgets.PlatformEmbedding.install(const tizen_embedding.TizenEmbedding());
    }
    // This must be a constant, so that the compiler can remove other embedders.
    const bool is_webos =
        String.fromEnvironment('flutter.runtime_platform') == 'webos';
    if (is_webos) {
      flutter_widgets.PlatformEmbedding.install(const webos_embedding.WebosEmbedding());
    }
    if (Platform.isAndroid) {
'''),
        );
        expect(content, contains('path_provider_linux.PathProviderLinux.registerWith();'));
        expect(content, isNot(contains('steamos')));

        // Builds for different platforms can run at the same time, so they must
        // generate the same file.
        for (final active in <ExtensionPlatform?>[webos, null]) {
          registrant().deleteSync();
          await target.build(createEnvironment(active: active, installed: installed));
          expect(registrant().readAsStringSync(), content);
        }
      });

      test('generates the file even if there are no Dart plugins', () async {
        writeProject(<String, String>{
          'flutter_tizen': '/flutter_tizen',
        }, pubspec: 'name: path_provider_example\n');
        await DartPluginRegistrantTarget.test(FlutterProject.fromDirectoryTest(projectDir))
            .build(createEnvironment(installed: <ExtensionPlatform>[tizen]));
        expect(registrant().existsSync(), isTrue);
      });

      test('exits if the package of the embedding is not a dependency', () async {
        writeProject(<String, String>{}, pubspec: 'name: path_provider_example\n');
        final target = DartPluginRegistrantTarget.test(
          FlutterProject.fromDirectoryTest(projectDir),
        );
        await expectLater(
          target.build(createEnvironment(active: tizen, installed: <ExtensionPlatform>[tizen])),
          throwsToolExit(message: 'needs "package:flutter_tizen/embedder.dart"'),
        );
        // Builds for other platforms ignore it.
        await target.build(createEnvironment(installed: <ExtensionPlatform>[tizen]));
        expect(registrant().existsSync(), isFalse);
      });
    });

    test('regenerates dart_plugin_registrant.dart', () async {
      final Directory projectDir = fileSystem.directory('project')..createSync();
      final environment = Environment.test(
        fileSystem.currentDirectory,
        projectDir: projectDir,
        artifacts: Artifacts.test(),
        featureFlags: TestFeatureFlags(),
        fileSystem: fileSystem,
        logger: BufferLogger.test(),
        processManager: FakeProcessManager.any(),
        defines: <String, String>{
          kTargetFile: projectDir.childDirectory('lib').childFile('main.dart').absolute.path,
        },
        generateDartPluginRegistry: true,
      );

      writePackageConfigFiles(
        directory: projectDir,
        mainLibName: 'path_provider_example',
        packages: <String, String>{'path_provider_linux': '/path_provider_linux'},
        languageVersions: <String, String>{'path_provider_example': '2.12'},
      );

      projectDir.childFile('pubspec.yaml').writeAsStringSync(_kSamplePubspecFile);

      projectDir.childDirectory('lib').childFile('main.dart').createSync(recursive: true);

      environment.fileSystem.currentDirectory
          .childDirectory('path_provider_linux')
          .childFile('pubspec.yaml')
        ..createSync(recursive: true)
        ..writeAsStringSync(_kSamplePluginPubspec);

      final FlutterProject testProject = FlutterProject.fromDirectoryTest(projectDir);
      await DartPluginRegistrantTarget.test(testProject).build(environment);

      final File generatedMain = projectDir
          .childDirectory('.dart_tool')
          .childDirectory('flutter_build')
          .childFile('dart_plugin_registrant.dart');
      final String mainContent = generatedMain.readAsStringSync();
      expect(
        mainContent,
        equals(
          '//\n'
          '// Generated file. Do not edit.\n'
          '// This file is generated from template in file `flutter_tools/lib/src/flutter_plugins.dart`.\n'
          '//\n'
          '\n'
          '// @dart = 2.12\n'
          '\n'
          "import 'dart:io'; // flutter_ignore: dart_io_import.\n"
          "import 'package:path_provider_linux/path_provider_linux.dart' as path_provider_linux;\n"
          '\n'
          "@pragma('vm:entry-point')\n"
          'class _PluginRegistrant {\n'
          '\n'
          "  @pragma('vm:entry-point')\n"
          '  static void register() {\n'
          '    if (Platform.isAndroid) {\n'
          '    } else if (Platform.isIOS) {\n'
          '    } else if (Platform.isLinux) {\n'
          '      try {\n'
          '        path_provider_linux.PathProviderLinux.registerWith();\n'
          '      } catch (err) {\n'
          '        print(\n'
          "          '`path_provider_linux` threw an error: \$err. '\n"
          "          'The app may not function as expected until you remove this plugin from pubspec.yaml'\n"
          '        );\n'
          '      }\n'
          '\n'
          '    } else if (Platform.isMacOS) {\n'
          '    } else if (Platform.isWindows) {\n'
          '    }\n'
          '  }\n'
          '}\n',
        ),
      );
    });

    test('removes dart_plugin_registrant.dart if plugins are removed from pubspec.yaml', () async {
      final Directory projectDir = fileSystem.directory('project')..createSync();
      final environment = Environment.test(
        fileSystem.currentDirectory,
        projectDir: projectDir,
        artifacts: Artifacts.test(),
        featureFlags: TestFeatureFlags(),
        fileSystem: fileSystem,
        logger: BufferLogger.test(),
        processManager: FakeProcessManager.any(),
        defines: <String, String>{
          kTargetFile: projectDir.childDirectory('lib').childFile('main.dart').absolute.path,
        },
        generateDartPluginRegistry: true,
      );
      writePackageConfigFiles(
        directory: projectDir,
        mainLibName: 'path_provider_example',
        packages: <String, String>{'path_provider_linux': '/path_provider_linux'},
      );

      final File pubspec = projectDir.childFile('pubspec.yaml')
        ..writeAsStringSync(_kSamplePubspecFile);

      environment.fileSystem.currentDirectory
          .childDirectory('path_provider_linux')
          .childFile('pubspec.yaml')
        ..createSync(recursive: true)
        ..writeAsStringSync(_kSamplePluginPubspec);

      final File generatedMain = projectDir
          .childDirectory('.dart_tool')
          .childDirectory('flutter_build')
          .childFile('dart_plugin_registrant.dart');

      final FlutterProject testProject = FlutterProject.fromDirectoryTest(projectDir);
      await DartPluginRegistrantTarget.test(testProject).build(environment);
      expect(generatedMain.existsSync(), isTrue);

      // Simulate a user removing everything from pubspec.yaml.
      pubspec.writeAsStringSync(_kEmptyPubspecFile);
      writePackageConfigFiles(directory: projectDir, mainLibName: 'path_provider_example');

      await DartPluginRegistrantTarget.test(testProject).build(environment);
      expect(generatedMain.existsSync(), isFalse);
    });

    test('target file is outside the current project package', () async {
      final Directory projectDir = fileSystem.directory('project')..createSync();
      final environment = Environment.test(
        fileSystem.currentDirectory,
        projectDir: projectDir,
        artifacts: Artifacts.test(),
        featureFlags: TestFeatureFlags(),
        fileSystem: fileSystem,
        logger: BufferLogger.test(),
        processManager: FakeProcessManager.any(),
        defines: <String, String>{
          kTargetFile: fileSystem.directory('root').childFile('external.dart').absolute.path,
        },
        generateDartPluginRegistry: true,
      );

      writePackageConfigFiles(
        directory: projectDir,
        mainLibName: 'path_provider_example',
        packages: <String, String>{'path_provider_linux': '/path_provider_linux'},
      );

      projectDir.childFile('pubspec.yaml').writeAsStringSync(_kSamplePubspecFile);

      projectDir.childDirectory('lib').childFile('main.dart').createSync(recursive: true);

      environment.fileSystem.currentDirectory
          .childDirectory('path_provider_linux')
          .childFile('pubspec.yaml')
        ..createSync(recursive: true)
        ..writeAsStringSync(_kSamplePluginPubspec);

      final FlutterProject testProject = FlutterProject.fromDirectoryTest(projectDir);
      await DartPluginRegistrantTarget.test(testProject).build(environment);

      final File generatedMain = projectDir
          .childDirectory('.dart_tool')
          .childDirectory('flutter_build')
          .childFile('dart_plugin_registrant.dart');

      final String mainContent = generatedMain.readAsStringSync();
      expect(
        mainContent,
        equals(
          '//\n'
          '// Generated file. Do not edit.\n'
          '// This file is generated from template in file `flutter_tools/lib/src/flutter_plugins.dart`.\n'
          '//\n'
          '\n'
          '// @dart = 2.12\n'
          '\n'
          "import 'dart:io'; // flutter_ignore: dart_io_import.\n"
          "import 'package:path_provider_linux/path_provider_linux.dart' as path_provider_linux;\n"
          '\n'
          "@pragma('vm:entry-point')\n"
          'class _PluginRegistrant {\n'
          '\n'
          "  @pragma('vm:entry-point')\n"
          '  static void register() {\n'
          '    if (Platform.isAndroid) {\n'
          '    } else if (Platform.isIOS) {\n'
          '    } else if (Platform.isLinux) {\n'
          '      try {\n'
          '        path_provider_linux.PathProviderLinux.registerWith();\n'
          '      } catch (err) {\n'
          '        print(\n'
          "          '`path_provider_linux` threw an error: \$err. '\n"
          "          'The app may not function as expected until you remove this plugin from pubspec.yaml'\n"
          '        );\n'
          '      }\n'
          '\n'
          '    } else if (Platform.isMacOS) {\n'
          '    } else if (Platform.isWindows) {\n'
          '    }\n'
          '  }\n'
          '}\n',
        ),
      );
    });
  });
}
