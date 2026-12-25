// Copyright 2014 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import 'dart:async';

import 'package:flutter/foundation.dart';
import 'package:flutter/widgets.dart';
import 'package:flutter_test/flutter_test.dart';

final class _TestEmbedding extends PlatformEmbedding {
  const _TestEmbedding();

  @override
  PlatformMenuDelegate createPlatformMenuDelegate() => _EmbeddingMenuDelegate();
}

class _EmbeddingMenuDelegate extends DefaultPlatformMenuDelegate {}

class _BindingMenuDelegate extends DefaultPlatformMenuDelegate {}

class _AppMenuDelegate extends DefaultPlatformMenuDelegate {}

class _CustomBinding extends WidgetsFlutterBinding {
  late final PlatformMenuDelegate initialDelegate;

  @override
  void initInstances() {
    super.initInstances();
    initialDelegate = platformMenuDelegate;
    platformMenuDelegate = _BindingMenuDelegate();
  }
}

void main() {
  // This must be the only test in this file, as it initializes a binding other
  // than the test binding.
  test('an embedding allows a custom binding, a custom zone, and an app override', () {
    PlatformEmbedding.install(const _TestEmbedding());

    final errors = <Object>[];
    runZonedGuarded(() {
      BindingBase.debugZoneErrorsAreFatal = true;
      final binding = _CustomBinding();
      expect(binding.initialDelegate, isA<_EmbeddingMenuDelegate>());
      expect(binding.platformMenuDelegate, isA<_BindingMenuDelegate>());

      // Throws if the binding was initialized in a different zone.
      runApp(const SizedBox());

      final appDelegate = _AppMenuDelegate();
      WidgetsBinding.instance.platformMenuDelegate = appDelegate;
      expect(WidgetsBinding.instance.platformMenuDelegate, same(appDelegate));
    }, (Object error, StackTrace stack) => errors.add(error));
    expect(errors, isEmpty);
  });
}
