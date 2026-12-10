// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Kaloyan Chehlarski <k.chehlarski@opencloud.eu>

import QtQml.Models
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import eu.OpenCloud.gui 1.0
import eu.OpenCloud.libsync 1.0

Pane {
    id: generalSettingsPanel
    readonly property GeneralSettings generalSettings: ocContext
    readonly property OCQuickWidget widget: ocQuickWidget

    anchors.fill: parent

    LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true

    Connections {
        target: widget

        function onFocusFirst() {
            if (startOnLoginCheckBox.enabled && startOnLoginCheckBox.visible) {
                startOnLoginCheckBox.forceActiveFocus(Qt.TabFocusReason);
            } else {
                languageComboBox.forceActiveFocus(Qt.TabFocusReason);
            }
        }

        function onFocusLast() {
            aboutButton.forceActiveFocus(Qt.TabFocusReason);
        }
    }

    // Reusable GroupBox with title inside the rectangle
    component OCGroupBox: GroupBox {
        id: groupBoxRoot
        default property alias content: layout.children // add children to the ColumnLayout

        Layout.fillWidth: true
        Layout.alignment: Qt.AlignTop
        Layout.preferredWidth: 1

        label: Label {
            visible: false
        }

        ColumnLayout {
            id: layout
            anchors.fill: parent

            spacing: 0

            Label {
                text: groupBoxRoot.title
                horizontalAlignment: Text.AlignHCenter
                Layout.bottomMargin: 10
                Layout.alignment: Qt.AlignHCenter
            }
        }
    }

    // CheckBox toggling whether notifications of a NotificationChannel are shown
    component NotificationChannelCheckBox: CheckBox {
        required property int channel

        leftPadding: 0
        rightPadding: 0

        checked: generalSettings.notificationChannels[channel]
        onToggled: generalSettings.notificationChannels[channel] = checked
    }

    ScrollView {
        id: scrollView
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: aboutButton.top
        anchors.bottomMargin: 10

        clip: true
        leftPadding: LayoutMirroring.enabled ? effectiveScrollBarWidth * 2 : 0
        rightPadding: LayoutMirroring.enabled ? 0 : effectiveScrollBarWidth * 2
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        // Only show the scroll bar when there's something to scroll, depending on the style the content might fit
        ScrollBar.vertical.policy: flickable.contentHeight > flickable.height ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff

        // Keep the section containing the keyboard focus visible when tabbing through the settings. Not on clicks,
        // that would move the clicked control away from the pointer.
        readonly property Item focusItem: Window.activeFocusItem
        onFocusItemChanged: {
            // Not available in older Qt versions
            if (typeof flickable.positionViewAtChild !== "function") {
                return;
            }

            // Only Controls know why they got the focus, e.g. ask the SpinBox about its text field
            let control = focusItem;
            while (control && control.focusReason === undefined) {
                control = control.parent;
            }
            if (!control || (control.focusReason !== Qt.TabFocusReason && control.focusReason !== Qt.BacktabFocusReason)) {
                return;
            }

            let section = focusItem;
            while (section && section.parent !== sections) {
                section = section.parent;
            }
            if (!section) {
                return;
            }

            // Flickable.Contain should prefer the top of a child taller than the view, but when scrolling down
            // it aligns the bottom (as of Qt 6.12), so request the top explicitly
            flickable.positionViewAtChild(section, section.height > flickable.height ? Flickable.AlignTop : Flickable.Contain);
            // The focused item might still be out of view in a section taller than the view
            flickable.positionViewAtChild(focusItem, Flickable.Contain);
        }

        Flickable {
            id: flickable

            boundsBehavior: Flickable.StopAtBounds
            contentWidth: width
            contentHeight: sections.implicitHeight

            ColumnLayout {
                id: sections
                width: flickable.width

                OCGroupBox {
                    title: qsTranslate("OCC::GeneralSettings", "General Settings")

                    CheckBox {
                        id: startOnLoginCheckBox
                        text: qsTranslate("OCC::GeneralSettings", "Start on Login")
                        leftPadding: 0
                        rightPadding: 0

                        // Hide the option completely when installed from the Windows store
                        visible: !(Qt.platform.os == "windows" && OCUtils.isInstalledByStore)

                        checked: OCUtils.hasSystemLaunchOnStartup || OCUtils.hasLaunchOnStartup
                        onToggled: {
                            if (visible && enabled)
                                OCUtils.hasLaunchOnStartup = checked;
                        }

                        // When the system launch on startup is enabled, grey out the checkbox and show an info tooltip
                        enabled: !OCUtils.hasSystemLaunchOnStartup
                        ToolTip.text: qsTranslate("OCC::GeneralSettings", "You cannot disable autostart because system-wide autostart is enabled.")
                        ToolTip.visible: OCUtils.hasSystemLaunchOnStartup && hovered
                    }

                    RowLayout {
                        Label {
                            text: qsTranslate("OCC::GeneralSettings", "Language")
                        }

                        ComboBox {
                            id: languageComboBox
                            Layout.fillWidth: true

                            Accessible.name: qsTranslate("OCC::GeneralSettings", "Language selector")

                            Dialog {
                                id: languageChangeRestartDialog
                                parent: generalSettingsPanel

                                anchors.centerIn: parent

                                contentItem: Label {
                                    text: qsTranslate("OCC::GeneralSettings", "Language changes require a restart of this application to take effect.")
                                }

                                standardButtons: Dialog.Ok
                                modal: true
                                closePolicy: Popup.CloseOnEscape
                                popupType: Popup.Window
                                visible: false

                                // Hack: without this, on Plasma/X11 the window will shrink vertically (and the Ok button will disappear)
                                // while the window closing animation is playing
                                onAboutToHide: {
                                    width = width;
                                    height = height;
                                }
                                onClosed: {
                                    width = undefined;
                                    height = undefined;
                                }
                            }

                            textRole: "displayName"
                            valueRole: "languageId"
                            model: generalSettings.allLanguages
                            currentIndex: {
                                let id = generalSettings.language;
                                for (let i = 0; i < generalSettings.allLanguages.length; ++i) {
                                    if (generalSettings.allLanguages[i].languageId == id) {
                                        return i;
                                    }
                                }
                                return 0;
                            }
                            onCurrentValueChanged: {
                                if (currentValue == generalSettings.language) // Triggered on instantiation
                                    return;

                                generalSettings.language = currentValue;
                                languageChangeRestartDialog.visible = true;
                            }
                        }
                    }
                }

                OCGroupBox {
                    title: qsTranslate("OCC::GeneralSettings", "Advanced")

                    CheckBox {
                        text: qsTranslate("OCC::GeneralSettings", "Sync hidden files")
                        leftPadding: 0
                        rightPadding: 0

                        enabled: FolderMan.folders.length != 0
                        checked: !FolderMan.ignoreHiddenFiles
                        onToggled: FolderMan.ignoreHiddenFiles = !checked
                    }

                    CheckBox {
                        text: qsTranslate("OCC::GeneralSettings", "Show crash reporter")
                        leftPadding: 0
                        rightPadding: 0

                        checked: generalSettings.crashReporter
                        onToggled: generalSettings.crashReporter = checked
                        visible: generalSettings.themeHasCrashReporter
                    }

                    CheckBox {
                        text: qsTranslate("OCC::GeneralSettings", "Move remotely deleted files to the local trash bin instead of deleting them")
                        leftPadding: 0
                        rightPadding: 0

                        checked: generalSettings.moveToTrash
                        onToggled: generalSettings.moveToTrash = checked
                    }

                    RowLayout {
                        Button {
                            text: qsTranslate("OCC::GeneralSettings", "Edit Ignored Files")
                            onClicked: generalSettings.slotIgnoreFilesEditor()
                        }

                        Button {
                            text: qsTranslate("OCC::GeneralSettings", "Log Settings")
                            onClicked: generalSettings.slotLogBrowser()
                        }
                    }
                }

                OCGroupBox {
                    title: qsTr("Notification Channels")

                    NotificationChannelCheckBox {
                        text: qsTr("Sync activity")
                        channel: NotificationChannel.SyncActivity
                    }

                    NotificationChannelCheckBox {
                        text: qsTr("Application updates")
                        channel: NotificationChannel.AppUpdates
                    }

                    NotificationChannelCheckBox {
                        text: qsTr("Server connection issues")
                        channel: NotificationChannel.Server
                    }

                    NotificationChannelCheckBox {
                        text: qsTr("Other")
                        channel: NotificationChannel.Other
                    }
                }

                OCGroupBox {
                    title: qsTranslate("OCC::GeneralSettings", "Network")

                    CheckBox {
                        text: qsTranslate("OCC::NetworkSettings", "Pause synchronization when the Internet connection is metered")
                        leftPadding: 0
                        rightPadding: 0

                        checked: generalSettings.pauseSyncWhenMetered
                        onToggled: {
                            if (visible)
                                generalSettings.pauseSyncWhenMetered = checked;
                        }

                        visible: generalSettings.supportsMetered
                    }

                    RowLayout {
                        NetworkSettingGroup {
                            title: qsTranslate("OCC::NetworkSettings", "Download Bandwidth")

                            useLimit: generalSettings.useDownloadLimit
                            onUseLimitChanged: {
                                if (generalSettings.useDownloadLimit != useLimit)
                                    generalSettings.useDownloadLimit = useLimit;
                            }
                            limit: generalSettings.downloadLimit
                            onLimitChanged: {
                                if (generalSettings.downloadLimit != limit)
                                    generalSettings.downloadLimit = limit;
                            }

                            spinBoxAccessibleName: qsTranslate("OCC::NetworkSettings", "Download bandwidth in kilobytes per second")
                        }

                        NetworkSettingGroup {
                            title: qsTranslate("OCC::NetworkSettings", "Upload Bandwidth")

                            useLimit: generalSettings.useUploadLimit
                            onUseLimitChanged: {
                                if (generalSettings.useUploadLimit != useLimit)
                                    generalSettings.useUploadLimit = useLimit;
                            }
                            limit: generalSettings.uploadLimit
                            onLimitChanged: {
                                if (generalSettings.uploadLimit != limit)
                                    generalSettings.uploadLimit = limit;
                            }

                            spinBoxAccessibleName: qsTranslate("OCC::NetworkSettings", "Upload bandwidth in kilobytes per second")
                        }
                    }
                }
            }
        }
    }

    // Reusable GroupBox with three radio buttons and a SpinBox
    component NetworkSettingGroup: OCGroupBox {
        required property int useLimit
        required property int limit
        required property string spinBoxAccessibleName

        Item { // needed because of the property alias above
            ButtonGroup {
                id: buttonGroup
                onClicked: function (button) {
                    useLimit = button.value;
                }
            }
        }

        RadioButton {
            text: qsTranslate("OCC::NetworkSettings", "No limit")
            ButtonGroup.group: buttonGroup
            property int value: 0
            checked: useLimit == value
        }

        RadioButton {
            text: qsTranslate("OCC::NetworkSettings", "Limit automatically")
            ButtonGroup.group: buttonGroup
            property int value: -1
            checked: useLimit == value
            ToolTip.text: qsTranslate("OCC::NetworkSettings", "Limit to 3/4 of estimated bandwidth")
            ToolTip.visible: hovered
        }

        RowLayout {
            RadioButton {
                id: manualLimitRadio
                text: qsTranslate("OCC::NetworkSettings", "Manual limit")
                ButtonGroup.group: buttonGroup
                property int value: 1
                checked: useLimit == value
            }

            SpinBox {
                id: spinBox
                enabled: manualLimitRadio.checked
                editable: true

                Accessible.name: spinBoxAccessibleName

                from: 1
                to: 9999
                value: limit
                onValueModified: limit = value

                Binding {
                    target: spinBox.contentItem
                    property: "horizontalAlignment"
                    value: Qt.AlignLeft
                }
            }

            Label {
                text: qsTranslate("OCC::NetworkSettings", "KBytes/s")
            }
        }
    }

    Button {
        id: aboutButton
        anchors.bottom: parent.bottom
        anchors.right: parent.right

        text: qsTranslate("OCC::GeneralSettings", "About")
        onClicked: generalSettings.slotAboutButton()
    }
}
