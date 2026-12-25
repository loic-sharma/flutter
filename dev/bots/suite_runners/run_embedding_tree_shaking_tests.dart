// Copyright 2014 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import 'dart:convert';
import 'dart:io' show Directory, File, Platform;

import 'package:path/path.dart' as path;

import '../run_command.dart';
import '../utils.dart';

/// Verifies that release builds don't include code for capabilities that the
/// target platform doesn't have.
///
/// The framework decides whether to start stylus handwriting by reading
/// `EmbeddingBase.instance.stylusHandwritingSupport`. For in-tree embedders, the
/// compiler must be able to evaluate that at compile time, so that Scribe, which
/// only Android supports, is removed from builds for other platforms.
///
/// This only compiles the Dart code of the app, so it doesn't need the native
/// toolchain of the target platforms. It must be run on a Linux x64 host.
Future<void> runEmbeddingTreeShakingTests() async {
  if (!Platform.isLinux) {
    printProgress('Skipping embedding tree shaking tests, which require a Linux host.');
    return;
  }
  printProgress('${green}Running embedding tree shaking tests$reset');

  // See dev/tracing_tests/lib/text_field.dart.
  const appString = 'TEXT FIELD TEST APP';
  const scribeString = 'Scribe.startStylusHandwriting';
  const hint =
      'Check that the in-tree capabilities in '
      'packages/flutter/lib/src/foundation/embedding.dart can be evaluated at compile time.';

  final String projectDirectory = path.join(flutterRoot, 'dev', 'tracing_tests');
  final Directory outputDirectory = Directory.systemTemp.createTempSync(
    'flutter_embedding_tree_shaking.',
  );

  Future<List<String>> verifyRelease({
    required String targetPlatform,
    required String target,
    required String library,
    required Set<String> allowed,
    Set<String> disallowed = const <String>{},
  }) async {
    final String output = path.join(outputDirectory.path, targetPlatform);
    await runCommand(flutter, <String>[
      'assemble',
      '--output=$output',
      '-dTargetPlatform=$targetPlatform',
      '-dBuildMode=release',
      '-dTargetFile=${path.join('lib', 'text_field.dart')}',
      target,
    ], workingDirectory: projectDirectory);
    final String strings = utf8.decode(
      File(path.join(output, library)).readAsBytesSync(),
      allowMalformed: true,
    );
    final description = 'When building $library for $targetPlatform';
    return <String>[
      for (final String pattern in allowed)
        if (!strings.contains(pattern))
          '$description, expected to find "$pattern" but could not find it.',
      for (final String pattern in disallowed)
        if (strings.contains(pattern))
          '$description, expected to not find "$pattern" but did find it. $hint',
    ];
  }

  try {
    final results = <String>[
      // This is the control. It makes sure that the string being searched for is
      // present when Scribe is used.
      ...await verifyRelease(
        targetPlatform: 'android-arm64',
        target: 'android_aot_bundle_release_android-arm64',
        library: path.join('arm64-v8a', 'app.so'),
        allowed: <String>{appString, scribeString},
      ),
      ...await verifyRelease(
        targetPlatform: 'linux-x64',
        target: 'release_bundle_linux-x64_assets',
        library: path.join('lib', 'libapp.so'),
        allowed: <String>{appString},
        disallowed: <String>{scribeString},
      ),
    ];
    if (results.isNotEmpty) {
      foundError(results);
    }
  } finally {
    await runCommand(flutter, <String>['clean'], workingDirectory: projectDirectory);
    outputDirectory.deleteSync(recursive: true);
  }
}
