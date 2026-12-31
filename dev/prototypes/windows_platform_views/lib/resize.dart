import 'package:flutter/material.dart';

void main() => runApp(const Demo());

// Corner colors identify orientation; the edges reveal stretching or stale
// sizes. The text box animates so that frames are continuously presented.
class Demo extends StatefulWidget {
  const Demo({super.key});
  @override
  State<Demo> createState() => _DemoState();
}

class _DemoState extends State<Demo> with SingleTickerProviderStateMixin {
  late final AnimationController _c = AnimationController(
    vsync: this,
    duration: const Duration(seconds: 2),
  )..repeat(reverse: true);

  @override
  void dispose() {
    _c.dispose();
    super.dispose();
  }

  Widget _corner(Alignment a, Color c) => Align(
    alignment: a,
    child: SizedBox(width: 60, height: 60, child: ColoredBox(color: c)),
  );

  @override
  Widget build(BuildContext context) => MaterialApp(
    debugShowCheckedModeBanner: false,
    home: ColoredBox(
      color: const Color(0xFFFFFFFF),
      child: Stack(
        children: [
          _corner(Alignment.topLeft, const Color(0xFFFF0000)),
          _corner(Alignment.topRight, const Color(0xFF00FF00)),
          _corner(Alignment.bottomLeft, const Color(0xFF0000FF)),
          _corner(Alignment.bottomRight, const Color(0xFFFFFF00)),
          AnimatedBuilder(
            animation: _c,
            builder: (_, child) => Align(alignment: Alignment(_c.value - 0.5, 0), child: child),
            child: const Text('Flutter', style: TextStyle(color: Color(0xFF000000), fontSize: 40)),
          ),
        ],
      ),
    ),
  );
}
