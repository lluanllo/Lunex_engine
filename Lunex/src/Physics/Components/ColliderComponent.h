#pragma once

#include "../BulletPhysics.h"
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <memory>
#include <vector>

namespace Lunex {

    /**
     * ColliderComponent - Defines collision shape for physics bodies
     * 
     * Supported shapes:
     * - Box
     * - Sphere
     * - Capsule
     * - Cylinder
     * - Cone
     * - Convex Hull (from mesh)
     * - Triangle Mesh (static only, concave)
     */
    class ColliderComponent
    {
    public:
        enum class ShapeType
        {
            Box,
            Sphere,
            Capsule,
            Cylinder,
            Cone,
            ConvexHull,
            TriangleMesh
        };

        ColliderComponent() = default;
        ~ColliderComponent();

        // Shape creation
        void CreateBoxShape(const glm::vec3& halfExtents);
        void CreateSphereShape(float radius);
        void CreateCapsuleShape(float radius, float height);
        void CreateCylinderShape(const glm::vec3& halfExtents);
        void CreateConeShape(float radius, float height);
        
        // Advanced shapes
        void CreateConvexHullShape(const std::vector<glm::vec3>& vertices);
        void CreateTriangleMeshShape(const std::vector<glm::vec3>& vertices, 
                                     const std::vector<uint32_t>& indices);

        // One made elsewhere, shared with other bodies (MeshShapes)
        void UseShape(std::shared_ptr<btCollisionShape> shape, ShapeType type);
        // The shapes of a mesh, with the data they read
        static std::shared_ptr<btCollisionShape> MakeConvexHull(const std::vector<glm::vec3>& vertices);
        static std::shared_ptr<btCollisionShape> MakeTriangleMesh(const std::vector<glm::vec3>& vertices, const std::vector<uint32_t>& indices);

        // Compound shapes (multiple shapes combined)
        void CreateCompoundShape();
        void AddChildShape(btCollisionShape* shape, const glm::vec3& position, const glm::quat& rotation);

        // Getters
        btCollisionShape* GetShape() const { return m_Shape.get(); }
        ShapeType GetShapeType() const { return m_ShapeType; }
        
        // Where the shape is, seen from the entity (in its axes, already scaled). The body is created there
        void SetOffset(const glm::vec3& position, const glm::quat& rotation = glm::quat(1, 0, 0, 0));
        glm::vec3 GetOffsetPosition() const { return m_OffsetPosition; }
        glm::quat GetOffsetRotation() const { return m_OffsetRotation; }
        btTransform GetOffset() const;

        // Properties
        bool IsValid() const { return m_Shape != nullptr; }

    private:
        void Cleanup();

    private:
        std::shared_ptr<btCollisionShape> m_Shape;
        ShapeType m_ShapeType = ShapeType::Box;
        
        // Local offset
        glm::vec3 m_OffsetPosition = glm::vec3(0.0f);
        glm::quat m_OffsetRotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    };

} // namespace Lunex
