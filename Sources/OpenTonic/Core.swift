import Foundation
import simd
import TonicCore

// Thin Swift wrappers over the portable C core (core/). The core owns level data, collision, Ed's controller and
// the viewer's logic (tc_viewer.h); these classes only read files and manage lifetimes.

struct CoreError: Error, CustomStringConvertible {
    let description: String
}

func float4x4(_ m: tc_mat4) -> simd_float4x4 { unsafeBitCast(m, to: simd_float4x4.self) }  // both column-major 4x4
extension SIMD3 where Scalar == Float {
    init(_ v: tc_vec3) { self.init(v.x, v.y, v.z) }
}

/// A .ttlv level loaded by tc_level_load (file read here, parsed in C) at a stable address, because the viewer points
/// into it. Freed on deinit.
final class Level {
    let pointer: UnsafeMutablePointer<tc_level>
    let folder: URL
    let url: URL

    init(url: URL) throws {
        let data = try Data(contentsOf: url)
        let p = UnsafeMutablePointer<tc_level>.allocate(capacity: 1)
        p.initialize(to: tc_level())
        let r = data.withUnsafeBytes { tc_level_load(p, $0.bindMemory(to: UInt8.self).baseAddress, data.count) }
        guard r == TC_OK else {
            p.deallocate()  // left empty by tc_level_load
            throw CoreError(description: String(cString: tc_result_string(r)))
        }
        pointer = p
        self.url = url
        folder = url.deletingLastPathComponent()
    }

    deinit { tc_level_free(pointer); pointer.deallocate() }

    var raw: tc_level { pointer.pointee }
    /// File name without extension ("bar").
    var name: String { url.deletingPathExtension().lastPathComponent }
    /// Texture files, resolved against the .ttlv's folder.
    var textures: [URL] {
        (0..<Int(raw.texture_count)).map { folder.appendingPathComponent(String(cString: raw.textures[$0]!)) }
    }
    /// The same, a skin's own copy instead where it has one (tc_skin_texture_path: Skins/<skin>/... beside Textures).
    func textures(skin: String) -> [URL] {
        let plain = textures
        guard !skin.isEmpty else { return plain }
        var buf = [CChar](repeating: 0, count: 512)
        return (0..<Int(raw.texture_count)).map { i in
            guard tc_skin_texture_path(raw.textures[i], skin, &buf, buf.count) > 0 else { return plain[i] }
            let path = String(decoding: buf.prefix { $0 != 0 }.map { UInt8(bitPattern: $0) }, as: UTF8.self)
            let url = folder.appendingPathComponent(path)
            return FileManager.default.fileExists(atPath: url.path) ? url : plain[i]
        }
    }
}

/// The SSX courses' best times (tc_viewer_set_course_record, custom gameplay): milliseconds per level, kept across
/// launches in UserDefaults ("courseRecord.<level>"; none: no record yet, the first run shows only its own clock).
enum CourseRecords {
    private static func key(_ level: String) -> String { "courseRecord.\(level)" }
    static func handIn(_ v: UnsafeMutablePointer<tc_viewer>, level: String) {
        tc_viewer_set_course_record(v, UInt32(clamping: UserDefaults.standard.integer(forKey: key(level))))
    }
    /// After a live frame: a run that beat the record (or the first to finish) is kept.
    static func keep(_ v: UnsafeMutablePointer<tc_viewer>, level: String) {
        var ms: UInt32 = 0
        if tc_viewer_take_course_record(v, &ms) { UserDefaults.standard.set(Int(ms), forKey: key(level)) }
    }
}

/// The core's viewer (tc_viewer.h): cameras, play mode (Ed's AI from the .ttai next to the .ttlv, or the simple
/// controller), settings and the per-frame draw list. Keeps its level alive.
final class Viewer {
    let raw: UnsafeMutablePointer<tc_viewer>
    let level: Level

    /// carry: arriving through a portal (the last level's `pendingLevel`). seed: the random stream (a recording's when
    /// playing one back; 0: a fresh one). recorder: records this level (Recording), nil: not.
    init(level: Level, carry: tc_viewer_carry? = nil, seed: UInt32 = 0, recorder: OpaquePointer? = nil) throws {
        let v = UnsafeMutablePointer<tc_viewer>.allocate(capacity: 1)
        let aiURL = level.url.deletingPathExtension().appendingPathExtension("ttai")
        let ai = try? Data(contentsOf: aiURL)
        var carried = carry ?? tc_viewer_carry()
        let r = level.name.withCString { name in
            (ai ?? Data()).withUnsafeBytes { bytes in
                withUnsafePointer(to: &carried) { carryPointer in
                    var desc = tc_viewer_desc(level: level.pointer, ai_data: ai != nil ? bytes.baseAddress : nil,
                                              ai_size: ai?.count ?? 0, level_name: name,
                                              carry: carry != nil ? carryPointer : nil,
                                              seed: seed != 0 ? seed : UInt32.random(in: 1...UInt32.max), recorder: recorder)
                    return tc_viewer_init(v, &desc)  // copies the model, the name and the carry
                }
            }
        }
        guard r == TC_OK else {
            v.deallocate()  // left empty by tc_viewer_init
            throw CoreError(description: String(cString: tc_result_string(r)))
        }
        if ai != nil, v.pointee.ai_result != TC_OK {
            print("\(aiURL.lastPathComponent): \(String(cString: tc_result_string(v.pointee.ai_result)))")
        }
        raw = v
        self.level = level
        // The debug menu's survey, from the levels' folder (tools/ttre/progress.py; none is fine: the menu says so).
        if let survey = try? Data(contentsOf: level.folder.appendingPathComponent("progress.ttpg")) {
            let sr = survey.withUnsafeBytes { tc_viewer_set_survey(v, $0.baseAddress, survey.count) }
            if sr != TC_OK { print("progress.ttpg: \(String(cString: tc_result_string(sr)))") }
        }
        // The game's HUD: its texts, fonts and atlas, from the levels' folder (tools/ttre/hud.py; none: no HUD).
        // The Special Edition's levels (out/se/ttlv) have none of their own: the retail one (out/ttlv).
        if let hud = (try? Data(contentsOf: level.folder.appendingPathComponent("hud.tthd")))
            ?? (try? Data(contentsOf: level.folder.appendingPathComponent("../../ttlv/hud.tthd"))) {
            let hr = hud.withUnsafeBytes { tc_viewer_set_hud(v, $0.baseAddress, hud.count) }
            if hr != TC_OK { print("hud.tthd: \(String(cString: tc_result_string(hr)))") }
        }
        CourseRecords.handIn(v, level: level.name)
    }

    deinit { tc_viewer_free(raw); raw.deallocate() }

    var playing: Bool { raw.pointee.playing }
    var canPlay: Bool { tc_viewer_can_play(raw) }
    var aiActive: Bool { tc_viewer_ai_active(raw) }
    /// The title's status changes by itself (the AI, the light persos): refresh it often.
    var statusLive: Bool { tc_viewer_status_live(raw) }
    var stats: tc_view_stats { raw.pointee.stats }

    /// What to draw over the frame this frame (screen transitions, black, the loading screen).
    var overlay: tc_view_overlay {
        var o = tc_view_overlay()
        tc_viewer_overlay(raw, &o)
        return o
    }
    /// After a red portal's loading screen: the level to open and what Ed brings along (a copy).
    var pendingLevel: tc_viewer_carry? { tc_viewer_pending_level(raw)?.pointee }
    /// The transition textures, relative to the level folder.
    var effectTextures: [String] {
        (0..<tc_viewer_effect_count(raw)).map { String(cString: tc_viewer_effect_texture(raw, $0)) }
    }

    /// The settings readout for the title bar ("view: anim 1.00×, ..."); extra = the app's own settings after the FOV.
    func status(extra: String = "") -> String {
        var buf = [CChar](repeating: 0, count: 512)
        tc_viewer_status(raw, extra, &buf, buf.count)
        return String(decoding: buf.prefix { $0 != 0 }.map { UInt8(bitPattern: $0) }, as: UTF8.self)
    }
}
