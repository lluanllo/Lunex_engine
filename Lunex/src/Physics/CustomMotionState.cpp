#include "stpch.h"
#include "CustomMotionState.h"
#include "PhysicsUtils.h"
#include <glm/gtc/matrix_transform.hpp>

namespace Lunex {

    CustomMotionState::CustomMotionState(const glm::vec3& position, const glm::quat& rotation, const btTransform& offset)
        : m_Offset(offset), m_OffsetInverse(offset.inverse()), m_Position(position), m_Rotation(rotation)
    {
    }

    void CustomMotionState::getWorldTransform(btTransform& worldTrans) const
    {
        worldTrans = btTransform(PhysicsUtils::ToBullet(m_Rotation), PhysicsUtils::ToBullet(m_Position)) * m_Offset;
    }

    void CustomMotionState::setWorldTransform(const btTransform& worldTrans)
    {
        const btTransform entity = worldTrans * m_OffsetInverse;
        m_Position = PhysicsUtils::GetPosition(entity);
        m_Rotation = PhysicsUtils::GetRotation(entity);

        // TODO: Update entity transform if m_Entity is valid
        // This is where you would call: entity->GetComponent<TransformComponent>().SetTransform(...)
    }

    void CustomMotionState::SetPosition(const glm::vec3& position)
    {
        m_Position = position;
    }

    void CustomMotionState::SetRotation(const glm::quat& rotation)
    {
        m_Rotation = rotation;
    }

    void CustomMotionState::SetTransform(const glm::vec3& position, const glm::quat& rotation)
    {
        m_Position = position;
        m_Rotation = rotation;
    }

    glm::mat4 CustomMotionState::GetTransformMatrix() const
    {
        glm::mat4 transform = glm::translate(glm::mat4(1.0f), m_Position);
        transform *= glm::mat4_cast(m_Rotation);
        return transform;
    }

} // namespace Lunex
