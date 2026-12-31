import 'dart:math' as math;

import 'package:flutter/foundation.dart';
import 'package:flutter/gestures.dart';
import 'package:flutter/material.dart';
import 'package:flutter/rendering.dart';
import 'package:flutter/services.dart';

// The left column shows platform views and the right column shows the same
// widgets around a Flutter box. Both columns should look the same.
void main() => runApp(const Demo());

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

Widget pv() => PlatformViewLink(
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
);

final List<Widget Function(Widget)> wrappers = [
  (w) => w,
  (w) => Opacity(opacity: 0.5, child: w),
  (w) => ClipRRect(
    borderRadius: const BorderRadius.only(
      topLeft: Radius.circular(40),
      bottomRight: Radius.circular(20),
    ),
    child: w,
  ),
  (w) => Transform.rotate(angle: math.pi / 9, child: w),
  (w) => Transform.scale(scaleX: 1.2, scaleY: 0.6, child: w),
  (w) => Transform.rotate(
    angle: -math.pi / 12,
    child: ClipRect(
      clipper: _Half(),
      child: Opacity(
        opacity: 0.7,
        child: Transform.translate(offset: const Offset(10, 8), child: w),
      ),
    ),
  ),
];

class _Half extends CustomClipper<Rect> {
  @override
  Rect getClip(Size size) => Rect.fromLTWH(20, 10, size.width / 2, size.height - 20);
  @override
  bool shouldReclip(_) => false;
}

class Demo extends StatelessWidget {
  const Demo({super.key});
  Widget column(Widget Function() child) => Column(
    children: [
      for (final w in wrappers)
        SizedBox(
          width: 300,
          height: 110,
          child: Center(child: SizedBox(width: 160, height: 80, child: w(child()))),
        ),
    ],
  );
  @override
  Widget build(BuildContext context) => MaterialApp(
    debugShowCheckedModeBanner: false,
    home: Material(
      color: Colors.white,
      child: Row(
        children: [
          column(pv),
          column(() => const ColoredBox(color: Color(0xFFFF00FF))),
        ],
      ),
    ),
  );
}
