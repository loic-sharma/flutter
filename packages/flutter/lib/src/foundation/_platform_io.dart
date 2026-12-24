// Copyright 2014 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import 'dart:io';

import 'assertions.dart';
import 'constants.dart';
import 'platform.dart' as platform;

export 'platform.dart' show FormFactor, RuntimePlatform, TargetPlatform;

/// The dart:io implementation of [platform.defaultTargetPlatform].
@pragma('vm:platform-const-if', !kDebugMode)
platform.TargetPlatform get defaultTargetPlatform {
  platform.TargetPlatform? result;
  if (Platform.isAndroid) {
    result = platform.TargetPlatform.android;
  } else if (Platform.isIOS) {
    result = platform.TargetPlatform.iOS;
  } else if (Platform.isFuchsia) {
    result = platform.TargetPlatform.fuchsia;
  } else if (Platform.isLinux) {
    result = platform.TargetPlatform.linux;
  } else if (Platform.isMacOS) {
    result = platform.TargetPlatform.macOS;
  } else if (Platform.isWindows) {
    result = platform.TargetPlatform.windows;
  }
  assert(() {
    if (Platform.environment.containsKey('FLUTTER_TEST')) {
      result = platform.TargetPlatform.android;
    }
    return true;
  }());
  if (kDebugMode && platform.debugDefaultTargetPlatformOverride != null) {
    result = platform.debugDefaultTargetPlatformOverride;
  }
  if (result == null) {
    throw FlutterError(
      'Unknown platform.\n'
      '${Platform.operatingSystem} was not recognized as a target platform. '
      'Consider updating the list of TargetPlatforms to include this platform.',
    );
  }
  return result!;
}

/// The dart:io implementation of [platform.defaultRuntimePlatform].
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
  platform.RuntimePlatform? testPlatform;
  assert(() {
    if (Platform.environment.containsKey('FLUTTER_TEST')) {
      testPlatform = platform.RuntimePlatform.android;
    }
    return true;
  }());
  if (testPlatform != null) {
    return testPlatform!;
  }
  final platform.RuntimePlatform? envPlatform = _runtimePlatformFromEnvironment();
  if (envPlatform != null) {
    return envPlatform;
  }
  if (Platform.isAndroid) {
    return platform.RuntimePlatform.android;
  } else if (Platform.isIOS) {
    return platform.RuntimePlatform.iOS;
  } else if (Platform.isFuchsia) {
    return platform.RuntimePlatform.fuchsia;
  } else if (Platform.isLinux) {
    return platform.RuntimePlatform.linux;
  } else if (Platform.isMacOS) {
    return platform.RuntimePlatform.macOS;
  } else if (Platform.isWindows) {
    return platform.RuntimePlatform.windows;
  }
  return platform.RuntimePlatform(Platform.operatingSystem);
}

/// The dart:io implementation of [platform.defaultFormFactor].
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
  platform.FormFactor? testFormFactor;
  assert(() {
    if (Platform.environment.containsKey('FLUTTER_TEST')) {
      testFormFactor = platform.FormFactor.mobile;
    }
    return true;
  }());
  if (testFormFactor != null) {
    return testFormFactor!;
  }
  final platform.FormFactor? envFormFactor = _formFactorFromEnvironment();
  if (envFormFactor != null) {
    return envFormFactor;
  }
  if (Platform.isLinux || Platform.isMacOS || Platform.isWindows) {
    return platform.FormFactor.desktop;
  }
  return platform.FormFactor.mobile;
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
