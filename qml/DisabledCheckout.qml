// SPDX-FileCopyrightText: 2026 x3ro
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

// Stands in for the Docker and Agents pages while the current checkout is disabled.
Rectangle {
    id: root
    readonly property Theme t: Theme {}
    readonly property var cur: app.current
    color: t.bg0

    Column {
        anchors.centerIn: parent
        width: Math.min(560, root.width - 64)
        spacing: 18

        Text {
            text: "CHECKOUT DISABLED"
            color: t.dim
            font.family: t.sans; font.pixelSize: 11; font.letterSpacing: 1.6
        }
        Text {
            width: parent.width
            wrapMode: Text.Wrap
            text: (root.cur.name || "") + " at " + (root.cur.path || "") + " is currently disabled. "
                  + "Please enable this checkout in the checkout's settings to work with this checkout."
            color: t.text
            font.family: t.sans; font.pixelSize: 15
            lineHeight: 1.3
        }
        NeonButton {
            width: 200
            text: "Open settings"
            variant: "outline"; accent: t.cyan
            onClicked: app.openSettings("checkouts/general")
        }
    }
}
