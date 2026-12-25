// Copyright 2014 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import 'dart:async';
import 'dart:convert';

import 'package:file/file.dart';
import 'package:flutter_tools/src/base/io.dart';
import 'package:flutter_tools/src/base/platform.dart';

import '../src/common.dart';
import 'test_utils.dart';

const _runtimePlatformDefine = 'flutter.runtime_platform';

final String _flutterRoot = getFlutterRoot();

String _packagePath(String name) =>
    fileSystem.path.join(_flutterRoot, 'packages', 'flutter_tools', 'packages', name);

/// Writes a package that provides an out-of-tree embedder for [platform].
///
/// Its device runs applications with `flutter_tester`, so that the test does not
/// need a real embedder. Its target platform is the one of the in-tree Linux
/// embedder, so that the test also covers that they are not mixed up.
void _writeEmbedder(Directory parent, {required String package, required String platform}) {
  final Directory directory = parent.childDirectory(package);
  final className = '${platform[0].toUpperCase()}${platform.substring(1)}';
  void write(String path, String content) => directory.childFile(path)
    ..createSync(recursive: true)
    ..writeAsStringSync(content);

  write('pubspec.yaml', '''
name: $package
publish_to: none
environment:
  sdk: ^3.10.0-0
dependencies:
  flutter:
    sdk: flutter
  flutter_tools_core:
    path: ${_packagePath('flutter_tools_core')}
  flutter_tools_extension:
    path: ${_packagePath('flutter_tools_extension')}
''');
  write('lib/embedder.dart', '''
import 'package:flutter/widgets.dart';

final class ${className}Embedding extends PlatformEmbedding {
  const ${className}Embedding();

  @override
  PlatformMenuDelegate createPlatformMenuDelegate() => ${className}MenuDelegate();
}

class ${className}MenuDelegate extends DefaultPlatformMenuDelegate {}
''');
  write('extension/flutter_tools/extension.dart', '''
import 'dart:async';
import 'dart:convert';
import 'dart:io';

import 'package:flutter_tools_core/flutter_tools_core.dart';
import 'package:flutter_tools_extension/flutter_tools_extension.dart';

Future<void> main(List<String> args, Object? message) => ToolExtensionEntryPoint.run(
  message,
  <ToolExtensionService>[TestBuildService(), TestDeviceService(), TestEmbeddingService()],
  extensionName: '$package',
);

final class TestEmbeddingService extends EmbeddingService {
  @override
  String get runtimePlatform => '$platform';

  @override
  ExtensionEmbedding get embedding => ExtensionEmbedding(
    library: 'package:$package/embedder.dart',
    className: '${className}Embedding',
  );
}

final class TestBuildService extends BuildService {
  @override
  List<BuildTarget> get buildTargets => const <BuildTarget>[TestBuildTarget()];

  @override
  List<AssembleTarget> get assembleTargets => const <AssembleTarget>[TestAssembleTarget()];
}

// Like a native build, this runs a built-in target in another process.
final class TestBuildTarget extends BuildTarget {
  const TestBuildTarget()
    : super(description: '$package', outputDir: '{OUTPUT_DIR}/$package', targetPlatform: 'linux-x64');

  @override
  String get name => '$package-build';

  @override
  Future<ExtensionBuildResult> build(ExtensionBuildContext context) async {
    final ProcessResult result = await Process.run(
      File.fromUri(context.flutterRoot.resolve('bin/flutter')).path,
      <String>[
        'assemble',
        '--no-version-check',
        '--output=\${context.outputDir.toFilePath()}',
        '-dTargetPlatform=linux-x64',
        '-dBuildMode=\${context.buildMode.cliName}',
        '-dTargetFile=\${context.mainPath}',
        '--DartDefines=\${context.encodedDartDefines}',
        'debug_bundle_linux-x64_assets',
      ],
      workingDirectory: context.projectRoot.toFilePath(),
    );
    if (result.exitCode != 0) {
      throw ToolExtensionException('\${result.stdout}\${result.stderr}');
    }
    return ExtensionBuildResult(
      executableUri: context.outputDir.resolve('flutter_assets/kernel_blob.bin'),
    );
  }
}

final class TestAssembleTarget extends AssembleTarget {
  const TestAssembleTarget() : super(description: '$package', targetPlatform: 'linux-x64');

  @override
  String get name => '$package-assemble';

  @override
  List<String> get dependencies => const <String>[BuiltInTargets.kernelSnapshot];

  @override
  Future<void> build(ExtensionAssembleContext context) async {
    Directory.fromUri(context.outputDir).createSync(recursive: true);
    File.fromUri(
      context.buildDir.resolve('app.dill'),
    ).copySync(context.outputDir.resolve('app.dill').toFilePath());
  }
}

final class TestDeviceService extends DeviceService {
  Process? _process;
  Completer<Uri?> _vmServiceUri = Completer<Uri?>();

  @override
  Future<List<TargetDevice>> getDevices() async => const <TargetDevice>[
    TargetDevice(
      category: Category.desktop,
      id: '$platform-device',
      name: '$platform device',
      buildTarget: '$package-build',
      ephemeral: false,
      targetPlatform: 'linux-x64',
    ),
  ];

  @override
  Future<bool> isSupportedForProject({
    required String deviceId,
    required ExtensionFlutterProject project,
  }) async => true;

  @override
  Future<void> launchApp({
    required String appId,
    required ExtensionDebuggingOptions debuggingOptions,
    required String deviceId,
    required Uri executableUri,
    bool prebuiltApplication = false,
  }) async {
    final Process process = await Process.start(
      ${jsonEncode(fileSystem.path.join(_flutterRoot, 'bin', 'cache', 'artifacts', 'engine', 'linux-x64', 'flutter_tester'))},
      <String>[
        '--run-forever',
        '--non-interactive',
        '--flutter-assets-dir=\${executableUri.resolve('.').toFilePath()}',
        executableUri.toFilePath(),
      ],
    );
    _process = process;
    void onLine(String line) {
      final Match? match = RegExp(r'The Dart VM service is listening on (\\S+)').firstMatch(line);
      if (match != null && !_vmServiceUri.isCompleted) {
        _vmServiceUri.complete(Uri.parse(match[1]!));
      }
    }
    process.stdout.transform(utf8.decoder).transform(const LineSplitter()).listen(onLine);
    process.stderr.transform(utf8.decoder).transform(const LineSplitter()).listen(onLine);
  }

  @override
  Future<Uri?> getVmServiceUri({required String deviceId}) => _vmServiceUri.future;

  @override
  Future<void> stopApp({required String deviceId, String? appId}) async {
    _process?.kill();
    _process = null;
  }

  @override
  Future<bool> isAppInstalled({required String appId, required String deviceId}) async => true;

  @override
  Future<void> shutdown() => stopApp(deviceId: '');
}
''');
}

/// Writes an application that depends on [embedders] and that appends a line to
/// a file each time its `main` function runs.
Directory _writeApp(Directory parent, String name, {required List<String> embedders}) {
  final Directory directory = parent.childDirectory(name);
  directory.childFile('pubspec.yaml')
    ..createSync(recursive: true)
    ..writeAsStringSync('''
name: $name
publish_to: none
environment:
  sdk: ^3.10.0-0
dependencies:
  flutter:
    sdk: flutter
  flutter_test:
    sdk: flutter
${embedders.map((String e) => '  $e:\n    path: ../$e\n').join()}
''');
  directory.childFile('lib/main.dart')
    ..createSync(recursive: true)
    ..writeAsStringSync('''
import 'dart:io';
import 'package:flutter/widgets.dart';

void main() {
  WidgetsFlutterBinding.ensureInitialized();
  final Type delegate = WidgetsBinding.instance.platformMenuDelegate.runtimeType;
  const platform = String.fromEnvironment('$_runtimePlatformDefine', defaultValue: 'none');
  File(const String.fromEnvironment('REPORT')).writeAsStringSync(
    '\$delegate \$platform\\n',
    mode: FileMode.append,
    flush: true,
  );
  runApp(const SizedBox());
}
''');
  return directory;
}

void main() {
  if (!const LocalPlatform().isLinux) {
    test('embedding extensions', () {}, skip: 'The test embedders run on Linux.');
    return;
  }

  late Directory tempDir;
  late Directory app;
  late Directory conflictingApp;
  late File report;

  Map<String, String> environment() => <String, String>{
    'HOME': tempDir.path,
    'BOT': 'true',
    'FLUTTER_TOOL_EXTENSIONS': 'true',
  };

  Future<ProcessResult> flutter(List<String> arguments, {Directory? project}) => processManager.run(
    <String>[flutterBin, ...arguments],
    workingDirectory: (project ?? app).path,
    environment: environment(),
  );

  /// Runs the application on [device], hot restarts it, and returns what it
  /// reported each time.
  Future<List<String>> runAndRestart(String device, {int deviceCount = 1}) async {
    if (report.existsSync()) {
      report.deleteSync();
    }
    final output = StringBuffer();
    final Process process = await processManager.start(
      <String>[flutterBin, 'run', '--no-pub', '-d', device, '--dart-define=REPORT=${report.path}'],
      workingDirectory: app.path,
      environment: environment(),
    );
    final Future<void> outputDone = Future.wait(<Future<void>>[
      process.stdout.transform(utf8.decoder).forEach(output.write),
      process.stderr.transform(utf8.decoder).forEach(output.write),
    ]);
    var exited = false;
    unawaited(process.exitCode.then((_) => exited = true));

    Future<void> waitFor(bool Function() condition, String what) async {
      final stopwatch = Stopwatch()..start();
      while (!condition()) {
        if (exited || stopwatch.elapsed > const Duration(minutes: 3)) {
          process.kill();
          fail('Timed out or exited while waiting for $what:\n$output');
        }
        await Future<void>.delayed(const Duration(milliseconds: 100));
      }
    }

    int reports() => report.existsSync() ? report.readAsLinesSync().length : 0;

    await waitFor(() => reports() == deviceCount, 'the application to start');
    await waitFor(() => '$output'.contains('Flutter run key commands'), 'the key commands');
    process.stdin.write('R');
    await waitFor(() => reports() == 2 * deviceCount, 'the hot restart');
    await waitFor(() => '$output'.contains('Restarted application'), 'the end of the hot restart');
    process.stdin.write('q');
    expect(await process.exitCode, 0, reason: '$output');
    await outputDone;
    return report.readAsLinesSync();
  }

  setUpAll(() async {
    tempDir = createResolvedTempDirectorySync('embedding_extension_test.');
    report = tempDir.childFile('report.txt');
    _writeEmbedder(tempDir, package: 'flutter_acme', platform: 'acme');
    _writeEmbedder(tempDir, package: 'flutter_beta', platform: 'beta');
    _writeEmbedder(tempDir, package: 'flutter_acme_fork', platform: 'acme');
    app = _writeApp(tempDir, 'app', embedders: <String>['flutter_acme', 'flutter_beta']);
    conflictingApp = _writeApp(
      tempDir,
      'conflicting_app',
      embedders: <String>['flutter_acme', 'flutter_acme_fork'],
    );
    // The application has no linux directory, which makes `-d all` fail. The home
    // directory of the test holds this setting.
    final ProcessResult config = await flutter(<String>['config', '--no-enable-linux-desktop']);
    expect(config, const ProcessResultMatcher());
    for (final project in <Directory>[app, conflictingApp]) {
      final ProcessResult result = await flutter(<String>['pub', 'get'], project: project);
      expect(result, const ProcessResultMatcher());
    }
  });

  tearDownAll(() {
    tryToDelete(tempDir);
  });

  test('flutter run and hot restart use the embedding of the device', () async {
    expect(await runAndRestart('acme-device'), <String>[
      'AcmeMenuDelegate acme',
      'AcmeMenuDelegate acme',
    ]);
    // The other embedder is not affected by the files of the first build.
    expect(await runAndRestart('beta-device'), <String>[
      'BetaMenuDelegate beta',
      'BetaMenuDelegate beta',
    ]);
    // Neither are in-tree platforms.
    expect(await runAndRestart('flutter-tester'), <String>[
      'DefaultPlatformMenuDelegate none',
      'DefaultPlatformMenuDelegate none',
    ]);
  });

  test('flutter run -d all uses the embedding of each device', () async {
    final List<String> reports = await runAndRestart('all', deviceCount: 2);
    // The devices start at the same time, so the order is not defined.
    expect(reports..sort(), <String>[
      'AcmeMenuDelegate acme',
      'AcmeMenuDelegate acme',
      'BetaMenuDelegate beta',
      'BetaMenuDelegate beta',
    ]);
  });

  test('flutter test does not install an embedding', () async {
    app.childFile('test/embedding_test.dart')
      ..createSync(recursive: true)
      ..writeAsStringSync('''
import 'package:flutter/widgets.dart';
import 'package:flutter_test/flutter_test.dart';

void main() {
  testWidgets('default embedding', (WidgetTester tester) async {
    expect('\${tester.binding.platformMenuDelegate.runtimeType}', 'DefaultPlatformMenuDelegate');
    expect(const String.fromEnvironment('$_runtimePlatformDefine'), isEmpty);
  });
}
''');
    final ProcessResult result = await flutter(<String>['test', '--no-pub']);
    expect(result, const ProcessResultMatcher());
  });

  test('release builds only contain the active embedder', () async {
    Future<Map<String, bool>> build(String name, List<String> dartDefines) async {
      final Directory output = tempDir.childDirectory(name);
      final ProcessResult result = await flutter(<String>[
        'assemble',
        '--output=${output.path}',
        '-dTargetPlatform=linux-x64',
        '-dBuildMode=release',
        '-dTargetFile=lib/main.dart',
        if (dartDefines.isNotEmpty)
          '--DartDefines=${dartDefines.map((String define) => base64.encode(utf8.encode(define))).join(',')}',
        'release_bundle_linux-x64_assets',
      ]);
      expect(result, const ProcessResultMatcher());
      final String library = latin1.decode(
        output.childDirectory('lib').childFile('libapp.so').readAsBytesSync(),
      );
      return <String, bool>{
        for (final name in <String>['DefaultPlatform', 'Acme', 'Beta'])
          name: library.contains('${name}MenuDelegate'),
      };
    }

    expect(await build('acme_release', <String>['$_runtimePlatformDefine=acme']), <String, bool>{
      'DefaultPlatform': true,
      'Acme': true,
      'Beta': false,
    });

    // This in-tree build has the same target platform as the extensions.
    expect(await build('linux_release', <String>[]), <String, bool>{
      'DefaultPlatform': true,
      'Acme': false,
      'Beta': false,
    });
  });

  test('flutter build fails if two packages provide the same platform', () async {
    final ProcessResult result = await flutter(<String>[
      'build',
      'flutter_acme-build',
      '--no-pub',
    ], project: conflictingApp);
    expect(
      result,
      ProcessResultMatcher(
        exitCode: 1,
        stderrPattern: RegExp(
          'The platform "acme" is provided by more than one package:\n'
          '  flutter_acme\n'
          '  flutter_acme_fork\n',
        ),
      ),
    );
  });
}
