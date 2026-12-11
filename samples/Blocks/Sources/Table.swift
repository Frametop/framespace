import FrameSpaceHands
import RealityKit
import SwiftUI

/// What meets what: fingers push blocks, and nothing else of theirs.
extension CollisionGroup {
    static let blocks = CollisionGroup(rawValue: 1 << 1)
    static let furniture = CollisionGroup(rawValue: 1 << 2)
    static let fingers = CollisionGroup(rawValue: 1 << 3)
}

/// A block, where it belongs, and what drags it.
struct BlockComponent: Component {
    enum Drag: Equatable {
        case none
        /// From where it's dragged by to its middle.
        case byLaser(SIMD3<Float>)
        case byHand
        /// A drag that's nothing to it: a hand has it.
        case refused
    }
    let home: SIMD3<Float>
    var drag = Drag.none
}

/// A table with a wall of blocks on it, and the floor they fall on.
@MainActor enum Table {
    static let height: Float = 0.85
    static let distance: Float = 0.55
    static let side: Float = 0.045

    /// `root` is on the floor at the viewer's feet.
    static func furnish(_ root: Entity) {
        root.addChild(slab([0.8, 0.03, 0.4], top: [0, height, -distance], material: SimpleMaterial(color: .brown, isMetallic: false)))
        root.addChild(slab([6, 0.1, 6], top: .zero, material: nil))
        let colours: [UIColor] = [.systemRed, .systemOrange, .systemYellow, .systemGreen, .systemBlue, .systemPurple]
        // a wall five wide, each row one fewer
        for row in 0..<5 {
            for k in 0..<(5 - row) {
                let x = (Float(k) - Float(4 - row) / 2) * (side + 0.004)
                let home = SIMD3<Float>(x, height + (Float(row) + 0.5) * side, -distance)
                root.addChild(block(home, colours[(row + k) % colours.count]))
            }
        }
    }

    static func stack(_ root: Entity) {
        for block in root.children {
            guard let home = block.components[BlockComponent.self]?.home else { continue }
            block.components[PhysicsBodyComponent.self]?.mode = .dynamic
            block.transform = Transform(translation: home)
            block.components.set(PhysicsMotionComponent())
        }
    }

    private static func block(_ home: SIMD3<Float>, _ colour: UIColor) -> Entity {
        let e = ModelEntity(mesh: .generateBox(size: side, cornerRadius: 0.004), materials: [SimpleMaterial(color: colour, isMetallic: false)])
        e.name = "block"
        e.position = home
        let shape = ShapeResource.generateBox(size: SIMD3<Float>(repeating: side))
        e.components.set(CollisionComponent(shapes: [shape], filter: CollisionFilter(group: .blocks, mask: .all)))
        var body = PhysicsBodyComponent(massProperties: .init(mass: 0.05), material: .generate(friction: 0.7, restitution: 0.1), mode: .dynamic)
        body.isContinuousCollisionDetectionEnabled = true   // thrown, it's fast
        e.components.set(body)
        e.components.set(InputTargetComponent())
        e.components.set(HoverEffectComponent())
        e.components.set(BlockComponent(home: home))
        e.components.set(HoldableComponent(size: SIMD3<Float>(repeating: side)))   // hands pick it up
        return e
    }

    private static func slab(_ size: SIMD3<Float>, top: SIMD3<Float>, material: SimpleMaterial?) -> Entity {
        let e = Entity()
        if let material { e.components.set(ModelComponent(mesh: .generateBox(size: size, cornerRadius: 0.01), materials: [material])) }
        e.position = top - [0, size.y / 2, 0]
        e.components.set(CollisionComponent(shapes: [.generateBox(size: size)], filter: CollisionFilter(group: .furniture, mask: .blocks)))
        e.components.set(PhysicsBodyComponent(massProperties: .default, material: .generate(friction: 0.7, restitution: 0.1), mode: .static))
        return e
    }
}
