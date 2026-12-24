// Copyright 2014 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import 'dart:ui_web' as ui_web;

import 'constants.dart';
import 'platform.dart' as platform;

export 'platform.dart' show FormFactor, RuntimePlatform, TargetPlatform;

/// The web implementation of [platform.defaultTargetPlatform].
@pragma('vm:platform-const-if', !kDebugMode)
platform.TargetPlatform get defaultTargetPlatform {
  // To get a better guess at the targetPlatform we need to be able to reference
  // the window, but that won't be available until we fix the platforms
  // configuration for Flutter.
  if (kDebugMode && platform.debugDefaultTargetPlatformOverride != null) {
    return platform.debugDefaultTargetPlatformOverride!;
  }
  return _testPlatform ?? _browserPlatform;
}

/// The web implementation of [platform.defaultRuntimePlatform].
@pragma('vm:platform-const-if', !kDebugMode)
platform.RuntimePlatform get defaultRuntimePlatform {
  if (kDebugMode) {
    if (platform.debugDefaultRuntimePlatformOverride != null) {
      return platform.debugDefaultRuntimePlatformOverride!;
    }
    if (platform.debugDefaultTargetPlatformOverride != null) {
      return _targetPlatformToRuntimePlatform(platform.debugDefaultTargetPlatformOverride!);
    }
  }
  return _testRuntimePlatform ?? _runtimePlatformFromEnvironment() ?? _browserRuntimePlatform;
}

/// The web implementation of [platform.defaultFormFactor].
@pragma('vm:platform-const-if', !kDebugMode)
platform.FormFactor get defaultFormFactor {
  if (kDebugMode) {
    if (platform.debugDefaultFormFactorOverride != null) {
      return platform.debugDefaultFormFactorOverride!;
    }
    if (platform.debugDefaultTargetPlatformOverride != null) {
      return _targetPlatformToFormFactor(platform.debugDefaultTargetPlatformOverride!);
    }
  }
  return _testFormFactor ?? _formFactorFromEnvironment() ?? _browserFormFactor;
}

// The TargetPlatform used on Web tests, unless overridden.
//
// Respects the `ui_web.browser.debugOperatingSystemOverride` value (when set).
platform.TargetPlatform? get _testPlatform {
  platform.TargetPlatform? testPlatform;
  assert(() {
    if (ui_web.TestEnvironment.instance == const ui_web.TestEnvironment.flutterTester()) {
      // Return the overridden operatingSystem in tests, if any...
      if (ui_web.browser.debugOperatingSystemOverride != null) {
        testPlatform = _operatingSystemToTargetPlatform(ui_web.browser.operatingSystem);
      } else {
        // Fall back to `android` for tests.
        testPlatform = platform.TargetPlatform.android;
      }
    }
    return true;
  }());
  return testPlatform;
}

platform.RuntimePlatform? get _testRuntimePlatform {
  platform.RuntimePlatform? testPlatform;
  assert(() {
    if (ui_web.TestEnvironment.instance == const ui_web.TestEnvironment.flutterTester()) {
      if (ui_web.browser.debugOperatingSystemOverride != null) {
        testPlatform = _operatingSystemToRuntimePlatform(ui_web.browser.operatingSystem);
      } else {
        testPlatform = platform.RuntimePlatform.android;
      }
    }
    return true;
  }());
  return testPlatform;
}

platform.FormFactor? get _testFormFactor {
  platform.FormFactor? testFormFactor;
  assert(() {
    if (ui_web.TestEnvironment.instance == const ui_web.TestEnvironment.flutterTester()) {
      if (ui_web.browser.debugOperatingSystemOverride != null) {
        testFormFactor = _operatingSystemToFormFactor(ui_web.browser.operatingSystem);
      } else {
        testFormFactor = platform.FormFactor.mobile;
      }
    }
    return true;
  }());
  return testFormFactor;
}

// Current browser platform.
//
// The computation of `operatingSystem` is cached in the ui_web package;
// this getter may be called dozens of times per frame.
//
// _browserPlatform is lazily initialized, and cached forever.
final platform.TargetPlatform _browserPlatform = _operatingSystemToTargetPlatform(
  ui_web.browser.operatingSystem,
);

final platform.RuntimePlatform _browserRuntimePlatform = _operatingSystemToRuntimePlatform(
  ui_web.browser.operatingSystem,
);

final platform.FormFactor _browserFormFactor = _operatingSystemToFormFactor(
  ui_web.browser.operatingSystem,
);

// Converts an ui_web.OperatingSystem enum into a platform.TargetPlatform.
platform.TargetPlatform _operatingSystemToTargetPlatform(ui_web.OperatingSystem os) {
  return switch (os) {
    ui_web.OperatingSystem.android => platform.TargetPlatform.android,
    ui_web.OperatingSystem.iOs => platform.TargetPlatform.iOS,
    ui_web.OperatingSystem.linux => platform.TargetPlatform.linux,
    ui_web.OperatingSystem.macOs => platform.TargetPlatform.macOS,
    ui_web.OperatingSystem.windows => platform.TargetPlatform.windows,
    // Resolve 'unknown' OS values to `android`.
    ui_web.OperatingSystem.unknown => platform.TargetPlatform.android,
  };
}

platform.RuntimePlatform _operatingSystemToRuntimePlatform(ui_web.OperatingSystem os) {
  return switch (os) {
    ui_web.OperatingSystem.android => platform.RuntimePlatform.android,
    ui_web.OperatingSystem.iOs => platform.RuntimePlatform.iOS,
    ui_web.OperatingSystem.linux => platform.RuntimePlatform.linux,
    ui_web.OperatingSystem.macOs => platform.RuntimePlatform.macOS,
    ui_web.OperatingSystem.windows => platform.RuntimePlatform.windows,
    ui_web.OperatingSystem.unknown => platform.RuntimePlatform.android,
  };
}

platform.FormFactor _operatingSystemToFormFactor(ui_web.OperatingSystem os) {
  return switch (os) {
    ui_web.OperatingSystem.android ||
    ui_web.OperatingSystem.iOs ||
    ui_web.OperatingSystem.unknown => platform.FormFactor.mobile,
    ui_web.OperatingSystem.linux ||
    ui_web.OperatingSystem.macOs ||
    ui_web.OperatingSystem.windows => platform.FormFactor.desktop,
  };
}

platform.RuntimePlatform _targetPlatformToRuntimePlatform(platform.TargetPlatform targetPlatform) {
  return switch (targetPlatform) {
    platform.TargetPlatform.android => platform.RuntimePlatform.android,
    platform.TargetPlatform.fuchsia => platform.RuntimePlatform.fuchsia,
    platform.TargetPlatform.iOS => platform.RuntimePlatform.iOS,
    platform.TargetPlatform.linux => platform.RuntimePlatform.linux,
    platform.TargetPlatform.macOS => platform.RuntimePlatform.macOS,
    platform.TargetPlatform.windows => platform.RuntimePlatform.windows,
  };
}

platform.FormFactor _targetPlatformToFormFactor(platform.TargetPlatform targetPlatform) {
  return switch (targetPlatform) {
    platform.TargetPlatform.android ||
    platform.TargetPlatform.fuchsia ||
    platform.TargetPlatform.iOS => platform.FormFactor.mobile,
    platform.TargetPlatform.linux ||
    platform.TargetPlatform.macOS ||
    platform.TargetPlatform.windows => platform.FormFactor.desktop,
  };
}

platform.RuntimePlatform? _runtimePlatformFromEnvironment() {
  const name = String.fromEnvironment('flutter.runtime_platform');
  if (name.isEmpty) {
    return null;
  }
  const hasIsDarwin = bool.hasEnvironment('flutter.runtime_platform.is_darwin');
  const isDarwin = bool.fromEnvironment('flutter.runtime_platform.is_darwin');
  if (!hasIsDarwin) {
    switch (name) {
      case 'android':
        return platform.RuntimePlatform.android;
      case 'fuchsia':
        return platform.RuntimePlatform.fuchsia;
      case 'iOS':
        return platform.RuntimePlatform.iOS;
      case 'linux':
        return platform.RuntimePlatform.linux;
      case 'macOS':
        return platform.RuntimePlatform.macOS;
      case 'windows':
        return platform.RuntimePlatform.windows;
    }
  }
  return isDarwin
      ? const platform.RuntimePlatform(name, isDarwin: true)
      : const platform.RuntimePlatform(name);
}

platform.FormFactor? _formFactorFromEnvironment() {
  const name = String.fromEnvironment('flutter.form_factor');
  if (name.isEmpty) {
    return null;
  }
  return switch (name) {
    'mobile' => platform.FormFactor.mobile,
    'desktop' => platform.FormFactor.desktop,
    _ => const platform.FormFactor(name),
  };
}
