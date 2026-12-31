import 'dart:async';
import 'dart:developer';
import 'dart:io';
import 'dart:ui';

import 'package:flutter/foundation.dart';
import 'package:flutter/gestures.dart';
import 'package:flutter/material.dart';
import 'package:flutter/rendering.dart';
import 'package:flutter/scheduler.dart';
import 'package:flutter/services.dart';

// Animates for COST_SECONDS, then goes idle and reacts to clicks. The squares
// show the frame number and whether the last click was odd. Timestamps use the
// same clock as Stopwatch in .NET.
final bool platformView = Platform.environment['COST_PV'] == '1';
final double seconds = double.parse(Platform.environment['COST_SECONDS'] ?? '15');
final File log = File(Platform.environment['COST_LOG']!);
final StringBuffer buffer = StringBuffer();

void flush() {
  log.writeAsStringSync(buffer.toString(), mode: FileMode.append);
  buffer.clear();
}

void main() {
  WidgetsFlutterBinding.ensureInitialized();
  FlutterError.onError = (FlutterErrorDetails d) => buffer.writeln('E ${d.exception}');
  SchedulerBinding.instance.addTimingsCallback((List<FrameTiming> timings) {
    for (final FrameTiming t in timings) {
      buffer.writeln(
        'R ${t.timestampInMicroseconds(FramePhase.rasterStart)} ${t.rasterDuration.inMicroseconds}',
      );
    }
  });
  Timer.periodic(const Duration(seconds: 1), (_) => flush());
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
  Future<void> dispose() async {}
}

class Demo extends StatefulWidget {
  const Demo({super.key});
  @override
  State<Demo> createState() => _DemoState();
}

class _DemoState extends State<Demo> with SingleTickerProviderStateMixin {
  late final Ticker _ticker = createTicker(_tick)..start();
  int _frame = 0;
  bool _click = false;

  @override
  void initState() {
    super.initState();
    _ticker;
  }

  void _tick(Duration t) {
    if (t.inMilliseconds > seconds * 1000) {
      buffer.writeln('I ${Timeline.now}');
      flush();
      _ticker.stop();
      return;
    }
    setState(() => _frame++);
    buffer.writeln('F $_frame ${Timeline.now}');
  }

  Widget _bit(bool on) =>
      SizedBox(width: 16, height: 16, child: ColoredBox(color: on ? Colors.white : Colors.black));

  @override
  Widget build(BuildContext context) => MaterialApp(
    debugShowCheckedModeBanner: false,
    home: Listener(
      behavior: HitTestBehavior.opaque,
      onPointerDown: (_) => setState(() => _click = !_click),
      child: Material(
        color: Colors.white,
        child: Stack(
          children: [
            for (int i = 0; i < 4; i++)
              Positioned(
                left: 20.0 + (_frame * 3 + i * 40) % 1200,
                top: 400.0 + i * 30,
                child: Text('Row $i of moving text'),
              ),
            Positioned(
              left: 0,
              top: 0,
              child: Row(
                children: [_bit(_click), for (int i = 0; i < 12; i++) _bit(_frame >> i & 1 == 1)],
              ),
            ),
            if (platformView) ...[
              Positioned(
                left: 100,
                top: 100,
                width: 300,
                height: 200,
                child: PlatformViewLink(
                  viewType: 'solid-color',
                  surfaceFactory: (_, PlatformViewController c) => PlatformViewSurface(
                    controller: c,
                    gestureRecognizers: const <Factory<OneSequenceGestureRecognizer>>{},
                    hitTestBehavior: PlatformViewHitTestBehavior.transparent,
                  ),
                  onCreatePlatformView: (PlatformViewCreationParams p) {
                    p.onPlatformViewCreated(p.id);
                    return _Controller(p.id);
                  },
                ),
              ),
              const Positioned(
                left: 200,
                top: 100,
                width: 100,
                height: 200,
                child: ColoredBox(color: Color(0xFF00FF00)),
              ),
            ],
          ],
        ),
      ),
    ),
  );
}
