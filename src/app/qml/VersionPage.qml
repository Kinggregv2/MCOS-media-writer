/*
 * Fedora Media Writer
 * Copyright (C) 2024 Jan Grulich <jgrulich@redhat.com>
 * Copyright (C) 2021-2022 Evžen Gasta <evzen.ml@seznam.cz>
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 */

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts

Page {
    id: versionPage

    text: qsTr("Which MC OS do you want?")
    layoutSpacing: units.gridUnit

    property QQC2.ButtonGroup editions: QQC2.ButtonGroup {}

    // a newer image may have come out while the app was open
    Component.onCompleted: {
        if (releases.selected.isLocal) // an .iso file was picked before
            releases.pickAgain()
        if (!releases.beingUpdated)
            releases.fetchReleases()
    }

    QQC2.Label {
        Layout.fillWidth: true
        wrapMode: QQC2.Label.Wrap
        text: releases.advice
    }

    Repeater {
        model: releases

        ColumnLayout {
            id: edition
            required property var release
            readonly property bool available: release.state === Units.ReleaseState.Available

            Layout.fillWidth: true
            spacing: 0

            QQC2.RadioButton {
                id: radio
                QQC2.ButtonGroup.group: versionPage.editions
                enabled: edition.available
                checked: releases.selectedIndex === edition.release.index
                font.bold: true
                text: edition.release.name
                onClicked: releases.choose(edition.release.index)
            }

            QQC2.Label {
                Layout.fillWidth: true
                Layout.leftMargin: radio.contentItem.leftPadding + radio.leftPadding
                wrapMode: QQC2.Label.Wrap
                text: edition.release.summary
            }

            QQC2.Label {
                Layout.fillWidth: true
                Layout.leftMargin: radio.contentItem.leftPadding + radio.leftPadding
                wrapMode: QQC2.Label.Wrap
                font.italic: true
                visible: !edition.available
                text: {
                    if (edition.release.state === Units.ReleaseState.Checking)
                        return qsTr("Checking…")
                    if (edition.release.state === Units.ReleaseState.Not_Out)
                        return qsTr("Not out yet")
                    return qsTr("Can't reach the download. Check your internet connection, this tries again by itself.")
                }
            }

            QQC2.Label {
                Layout.fillWidth: true
                Layout.leftMargin: radio.contentItem.leftPadding + radio.leftPadding
                wrapMode: QQC2.Label.Wrap
                font.italic: true
                visible: text
                text: releases.advice && edition.available ? releases.problemWith(edition.release) : ""
            }
        }
    }

    QQC2.CheckBox {
        visible: releases.canBeThisComputer
        text: qsTr("It's for a different computer")
        checked: !releases.forThisComputer
        onToggled: releases.forThisComputer = !checked
    }

    nextButtonEnabled: releases.selected && releases.selected.state === Units.ReleaseState.Available

    onPreviousButtonClicked: selectedPage = Units.Page.MainPage
    onNextButtonClicked: selectedPage = Units.Page.DrivePage
}
