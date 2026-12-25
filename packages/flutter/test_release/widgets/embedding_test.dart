// Copyright 2014 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import 'package:flutter/foundation.dart';
import 'package:flutter/widgets.dart';
import 'package:flutter_test/flutter_test.dart';

final class _TestEmbedding extends PlatformEmbedding {
  const _TestEmbedding();
}

void main() {
  // ignore: invalid_use_of_visible_for_testing_member
  tearDown(EmbeddingBase.debugReset);

  test('the embedding can be installed again after the binding is initialized', () {
    expect(kReleaseMode, isTrue);
    const embedding = _TestEmbedding();
    PlatformEmbedding.install(embedding);
    TestWidgetsFlutterBinding.ensureInitialized();
    PlatformEmbedding.install(const _TestEmbedding());
    expect(EmbeddingBase.instance, same(embedding));
  });

  test('installing after the binding is initialized throws in release mode', () {
    expect(kReleaseMode, isTrue);
    TestWidgetsFlutterBinding.ensureInitialized();
    // This must not be an AssertionError, as asserts don't run in release builds.
    expect(() => PlatformEmbedding.install(const _TestEmbedding()), throwsStateError);
  });
}
