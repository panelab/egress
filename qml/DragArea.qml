import QtQuick

// Empty title-bar strip: drag moves the window, double-click zooms (native title bar behaviour).
Item {
    DragHandler {
        target: null
        grabPermissions: PointerHandler.CanTakeOverFromAnything
        onActiveChanged: if (active) Window.window.startSystemMove()
    }
    TapHandler {
        onDoubleTapped: {
            const w = Window.window
            w.visibility = w.visibility === Window.Maximized ? Window.Windowed : Window.Maximized
        }
    }
}
