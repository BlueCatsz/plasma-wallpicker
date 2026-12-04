import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window
import org.kde.kirigami as Kirigami

Window {
    id: root
    visible: false
    color: "transparent"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint

    property bool closing: false
    property bool everActive: false
    property bool entered: false
    property bool settingsOpen: false

    function syncBlurRegions() {
        if (!visible || closing) {
            return;
        }
        var rects = [];
        // Compute unscaled final geometry so blur matches flush at scale=1.0
        var kx = (root.width - keyRoot.width) / 2;
        var ky = (root.height - keyRoot.height) / 2;
        var px = kx + (keyRoot.width - topPill.width) / 2;
        var py = ky;
        rects.push({ x: px, y: py, w: topPill.width, h: topPill.height, r: topPill.radius });
        if (settingsOpen) {
            var sx = Math.max(16, Math.min(root.width - settingsPanel.width - 16, px + topPill.width - settingsPanel.width));
            var sy = py + topPill.height + 8;
            rects.push({ x: sx, y: sy, w: settingsPanel.width, h: settingsPanel.height, r: settingsPanel.radius });
        }
        controller.updateBlurRegions(root, rects);
    }

    onVisibleChanged: {
        if (visible) {
            entered = true;
            Qt.callLater(syncBlurRegions);
        }
    }
    onWidthChanged: syncBlurRegions()
    onHeightChanged: syncBlurRegions()
    onSettingsOpenChanged: {
        if (!settingsOpen && !searchField.activeFocus) {
            keyRoot.forceActiveFocus();
        }
        Qt.callLater(syncBlurRegions);
    }

    onActiveChanged: {
        if (active) {
            everActive = true;
        } else if (everActive && !closing && !controller.pickingFolder) {
            closing = true;
            controller.closePicker();
        }
    }

    Connections {
        target: controller
        function onRequestClose() {
            root.closing = true;
            root.visible = false;
        }
        function onPickingFolderChanged() {
            if (controller.pickingFolder) {
                root.everActive = false;
                root.visible = false;
            } else if (!root.closing) {
                root.visible = true;
                root.requestActivate();
                keyRoot.forceActiveFocus();
                Qt.callLater(root.syncBlurRegions);
            }
        }
    }

    readonly property color activeAccent: {
        var rev = controller.modelRevision;
        if (rev >= 0 && controller.wallpaperCount > 0 && controller.currentIndex >= 0 && controller.currentIndex < controller.wallpaperCount) {
            var it = controller.itemAt(controller.currentIndex);
            if (it && it.accent)
                return it.accent;
        }
        return "#3C8CE7";
    }

    // Subtle configurable backdrop scrim
    Rectangle {
        anchors.fill: parent
        color: "#090B10"
        opacity: root.entered && !root.closing ? controller.backdropOpacity : 0.0
        Behavior on opacity { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }

        MouseArea {
            anchors.fill: parent
            onClicked: {
                if (root.settingsOpen) {
                    root.settingsOpen = false;
                } else {
                    root.closing = true;
                    controller.closePicker();
                }
            }
        }
    }

    Item {
        id: keyRoot
        width: Math.max(320, Math.min(1300, root.width - 72))
        height: 492
        anchors.centerIn: parent
        focus: true

        opacity: root.entered && !root.closing ? 1.0 : 0.0
        scale: root.entered && !root.closing ? 1.0 : 0.97
        Behavior on opacity { NumberAnimation { duration: 170; easing.type: Easing.OutCubic } }
        Behavior on scale { NumberAnimation { duration: 190; easing.type: Easing.OutCubic } }

        Keys.onEscapePressed: {
            if (root.settingsOpen) {
                root.settingsOpen = false;
            } else {
                root.closing = true;
                controller.closePicker();
            }
        }
        Keys.onLeftPressed: if (!root.settingsOpen) carouselBox.stepBy(-1)
        Keys.onRightPressed: if (!root.settingsOpen) carouselBox.stepBy(1)
        Keys.onReturnPressed: if (!root.settingsOpen) controller.applyByIndex(controller.currentIndex)
        Keys.onEnterPressed: if (!root.settingsOpen) controller.applyByIndex(controller.currentIndex)
        Keys.onPressed: function(event) {
            if (event.key === Qt.Key_R && !searchField.activeFocus && !root.settingsOpen) {
                controller.selectRandom();
                event.accepted = true;
            } else if (event.key === Qt.Key_Slash && !searchField.activeFocus) {
                root.settingsOpen = false;
                searchField.forceActiveFocus();
                event.accepted = true;
            }
        }

        ColumnLayout {
            anchors.fill: parent
            spacing: 16

            // Top floating frosted pill
            Rectangle {
                id: topPill
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: Math.min(parent.width - 20, topBarRow.implicitWidth + 28)
                Layout.preferredHeight: 46
                radius: 23
                color: "#C8111319"
                border.color: Qt.rgba(activeAccent.r, activeAccent.g, activeAccent.b, 0.38)
                border.width: 1

                onWidthChanged: root.syncBlurRegions()
                onHeightChanged: root.syncBlurRegions()

                Behavior on border.color { ColorAnimation { duration: 220 } }

                MouseArea {
                    anchors.fill: parent
                }

                RowLayout {
                    id: topBarRow
                    anchors.centerIn: parent
                    spacing: 10

                    // Folder picker button
                    Rectangle {
                        width: 28
                        height: 28
                        radius: 14
                        color: folderMouse.containsMouse ? "#22FFFFFF" : "transparent"
                        Behavior on color { ColorAnimation { duration: 130 } }

                        Kirigami.Icon {
                            anchors.centerIn: parent
                            width: 15
                            height: 15
                            source: controller.icons.folder
                            isMask: true
                            color: folderMouse.containsMouse ? "#FFFFFF" : "#C4CCD8"
                        }

                        MouseArea {
                            id: folderMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: controller.chooseFolder()
                        }

                        ToolTip.visible: folderMouse.containsMouse
                        ToolTip.delay: 450
                        ToolTip.text: "Select wallpaper folder"
                    }

                    // Auto-scanned category chips (hidden when folder has no subfolders; scrollable if many)
                    Flickable {
                        visible: controller.hasCategories
                        Layout.preferredWidth: Math.min(catRow.implicitWidth, Math.max(140, keyRoot.width - 540))
                        Layout.preferredHeight: 28
                        contentWidth: catRow.implicitWidth
                        contentHeight: 28
                        clip: true
                        interactive: contentWidth > width
                        boundsBehavior: Flickable.StopAtBounds

                        WheelHandler {
                            enabled: parent.contentWidth > parent.width
                            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                            onWheel: function(event) {
                                var delta = Math.abs(event.angleDelta.x) > Math.abs(event.angleDelta.y)
                                    ? event.angleDelta.x
                                    : event.angleDelta.y;
                                var maxX = Math.max(0, parent.contentWidth - parent.width);
                                parent.contentX = Math.max(0, Math.min(maxX, parent.contentX - delta * 0.5));
                                event.accepted = true;
                            }
                        }

                        Row {
                            id: catRow
                            spacing: 3
                            Repeater {
                                model: controller.categories
                                delegate: Rectangle {
                                    readonly property bool active: controller.selectedCategory === modelData
                                    width: catText.implicitWidth + 16
                                    height: 28
                                    radius: 14
                                    color: active
                                        ? Qt.rgba(activeAccent.r, activeAccent.g, activeAccent.b, 0.26)
                                        : (catMouse.containsMouse ? "#18FFFFFF" : "transparent")
                                    border.color: active
                                        ? Qt.rgba(activeAccent.r, activeAccent.g, activeAccent.b, 0.68)
                                        : "transparent"
                                    border.width: 1

                                    Behavior on color { ColorAnimation { duration: 140 } }

                                    Text {
                                        id: catText
                                        anchors.centerIn: parent
                                        text: modelData
                                        color: active ? "#FFFFFF" : "#AEB7C4"
                                        font.pixelSize: 12
                                        font.weight: active ? Font.DemiBold : Font.Medium
                                    }

                                    MouseArea {
                                        id: catMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            controller.selectedCategory = modelData;
                                            keyRoot.forceActiveFocus();
                                        }
                                    }
                                }
                            }
                        }
                    }

                    Rectangle {
                        visible: controller.hasCategories
                        width: 1
                        height: 18
                        color: "#22FFFFFF"
                    }

                    // Circular Color Swatch Filter Bar
                    Row {
                        spacing: 6
                        Repeater {
                            model: controller.colorBuckets
                            delegate: Item {
                                readonly property bool active: controller.selectedColor === modelData.id
                                width: 20
                                height: 20
                                anchors.verticalCenter: parent.verticalCenter

                                Rectangle {
                                    anchors.centerIn: parent
                                    width: 20
                                    height: 20
                                    radius: 10
                                    color: "transparent"
                                    border.color: active ? "#E8EEF6" : "transparent"
                                    border.width: 2
                                    opacity: active ? 1.0 : 0.0
                                    Behavior on opacity { NumberAnimation { duration: 150 } }
                                }

                                Rectangle {
                                    anchors.centerIn: parent
                                    width: active ? 12 : (swatchMouse.containsMouse ? 14 : 12)
                                    height: width
                                    radius: width / 2
                                    color: modelData.id === "all" ? "#2A2F3B" : modelData.hex
                                    border.color: modelData.id === "all" ? "#66FFFFFF" : "#30FFFFFF"
                                    border.width: 1

                                    Behavior on width { NumberAnimation { duration: 130; easing.type: Easing.OutCubic } }

                                    Kirigami.Icon {
                                        visible: modelData.id === "all"
                                        anchors.centerIn: parent
                                        width: 8
                                        height: 8
                                        source: controller.icons.allColors
                                        isMask: true
                                        color: "#E0E6F0"
                                    }
                                }

                                MouseArea {
                                    id: swatchMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        controller.selectedColor = (active && modelData.id !== "all") ? "all" : modelData.id;
                                        keyRoot.forceActiveFocus();
                                    }
                                }

                                ToolTip.visible: swatchMouse.containsMouse
                                ToolTip.delay: 450
                                ToolTip.text: modelData.label
                            }
                        }
                    }

                    Rectangle {
                        width: 1
                        height: 18
                        color: "#22FFFFFF"
                    }

                    // Search pill
                    Rectangle {
                        width: 150
                        height: 28
                        radius: 14
                        color: searchField.activeFocus ? "#22FFFFFF" : "#14FFFFFF"
                        border.color: searchField.activeFocus ? activeAccent : "#1FFFFFFF"
                        border.width: 1

                        Behavior on border.color { ColorAnimation { duration: 150 } }

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 9
                            anchors.rightMargin: 9
                            spacing: 6

                            Kirigami.Icon {
                                Layout.preferredWidth: 13
                                Layout.preferredHeight: 13
                                source: controller.icons.search
                                isMask: true
                                color: searchField.activeFocus ? "#FFFFFF" : "#8A94A3"
                            }

                            TextField {
                                id: searchField
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                placeholderText: "Search..."
                                placeholderTextColor: "#7E8794"
                                color: "#F0F4FA"
                                font.pixelSize: 12
                                verticalAlignment: TextInput.AlignVCenter
                                leftPadding: 0
                                rightPadding: 0
                                background: Item {}
                                onTextChanged: controller.searchQuery = text
                                Keys.onEscapePressed: {
                                    if (text.length > 0) {
                                        text = "";
                                    } else {
                                        root.closing = true;
                                        controller.closePicker();
                                    }
                                }
                                Keys.onReturnPressed: {
                                    keyRoot.forceActiveFocus();
                                    controller.applyByIndex(controller.currentIndex);
                                }
                                Keys.onEnterPressed: {
                                    keyRoot.forceActiveFocus();
                                    controller.applyByIndex(controller.currentIndex);
                                }
                                Keys.onDownPressed: keyRoot.forceActiveFocus()
                            }
                        }
                    }

                    // Random button
                    Rectangle {
                        width: 28
                        height: 28
                        radius: 14
                        color: randMouse.containsMouse ? "#22FFFFFF" : "transparent"
                        Behavior on color { ColorAnimation { duration: 130 } }

                        Kirigami.Icon {
                            anchors.centerIn: parent
                            width: 15
                            height: 15
                            source: controller.icons.shuffle
                            isMask: true
                            color: randMouse.containsMouse ? "#FFFFFF" : "#C4CCD8"
                        }

                        MouseArea {
                            id: randMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: controller.selectRandom()
                        }

                        ToolTip.visible: randMouse.containsMouse
                        ToolTip.delay: 450
                        ToolTip.text: "Random wallpaper (R)"
                    }

                    // Settings gear button
                    Rectangle {
                        width: 28
                        height: 28
                        radius: 14
                        color: root.settingsOpen
                            ? Qt.rgba(activeAccent.r, activeAccent.g, activeAccent.b, 0.28)
                            : (settingsMouse.containsMouse ? "#22FFFFFF" : "transparent")
                        border.color: root.settingsOpen
                            ? Qt.rgba(activeAccent.r, activeAccent.g, activeAccent.b, 0.7)
                            : "transparent"
                        border.width: 1
                        Behavior on color { ColorAnimation { duration: 130 } }

                        Kirigami.Icon {
                            anchors.centerIn: parent
                            width: 15
                            height: 15
                            source: controller.icons.settings
                            isMask: true
                            color: root.settingsOpen || settingsMouse.containsMouse ? "#FFFFFF" : "#C4CCD8"
                        }

                        MouseArea {
                            id: settingsMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.settingsOpen = !root.settingsOpen
                        }

                        ToolTip.visible: settingsMouse.containsMouse
                        ToolTip.delay: 450
                        ToolTip.text: "Settings"
                    }

                    // Close button
                    Rectangle {
                        width: 28
                        height: 28
                        radius: 14
                        color: closeMouse.containsMouse ? "#3CE05260" : "transparent"
                        Behavior on color { ColorAnimation { duration: 130 } }

                        Kirigami.Icon {
                            anchors.centerIn: parent
                            width: 14
                            height: 14
                            source: controller.icons.close
                            isMask: true
                            color: closeMouse.containsMouse ? "#FF808C" : "#AEB7C4"
                        }

                        MouseArea {
                            id: closeMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                root.closing = true;
                                controller.closePicker();
                            }
                        }

                        ToolTip.visible: closeMouse.containsMouse
                        ToolTip.delay: 450
                        ToolTip.text: "Close (Esc)"
                    }
                }
            }

            // Seamless Infinite Circular Accordion Card Carousel
            Item {
                id: carouselBox
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: false

                readonly property int totalCount: controller.wallpaperCount
                readonly property int modelRev: controller.modelRevision
                readonly property bool infiniteLoop: totalCount >= 9
                readonly property int slotCount: infiniteLoop ? 15 : totalCount

                property int virtualIndex: controller.currentIndex
                property bool snapVisual: false
                property real visualPos: virtualIndex
                property real wheelAccum: 0
                property var previewOverrides: ({})

                Behavior on visualPos {
                    enabled: !carouselBox.snapVisual
                    NumberAnimation { duration: 250; easing.type: Easing.OutCubic }
                }

                function stepBy(delta) {
                    if (totalCount <= 0) return;
                    if (infiniteLoop) {
                        virtualIndex += delta;
                        controller.currentIndex = ((virtualIndex % totalCount) + totalCount) % totalCount;
                    } else {
                        var next = ((virtualIndex + delta) % totalCount + totalCount) % totalCount;
                        virtualIndex = next;
                        controller.currentIndex = next;
                    }
                }

                function resetToCurrent() {
                    previewOverrides = ({});
                    snapVisual = true;
                    virtualIndex = controller.currentIndex;
                    snapVisual = false;
                }

                Connections {
                    target: controller
                    function onWallpapersChanged() {
                        carouselBox.resetToCurrent();
                    }
                    function onPreviewReady(path, uri) {
                        var m = Object.assign({}, carouselBox.previewOverrides);
                        m[path] = uri;
                        carouselBox.previewOverrides = m;
                    }
                }

                WheelHandler {
                    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                    onWheel: function(event) {
                        if (root.settingsOpen) return;
                        var delta = Math.abs(event.angleDelta.y) >= Math.abs(event.angleDelta.x)
                            ? event.angleDelta.y
                            : event.angleDelta.x;
                        if (delta === 0) return;
                        carouselBox.wheelAccum += delta;
                        var steps = 0;
                        while (carouselBox.wheelAccum >= 120 && steps < 3) {
                            carouselBox.stepBy(-1);
                            carouselBox.wheelAccum -= 120;
                            steps++;
                        }
                        while (carouselBox.wheelAccum <= -120 && steps < 3) {
                            carouselBox.stepBy(1);
                            carouselBox.wheelAccum += 120;
                            steps++;
                        }
                        if (steps >= 3) {
                            carouselBox.wheelAccum = 0;
                        }
                        event.accepted = true;
                    }
                }

                Repeater {
                    model: carouselBox.slotCount

                    delegate: Item {
                        id: cardRoot
                        readonly property int k: carouselBox.infiniteLoop
                            ? Math.round((carouselBox.visualPos - index) / 15.0) * 15 + index
                            : index
                        readonly property int itemIndex: carouselBox.totalCount > 0
                            ? ((k % carouselBox.totalCount) + carouselBox.totalCount) % carouselBox.totalCount
                            : 0
                        readonly property var itemData: (carouselBox.modelRev >= 0 && carouselBox.totalCount > 0)
                            ? controller.itemAt(itemIndex)
                            : null
                        readonly property color cardAccent: (itemData && itemData.accent)
                            ? Qt.color(itemData.accent)
                            : "#3C8CE7"

                        readonly property real d: k - carouselBox.visualPos
                        readonly property real absD: Math.abs(d)
                        readonly property real focusFactor: Math.max(0.0, 1.0 - absD)
                        readonly property bool isCurrent: absD < 0.35

                        readonly property real cardW: 66.0 + (360.0 - 66.0) * focusFactor
                        readonly property real baseH: (296.0 + Math.max(0.0, 1.0 - absD / 3.0) * 52.0) + (404.0 - 348.0) * focusFactor
                        readonly property real cardH: baseH + (!isCurrent && cardMouse.containsMouse ? 14.0 : 0.0)
                        readonly property real xOffset: absD <= 1.0
                            ? d * 222.0
                            : (d > 0 ? 1.0 : -1.0) * (222.0 + (absD - 1.0) * 75.0)

                        readonly property string livePreviewUri: {
                            if (!itemData || !itemData.path) return "";
                            return carouselBox.previewOverrides[itemData.path] || itemData.previewUri || "";
                        }

                        visible: itemData !== null && Boolean(itemData.path) && opacity > 0.01
                        opacity: carouselBox.infiniteLoop ? Math.max(0.0, Math.min(1.0, 7.2 - absD)) : 1.0
                        x: carouselBox.width / 2 + xOffset - cardW / 2
                        y: (carouselBox.height - cardH) / 2
                        width: cardW
                        height: cardH
                        z: Math.round(100 - absD * 10)

                        Behavior on height {
                            enabled: !cardRoot.isCurrent && Math.abs(carouselBox.visualPos - carouselBox.virtualIndex) < 0.01
                            NumberAnimation { duration: 150; easing.type: Easing.OutCubic }
                        }

                        // Soft ambient accent halo behind focused card
                        Rectangle {
                            anchors.centerIn: parent
                            width: parent.width + 16
                            height: parent.height + 16
                            radius: 21
                            color: Qt.rgba(cardRoot.cardAccent.r, cardRoot.cardAccent.g, cardRoot.cardAccent.b, 0.14)
                            opacity: cardRoot.focusFactor
                        }

                        Rectangle {
                            anchors.centerIn: parent
                            width: parent.width + 7
                            height: parent.height + 7
                            radius: 17
                            color: Qt.rgba(cardRoot.cardAccent.r, cardRoot.cardAccent.g, cardRoot.cardAccent.b, 0.22)
                            opacity: cardRoot.focusFactor
                        }

                        Item {
                            id: cardContent
                            anchors.fill: parent
                            visible: true
                            layer.enabled: cardRoot.visible
                            layer.smooth: true
                            layer.effect: ShaderEffect {
                                property real itemWidth: cardContent.width
                                property real itemHeight: cardContent.height
                                property real radius: 16.0
                                fragmentShader: "qrc:/shaders/rounded_card.frag.qsb"
                            }

                            Image {
                                anchors.fill: parent
                                source: (itemData && itemData.thumbUri) ? itemData.thumbUri : ""
                                sourceSize.width: 480
                                sourceSize.height: 480
                                fillMode: Image.PreserveAspectCrop
                                asynchronous: true
                                cache: true
                                smooth: true
                            }

                            // 1:1 native card-cropped WebP AnimatedImage preview
                            AnimatedImage {
                                anchors.fill: parent
                                visible: cardRoot.isCurrent && Boolean(itemData && itemData.isVideo) && controller.animatedPreviewEnabled && cardRoot.livePreviewUri !== ""
                                source: visible ? cardRoot.livePreviewUri : ""
                                playing: visible
                                fillMode: Image.PreserveAspectCrop
                                asynchronous: true
                                cache: false
                                smooth: true
                                opacity: status === AnimatedImage.Ready ? 1.0 : 0.0
                                Behavior on opacity { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }
                            }

                            // Distance-stepped dark veil on side slices
                            Rectangle {
                                anchors.fill: parent
                                color: "#06080D"
                                opacity: {
                                    if (cardRoot.isCurrent) return 0.0;
                                    if (cardMouse.containsMouse) return 0.14;
                                    return Math.min(0.54, 0.24 + cardRoot.absD * 0.06);
                                }
                            }

                            // Subtle bottom footnote scrim
                            Rectangle {
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                height: 64
                                opacity: cardRoot.focusFactor
                                gradient: Gradient {
                                    GradientStop { position: 0.0; color: "#00000000" }
                                    GradientStop { position: 1.0; color: "#C8090B10" }
                                }
                            }

                            // Clean small footnote title only
                            Text {
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                anchors.leftMargin: 16
                                anchors.rightMargin: 16
                                anchors.bottomMargin: 12
                                horizontalAlignment: Text.AlignHCenter
                                elide: Text.ElideRight
                                text: (itemData && itemData.title) ? itemData.title : ""
                                color: "#E8EDF5"
                                font.pixelSize: 12
                                font.weight: Font.Medium
                                opacity: cardRoot.focusFactor * 0.94
                            }
                        }

                        // Crisp border
                        Rectangle {
                            anchors.fill: parent
                            radius: 16
                            color: "transparent"
                            border.width: cardRoot.isCurrent ? 1.5 : 1
                            border.color: cardRoot.isCurrent
                                ? Qt.rgba(cardRoot.cardAccent.r, cardRoot.cardAccent.g, cardRoot.cardAccent.b, 0.88)
                                : (cardMouse.containsMouse ? "#55FFFFFF" : "#20FFFFFF")
                        }

                        MouseArea {
                            id: cardMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (root.settingsOpen) {
                                    root.settingsOpen = false;
                                    return;
                                }
                                if (cardRoot.isCurrent) {
                                    controller.applyByIndex(cardRoot.itemIndex);
                                } else {
                                    carouselBox.stepBy(Math.round(cardRoot.d));
                                }
                            }
                        }
                    }
                }

                // Empty state
                Text {
                    visible: carouselBox.totalCount === 0
                    anchors.centerIn: parent
                    text: "No wallpapers match this filter"
                    color: "#B8C0CC"
                    font.pixelSize: 14
                }
            }
        }
    }

    // Floating in-carousel Settings Popover (anchored under top-right of pill)
    Rectangle {
        id: settingsPanel
        visible: opacity > 0.01
        opacity: root.settingsOpen ? 1.0 : 0.0
        scale: root.settingsOpen ? 1.0 : 0.96
        transformOrigin: Item.TopRight
        width: 312
        height: settingsCol.implicitHeight + 28
        radius: 16
        z: 100
        color: "#DC111319"
        border.color: Qt.rgba(activeAccent.r, activeAccent.g, activeAccent.b, 0.42)
        border.width: 1

        x: {
            var kx = (root.width - keyRoot.width) / 2;
            var px = kx + (keyRoot.width - topPill.width) / 2;
            return Math.max(16, Math.min(root.width - width - 16, px + topPill.width - width));
        }
        y: (root.height - keyRoot.height) / 2 + topPill.height + 8

        onXChanged: if (root.settingsOpen) root.syncBlurRegions()
        onYChanged: if (root.settingsOpen) root.syncBlurRegions()
        onHeightChanged: if (root.settingsOpen) root.syncBlurRegions()

        Keys.onEscapePressed: {
            root.settingsOpen = false;
            keyRoot.forceActiveFocus();
        }

        Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
        Behavior on scale { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }

        MouseArea { anchors.fill: parent }

        component SettingToggleRow: RowLayout {
            property string label: ""
            property bool checked: false
            signal toggled(bool value)
            Layout.fillWidth: true
            spacing: 8

            Text {
                Layout.fillWidth: true
                text: label
                color: "#E2E8F2"
                font.pixelSize: 12
            }

            Rectangle {
                width: 36
                height: 20
                radius: 10
                color: checked
                    ? Qt.rgba(root.activeAccent.r, root.activeAccent.g, root.activeAccent.b, 0.78)
                    : "#2A2F3A"
                Behavior on color { ColorAnimation { duration: 140 } }

                Rectangle {
                    width: 14
                    height: 14
                    radius: 7
                    y: 3
                    x: checked ? 19 : 3
                    color: "#FFFFFF"
                    Behavior on x { NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }
                }

                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: toggled(!checked)
                }
            }
        }

        ColumnLayout {
            id: settingsCol
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 14
            spacing: 11

            Text {
                text: "Wallpicker Settings"
                color: "#FFFFFF"
                font.pixelSize: 13
                font.weight: Font.DemiBold
            }

            Rectangle { Layout.fillWidth: true; height: 1; color: "#1EFFFFFF" }

            // Folder row
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Text {
                    Layout.fillWidth: true
                    elide: Text.ElideMiddle
                    text: controller.wallpaperDir
                    color: "#9AA4B4"
                    font.pixelSize: 11
                }
                Rectangle {
                    width: browseLbl.implicitWidth + 16
                    height: 24
                    radius: 8
                    color: browseMouse.containsMouse ? "#28FFFFFF" : "#18FFFFFF"
                    border.color: "#24FFFFFF"
                    border.width: 1
                    Text {
                        id: browseLbl
                        anchors.centerIn: parent
                        text: "Browse"
                        color: "#E8EEF6"
                        font.pixelSize: 11
                    }
                    MouseArea {
                        id: browseMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: controller.chooseFolder()
                    }
                }
            }

            SettingToggleRow {
                label: "Animated previews"
                checked: controller.animatedPreviewEnabled
                onToggled: function(v) { controller.animatedPreviewEnabled = v; }
            }

            SettingToggleRow {
                label: "KDE & Konsole color sync"
                checked: controller.syncMaterialYou
                onToggled: function(v) { controller.syncMaterialYou = v; }
            }

            SettingToggleRow {
                label: "Kurve visualizer sync"
                checked: controller.syncKurve
                onToggled: function(v) { controller.syncKurve = v; }
            }

            SettingToggleRow {
                label: "Change notifications"
                checked: controller.notificationsEnabled
                onToggled: function(v) { controller.notificationsEnabled = v; }
            }

            // Wallpaper Blur live slider (0 = Off .. 64px)
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4
                RowLayout {
                    Layout.fillWidth: true
                    Text {
                        Layout.fillWidth: true
                        text: "Wallpaper blur"
                        color: "#E2E8F2"
                        font.pixelSize: 12
                    }
                    Text {
                        text: controller.wallpaperBlur === 0 ? "Off" : (controller.wallpaperBlur + "px")
                        color: controller.wallpaperBlur === 0 ? "#8E98A8" : root.activeAccent
                        font.pixelSize: 11
                        font.weight: Font.DemiBold
                    }
                }
                Slider {
                    id: blurSlider
                    Layout.fillWidth: true
                    implicitHeight: 22
                    focusPolicy: Qt.NoFocus
                    from: 0
                    to: 64
                    stepSize: 2
                    value: controller.wallpaperBlur
                    onMoved: controller.wallpaperBlur = Math.round(value)

                    background: Rectangle {
                        x: blurSlider.leftPadding
                        y: blurSlider.topPadding + blurSlider.availableHeight / 2 - height / 2
                        width: blurSlider.availableWidth
                        height: 4
                        radius: 2
                        color: "#28FFFFFF"

                        Rectangle {
                            width: blurSlider.visualPosition * parent.width
                            height: parent.height
                            radius: 2
                            color: root.activeAccent
                        }
                    }

                    handle: Rectangle {
                        x: blurSlider.leftPadding + blurSlider.visualPosition * (blurSlider.availableWidth - width)
                        y: blurSlider.topPadding + blurSlider.availableHeight / 2 - height / 2
                        width: 14
                        height: 14
                        radius: 7
                        color: "#FFFFFF"
                        border.color: root.activeAccent
                        border.width: 2
                    }
                }
            }

            // Target Monitor selector
            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                Text {
                    Layout.fillWidth: true
                    text: "Apply to"
                    color: "#E2E8F2"
                    font.pixelSize: 12
                }
                Repeater {
                    model: [
                        { label: "Primary", val: 0 },
                        { label: "All Monitors", val: -1 }
                    ]
                    delegate: Rectangle {
                        readonly property bool active: controller.targetScreen === modelData.val
                        width: scrLbl.implicitWidth + 14
                        height: 22
                        radius: 7
                        color: active ? Qt.rgba(root.activeAccent.r, root.activeAccent.g, root.activeAccent.b, 0.34) : "#16FFFFFF"
                        border.color: active ? root.activeAccent : "transparent"
                        border.width: 1
                        Text {
                            id: scrLbl
                            anchors.centerIn: parent
                            text: modelData.label
                            color: active ? "#FFFFFF" : "#AEB7C4"
                            font.pixelSize: 11
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: controller.targetScreen = modelData.val
                        }
                    }
                }
            }

            // Background Dim selector
            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                Text {
                    Layout.fillWidth: true
                    text: "Background dim"
                    color: "#E2E8F2"
                    font.pixelSize: 12
                }
                Repeater {
                    model: [
                        { label: "Off", val: 0.0 },
                        { label: "Light", val: 0.12 },
                        { label: "Dark", val: 0.32 }
                    ]
                    delegate: Rectangle {
                        readonly property bool active: Math.abs(controller.backdropOpacity - modelData.val) < 0.04
                        width: dimLbl.implicitWidth + 14
                        height: 22
                        radius: 7
                        color: active ? Qt.rgba(root.activeAccent.r, root.activeAccent.g, root.activeAccent.b, 0.34) : "#16FFFFFF"
                        border.color: active ? root.activeAccent : "transparent"
                        border.width: 1
                        Text {
                            id: dimLbl
                            anchors.centerIn: parent
                            text: modelData.label
                            color: active ? "#FFFFFF" : "#AEB7C4"
                            font.pixelSize: 11
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: controller.backdropOpacity = modelData.val
                        }
                    }
                }
            }

            // Transition Duration selector
            RowLayout {
                Layout.fillWidth: true
                spacing: 5
                Text {
                    Layout.fillWidth: true
                    text: "Transition"
                    color: "#E2E8F2"
                    font.pixelSize: 12
                }
                Repeater {
                    model: [600, 900, 1100, 1500]
                    delegate: Rectangle {
                        readonly property bool active: controller.transitionDurationMs === modelData
                        width: trLbl.implicitWidth + 12
                        height: 22
                        radius: 7
                        color: active ? Qt.rgba(root.activeAccent.r, root.activeAccent.g, root.activeAccent.b, 0.34) : "#16FFFFFF"
                        border.color: active ? root.activeAccent : "transparent"
                        border.width: 1
                        Text {
                            id: trLbl
                            anchors.centerIn: parent
                            text: (modelData / 1000).toFixed(1) + "s"
                            color: active ? "#FFFFFF" : "#AEB7C4"
                            font.pixelSize: 11
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: controller.transitionDurationMs = modelData
                        }
                    }
                }
            }

            Rectangle { Layout.fillWidth: true; height: 1; color: "#1EFFFFFF" }

            // Rebuild preview cache action
            Rectangle {
                Layout.fillWidth: true
                height: 28
                radius: 9
                color: rebuildMouse.containsMouse ? "#24FFFFFF" : "#14FFFFFF"
                border.color: "#22FFFFFF"
                border.width: 1
                Text {
                    anchors.centerIn: parent
                    text: "Refresh Wallpapers & Preview Cache"
                    color: "#D5DCE6"
                    font.pixelSize: 11
                }
                MouseArea {
                    id: rebuildMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        controller.clearPreviewCache();
                        root.settingsOpen = false;
                    }
                }
            }
        }
    }
}
