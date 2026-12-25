// Copyright 2014 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import 'package:flutter/foundation.dart';
import 'package:flutter/widgets.dart';
import 'package:flutter_test/flutter_test.dart';

final class _EmbeddingA extends PlatformEmbedding {
  const _EmbeddingA(this.id);

  final int id;
}

final class _EmbeddingB extends PlatformEmbedding {
  const _EmbeddingB();
}

// None of the tests in this file may initialize the binding.
void main() {
  tearDown(() {
    expect(BindingBase.initializationStarted, isFalse);
    EmbeddingBase.debugReset();
  });

  test('install makes the embedding active without initializing the binding', () {
    const embedding = _EmbeddingA(1);
    PlatformEmbedding.install(embedding);
    expect(EmbeddingBase.instance, same(embedding));
    expect(PlatformEmbedding.hooks, same(embedding));
  });

  test('installing the same type again keeps the first embedding', () {
    const first = _EmbeddingA(1);
    PlatformEmbedding.install(first);
    PlatformEmbedding.install(const _EmbeddingA(2));
    expect(EmbeddingBase.instance, same(first));
  });

  test('installing a different type throws and names both embeddings', () {
    const first = _EmbeddingA(1);
    PlatformEmbedding.install(first);
    expect(
      () => PlatformEmbedding.install(const _EmbeddingB()),
      throwsA(
        isStateError.having(
          (StateError error) => error.message,
          'message',
          allOf(contains('_EmbeddingA'), contains('_EmbeddingB')),
        ),
      ),
    );
    expect(EmbeddingBase.instance, same(first));
  });
}
