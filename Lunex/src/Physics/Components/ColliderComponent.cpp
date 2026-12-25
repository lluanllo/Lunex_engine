#include "stpch.h"
#include "ColliderComponent.h"
#include "../PhysicsWorld.h"
#include "../PhysicsUtils.h"

namespace Lunex {

    ColliderComponent::~ColliderComponent()
    {
        Cleanup();
    }

    void ColliderComponent::Cleanup()
    {
        m_Shape.reset();
    }

    void ColliderComponent::CreateBoxShape(const glm::vec3& halfExtents)
    {
        Cleanup();
        m_ShapeType = ShapeType::Box;
        m_Shape = std::make_unique<btBoxShape>(PhysicsUtils::ToBullet(halfExtents));
        
        // ? CRITICAL: Set proper collision margin
        m_Shape->setMargin(0.04f); // 4cm margin for stable collisions
    }

    void ColliderComponent::CreateSphereShape(float radius)
    {
        Cleanup();
        m_ShapeType = ShapeType::Sphere;
        m_Shape = std::make_unique<btSphereShape>(radius);
        
        // ? Spheres already have good margin by default, but set explicitly
        m_Shape->setMargin(0.04f);
    }

    void ColliderComponent::CreateCapsuleShape(float radius, float height)
    {
        Cleanup();
        m_ShapeType = ShapeType::Capsule;
        // btCapsuleShape: height is total height (including hemisphere caps)
        m_Shape = std::make_unique<btCapsuleShape>(radius, height);
        
        // ? Set margin
        m_Shape->setMargin(0.04f);
    }

    void ColliderComponent::CreateCylinderShape(const glm::vec3& halfExtents)
    {
        Cleanup();
        m_ShapeType = ShapeType::Cylinder;
        m_Shape = std::make_unique<btCylinderShape>(PhysicsUtils::ToBullet(halfExtents));
        
        // ? Set margin
        m_Shape->setMargin(0.04f);
    }

    void ColliderComponent::CreateConeShape(float radius, float height)
    {
        Cleanup();
        m_ShapeType = ShapeType::Cone;
        m_Shape = std::make_unique<btConeShape>(radius, height);
        
        // ? Set margin
        m_Shape->setMargin(0.04f);
    }

    void ColliderComponent::CreateConvexHullShape(const std::vector<glm::vec3>& vertices)
    {
        UseShape(MakeConvexHull(vertices), ShapeType::ConvexHull);
    }

    void ColliderComponent::CreateTriangleMeshShape(const std::vector<glm::vec3>& vertices,
                                                     const std::vector<uint32_t>& indices)
    {
        UseShape(MakeTriangleMesh(vertices, indices), ShapeType::TriangleMesh);
    }

    void ColliderComponent::UseShape(std::shared_ptr<btCollisionShape> shape, ShapeType type)
    {
        Cleanup();
        m_ShapeType = type;
        m_Shape = std::move(shape);
    }

    std::shared_ptr<btCollisionShape> ColliderComponent::MakeConvexHull(const std::vector<glm::vec3>& vertices)
    {
        auto convexHull = std::make_shared<btConvexHullShape>();
        for (const auto& vertex : vertices)
            convexHull->addPoint(PhysicsUtils::ToBullet(vertex), false);

        convexHull->recalcLocalAabb();
        convexHull->optimizeConvexHull();
        convexHull->setMargin(0.04f);
        return convexHull;
    }

    std::shared_ptr<btCollisionShape> ColliderComponent::MakeTriangleMesh(const std::vector<glm::vec3>& vertices, const std::vector<uint32_t>& indices)
    {
        // Bullet reads the triangles from here for as long as the shape lives
        struct Cooked
        {
            std::vector<btVector3> Vertices;
            std::vector<int> Indices;
            std::unique_ptr<btTriangleIndexVertexArray> Triangles;
            std::unique_ptr<btBvhTriangleMeshShape> Shape;   // (last: destroyed first)
        };
        auto cooked = std::make_shared<Cooked>();
        cooked->Vertices.reserve(vertices.size());
        for (const auto& v : vertices) cooked->Vertices.push_back(PhysicsUtils::ToBullet(v));
        cooked->Indices.assign(indices.begin(), indices.end());

        cooked->Triangles = std::make_unique<btTriangleIndexVertexArray>(
            static_cast<int>(cooked->Indices.size() / 3), cooked->Indices.data(), static_cast<int>(3 * sizeof(int)),
            static_cast<int>(cooked->Vertices.size()), reinterpret_cast<btScalar*>(cooked->Vertices.data()), static_cast<int>(sizeof(btVector3)));

        // Static bodies only
        cooked->Shape = std::make_unique<btBvhTriangleMeshShape>(cooked->Triangles.get(), true);
        cooked->Shape->setMargin(0.04f);
        return { cooked, cooked->Shape.get() };
    }

    void ColliderComponent::CreateCompoundShape()
    {
        Cleanup();
        m_ShapeType = ShapeType::Box; // Generic type for compound
        auto compound = std::make_shared<btCompoundShape>();
        
        // ? Set margin for compound
        compound->setMargin(0.04f);
        
        m_Shape = std::move(compound);
    }

    void ColliderComponent::AddChildShape(btCollisionShape* shape, const glm::vec3& position, const glm::quat& rotation)
    {
        if (!m_Shape || !shape)
            return;

        btCompoundShape* compound = dynamic_cast<btCompoundShape*>(m_Shape.get());
        if (!compound)
            return;

        btTransform localTransform;
        localTransform.setOrigin(PhysicsUtils::ToBullet(position));
        localTransform.setRotation(PhysicsUtils::ToBullet(rotation));

        compound->addChildShape(localTransform, shape);
    }

    void ColliderComponent::SetOffset(const glm::vec3& position, const glm::quat& rotation)
    {
        m_OffsetPosition = position;
        m_OffsetRotation = rotation;
    }

    btTransform ColliderComponent::GetOffset() const
    {
        return btTransform(PhysicsUtils::ToBullet(m_OffsetRotation), PhysicsUtils::ToBullet(m_OffsetPosition));
    }

} // namespace Lunex
