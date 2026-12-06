import RealityKit

/// A planet's path round its parent: how far out, how fast (radians a second), and where it is now.
struct OrbitComponent: Component {
    var radius: Float
    var speed: Float
    var angle: Float = 0
}

/// Moves everything with an OrbitComponent along its circle, every frame.
final class OrbitSystem: System {
    private static let query = EntityQuery(where: .has(OrbitComponent.self))

    required init(scene: RealityKit.Scene) {}

    func update(context: SceneUpdateContext) {
        for entity in context.entities(matching: Self.query, updatingSystemWhen: .rendering) {
            guard var orbit = entity.components[OrbitComponent.self] else { continue }
            orbit.angle += orbit.speed * Float(context.deltaTime)
            entity.components[OrbitComponent.self] = orbit
            entity.position = [cos(orbit.angle) * orbit.radius, 0, sin(orbit.angle) * orbit.radius]
        }
    }
}
