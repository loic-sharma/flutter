// Copyright 2014 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import 'package:flutter_tools_core/flutter_tools_core.dart' hide BuildMode;

import '../build_info.dart';
import '../convert.dart';

/// The build define that holds the JSON-encoded out-of-tree [ExtensionPlatform]s
/// that the application depends on.
///
/// The tool gets these from the tool extensions. Users cannot set it. It is
/// absent if there are none.
const kInstalledPlatforms = 'InstalledPlatforms';

/// Returns the out-of-tree platforms that the application depends on.
///
/// At most one of these is active, see [kRuntimePlatformDefine].
List<ExtensionPlatform> installedPlatformsFromDefines(Map<String, String> defines) =>
    switch (defines[kInstalledPlatforms]) {
      null => const <ExtensionPlatform>[],
      final String encoded => <ExtensionPlatform>[
        for (final Object? platform in json.decode(encoded) as List<Object?>)
          ExtensionPlatform.fromJson(platform! as Map<String, Object?>),
      ],
    };

/// Returns a copy of [defines] with the [installed] out-of-tree platforms, in
/// which [active] is the active one.
Map<String, String> addPlatformsToDefines(
  Map<String, String> defines, {
  required ExtensionPlatform? active,
  required List<ExtensionPlatform> installed,
}) => <String, String>{
  ...defines,
  if (active != null)
    kDartDefines: encodeDartDefines(
      addPlatformToDartDefines(decodeDartDefines(defines, kDartDefines), active),
    ),
  if (installed.isNotEmpty)
    kInstalledPlatforms: json.encode(<Object?>[
      for (final ExtensionPlatform platform in installed) platform.toMap(),
    ]),
};

/// Returns a copy of [dartDefines] in which [kRuntimePlatformDefine] is set to
/// [platform].
List<String> addPlatformToDartDefines(List<String> dartDefines, ExtensionPlatform platform) =>
    <String>[
      ...dartDefines.where((String define) => !define.startsWith('$kRuntimePlatformDefine=')),
      '$kRuntimePlatformDefine=${platform.runtimePlatform}',
    ];
