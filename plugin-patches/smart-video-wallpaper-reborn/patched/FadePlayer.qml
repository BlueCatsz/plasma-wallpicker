import QtQuick
import QtMultimedia
import "code/utils.js" as Utils
import "code/enum.js" as Enum

Item {
    id: root
    property var currentSource: Utils.createVideo("")
    property real volume: 1.0
    property bool muted: true
    property real playbackRate: 1
    property int fillMode
    property bool crossfadeEnabled: false
    property int targetCrossfadeDuration: 1000
    property bool multipleVideos: false
    property int lastVideoPosition: 0
    property bool restoreLastPosition: true
    property bool debugEnabled: false
    property int changeWallpaperMode: Enum.ChangeWallpaperMode.Slideshow
    property int changeWallpaperTimerSeconds: 0
    property int changeWallpaperTimerMinutes: 10
    property int changeWallpaperTimerHours: 0
    property int changeWallpaperTimerMs: ((changeWallpaperTimerHours * 60 * 60) + (changeWallpaperTimerMinutes * 60) + changeWallpaperTimerSeconds) * 1000
    property bool resumeLastVideo: true
    property int fillBlurRadius: 32
    property bool fillBlur: true
    property real alternativePlaybackRateGlobal: 0.5
    property bool useAlternativePlaybackRate: false
    property string audioOutputDevice

    // Crossfade must not be longer than the shortest video or the fade becomes glitchy
    // we don't know the length until a video gets played, so the crossfade duration
    // will decrease below the configured duration if needed as videos get played
    // Split the crossfade duration between the two videos. If either video is too short,
    // reduce only it's part of the crossfade duration accordingly
    property int crossfadeMinDurationLast: Math.min(root.targetCrossfadeDuration / 2, otherPlayer.actualDuration / 3)
    property int crossfadeMinDurationCurrent: Math.min(root.targetCrossfadeDuration / 2, player.actualDuration / 3)
    property int crossfadeDuration: {
        if (!root.crossfadeEnabled) {
            return 0;
        } else if (root.changeWallpaperMode === Enum.ChangeWallpaperMode.OnATimer) {
            return Math.min(root.targetCrossfadeDuration, changeWallpaperTimerMs / 3 * 2);
        } else {
            return crossfadeMinDurationLast + crossfadeMinDurationCurrent;
        }
    }

    property bool primaryPlayer: true
    property real reveal1: 1.0
    property real reveal2: 1.0
    property bool pendingReveal1: false
    property bool pendingReveal2: false
    property string activeUrl: ""
    property VideoPlayer player: primaryPlayer ? videoPlayer1 : videoPlayer2
    property VideoPlayer otherPlayer: primaryPlayer ? videoPlayer2 : videoPlayer1
    readonly property alias player1: videoPlayer1
    readonly property alias player2: videoPlayer2

    Timer {
        id: fallbackReveal1
        interval: 350
        onTriggered: {
            if (root.pendingReveal1) {
                root.pendingReveal1 = false;
                revealAnim1.restart();
            }
        }
    }

    Timer {
        id: fallbackReveal2
        interval: 350
        onTriggered: {
            if (root.pendingReveal2) {
                root.pendingReveal2 = false;
                revealAnim2.restart();
            }
        }
    }

    Timer {
        id: retireTimer
        interval: 160
        onTriggered: {
            if (root.primaryPlayer) {
                videoPlayer2.stop();
                videoPlayer2.playerSource = Utils.createVideo("");
            } else {
                videoPlayer1.stop();
                videoPlayer1.playerSource = Utils.createVideo("");
            }
        }
    }

    NumberAnimation {
        id: revealAnim1
        target: root
        property: "reveal1"
        from: 0.001
        to: 1.0
        duration: Math.max(500, Math.min(1200, root.crossfadeDuration))
        easing.type: Easing.InOutCubic
        onFinished: retireTimer.restart()
    }

    NumberAnimation {
        id: revealAnim2
        target: root
        property: "reveal2"
        from: 0.001
        to: 1.0
        duration: Math.max(500, Math.min(1200, root.crossfadeDuration))
        easing.type: Easing.InOutCubic
        onFinished: retireTimer.restart()
    }

    function play() {
        player.play();
    }
    function pause() {
        player.pause();
    }
    function stop() {
        player.stop();
    }
    function next(switchSource, forceSwitch) {
        if ((switchSource && !currentSource.loop) || forceSwitch) {
            setNextSource();
        }
        const nextUrl = root.currentSource ? (root.currentSource.filename ?? "") : "";
        const isNewWallpaper = (nextUrl !== "" && nextUrl !== root.activeUrl) || !!forceSwitch;
        if (!isNewWallpaper) {
            return;
        }
        root.activeUrl = nextUrl;
        if (primaryPlayer) {
            revealAnim1.stop();
            fallbackReveal1.stop();
            pendingReveal1 = false;
            reveal1 = 1.0;
            videoPlayer2.playerSource = root.currentSource;
            videoPlayer2.play();
            root.primaryPlayer = false;
            if (root.crossfadeEnabled && root.crossfadeDuration > 0) {
                reveal2 = 0.0;
                pendingReveal2 = true;
                fallbackReveal2.restart();
            } else {
                reveal2 = 1.0;
                videoPlayer1.stop();
                videoPlayer1.playerSource = Utils.createVideo("");
            }
        } else {
            revealAnim2.stop();
            fallbackReveal2.stop();
            pendingReveal2 = false;
            reveal2 = 1.0;
            videoPlayer1.playerSource = root.currentSource;
            videoPlayer1.play();
            root.primaryPlayer = true;
            if (root.crossfadeEnabled && root.crossfadeDuration > 0) {
                reveal1 = 0.0;
                pendingReveal1 = true;
                fallbackReveal1.restart();
            } else {
                reveal1 = 1.0;
                videoPlayer2.stop();
                videoPlayer2.playerSource = Utils.createVideo("");
            }
        }
    }
    signal setNextSource

    PausableTimer {
        id: changeTimer
        running: root.changeWallpaperMode === Enum.ChangeWallpaperMode.OnATimer && root.player.playing
        interval: root.changeWallpaperTimerMs - (root.crossfadeEnabled ? root.crossfadeMinDurationCurrent : 0)
        repeat: true
        useNewIntervalImmediately: true
        onTriggered: {
            if (root.debugEnabled) {
                console.log("Timer triggered, changing wallpaper");
            }
            root.next(true);
        }
        onIntervalChanged: {
            if (root.debugEnabled) {
                console.log("Timer changed:", interval);
            }
        }
    }

    VideoPlayer {
        id: videoPlayer1
        objectName: "1"
        anchors.fill: parent
        property var playerSource: root.currentSource
        property int actualDuration: duration / playbackRate
        playbackRate: {
            if (root.useAlternativePlaybackRate) {
                return playerSource.alternativePlaybackRate || root.alternativePlaybackRateGlobal;
            }
            return playerSource.playbackRate || root.playbackRate;
        }
        source: playerSource.filename ?? ""
        volume: root.volume
        muted: root.muted
        audioOutputDevice: root.audioOutputDevice
        z: root.primaryPlayer ? 2 : 1
        opacity: root.reveal1 > 0.0 ? 1.0 : 0.0
        layer.enabled: root.reveal1 > 0.0 && root.reveal1 < 0.999
        layer.effect: ShaderEffect {
            property real progress: root.reveal1
            property real aspect: root.height > 0 ? root.width / root.height : 1.777
            property real softness: 0.06
            fragmentShader: Qt.resolvedUrl("radial_wipe.frag.qsb")
        }
        fillMode: root.fillMode
        fillBlur: root.fillBlur
        fillBlurRadius: root.fillBlurRadius
        loops: {
            if (!root.multipleVideos || (root.currentSource.loop && !root.crossfadeEnabled))
                return MediaPlayer.Infinite;
            else if (root.changeWallpaperMode === Enum.ChangeWallpaperMode.Slideshow)
                return 1;
            else
                return MediaPlayer.Infinite;
        }
        onImageReadyChanged: {
            if (imageReady && root.pendingReveal1) {
                root.pendingReveal1 = false;
                fallbackReveal1.stop();
                revealAnim1.restart();
            }
        }
        onPositionChanged: {
            if (root.pendingReveal1 && position > 0) {
                root.pendingReveal1 = false;
                fallbackReveal1.stop();
                revealAnim1.restart();
            }
            if (!root.primaryPlayer) {
                return;
            }
            if (!root.restoreLastPosition) {
                root.lastVideoPosition = position;
            }

            if (root.crossfadeEnabled && root.multipleVideos) {
                if ((position / playbackRate) > (actualDuration - root.crossfadeMinDurationCurrent)) {
                    if (root.changeWallpaperMode === Enum.ChangeWallpaperMode.Slideshow) {
                        root.next(true);
                    } else if (root.changeWallpaperMode === Enum.ChangeWallpaperMode.Never) {
                        root.next(false);
                    }
                }
            }
        }
        onMediaStatusChanged: {
            if (mediaStatus == MediaPlayer.EndOfMedia) {
                if (root.crossfadeEnabled) {
                    return;
                } else if (root.changeWallpaperMode === Enum.ChangeWallpaperMode.Slideshow) {
                    root.next(true);
                }
            }

            if (mediaStatus == MediaPlayer.LoadedMedia && seekable) {
                if (root.restoreLastPosition && root.resumeLastVideo) {
                    if (root.lastVideoPosition < duration) {
                        console.error("RESTORE LAST POSITION:", root.lastVideoPosition);
                        videoPlayer1.position = root.lastVideoPosition;
                    }
                }
                root.restoreLastPosition = false;
            }
        }
        onLoopsChanged: {
            if (primaryPlayer) {
                // needed to correctly update player with new loops value
                let pos = videoPlayer1.position;
                videoPlayer1.stop();
                videoPlayer1.play();
                videoPlayer1.position = pos;
            }
        }
        onPlayingChanged: {
            if (playing) {
                if (root.debugEnabled) {
                    console.log("Player 1 playing");
                }
            }
        }
    }

    VideoPlayer {
        id: videoPlayer2
        objectName: "2"
        anchors.fill: parent
        property var playerSource: Utils.createVideo("")
        property int actualDuration: duration / playbackRate
        playbackRate: {
            if (root.useAlternativePlaybackRate) {
                return playerSource.alternativePlaybackRate || root.alternativePlaybackRateGlobal;
            }
            return playerSource.playbackRate || root.playbackRate;
        }
        source: playerSource.filename ?? ""
        volume: root.volume
        muted: root.muted
        audioOutputDevice: root.audioOutputDevice
        z: root.primaryPlayer ? 1 : 2
        opacity: root.reveal2 > 0.0 ? 1.0 : 0.0
        layer.enabled: root.reveal2 > 0.0 && root.reveal2 < 0.999
        layer.effect: ShaderEffect {
            property real progress: root.reveal2
            property real aspect: root.height > 0 ? root.width / root.height : 1.777
            property real softness: 0.06
            fragmentShader: Qt.resolvedUrl("radial_wipe.frag.qsb")
        }
        fillMode: root.fillMode
        fillBlur: root.fillBlur
        fillBlurRadius: root.fillBlurRadius
        loops: {
            if (!root.multipleVideos || (root.currentSource.loop && !root.crossfadeEnabled))
                return MediaPlayer.Infinite;
            else if (root.changeWallpaperMode === Enum.ChangeWallpaperMode.Slideshow)
                return 1;
            else
                return MediaPlayer.Infinite;
        }
        onImageReadyChanged: {
            if (imageReady && root.pendingReveal2) {
                root.pendingReveal2 = false;
                fallbackReveal2.stop();
                revealAnim2.restart();
            }
        }
        onPositionChanged: {
            if (root.pendingReveal2 && position > 0) {
                root.pendingReveal2 = false;
                fallbackReveal2.stop();
                revealAnim2.restart();
            }
            if (root.primaryPlayer) {
                return;
            }
            root.lastVideoPosition = position;

            if (root.crossfadeEnabled && root.multipleVideos) {
                if ((position / playbackRate) > (actualDuration - root.crossfadeMinDurationCurrent)) {
                    if (root.changeWallpaperMode === Enum.ChangeWallpaperMode.Slideshow) {
                        root.next(true);
                    } else if (root.changeWallpaperMode === Enum.ChangeWallpaperMode.Never) {
                        root.next(false);
                    }
                }
            }
        }
        onMediaStatusChanged: {
            if (mediaStatus == MediaPlayer.EndOfMedia) {
                if (root.crossfadeEnabled) {
                    return;
                } else if (root.changeWallpaperMode === Enum.ChangeWallpaperMode.Slideshow) {
                    root.next(true);
                }
            }
        }
        onLoopsChanged: {
            if (!primaryPlayer) {
                // needed to correctly update player with new loops value
                let pos = videoPlayer2.position;
                videoPlayer2.stop();
                videoPlayer2.play();
                videoPlayer2.position = pos;
            }
        }
        onPlayingChanged: {
            if (playing) {
                if (root.debugEnabled) {
                    console.log("Player 2 playing");
                }
            }
        }
    }
}
