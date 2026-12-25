// Copyright 2014 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import 'package:flutter/foundation.dart';
import 'package:flutter_test/flutter_test.dart';

final class _EmbeddingA extends EmbeddingBase {
  const _EmbeddingA();
}

final class _EmbeddingB extends EmbeddingBase {
  const _EmbeddingB();
}

void main() {
  tearDown(() {
    debugEmbeddingOverride = null;
    EmbeddingBase.debugReset();
  });

  test('capabilities default to unsupported for an embedding', () {
    expect(const _EmbeddingB().stylusHandwritingSupport, StylusHandwritingSupport.none);
  });

  test('in-tree capabilities follow the target platform', () {
    addTearDown(() => debugDefaultTargetPlatformOverride = null);
    for (final TargetPlatform platform in TargetPlatform.values) {
      debugDefaultTargetPlatformOverride = platform;
      expect(EmbeddingBase.instance.stylusHandwritingSupport, switch (platform) {
        TargetPlatform.android => StylusHandwritingSupport.frameworkInitiated,
        TargetPlatform.iOS => StylusHandwritingSupport.platformInitiated,
        _ => StylusHandwritingSupport.none,
      }, reason: '$platform');
    }
  });

  test('debugEmbeddingOverride takes precedence and must be unset', () {
    const installed = _EmbeddingA();
    const override = _EmbeddingB();
    EmbeddingBase.installInstance(installed);
    debugEmbeddingOverride = override;
    expect(EmbeddingBase.instance, same(override));
    expect(() => debugAssertAllFoundationVarsUnset('leak'), throwsFlutterError);

    debugEmbeddingOverride = null;
    expect(EmbeddingBase.instance, same(installed));
    expect(debugAssertAllFoundationVarsUnset('leak'), isTrue);
  });
}
