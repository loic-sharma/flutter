import 'dart:io';
import 'dart:typed_data';

import 'package:flutter/foundation.dart';
import 'package:flutter/gestures.dart';
import 'package:flutter/material.dart';
import 'package:flutter/rendering.dart';
import 'package:flutter/services.dart';

final String? logPath = Platform.environment['DEMO_LOG'];
void log(String s) {
  if (logPath != null) {
    File(logPath!).writeAsStringSync('$s\n', mode: FileMode.append);
  }
}

void main() {
  WidgetsFlutterBinding.ensureInitialized();
  FlutterError.onError = (FlutterErrorDetails d) => log('error ${d.exception}');
  AppLifecycleListener(onStateChange: (AppLifecycleState s) => log('lifecycle ${s.name}'));
  runApp(const MaterialApp(debugShowCheckedModeBanner: false, home: Demo()));
}

/// Forwards input to the web view in the runner.
class WebViewController extends PlatformViewController {
  WebViewController(this.viewId, this.onFocusChanged) {
    _controllers[viewId] = this;
    SystemChannels.platform_views.setMethodCallHandler((MethodCall call) async {
      if (call.method == 'viewFocused') {
        log('viewFocused ${call.arguments}');
        _controllers[call.arguments as int]?.onFocusChanged(true);
      }
    });
  }

  static final Map<int, WebViewController> _controllers = <int, WebViewController>{};
  static const BasicMessageChannel<ByteData?> _mouse = BasicMessageChannel<ByteData?>(
    'demo/mouse',
    BinaryCodec(),
  );

  @override
  final int viewId;
  final ValueChanged<bool> onFocusChanged;
  double pixelRatio = 1;
  bool failed = false;
  int _buttons = 0;

  @override
  Future<void> dispatchPointerEvent(PointerEvent event) async {
    if (event.kind != PointerDeviceKind.mouse && event.kind != PointerDeviceKind.trackpad) {
      return;
    }
    if (event is PointerDownEvent) {
      // WebView2 reports focus changes late, so don't wait for it.
      onFocusChanged(true);
    }
    if (event is PointerHoverEvent ||
        event is PointerMoveEvent ||
        event is PointerDownEvent ||
        event is PointerUpEvent) {
      _send(0x200, event);
      _setButtons(event.buttons, event);
    } else if (event is PointerCancelEvent) {
      _setButtons(0, event);
    }
  }

  // Windows sends one message per button, but Flutter only sends the new state.
  void _setButtons(int buttons, PointerEvent event) {
    for (final (int button, int down, int data) in const <(int, int, int)>[
      (kPrimaryButton, 0x201, 0),
      (kSecondaryButton, 0x204, 0),
      (kMiddleMouseButton, 0x207, 0),
      (kBackMouseButton, 0x20B, 1),
      (kForwardMouseButton, 0x20B, 2),
    ]) {
      if ((_buttons ^ buttons) & button != 0) {
        _buttons ^= button;
        _send(_buttons & button != 0 ? down : down + 1, event, data: data);
      }
    }
  }

  void scroll(PointerScrollEvent event) {
    // Flutter scrolls 100 logical pixels per wheel notch, which is 120 units.
    if (event.scrollDelta.dy != 0) {
      _send(0x20A, event, data: (-event.scrollDelta.dy * 1.2).round());
    }
    if (event.scrollDelta.dx != 0) {
      _send(0x20E, event, data: (event.scrollDelta.dx * 1.2).round());
    }
  }

  void leave() => _send(0x2A3, null);

  void _send(int kind, PointerEvent? event, {int data = 0}) {
    final HardwareKeyboard keyboard = HardwareKeyboard.instance;
    int keys =
        (_buttons & 3) |
        (_buttons & kMiddleMouseButton != 0 ? 0x10 : 0) |
        (_buttons & kBackMouseButton != 0 ? 0x20 : 0) |
        (_buttons & kForwardMouseButton != 0 ? 0x40 : 0);
    keys |= (keyboard.isShiftPressed ? 4 : 0) | (keyboard.isControlPressed ? 8 : 0);
    final Offset p = (event?.localPosition ?? Offset.zero) * pixelRatio;
    final message = ByteData(24);
    for (final (int i, int v) in <int>[
      viewId,
      kind,
      keys,
      data,
      p.dx.floor(),
      p.dy.floor(),
    ].indexed) {
      message.setInt32(i * 4, v, Endian.little);
    }
    _mouse.send(message);
  }

  void focus() {
    log('focus $viewId');
    _invoke('focus', <String, dynamic>{'id': viewId, 'direction': 0, 'focus': true});
  }

  @override
  Future<void> clearFocus() {
    log('clearFocus $viewId');
    return _invoke('focus', <String, dynamic>{'id': viewId, 'direction': 0, 'focus': false});
  }

  @override
  Future<void> dispose() {
    _controllers.remove(viewId);
    return failed ? Future<void>.value() : _invoke('dispose', <String, dynamic>{'id': viewId});
  }

  static Future<void> _invoke(String method, Map<String, dynamic> args) async {
    try {
      await SystemChannels.platform_views.invokeMethod<void>(method, args);
    } on PlatformException catch (e) {
      log('failed $method ${e.code}');
    }
  }
}

class WebView extends StatefulWidget {
  const WebView({super.key});
  @override
  State<WebView> createState() => _WebViewState();
}

class _WebViewState extends State<WebView> {
  WebViewController? _controller;
  String? _error;

  @override
  Widget build(BuildContext context) {
    if (_error != null) {
      return ColoredBox(
        color: Colors.amber.shade100,
        child: Center(child: Text('Fallback: $_error', textAlign: TextAlign.center)),
      );
    }
    _controller?.pixelRatio = MediaQuery.devicePixelRatioOf(context);
    return Focus(
      canRequestFocus: false,
      skipTraversal: true,
      onFocusChange: (bool focused) {
        if (focused) {
          _controller?.focus();
        }
      },
      child: Listener(
        onPointerSignal: (PointerSignalEvent event) {
          if (event is PointerScrollEvent) {
            // The innermost widget wins, so the page scrolls and not the list.
            GestureBinding.instance.pointerSignalResolver.register(
              event,
              (PointerSignalEvent e) => _controller?.scroll(e as PointerScrollEvent),
            );
          }
        },
        child: MouseRegion(
          onExit: (_) => _controller?.leave(),
          child: PlatformViewLink(
            viewType: 'webview',
            surfaceFactory: (_, PlatformViewController c) => PlatformViewSurface(
              controller: c,
              gestureRecognizers: <Factory<OneSequenceGestureRecognizer>>{
                Factory<OneSequenceGestureRecognizer>(EagerGestureRecognizer.new),
              },
              hitTestBehavior: PlatformViewHitTestBehavior.opaque,
            ),
            onCreatePlatformView: (PlatformViewCreationParams p) {
              final c = WebViewController(p.id, p.onFocusChanged)
                ..pixelRatio = MediaQuery.devicePixelRatioOf(context);
              _controller = c;
              SystemChannels.platform_views
                  .invokeMethod<void>('create', <String, dynamic>{
                    'id': p.id,
                    'viewType': 'webview',
                  })
                  .then(
                    (_) => p.onPlatformViewCreated(p.id),
                    onError: (Object e) {
                      log('create failed: $e');
                      c.failed = true;
                      if (mounted) {
                        setState(
                          () => _error = e is PlatformException ? '${e.code}: ${e.message}' : '$e',
                        );
                      }
                    },
                  );
              return c;
            },
          ),
        ),
      ),
    );
  }
}

class Demo extends StatefulWidget {
  const Demo({super.key});
  @override
  State<Demo> createState() => _DemoState();
}

class _DemoState extends State<Demo> {
  final TextEditingController _text = TextEditingController();
  final FocusNode _textFocus = FocusNode();
  final ScrollController _scroll = ScrollController();
  bool _large = false, _second = false, _shown = true;

  @override
  void initState() {
    super.initState();
    _text.addListener(() => log('text ${_text.text}'));
    _textFocus.addListener(() => log('textfocus ${_textFocus.hasFocus}'));
    _scroll.addListener(() => log('list ${_scroll.offset.round()}'));
  }

  void _dialog() {
    log('dialog open');
    showDialog<void>(
      context: context,
      barrierColor: Colors.black26,
      builder: (BuildContext context) => AlertDialog(
        title: const Text('Flutter dialog'),
        content: const SizedBox(
          width: 300,
          height: 80,
          child: Text('This is above the web page. Clicks here must not reach the page.'),
        ),
        actions: <Widget>[
          TextButton(
            onPressed: () {
              log('dialog close');
              Navigator.pop(context);
            },
            child: const Text('Close'),
          ),
        ],
      ),
    );
  }

  @override
  Widget build(BuildContext context) => Scaffold(
    body: Column(
      children: <Widget>[
        SizedBox(
          height: 60,
          child: Row(
            children: <Widget>[
              const SizedBox(width: 10),
              SizedBox(
                width: 200,
                child: TextField(
                  controller: _text,
                  focusNode: _textFocus,
                  decoration: const InputDecoration(hintText: 'Flutter text field', isDense: true),
                ),
              ),
              SizedBox(
                width: 100,
                child: TextButton(onPressed: _dialog, child: const Text('Dialog')),
              ),
              SizedBox(
                width: 100,
                child: TextButton(
                  onPressed: () => setState(() => _large = !_large),
                  child: const Text('Resize'),
                ),
              ),
              SizedBox(
                width: 100,
                child: TextButton(
                  onPressed: () => setState(() => _second = !_second),
                  child: const Text('Second'),
                ),
              ),
              SizedBox(
                width: 100,
                child: TextButton(
                  onPressed: () => setState(() => _shown = !_shown),
                  child: const Text('Remove'),
                ),
              ),
            ],
          ),
        ),
        Expanded(
          child: ListView(
            controller: _scroll,
            cacheExtent: 3000,
            children: <Widget>[
              const SizedBox(
                height: 60,
                child: Center(child: Text('Scroll here to move the list')),
              ),
              if (_shown)
                Align(
                  key: const ValueKey<String>('first'),
                  alignment: Alignment.topLeft,
                  child: Padding(
                    padding: const EdgeInsets.only(left: 40),
                    child: SizedBox(
                      width: _large ? 620 : 500,
                      height: _large ? 420 : 300,
                      child: const WebView(key: ValueKey<int>(1)),
                    ),
                  ),
                ),
              const SizedBox(height: 60, child: Center(child: Text('Between'))),
              if (_second)
                const Align(
                  key: ValueKey<String>('second'),
                  alignment: Alignment.topLeft,
                  child: Padding(
                    padding: EdgeInsets.only(left: 40),
                    child: SizedBox(width: 500, height: 300, child: WebView(key: ValueKey<int>(2))),
                  ),
                ),
              for (int i = 0; i < 20; i++)
                SizedBox(height: 60, child: Center(child: Text('Row $i'))),
            ],
          ),
        ),
      ],
    ),
  );
}
