import 'dart:io';
import 'dart:math' as math;
import 'dart:ui' as ui;

import 'package:flutter/foundation.dart';
import 'package:flutter/gestures.dart';
import 'package:flutter/material.dart';
import 'package:flutter/rendering.dart';
import 'package:flutter/scheduler.dart';
import 'package:flutter/services.dart';

// Scrolls a platform view. The blue bar is in the Flutter layer below it and
// the green bar is in the Flutter layer above it. All three have the same top,
// so any difference between them on screen is a synchronization error.
final int load = int.parse(Platform.environment['SYNC_LOAD'] ?? '0');
final bool manual = Platform.environment['SYNC_MANUAL'] == '1';
// Shows the engine's solid color placeholder instead of WebView2.
final bool solid = Platform.environment['SYNC_SOLID'] == '1';
final String? perfLog = Platform.environment['PERF_LOG'];
final int churn = int.parse(Platform.environment['WV_CHURN'] ?? '0');

void main() {
  FlutterError.onError = (FlutterErrorDetails d) => stderr.writeln(
    "Exception: ${d.exception}\n${d.stack.toString().split("\n").take(12).join("\n")}",
  );
  WidgetsFlutterBinding.ensureInitialized();
  if (perfLog != null) {
    SchedulerBinding.instance.addTimingsCallback((List<ui.FrameTiming> timings) {
      File(perfLog!).writeAsStringSync(
        timings
            .map(
              (ui.FrameTiming t) =>
                  '${t.timestampInMicroseconds(ui.FramePhase.rasterFinish)} ${t.buildDuration.inMicroseconds} ${t.rasterDuration.inMicroseconds}\n',
            )
            .join(),
        mode: FileMode.append,
      );
    });
  }
  runApp(const Demo());
}

class _Controller extends PlatformViewController {
  _Controller(this.viewId);
  @override
  final int viewId;
  @override
  Future<void> clearFocus() async {}
  @override
  Future<void> dispatchPointerEvent(PointerEvent event) async {}
  @override
  Future<void> dispose() async => solid
      ? null
      : SystemChannels.platform_views.invokeMethod<void>('dispose', <String, dynamic>{
          'id': viewId,
        });
}

class Demo extends StatefulWidget {
  const Demo({super.key});
  @override
  State<Demo> createState() => _DemoState();
}

class _DemoState extends State<Demo> with SingleTickerProviderStateMixin {
  final ScrollController _scroll = ScrollController();
  bool _shown = true;
  late final Ticker _ticker = createTicker(_tick);

  @override
  void initState() {
    super.initState();
    if (churn > 0) {
      Stream<void>.periodic(Duration(milliseconds: churn))
          .take(20)
          .forEach((_) => setState(() => _shown = !_shown));
    }
    if (!manual) {
      WidgetsBinding.instance.addPostFrameCallback((_) => _ticker.start());
    }
  }

  void _tick(Duration t) {
    if (!_scroll.hasClients) {
      return;
    }
    final double dpr = MediaQueryData.fromView(View.of(context)).devicePixelRatio;
    final double y = 250 + 180 * math.sin(t.inMicroseconds / 1e6 * 5);
    _scroll.jumpTo((y * dpr).roundToDouble() / dpr);
  }

  @override
  void dispose() {
    _ticker.dispose();
    _scroll.dispose();
    super.dispose();
  }

  Widget _platformView() => PlatformViewLink(
    viewType: 'webview-magenta',
    surfaceFactory: (_, PlatformViewController c) => PlatformViewSurface(
      controller: c,
      gestureRecognizers: const <Factory<OneSequenceGestureRecognizer>>{},
      hitTestBehavior: PlatformViewHitTestBehavior.transparent,
    ),
    onCreatePlatformView: (PlatformViewCreationParams p) {
      if (solid) {
        p.onPlatformViewCreated(p.id);
        return _Controller(p.id);
      }
      SystemChannels.platform_views
          .invokeMethod<void>('create', <String, dynamic>{
            'id': p.id,
            'viewType': 'webview-magenta',
          })
          .then((_) => p.onPlatformViewCreated(p.id));
      return _Controller(p.id);
    },
  );

  @override
  Widget build(BuildContext context) => MaterialApp(
    debugShowCheckedModeBanner: false,
    home: Material(
      color: Colors.white,
      child: ListView(
        controller: _scroll,
        cacheExtent: 2000,
        children: [
          for (int i = 0; i < 5; i++) SizedBox(height: 100, child: Center(child: Text('Above $i'))),
          SizedBox(
            height: 200,
            child: Stack(
              children: [
                if (load > 0)
                  Positioned(
                    left: 420,
                    top: 0,
                    bottom: 0,
                    width: 200,
                    child: ClipRect(
                      child: Stack(
                        children: [
                          for (int i = 0; i < load; i++)
                            Positioned.fill(
                              child: ImageFiltered(
                                imageFilter: ui.ImageFilter.blur(
                                  sigmaX: 20.0 + i,
                                  sigmaY: 20.0 + i,
                                ),
                                child: ColoredBox(color: Color.fromARGB(40, i * 9 % 255, 90, 160)),
                              ),
                            ),
                        ],
                      ),
                    ),
                  ),
                const Positioned(
                  left: 0,
                  top: 0,
                  width: 100,
                  height: 200,
                  child: ColoredBox(color: Color(0xFF0000FF)),
                ),
                if (_shown)
                  Positioned(left: 100, top: 0, width: 300, height: 200, child: _platformView()),
                const Positioned(
                  left: 200,
                  top: 0,
                  width: 100,
                  height: 200,
                  child: ColoredBox(color: Color(0xFF00FF00)),
                ),
              ],
            ),
          ),
          for (int i = 0; i < 20; i++)
            SizedBox(height: 100, child: Center(child: Text('Below $i'))),
        ],
      ),
    ),
  );
}
