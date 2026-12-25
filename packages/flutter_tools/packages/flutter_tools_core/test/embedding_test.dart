// Copyright 2014 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import 'dart:convert';

import 'package:flutter_tools_core/flutter_tools_core.dart';
import 'package:test/test.dart';

const _library = 'package:flutter_tizen/embedder.dart';

void main() {
  test('ExtensionPlatform survives a JSON round trip', () {
    for (final platform in <ExtensionPlatform>[
      ExtensionPlatform(runtimePlatform: 'tizen'),
      ExtensionPlatform(
        runtimePlatform: 'tizen',
        embedding: ExtensionEmbedding(className: 'TizenEmbedding', library: _library),
      ),
    ]) {
      final Object? json = jsonDecode(jsonEncode(platform.toMap()));
      final decoded = ExtensionPlatform.fromJson(json! as Map<String, Object?>);
      expect(decoded, platform);
      expect(decoded.hashCode, platform.hashCode);
    }
  });

  test('ExtensionPlatform rejects invalid names', () {
    for (final name in <String>[
      '',
      '../tizen',
      'tizen-tv',
      '1tizen',
      'tvOS',
      ...ExtensionPlatform.builtInRuntimePlatforms,
    ]) {
      expect(() => ExtensionPlatform(runtimePlatform: name), throwsArgumentError, reason: name);
    }
  });

  test('ExtensionEmbedding rejects values that are not safe in generated code', () {
    for (final name in <String>['', '_Private', 'A.B', 'A(); evil(']) {
      expect(
        () => ExtensionEmbedding(className: name, library: _library),
        throwsArgumentError,
        reason: name,
      );
    }
    for (final library in <String>[
      '',
      'embedder.dart',
      'dart:io',
      'file:///embedder.dart',
      'package:flutter_tizen',
      "package:flutter_tizen/embedder.dart'; import 'dart:io.dart",
    ]) {
      expect(
        () => ExtensionEmbedding(className: 'TizenEmbedding', library: library),
        throwsArgumentError,
        reason: library,
      );
    }
  });

  test('ExtensionBuildContext.encodedDartDefines encodes each define', () {
    final context = ExtensionBuildContext(
      buildMode: BuildMode.debug,
      dartDefines: const <String, String>{kRuntimePlatformDefine: 'tizen', 'LIST': 'a,b=c'},
      flutterRoot: Uri.parse('file:///flutter/'),
      mainPath: '/app/lib/main.dart',
      outputDir: Uri.parse('file:///app/build/'),
      projectRoot: Uri.parse('file:///app/'),
      resolvedArtifacts: const <String, String>{},
      trackWidgetCreation: true,
      treeShakeIcons: false,
    );
    expect(
      context.encodedDartDefines
          .split(',')
          .map((String define) => utf8.decode(base64.decode(define))),
      <String>['flutter.runtime_platform=tizen', 'LIST=a,b=c'],
    );
  });
}
