import AVFoundation

/// Level music for the viewer. The level -> track mapping is a user-edited table, because the game
/// picks music at runtime (sound events/AI, not yet decoded):
///   out/audio/music.tsv  lines "<level name><TAB><file in out/audio/music>", '#' comments.
/// Tracks are extracted from the sound banks with vgmstream (see docs/NOTES.md, Audio).
final class Music {
    nonisolated(unsafe) static let shared = Music()

    private var player: AVAudioPlayer?
    private(set) var current: String?
    /// The Special Edition's themes, started by its sectors' sound events (`playTheme`): the music in place of the
    /// table's track, an ambience beside it. Each: its intro once (se_<name>.intro.wav, when it has one), then its loop.
    private final class Theme {
        let file: String
        let gain: Float
        var players: [AVAudioPlayer] = []
        init(file: String, gain: Float) { self.file = file; self.gain = gain }
        func stop() { players.forEach { $0.stop() } }
    }
    private var themes: [Bool: Theme] = [:]  // key: ambience
    var muted = false {  // M: the sound effects follow
        didSet {
            player?.volume = muted ? 0 : volume
            applyThemeVolume()
            Sfx.shared.muted = muted
        }
    }
    /// The menus' MUSIC VOLUME, 0...1, kept across launches.
    var volume = UserDefaults.standard.object(forKey: "musicVolume") as? Float ?? 1 {
        didSet {
            player?.volume = muted ? 0 : volume
            applyThemeVolume()
            UserDefaults.standard.set(volume, forKey: "musicVolume")
        }
    }

    /// Plays the track mapped to `level` (looping), or stops if there is none. `audioDir` = out/audio.
    /// The level picker uses the entry named "menu". A track that is already playing just continues.
    func play(level: String, audioDir: URL) {
        let file = track(for: level, audioDir: audioDir)
        stopTheme(ambience: true)  // a new level: the last one's ambience ends (its music theme with the track below)
        if let file, file == current, player?.isPlaying == true { return }
        stop()
        guard let file else { return }
        let url = audioDir.appendingPathComponent("music").appendingPathComponent(file)
        guard let p = try? AVAudioPlayer(contentsOf: url) else {
            print("Music: cannot open \(url.path)")
            return
        }
        p.numberOfLoops = -1
        p.volume = muted ? 0 : volume
        p.play()
        player = p
        current = file
    }

    private func track(for level: String, audioDir: URL) -> String? {
        guard let table = try? String(contentsOf: audioDir.appendingPathComponent("music.tsv"), encoding: .utf8) else { return nil }
        for line in table.split(separator: "\n") where !line.hasPrefix("#") {
            let cols = line.split(separator: "\t").map { $0.trimmingCharacters(in: .whitespaces) }
            if cols.count >= 2, !cols[1].isEmpty, cols[0].caseInsensitiveCompare(level) == .orderedSame { return cols[1] }
        }
        return nil
    }

    func stop() {
        player?.stop()
        player = nil
        current = nil
        themes.values.forEach { $0.stop() }
        themes = [:]
    }

    /// A Special Edition theme (`file` in audio/music): the music replaces what plays (the table's track or the music
    /// theme), an ambience replaces the ambience. The same theme again just continues.
    func playTheme(_ file: String, ambience: Bool, volume gain: Float, audioDir: URL) {
        guard !file.isEmpty else { return }
        if themes[ambience]?.file == file, themes[ambience]?.players.contains(where: \.isPlaying) == true { return }
        stopTheme(ambience: ambience)
        if !ambience {
            player?.stop()
            player = nil
            current = nil
        }
        let dir = audioDir.appendingPathComponent("music")
        let base = (file as NSString).deletingPathExtension
        // the app bundle holds the tracks as AAC (tools/install_macos.sh encodes every .wav): whichever is there
        func url(_ name: String) -> URL? {
            ["wav", "m4a"].map { dir.appendingPathComponent(name + "." + $0) }
                .first { FileManager.default.fileExists(atPath: $0.path) }
        }
        let theme = Theme(file: file, gain: gain)
        guard let loopURL = url(base), let loop = try? AVAudioPlayer(contentsOf: loopURL) else {
            print("Music: cannot open \(dir.appendingPathComponent(file).path)")
            return
        }
        loop.numberOfLoops = -1
        if let introURL = url(base + ".intro"), let intro = try? AVAudioPlayer(contentsOf: introURL) {
            intro.prepareToPlay()
            loop.prepareToPlay()
            let start = intro.deviceCurrentTime + 0.05
            intro.play(atTime: start)
            loop.play(atTime: start + intro.duration)  // scheduled on the same clock: no gap between the two
            theme.players = [intro, loop]
        } else {
            loop.play()
            theme.players = [loop]
        }
        themes[ambience] = theme
        applyThemeVolume()
    }

    func stopTheme(ambience: Bool) {
        themes[ambience]?.stop()
        themes[ambience] = nil
    }

    private func applyThemeVolume() {
        for t in themes.values { t.players.forEach { $0.volume = muted ? 0 : volume * t.gain } }
    }
}
