// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import 'dart:async';
import 'dart:convert';
import 'dart:ffi' as ffi;
import 'dart:io' as io;
import 'dart:typed_data' show ByteData, Endian, Float64List, Int32List, Uint8List;
import 'dart:ui' as ui;

// Signals a waiting latch in the native test.
@ffi.Native<ffi.Void Function()>(symbol: 'Signal')
external void signal();

// Signals a waiting latch in the native test, passing a boolean value.
@ffi.Native<ffi.Void Function(ffi.Bool)>(symbol: 'SignalBoolValue')
external void signalBoolValue(bool value);

// Signals a waiting latch in the native test, passing a string value.
@ffi.Native<ffi.Void Function(ffi.Handle)>(symbol: 'SignalStringValue')
external void signalStringValue(String value);

// Signals a waiting latch in the native test, which returns a value to the fixture.
@ffi.Native<ffi.Bool Function()>(symbol: 'SignalBoolReturn')
external bool signalBoolReturn();

// Notify the native test that the first frame has been scheduled.
@ffi.Native<ffi.Void Function()>(symbol: 'NotifyFirstFrameScheduled')
external void notifyFirstFrameScheduled();

void main() {}

@pragma('vm:entry-point')
void hiPlatformChannels() {
  ui.channelBuffers.setListener('hi', (
    ByteData? data,
    ui.PlatformMessageResponseCallback callback,
  ) async {
    ui.PlatformDispatcher.instance.sendPlatformMessage('hi', data, (ByteData? reply) {
      ui.PlatformDispatcher.instance.sendPlatformMessage('hi', reply, (ByteData? reply) {});
    });
    callback(data);
  });
}

/// Returns a future that completes when
/// `PlatformDispatcher.instance.onSemanticsEnabledChanged` fires.
Future<void> get semanticsChanged {
  final semanticsChanged = Completer<void>();
  ui.PlatformDispatcher.instance.onSemanticsEnabledChanged = semanticsChanged.complete;
  return semanticsChanged.future;
}

@pragma('vm:entry-point')
Future<void> sendAccessibilityAnnouncement() async {
  // Wait until semantics are enabled.
  if (!ui.PlatformDispatcher.instance.semanticsEnabled) {
    await semanticsChanged;
  }

  // Standard message codec magic number identifiers.
  // See: https://github.com/flutter/flutter/blob/ee94fe262b63b0761e8e1f889ae52322fef068d2/packages/flutter/lib/src/services/message_codecs.dart#L262
  const valueMap = 13, valueString = 7, valueInt64 = 4;

  // Corresponds to: {"type": "announce", "data": {"viewId": 0, "message": "hello"}}
  // See: https://github.com/flutter/flutter/blob/b781da9b5822de1461a769c3b245075359f5464d/packages/flutter/lib/src/semantics/semantics_event.dart#L86
  final data = Uint8List.fromList([
    // Map with 2 entries
    valueMap, 2,
    // Map key: "type"
    valueString, 'type'.length, ...'type'.codeUnits,
    // Map value: "announce"
    valueString, 'announce'.length, ...'announce'.codeUnits,
    // Map key: "data"
    valueString, 'data'.length, ...'data'.codeUnits,
    // Map value: map with 2 entries
    valueMap, 2,
    // Map key: "viewId"
    valueString, 'viewId'.length, ...'viewId'.codeUnits,
    // Map value: 0
    valueInt64, 0, 0, 0, 0, 0, 0, 0, 0,
    // Map key: "message"
    valueString, 'message'.length, ...'message'.codeUnits,
    // Map value: "hello"
    valueString, 'hello'.length, ...'hello'.codeUnits,
  ]);
  final ByteData byteData = data.buffer.asByteData();

  ui.PlatformDispatcher.instance.sendPlatformMessage(
    'flutter/accessibility',
    byteData,
    (ByteData? _) => signal(),
  );
}

@pragma('vm:entry-point')
Future<void> sendAccessibilityTooltipEvent() async {
  // Wait until semantics are enabled.
  if (!ui.PlatformDispatcher.instance.semanticsEnabled) {
    await semanticsChanged;
  }

  // Standard message codec magic number identifiers.
  // See: https://github.com/flutter/flutter/blob/ee94fe262b63b0761e8e1f889ae52322fef068d2/packages/flutter/lib/src/services/message_codecs.dart#L262
  const valueMap = 13, valueString = 7;

  // Corresponds to: {"type": "tooltip", "data": {"message": "hello"}}
  // See: https://github.com/flutter/flutter/blob/b781da9b5822de1461a769c3b245075359f5464d/packages/flutter/lib/src/semantics/semantics_event.dart#L120
  final data = Uint8List.fromList([
    // Map with 2 entries
    valueMap, 2,
    // Map key: "type"
    valueString, 'type'.length, ...'type'.codeUnits,
    // Map value: "tooltip"
    valueString, 'tooltip'.length, ...'tooltip'.codeUnits,
    // Map key: "data"
    valueString, 'data'.length, ...'data'.codeUnits,
    // Map value: map with 1 entry
    valueMap, 1,
    // Map key: "message"
    valueString, 'message'.length, ...'message'.codeUnits,
    // Map value: "hello"
    valueString, 'hello'.length, ...'hello'.codeUnits,
  ]);
  final ByteData byteData = data.buffer.asByteData();

  ui.PlatformDispatcher.instance.sendPlatformMessage(
    'flutter/accessibility',
    byteData,
    (ByteData? _) => signal(),
  );
}

@pragma('vm:entry-point')
Future<void> exitTestExit() async {
  final closed = Completer<ByteData?>();
  ui.channelBuffers.setListener('flutter/platform', (
    ByteData? data,
    ui.PlatformMessageResponseCallback callback,
  ) async {
    final String jsonString = json.encode(<Map<String, String>>[
      {'response': 'exit'},
    ]);
    final responseData = ByteData.sublistView(utf8.encode(jsonString));
    callback(responseData);
    closed.complete(data);
  });
  await closed.future;
}

@pragma('vm:entry-point')
Future<void> exitTestCancel() async {
  final closed = Completer<ByteData?>();
  ui.channelBuffers.setListener('flutter/platform', (
    ByteData? data,
    ui.PlatformMessageResponseCallback callback,
  ) async {
    final String jsonString = json.encode(<Map<String, String>>[
      {'response': 'cancel'},
    ]);
    final responseData = ByteData.sublistView(utf8.encode(jsonString));
    callback(responseData);
    closed.complete(data);
  });
  await closed.future;

  // Because the request was canceled, the below shall execute.
  final exited = Completer<ByteData?>();
  final String jsonString = json.encode(<String, dynamic>{
    'method': 'System.exitApplication',
    'args': <String, dynamic>{'type': 'required', 'exitCode': 0},
  });
  ui.PlatformDispatcher.instance.sendPlatformMessage(
    'flutter/platform',
    ByteData.sublistView(utf8.encode(jsonString)),
    (ByteData? reply) {
      exited.complete(reply);
    },
  );
  await exited.future;
}

@pragma('vm:entry-point')
Future<void> enableLifecycleTest() async {
  final finished = Completer<ByteData?>();
  ui.channelBuffers.setListener('flutter/lifecycle', (
    ByteData? data,
    ui.PlatformMessageResponseCallback callback,
  ) async {
    if (data != null) {
      ui.PlatformDispatcher.instance.sendPlatformMessage('flutter/unittest', data, (
        ByteData? reply,
      ) {
        finished.complete();
      });
    }
  });
  await finished.future;
}

@pragma('vm:entry-point')
Future<void> enableLifecycleToFrom() async {
  ui.channelBuffers.setListener('flutter/lifecycle', (
    ByteData? data,
    ui.PlatformMessageResponseCallback callback,
  ) async {
    if (data != null) {
      ui.PlatformDispatcher.instance.sendPlatformMessage(
        'flutter/unittest',
        data,
        (ByteData? reply) {},
      );
    }
  });
  final enabledLifecycle = Completer<ByteData?>();
  ui.PlatformDispatcher.instance.sendPlatformMessage(
    'flutter/platform',
    ByteData.sublistView(utf8.encode('{"method":"System.initializationComplete"}')),
    (ByteData? data) {
      enabledLifecycle.complete(data);
    },
  );
}

@pragma('vm:entry-point')
Future<void> sendCreatePlatformViewMethod() async {
  // The platform view method channel uses the standard method codec.
  // See https://github.com/flutter/flutter/blob/master/packages/flutter/lib/src/services/message_codecs.dart#L262
  // for the implementation of the encoding and magic number identifiers.
  const valueString = 7;
  const valueMap = 13;
  const valueInt32 = 3;
  const method = 'create';
  const typeKey = 'viewType';
  const typeValue = 'type';
  const idKey = 'id';
  final data = <int>[
    // Method name
    valueString, method.length, ...utf8.encode(method),
    // Method arguments: {'type': 'type':, 'id': 0}
    valueMap, 2,
    valueString, typeKey.length, ...utf8.encode(typeKey),
    valueString, typeValue.length, ...utf8.encode(typeValue),
    valueString, idKey.length, ...utf8.encode(idKey),
    valueInt32, 0, 0, 0, 0,
  ];

  final completed = Completer<ByteData?>();
  final bytes = ByteData.sublistView(Uint8List.fromList(data));
  ui.PlatformDispatcher.instance.sendPlatformMessage('flutter/platform_views', bytes, (
    ByteData? response,
  ) {
    completed.complete(response);
  });
  await completed.future;
}

@pragma('vm:entry-point')
Future<void> sendGetKeyboardState() async {
  // The keyboard method channel uses the standard method codec.
  // See https://github.com/flutter/flutter/blob/master/packages/flutter/lib/src/services/message_codecs.dart#L262
  // for the implementation of the encoding and magic number identifiers.
  const valueNull = 0;
  const valueString = 7;
  const valueMap = 13;

  const method = 'getKeyboardState';
  final data = <int>[
    // Method name
    valueString, method.length, ...utf8.encode(method),
    // Method arguments: null
    valueNull, 2,
  ];

  final completer = Completer<void>();
  final bytes = ByteData.sublistView(Uint8List.fromList(data));
  ui.PlatformDispatcher.instance.sendPlatformMessage('flutter/keyboard', bytes, (
    ByteData? response,
  ) {
    // For magic numbers for decoding a reply envelope, see:
    // https://github.com/flutter/flutter/blob/67271f69f7f88a4edba6d8023099e3bd27a072d2/packages/flutter/lib/src/services/message_codecs.dart#L577-L587
    const replyEnvelopeSuccess = 0;

    // Ensure the response is a success containing a map of keyboard states.
    if (response == null) {
      signalStringValue('Unexpected null response');
    } else if (response.lengthInBytes < 2) {
      signalStringValue('Unexpected response length of ${response.lengthInBytes} bytes');
    } else if (response.getUint8(0) != replyEnvelopeSuccess) {
      signalStringValue('Unexpected response envelope status: ${response.getUint8(0)}');
    } else if (response.getUint8(1) != valueMap) {
      signalStringValue('Unexpected response value magic number: ${response.getUint8(1)}');
    } else {
      signalStringValue('Success');
    }
    completer.complete();
  });
  await completer.future;
}

@pragma('vm:entry-point')
void customEntrypoint() {}

@pragma('vm:entry-point')
void verifyNativeFunction() {
  signal();
}

@pragma('vm:entry-point')
void verifyNativeFunctionWithParameters() {
  signalBoolValue(true);
}

@pragma('vm:entry-point')
void verifyNativeFunctionWithReturn() {
  final bool value = signalBoolReturn();
  signalBoolValue(value);
}

@pragma('vm:entry-point')
void readPlatformExecutable() {
  signalStringValue(io.Platform.executable);
}

@pragma('vm:entry-point')
void drawHelloWorld() {
  ui.PlatformDispatcher.instance.onBeginFrame = (Duration duration) {
    final paragraphBuilder = ui.ParagraphBuilder(ui.ParagraphStyle())..addText('Hello world');
    final ui.Paragraph paragraph = paragraphBuilder.build();

    paragraph.layout(const ui.ParagraphConstraints(width: 800.0));

    final recorder = ui.PictureRecorder();
    final canvas = ui.Canvas(recorder);

    canvas.drawParagraph(paragraph, ui.Offset.zero);

    final ui.Picture picture = recorder.endRecording();
    final sceneBuilder = ui.SceneBuilder()
      ..addPicture(ui.Offset.zero, picture)
      ..pop();

    ui.PlatformDispatcher.instance.implicitView?.render(sceneBuilder.build());
  };

  ui.PlatformDispatcher.instance.scheduleFrame();
  notifyFirstFrameScheduled();
}

ui.Picture _createColoredBox(ui.Color color, ui.Size size) {
  final paint = ui.Paint();
  paint.color = color;
  final baseRecorder = ui.PictureRecorder();
  final canvas = ui.Canvas(baseRecorder);
  canvas.drawRect(ui.Rect.fromLTRB(0.0, 0.0, size.width, size.height), paint);
  return baseRecorder.endRecording();
}

@pragma('vm:entry-point')
void renderImplicitView() {
  ui.PlatformDispatcher.instance.onBeginFrame = (Duration duration) {
    const size = ui.Size(800.0, 600.0);
    const red = ui.Color.fromARGB(127, 255, 0, 0);

    final builder = ui.SceneBuilder();

    builder.pushOffset(0.0, 0.0);

    builder.addPicture(ui.Offset.zero, _createColoredBox(red, size));

    builder.pop();

    ui.PlatformDispatcher.instance.implicitView?.render(builder.build());
  };
  ui.PlatformDispatcher.instance.scheduleFrame();
}

@pragma('vm:entry-point')
void signalViewIds() {
  final Iterable<ui.FlutterView> views = ui.PlatformDispatcher.instance.views;
  final List<int> viewIds = views.map((ui.FlutterView view) => view.viewId).toList();

  viewIds.sort();

  signalStringValue('View IDs: [${viewIds.join(', ')}]');
}

@pragma('vm:entry-point')
void onMetricsChangedSignalViewIds() {
  ui.PlatformDispatcher.instance.onMetricsChanged = () {
    signalViewIds();
  };

  signal();
}

@pragma('vm:entry-point')
void mergedUIThread() {
  signal();
}

@ffi.Native<ffi.Void Function(ffi.Handle)>(symbol: 'NotifyEngineId')
external void notifyEngineId(int? handle);

@pragma('vm:entry-point')
void testEngineId() {
  notifyEngineId(ui.PlatformDispatcher.instance.engineId);
}

@pragma('vm:entry-point')
void testWindowController() {
  signal();
}

@pragma('vm:entry-point')
Future<void> sendSemanticsTreeInfo() async {
  // Wait until semantics are enabled.
  if (!ui.PlatformDispatcher.instance.semanticsEnabled) {
    await semanticsChanged;
  }

  final Iterable<ui.FlutterView> views = ui.PlatformDispatcher.instance.views;
  final ui.FlutterView view1 = views.firstWhere(
    (ui.FlutterView view) => view != ui.PlatformDispatcher.instance.implicitView,
  );
  final ui.FlutterView view2 = views.firstWhere(
    (ui.FlutterView view) => view != view1 && view != ui.PlatformDispatcher.instance.implicitView,
  );

  ui.SemanticsUpdate createSemanticsUpdate(int nodeId) {
    final builder = ui.SemanticsUpdateBuilder();
    final transform = Float64List(16);
    final hitTestTransform = Float64List(16);
    final childrenInTraversalOrder = Int32List(0);
    final childrenInHitTestOrder = Int32List(0);
    final additionalActions = Int32List(0);
    // Identity matrix 4x4.
    transform[0] = 1;
    transform[5] = 1;
    transform[10] = 1;
    builder.updateNode(
      id: nodeId,
      flags: ui.SemanticsFlags.none,
      actions: 0,
      maxValueLength: 0,
      currentValueLength: 0,
      textSelectionBase: -1,
      textSelectionExtent: -1,
      platformViewId: -1,
      scrollChildren: 0,
      scrollIndex: 0,
      traversalParent: -1,
      scrollPosition: 0,
      scrollExtentMax: 0,
      scrollExtentMin: 0,
      rect: const ui.Rect.fromLTRB(0, 0, 10, 10),
      identifier: 'identifier',
      label: 'label',
      labelAttributes: const <ui.StringAttribute>[],
      value: 'value',
      valueAttributes: const <ui.StringAttribute>[],
      increasedValue: 'increasedValue',
      increasedValueAttributes: const <ui.StringAttribute>[],
      decreasedValue: 'decreasedValue',
      decreasedValueAttributes: const <ui.StringAttribute>[],
      hint: 'hint',
      hintAttributes: const <ui.StringAttribute>[],
      tooltip: 'tooltip',
      textDirection: ui.TextDirection.ltr,
      transform: transform,
      hitTestTransform: hitTestTransform,
      childrenInTraversalOrder: childrenInTraversalOrder,
      childrenInHitTestOrder: childrenInHitTestOrder,
      additionalActions: additionalActions,
      role: ui.SemanticsRole.tab,
      controlsNodes: null,
      inputType: ui.SemanticsInputType.none,
      locale: null,
      minValue: '0',
      maxValue: '0',
    );
    return builder.build();
  }

  ui.PlatformDispatcher.instance.setSemanticsTreeEnabled(true);
  view1.updateSemantics(createSemanticsUpdate(view1.viewId + 1));
  view2.updateSemantics(createSemanticsUpdate(view2.viewId + 1));
  signal();
}

@pragma('vm:entry-point')
Future<void> sendSemanticsTree() async {
  // Wait until semantics are enabled.
  if (!ui.PlatformDispatcher.instance.semanticsEnabled) {
    await semanticsChanged;
  }

  final Iterable<ui.FlutterView> views = ui.PlatformDispatcher.instance.views;
  final ui.FlutterView view1 = views.first;

  ui.SemanticsUpdate createSemanticsUpdate(int nodeId) {
    final builder = ui.SemanticsUpdateBuilder();
    final transform = Float64List(16);
    final hitTestTransform = Float64List(16);
    final childrenInTraversalOrder = Int32List(0);
    final childrenInHitTestOrder = Int32List(0);
    final additionalActions = Int32List(0);
    // Identity matrix 4x4.
    transform[0] = 1;
    transform[5] = 1;
    transform[10] = 1;
    builder.updateNode(
      id: nodeId,
      flags: ui.SemanticsFlags.none,
      actions: 0,
      maxValueLength: 0,
      currentValueLength: 0,
      textSelectionBase: -1,
      textSelectionExtent: -1,
      platformViewId: -1,
      scrollChildren: 0,
      scrollIndex: 0,
      traversalParent: -1,
      scrollPosition: 0,
      scrollExtentMax: 0,
      scrollExtentMin: 0,
      rect: const ui.Rect.fromLTRB(0, 0, 10, 10),
      identifier: 'identifier',
      label: 'label',
      labelAttributes: const <ui.StringAttribute>[],
      value: 'value',
      valueAttributes: const <ui.StringAttribute>[],
      increasedValue: 'increasedValue',
      increasedValueAttributes: const <ui.StringAttribute>[],
      decreasedValue: 'decreasedValue',
      decreasedValueAttributes: const <ui.StringAttribute>[],
      hint: 'hint',
      hintAttributes: const <ui.StringAttribute>[],
      tooltip: 'tooltip',
      textDirection: ui.TextDirection.ltr,
      transform: transform,
      hitTestTransform: hitTestTransform,
      childrenInTraversalOrder: childrenInTraversalOrder,
      childrenInHitTestOrder: childrenInHitTestOrder,
      additionalActions: additionalActions,
      role: ui.SemanticsRole.tab,
      controlsNodes: null,
      inputType: ui.SemanticsInputType.none,
      locale: null,
      minValue: '0',
      maxValue: '0',
    );
    return builder.build();
  }

  ui.PlatformDispatcher.instance.setSemanticsTreeEnabled(true);
  view1.updateSemantics(createSemanticsUpdate(view1.viewId + 1));
  signal();
}

int? _readStandardInt(ByteData data, int offset, List<int> nextOffset) {
  if (offset >= data.lengthInBytes) {
    return null;
  }
  final int magic = data.getUint8(offset);
  if (magic == 3 && offset + 5 <= data.lengthInBytes) {
    nextOffset[0] = offset + 5;
    return data.getInt32(offset + 1, Endian.host);
  }
  if (magic == 4 && offset + 9 <= data.lengthInBytes) {
    nextOffset[0] = offset + 9;
    return data.getInt64(offset + 1, Endian.host);
  }
  return null;
}

ByteData _encodeStandardMethodCall(String method, Map<String, Object>? mapArgs) {
  const valueNull = 0;
  const valueInt32 = 3;
  const valueString = 7;
  const valueMap = 13;

  final List<int> methodBytes = utf8.encode(method);
  final bytes = <int>[valueString, methodBytes.length, ...methodBytes];
  if (mapArgs == null) {
    bytes.add(valueNull);
  } else {
    bytes.add(valueMap);
    bytes.add(mapArgs.length);
    for (final MapEntry<String, Object> entry in mapArgs.entries) {
      final List<int> keyBytes = utf8.encode(entry.key);
      bytes.add(valueString);
      bytes.add(keyBytes.length);
      bytes.addAll(keyBytes);
      final Object value = entry.value;
      if (value is String) {
        final List<int> valBytes = utf8.encode(value);
        bytes.add(valueString);
        bytes.add(valBytes.length);
        bytes.addAll(valBytes);
      } else if (value is int) {
        final intBuf = ByteData(4)..setInt32(0, value, Endian.host);
        bytes.add(valueInt32);
        bytes.addAll(intBuf.buffer.asUint8List());
      }
    }
  }
  return ByteData.sublistView(Uint8List.fromList(bytes));
}

Future<ByteData?> _sendPlatformMessageFuture(String channel, ByteData? data) {
  final completer = Completer<ByteData?>();
  ui.PlatformDispatcher.instance.sendPlatformMessage(
    channel,
    data,
    (ByteData? response) => completer.complete(response),
  );
  return completer.future;
}

@pragma('vm:entry-point')
void conformanceInputChannelHarness() {
  ui.PlatformDispatcher.instance.onKeyData = (ui.KeyData data) => false;

  ui.channelBuffers.setListener('flutter/keyevent', (
    ByteData? data,
    ui.PlatformMessageResponseCallback callback,
  ) async {
    final String payload = data == null
        ? ''
        : utf8.decode(data.buffer.asUint8List(data.offsetInBytes, data.lengthInBytes));
    signalStringValue('keyevent:$payload');
    callback(ByteData.sublistView(utf8.encode('{"handled":false}')));
  });

  ui.channelBuffers.setListener('flutter/textinput', (
    ByteData? data,
    ui.PlatformMessageResponseCallback callback,
  ) async {
    final String payload = data == null
        ? ''
        : utf8.decode(data.buffer.asUint8List(data.offsetInBytes, data.lengthInBytes));
    signalStringValue('textinput:$payload');
    callback(ByteData.sublistView(utf8.encode('[null]')));
  });

  ui.channelBuffers.setListener('flutter/unittest', (
    ByteData? data,
    ui.PlatformMessageResponseCallback callback,
  ) async {
    final String command = data == null
        ? ''
        : utf8.decode(data.buffer.asUint8List(data.offsetInBytes, data.lengthInBytes));
    callback(null);

    if (command == 'activateSystemCursor') {
      final ByteData? reply = await _sendPlatformMessageFuture(
        'flutter/mousecursor',
        _encodeStandardMethodCall('activateSystemCursor', <String, Object>{
          'device': 0,
          'kind': 'click',
        }),
      );
      if (reply != null &&
          reply.lengthInBytes >= 2 &&
          reply.getUint8(0) == 0 &&
          reply.getUint8(1) == 0) {
        signalStringValue('cursor:ok');
      } else {
        signalStringValue('cursor:unexpected');
      }
    } else if (command == 'activateSystemCursorMissingKind') {
      final ByteData? reply = await _sendPlatformMessageFuture(
        'flutter/mousecursor',
        _encodeStandardMethodCall('activateSystemCursor', <String, Object>{}),
      );
      if (reply != null && reply.lengthInBytes >= 2 && reply.getUint8(0) == 1) {
        signalStringValue('cursor_err:ok');
      } else {
        signalStringValue('cursor_err:unexpected');
      }
    } else if (command == 'getKeyboardState') {
      final ByteData? reply = await _sendPlatformMessageFuture(
        'flutter/keyboard',
        _encodeStandardMethodCall('getKeyboardState', null),
      );
      if (reply == null ||
          reply.lengthInBytes < 3 ||
          reply.getUint8(0) != 0 ||
          reply.getUint8(1) != 13) {
        signalStringValue('kbd:unexpected');
        return;
      }
      final int count = reply.getUint8(2);
      var offset = 3;
      final nextOffset = <int>[offset];
      var hasA = false;
      for (var i = 0; i < count; i++) {
        final int? phys = _readStandardInt(reply, offset, nextOffset);
        if (phys == null) {
          signalStringValue('kbd:decode_key_error');
          return;
        }
        offset = nextOffset[0];
        final int? log = _readStandardInt(reply, offset, nextOffset);
        if (log == null) {
          signalStringValue('kbd:decode_val_error');
          return;
        }
        offset = nextOffset[0];
        if (phys == 0x70004 && log == 0x61) {
          hasA = true;
        }
      }
      signalStringValue('kbd:hasA=$hasA');
    } else if (command == 'setTextInputClient') {
      final String setClientJson = json.encode(<String, Object?>{
        'method': 'TextInput.setClient',
        'args': <Object?>[
          1,
          <String, Object?>{
            'viewId': 0,
            'inputAction': 'TextInputAction.done',
            'inputType': <String, Object?>{'name': 'TextInputType.text'},
          },
        ],
      });
      final ByteData? setReply = await _sendPlatformMessageFuture(
        'flutter/textinput',
        ByteData.sublistView(utf8.encode(setClientJson)),
      );
      final String showJson = json.encode(<String, Object?>{
        'method': 'TextInput.show',
        'args': null,
      });
      final ByteData? showReply = await _sendPlatformMessageFuture(
        'flutter/textinput',
        ByteData.sublistView(utf8.encode(showJson)),
      );
      final String setStr = setReply == null
          ? ''
          : utf8.decode(
              setReply.buffer.asUint8List(setReply.offsetInBytes, setReply.lengthInBytes),
            );
      final String showStr = showReply == null
          ? ''
          : utf8.decode(
              showReply.buffer.asUint8List(showReply.offsetInBytes, showReply.lengthInBytes),
            );
      if (setStr == '[null]' && showStr == '[null]') {
        signalStringValue('textinput_ready');
      } else {
        signalStringValue('textinput_err:$setStr|$showStr');
      }
    } else if (command == 'clearTextInputClient') {
      final String clearJson = json.encode(<String, Object?>{
        'method': 'TextInput.clearClient',
        'args': <Object?>[1],
      });
      await _sendPlatformMessageFuture(
        'flutter/textinput',
        ByteData.sublistView(utf8.encode(clearJson)),
      );
      signalStringValue('textinput_cleared');
    }
  });

  signal();
}

@pragma('vm:entry-point')
void conformancePlatformViewCreate() {
  ui.channelBuffers.setListener('flutter/unittest', (
    ByteData? data,
    ui.PlatformMessageResponseCallback callback,
  ) async {
    callback(null);
    final ByteData? okReply = await _sendPlatformMessageFuture(
      'flutter/platform_views',
      _encodeStandardMethodCall('create', <String, Object>{'viewType': 'type', 'id': 0}),
    );
    if (okReply == null ||
        okReply.lengthInBytes < 2 ||
        okReply.getUint8(0) != 0 ||
        okReply.getUint8(1) != 0) {
      signalStringValue('create_ok_failed');
      return;
    }

    final ByteData? errReply = await _sendPlatformMessageFuture(
      'flutter/platform_views',
      _encodeStandardMethodCall('create', <String, Object>{'id': 1}),
    );
    if (errReply == null || errReply.lengthInBytes < 2 || errReply.getUint8(0) != 1) {
      signalStringValue('create_err_failed');
      return;
    }

    signalStringValue('ok');
  });

  signal();
}
