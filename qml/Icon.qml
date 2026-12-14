import QtQuick
import QtQuick.Controls.impl

// Single-color icon from qml/icons, tinted per state.
IconImage {
    property string iconName
    property int size: 16
    source: iconName ? "icons/" + iconName + ".svg" : ""
    sourceSize: Qt.size(size, size)
    width: size
    height: size
}
