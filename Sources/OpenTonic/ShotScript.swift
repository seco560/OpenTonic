import Foundation
import TonicCore

/// OPENTONIC_SHOT_DO, for the development shots (docs/BUILD.md "Shots of the macOS app"): things done to the game at given
/// times while the shots are taken, as the probe's commands of the same names (core/tests/probe.c): "seconds command
/// arguments", ";" between them. Persos by their id, 0 = Ed.
@MainActor struct ShotScript {
    private struct Step {
        let at: Double
        let command: String
        let numbers: [Float]
    }
    private var steps: [Step]
    private var sight: Int32 = 0
    private var sightUp: Float = 0

    init(_ text: String) {
        steps = text.split(separator: ";").compactMap { item in
            let words = item.split(separator: " ")
            guard words.count >= 2, let at = Double(words[0]) else { return nil }
            return Step(at: at, command: String(words[1]), numbers: words.dropFirst(2).compactMap { Float($0) })
        }.sorted { $0.at < $1.at }
    }

    /// A frame: the steps whose time has come, then the look kept on what `sight` named.
    mutating func run(_ v: UnsafeMutablePointer<tc_viewer>, clock: Double) {
        while let step = steps.first, clock >= step.at {
            steps.removeFirst()
            perform(step, v)
        }
        guard sight != 0, let p = tc_viewer_player(v), let to = ai(sight, v)?.pointee.position else { return }
        let from = p.pointee.position
        let dx = to.x - from.x, dy = to.y - from.y
        v.pointee.camera.yaw = .pi - atan2f(dx, -dy)
        v.pointee.camera.pitch = atan2f(to.z + sightUp - (from.z + 1.3), hypotf(dx, dy))
    }

    private func ai(_ id: Int32, _ v: UnsafeMutablePointer<tc_viewer>) -> UnsafeMutablePointer<tc_ai_perso>? {
        guard let cast = tc_viewer_cast(v) else { return nil }
        if id == 0 { return cast.pointee.main }
        let found = (0..<Int(cast.pointee.count)).first { cast.pointee.actors[$0].entry.pointee.id == id }
        return found.map { cast.pointee.actors[$0].ai }
    }

    private mutating func perform(_ step: Step, _ v: UnsafeMutablePointer<tc_viewer>) {
        let n = step.numbers
        switch (step.command, n.count) {
        case ("firstperson", 0): tc_viewer_toggle_first_person(v)
        case ("daylight", 0): _ = tc_viewer_next_daylight(v)  // the N key: custom gameplay's next time of day
        case ("lighting", 0): tc_viewer_cycle_lighting(v)  // the L key, not saved: the original's lighting <-> the port's
        case ("place", 3...):  // x y z [heading]
            guard let p = tc_viewer_player(v) else { return }
            tc_player_teleport(UnsafeMutablePointer(mutating: p), tc_vec3(x: n[0], y: n[1], z: n[2]),
                               n.count > 3 ? n[3] : p.pointee.heading)
            tc_viewer_recenter_camera(v)
        case ("cam", 5):  // x y z yaw pitch (degrees): free-fly, there, the whole level drawn
            if v.pointee.playing { tc_viewer_toggle_play(v) }
            if v.pointee.sectors != nil { for _ in 0..<2 where v.pointee.sector_mode != TC_VS_ALL { tc_viewer_cycle_sectors(v) } }
            v.pointee.camera.position = tc_vec3(x: n[0], y: n[1], z: n[2])
            v.pointee.camera.yaw = n[3] * .pi / 180
            v.pointee.camera.pitch = n[4] * .pi / 180
        case ("sight", 1...): (sight, sightUp) = (Int32(n[0]), n.count > 1 ? n[1] : 0)  // perso [how far above its place]
        case ("force", 2): if let p = ai(Int32(n[0]), v) { tc_ai_force_behaviour(p, UInt16(n[1])) }
        case ("setdsg", 3): if let p = ai(Int32(n[0]), v) { tc_ai_dsgvar_set_float(p, UInt32(n[1]), n[2]) }
        case ("value", 2):
            guard let cast = tc_viewer_cast(v), n[0] >= 0, n[0] < 31 else { return }
            withUnsafeMutableBytes(of: &UnsafeMutablePointer(mutating: cast).pointee.globals.values) {
                $0.bindMemory(to: Int16.self)[Int(n[0])] = Int16(n[1])
            }
        default: print("OPENTONIC_SHOT_DO: \(step.command) with \(n.count) numbers?")
        }
    }
}
