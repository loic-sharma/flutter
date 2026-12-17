// ignore_for_file: invalid_use_of_internal_member
// ignore_for_file: implementation_imports
// ignore_for_file: unreachable_from_main

import 'dart:async';
import 'dart:ui';

import 'package:flutter/services.dart';
import 'package:flutter/src/widgets/_window.dart';
import 'package:flutter/src/widgets/_window_positioner.dart';
import 'package:flutter/src/widgets/view.dart';
import 'package:material_ui/material_ui.dart';

// This example illustrates the problem that a tooltip that isn't shown still
// ends up getting marked for layout every frame.
// It's meant to be run with @loic-sharma's branch: https://github.com/loic-sharma/flutter/tree/window_anchor
//
// I believe the problem happens in here:
// https://github.com/loic-sharma/flutter/blob/a18673e991d3a32d1eab545f23dd5030549fd1f7/packages/flutter/lib/src/widgets/view.dart#L1216
//
// Expected: The app launches and runs performantly and easily shows and hides tooltips on cell hover.
// Actual: The app barely starts and runs unusably slowly.

class _MainWindowDelegate with WindowControllerDelegate {
  @override
  void onWindowDestroyed() {
    super.onWindowDestroyed();
    ServicesBinding.instance.exitApplication(AppExitType.required);
  }
}

void main() {
  WidgetsFlutterBinding.ensureInitialized();

  runWidget(const _MultiWindowApp());
}

class _MultiWindowApp extends StatefulWidget {
  const _MultiWindowApp();

  @override
  State<_MultiWindowApp> createState() => _MultiWindowAppState();
}

class _MultiWindowAppState extends State<_MultiWindowApp> {
  final controller = WindowController(
    size: const Size(900, 700),
    title: 'ViewAnchorLayoutBuilder Idle Cost Repro',
    delegate: _MainWindowDelegate(),
  );
  final WindowSettings settings = WindowSettings();

  @override
  void dispose() {
    controller.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    return WindowSettingsAccessor(
      windowSettings: settings,
      child: WindowManager(
        initialWindows: [
          WindowEntry(controller: controller, builder: (context) => const _GridApp()),
        ],
      ),
    );
  }
}

class _GridApp extends StatelessWidget {
  const _GridApp();

  @override
  Widget build(BuildContext context) {
    return MaterialApp(
      home: Scaffold(
        body: SingleChildScrollView(
          padding: const EdgeInsets.all(16),
          child: Column(
            crossAxisAlignment: CrossAxisAlignment.start,
            children: <Widget>[
              const Wrap(
                spacing: 12,
                crossAxisAlignment: WrapCrossAlignment.center,
                children: <Widget>[Text('400 Idle Tooltip Anchors')],
              ),
              const SizedBox(height: 12),
              Wrap(
                spacing: 4,
                runSpacing: 4,
                children: List<Widget>.generate(400, (int index) => _TooltipCell(index: index)),
              ),
            ],
          ),
        ),
      ),
    );
  }
}

class _TooltipCell extends StatefulWidget {
  const _TooltipCell({required this.index});

  final int index;

  @override
  State<_TooltipCell> createState() => _TooltipCellState();
}

class _TooltipCellState extends State<_TooltipCell> {
  bool _hovered = false;

  @override
  Widget build(BuildContext context) {
    return MouseRegion(
      onEnter: (_) => setState(() => _hovered = true),
      onExit: (_) => setState(() => _hovered = false),
      child: ViewAnchorLayoutBuilder(
        // Even when this returns null (not hovered):
        // 1. On EVERY frame produced by the spinner above,
        //    _RenderDeferredViewRoot._handleFrame() calls markNeedsLayout()
        //    -> child PipelineOwner.flushLayout() -> _rebuild()
        //    -> computeLayoutInfo() (walks render tree to RenderView +
        //    Matrix4 multiply via getTransformTo).
        // 2. While scrolling the SingleChildScrollView, info.childPaintTransform
        //    changes for every cell, so this viewBuilder ALSO executes 400
        //    times per frame just to return null.
        enabled: _hovered,
        viewBuilder: (BuildContext context, ViewAnchorLayoutInfo info) {
          // if (!_hovered) {
          //   return null;
          // }
          
          return _CellTooltipWindow(
            parent: WindowScope.of(context),
            anchorRect: info.childRect,
            label: 'Cell ${widget.index}',
          );
        },
        child: Container(
          width: 40,
          height: 28,
          alignment: Alignment.center,
          color: _hovered ? Colors.blue.shade200 : Colors.grey.shade200,
          child: Text('${widget.index}', style: const TextStyle(fontSize: 11)),
        ),
      ),
    );
  }
}

class _CellTooltipWindow extends StatefulWidget {
  const _CellTooltipWindow({required this.parent, required this.anchorRect, required this.label});

  final BaseWindowController parent;
  final Rect anchorRect;
  final String label;

  @override
  State<_CellTooltipWindow> createState() => _CellTooltipWindowState();
}

class _CellTooltipWindowState extends State<_CellTooltipWindow> {
  late final TooltipWindowController _controller;

  @override
  void initState() {
    super.initState();
    _controller = TooltipWindowController(
      parent: widget.parent,
      anchorRect: widget.anchorRect,
      positioner: const WindowPositioner(
        parentAnchor: WindowPositionerAnchor.bottom,
        childAnchor: WindowPositionerAnchor.top,
      ),
    );
  }

  @override
  void didUpdateWidget(_CellTooltipWindow oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (oldWidget.anchorRect != widget.anchorRect) {
      _controller.updatePosition(anchorRect: widget.anchorRect);
    }
  }

  @override
  void dispose() {
    // Defer destroy() to the next event-loop turn. On macOS, destroyWindow
    // spins FlutterRunLoop while waiting for RemoveView, which can re-entrantly
    // dispatch a new frame while SchedulerBinding.handleDrawFrame is still in
    // finalizeTree().
    Timer.run(() {
      if (!_controller.isDestroyed) {
        _controller.destroy();
      }
    });
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    return TooltipWindow(
      controller: _controller,
      child: Material(
        color: Colors.black87,
        child: Padding(
          padding: const EdgeInsets.symmetric(horizontal: 8, vertical: 4),
          child: Text(widget.label, style: const TextStyle(color: Colors.white)),
        ),
      ),
    );
  }
}

// ----------------------------------------------------------------------
// The code below is from app/models.dart in the mutlple_windows example.
// ----------------------------------------------------------------------
class TooltipSettings {}

/// Settings that control the behavior of newly created windows.
class WindowSettings {
  WindowSettings({
    this.regularSize = const Size(800, 600),
    this.shrinkWrap = false,
    this.regularResizable = true,
    this.dialogSize = const Size(400, 400),
    this.dialogShrinkWrap = false,
    this.dialogResizable = true,
    this.satelliteSize = const Size(400, 400),
    this.satelliteShrinkWrap = false,
    this.satelliteResizable = true,
    this.positioner = const WindowPositioner(
      parentAnchor: WindowPositionerAnchor.right,
      childAnchor: WindowPositionerAnchor.left,
    ),
  });

  /// The initial size for newly created regular windows.
  /// Ignored when [shrinkWrap] is true.
  Size regularSize;

  /// If true, new regular windows will be sized to fit their content.
  bool shrinkWrap;

  /// If true, regular windows may be manually resized by the user.
  bool regularResizable;

  /// The initial size of the dialog window.
  /// Ignored when [dialogShrinkWrap] is true.
  Size dialogSize;

  /// If true, new dialog windows will be sized to fit their content.
  bool dialogShrinkWrap;

  /// If true, dialog windows may be manually resized by the user.
  bool dialogResizable;

  /// The initial size of the satellite window.
  /// Ignored when [satelliteShrinkWrap] is true.
  Size satelliteSize;

  /// If true, new satellite windows will be sized to fit their content.
  bool satelliteShrinkWrap;

  /// If true, content-sized satellite windows may be manually resized by the user.
  bool satelliteResizable;

  /// The positioner used to place tooltips, popups, and new satellite windows.
  WindowPositioner positioner;
}

/// Provides access to the [WindowSettings] from the widget tree.
class WindowSettingsAccessor extends InheritedWidget {
  const WindowSettingsAccessor({super.key, required super.child, required this.windowSettings});

  final WindowSettings windowSettings;

  static WindowSettings of(BuildContext context) {
    final WindowSettingsAccessor? result = context
        .dependOnInheritedWidgetOfExactType<WindowSettingsAccessor>();
    assert(result != null, 'No WindowSettings found in context');
    return result!.windowSettings;
  }

  @override
  bool updateShouldNotify(WindowSettingsAccessor oldWidget) {
    return windowSettings != oldWidget.windowSettings;
  }
}

class CallbackDialogWindowControllerDelegate with DialogWindowControllerDelegate {
  CallbackDialogWindowControllerDelegate({required this.onDestroyed});

  @override
  void onWindowDestroyed() {
    onDestroyed();
    super.onWindowDestroyed();
  }

  final VoidCallback onDestroyed;
}

class CallbackSatelliteWindowControllerDelegate with SatelliteWindowControllerDelegate {
  CallbackSatelliteWindowControllerDelegate({required this.onDestroyed});

  @override
  void onWindowDestroyed() {
    onDestroyed();
    super.onWindowDestroyed();
  }

  final VoidCallback onDestroyed;
}

String? validateWindowDimension(String? value) {
  final double? dimension = double.tryParse(value ?? '');
  if (dimension == null || !dimension.isFinite || dimension <= 0) {
    return 'Enter a positive, finite number';
  }
  return null;
}

String anchorToString(WindowPositionerAnchor anchor) {
  return switch (anchor) {
    WindowPositionerAnchor.center => 'Center',
    WindowPositionerAnchor.top => 'Top',
    WindowPositionerAnchor.bottom => 'Bottom',
    WindowPositionerAnchor.left => 'Left',
    WindowPositionerAnchor.right => 'Right',
    WindowPositionerAnchor.topLeft => 'Top Left',
    WindowPositionerAnchor.bottomLeft => 'Bottom Left',
    WindowPositionerAnchor.topRight => 'Top Right',
    WindowPositionerAnchor.bottomRight => 'Bottom Right',
  };
}
