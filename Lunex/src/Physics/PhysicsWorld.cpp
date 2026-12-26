#include "stpch.h"
#include "PhysicsWorld.h"
#include "BodyOwner.h"
#include "PhysicsUtils.h"
#include "Debug/PhysicsDebugDrawer.h"

namespace Lunex {

    PhysicsWorld::PhysicsWorld(const PhysicsConfig& config)
        : m_Config(config)
    {
        Initialize(config);
    }

    PhysicsWorld::~PhysicsWorld()
    {
        Cleanup();
    }

    namespace
    {
        bool IsSolidLevel(const btCollisionObject* o)
        {
            return o && o->isStaticObject() && o->hasContactResponse() && o->getCollisionShape() && o->getCollisionShape()->isConcave();
        }

        // The layers of both, as Bullet does without a filter, and not two hit boxes, nor a hit box and the triangles
        // of the level: with a crowd they are nearly all the pairs there are, and neither can push the other.
        // (Triggers and convex bodies do meet hit boxes: a script may want to know)
        struct PairFilter : btOverlapFilterCallback
        {
            bool needBroadphaseCollision(btBroadphaseProxy* a, btBroadphaseProxy* b) const override
            {
                if (!(a->m_collisionFilterGroup & b->m_collisionFilterMask) || !(b->m_collisionFilterGroup & a->m_collisionFilterMask)) return false;
                const auto* first = static_cast<const btCollisionObject*>(a->m_clientObject);
                const auto* second = static_cast<const btCollisionObject*>(b->m_clientObject);
                if (BodyOwner::IsSoft(first) || BodyOwner::IsSoft(second)) return false;
                // Snow and sand hold what is on them in their own way: their surfaces are for rays, feet and cloth
                if (BodyOwner::IsLoose(first) || BodyOwner::IsLoose(second)) return false;
                if (BodyOwner::IsLightPiece(first) && BodyOwner::IsLightPiece(second)) return false;
                const bool one = BodyOwner::IsHitBox(first), other = BodyOwner::IsHitBox(second);
                return !((one && other) || (one && IsSolidLevel(second)) || (other && IsSolidLevel(first)));
            }
        };
    }

    void PhysicsWorld::Initialize(const PhysicsConfig& config)
    {
        // 1. Collision configuration
        m_CollisionConfiguration = std::make_unique<btDefaultCollisionConfiguration>();

        // 2. Dispatcher
        m_Dispatcher = std::make_unique<btCollisionDispatcher>(m_CollisionConfiguration.get());
        // A heap of rubble has thousands of pairs of pieces with boxes that touch
        m_Dispatcher->setNearCallback([](btBroadphasePair& pair, btCollisionDispatcher& dispatcher, const btDispatcherInfo& info) {
            const auto* a = static_cast<const btCollisionObject*>(pair.m_pProxy0->m_clientObject);
            const auto* b = static_cast<const btCollisionObject*>(pair.m_pProxy1->m_clientObject);
            const bool pieceA = BodyOwner::IsPiece(a), pieceB = BodyOwner::IsPiece(b);
            if (!pieceA && !pieceB) { btCollisionDispatcher::defaultNearCallback(pair, dispatcher, info); return; }
            if (pieceA && pieceB && !pair.m_algorithm) {
                // Their spheres do not: nothing to look for yet
                const float reach = BodyOwner::PieceReach(a) + BodyOwner::PieceReach(b);
                if (a->getWorldTransform().getOrigin().distance2(b->getWorldTransform().getOrigin()) > reach * reach) return;
            }
            // What lies still looks for new contacts one step in four (counted in the pair) and only moves those it has
            const auto still = [](const btCollisionObject* o) { return BodyOwner::IsSettledPiece(o) || (o->isStaticObject() && !o->isKinematicObject()); };
            const bool keeps = pair.m_algorithm && still(a) && still(b) && (++pair.m_internalTmpValue & 3);
            if (!keeps) btCollisionDispatcher::defaultNearCallback(pair, dispatcher, info);
            if (!pair.m_algorithm) return;
            btManifoldArray manifolds;
            pair.m_algorithm->getAllContactManifolds(manifolds);
            for (int m = 0; m < manifolds.size(); m++) {
                btPersistentManifold& manifold = *manifolds[m];
                if (keeps && manifold.getNumContacts()) manifold.refreshContactPoints(manifold.getBody0()->getWorldTransform(), manifold.getBody1()->getWorldTransform());
                // (hundreds of pieces that push each other out as hard as the rest of the world does, m_erp, never lie still)
                for (int c = 0; c < manifold.getNumContacts(); c++) {
                    btManifoldPoint& contact = manifold.getContactPoint(c);
                    contact.m_contactERP = 0.2f;
                    contact.m_contactPointFlags |= BT_CONTACT_FLAG_HAS_CONTACT_ERP;
                }
            }
        });

        // 3. Broadphase
        // Using btDbvtBroadphase (Dynamic AABB tree) - good general purpose broadphase
        m_Broadphase = std::make_unique<btDbvtBroadphase>();
        m_PairFilter = std::make_unique<PairFilter>();
        m_Broadphase->getOverlappingPairCache()->setOverlapFilterCallback(m_PairFilter.get());

        // Alternative: btAxisSweep3 for limited world size (faster for smaller worlds)
        // m_Broadphase = std::make_unique<btAxisSweep3>(
        //     PhysicsUtils::ToBullet(config.WorldAabbMin),
        //     PhysicsUtils::ToBullet(config.WorldAabbMax),
        //     config.MaxProxies
        // );

        // 4. Constraint solver
        m_Solver = std::make_unique<btSequentialImpulseConstraintSolver>();

        // 5. Dynamics world
        m_DynamicsWorld = std::make_unique<btDiscreteDynamicsWorld>(
            m_Dispatcher.get(),
            m_Broadphase.get(),
            m_Solver.get(),
            m_CollisionConfiguration.get()
        );

        // ========================================
        // ? IMPROVED PHYSICS CONFIGURATION
        // ========================================
        
        // Configure gravity
        m_DynamicsWorld->setGravity(PhysicsUtils::ToBullet(config.Gravity));
        
        // Configure solver (more iterations = better stability)
        btContactSolverInfo& solverInfo = m_DynamicsWorld->getSolverInfo();
        solverInfo.m_numIterations = config.SolverIterations;
        solverInfo.m_solverMode = SOLVER_SIMD | SOLVER_USE_WARMSTARTING;
        
        // ? CRITICAL: Improve contact resolution (más agresivo para masas grandes)
        solverInfo.m_erp = 0.6f;  // ?? Error Reduction Parameter (0.6 = muy agresivo)
        solverInfo.m_erp2 = 0.6f; // ERP for split impulse
        solverInfo.m_globalCfm = 0.0f; // Constraint Force Mixing (0 = duro, sin softness)
        
        // ? CRITICAL: Enable split impulse for better penetration recovery
        solverInfo.m_splitImpulse = true;
        solverInfo.m_splitImpulsePenetrationThreshold = -0.05f; // ? de -0.04 a -0.05 (5cm threshold)
        solverInfo.m_splitImpulseTurnErp = 0.2f; // ? NEW: Turn correction in split impulse
        
        // ? CRITICAL: Linear and angular dampings
        solverInfo.m_linearSlop = 0.0f; // Zero allowed penetration
        solverInfo.m_warmstartingFactor = 0.85f; // Warm starting for faster convergence
        
        // ? NEW: Contact breaking threshold (cuándo se considera que el contacto terminó)
        solverInfo.m_restingContactRestitutionThreshold = 0.5f; // m/s
        
        // ? NEW: Más pasos de solver para mejor convergencia
        solverInfo.m_minimumSolverBatchSize = 128; // Batch size mínimo
        
        // ? NEW: Friction handling for heavy objects
        solverInfo.m_frictionERP = 0.5f; // Friction error reduction (default 0.2)
        solverInfo.m_frictionCFM = 0.0f; // No softness in friction
        
        // ? NEW: Maximum error per iteration (prevent explosions with heavy objects)
        solverInfo.m_maxGyroscopicForce = 100.0f; // Cap gyroscopic forces
    }

    void PhysicsWorld::Cleanup()
    {
        if (m_DynamicsWorld)
        {
            // Remove all rigid bodies
            for (int i = m_DynamicsWorld->getNumCollisionObjects() - 1; i >= 0; --i)
            {
                btCollisionObject* obj = m_DynamicsWorld->getCollisionObjectArray()[i];
                btRigidBody* body = btRigidBody::upcast(obj);
                if (body)
                {
                    m_DynamicsWorld->removeRigidBody(body);
                }
            }
        }

        // Unique_ptr will automatically delete in reverse order
        m_DynamicsWorld.reset();
        m_Solver.reset();
        m_Broadphase.reset();
        m_Dispatcher.reset();
        m_CollisionConfiguration.reset();
    }

    void PhysicsWorld::StepSimulation(float deltaTime)
    {
        StepSimulation(deltaTime, m_Config.MaxSubSteps, m_Config.FixedTimestep);
    }

    void PhysicsWorld::StepSimulation(float deltaTime, int maxSubSteps, float fixedTimeStep)
    {
        if (m_DynamicsWorld)
        {
            m_DynamicsWorld->stepSimulation(deltaTime, maxSubSteps, fixedTimeStep);
        }
    }

    void PhysicsWorld::AddRigidBody(btRigidBody* body)
    {
        if (m_DynamicsWorld && body)
        {
            m_DynamicsWorld->addRigidBody(body);
        }
    }

    void PhysicsWorld::AddRigidBody(btRigidBody* body, int group, int mask)
    {
        if (m_DynamicsWorld && body)
        {
            m_DynamicsWorld->addRigidBody(body, group, mask);
        }
    }

    void PhysicsWorld::RemoveRigidBody(btRigidBody* body)
    {
        if (m_DynamicsWorld && body)
        {
            m_DynamicsWorld->removeRigidBody(body);
        }
    }

    void PhysicsWorld::SetGravity(const glm::vec3& gravity)
    {
        m_Config.Gravity = gravity;
        if (m_DynamicsWorld)
        {
            m_DynamicsWorld->setGravity(PhysicsUtils::ToBullet(gravity));
        }
    }

    glm::vec3 PhysicsWorld::GetGravity() const
    {
        if (m_DynamicsWorld)
        {
            return PhysicsUtils::ToGLM(m_DynamicsWorld->getGravity());
        }
        return m_Config.Gravity;
    }

    void PhysicsWorld::SetDebugDrawer(PhysicsDebugDrawer* debugDrawer)
    {
        if (m_DynamicsWorld)
        {
            m_DynamicsWorld->setDebugDrawer(debugDrawer);
        }
    }

    void PhysicsWorld::DebugDrawWorld()
    {
        if (m_DynamicsWorld && m_Config.EnableDebugDraw)
        {
            m_DynamicsWorld->debugDrawWorld();
        }
    }

    PhysicsWorld::RaycastResult PhysicsWorld::Raycast(const glm::vec3& from, const glm::vec3& to)
    {
        return RaycastIgnoring(from, to, entt::to_integral(entt::entity{ entt::null }));
    }

    PhysicsWorld::RaycastResult PhysicsWorld::RaycastIgnoring(const glm::vec3& from, const glm::vec3& to, uint32_t ignore)
    {
        RaycastResult result;
        if (!m_DynamicsWorld)
            return result;

        struct Callback : btCollisionWorld::ClosestRayResultCallback {
            entt::entity Skip;
            int Triangle = -1;
            Callback(const btVector3& a, const btVector3& b, entt::entity skip) : ClosestRayResultCallback(a, b), Skip(skip) { m_collisionFilterGroup = btBroadphaseProxy::AllFilter; }
            btScalar addSingleResult(btCollisionWorld::LocalRayResult& r, bool worldNormal) override {
                Triangle = PhysicsUtils::TriangleOf(r.m_localShapeInfo);
                return ClosestRayResultCallback::addSingleResult(r, worldNormal);
            }
            bool needsCollision(btBroadphaseProxy* proxy) const override {
                if (!ClosestRayResultCallback::needsCollision(proxy)) return false;
                const auto* object = static_cast<const btCollisionObject*>(proxy->m_clientObject);
                if (object->getCollisionFlags() & btCollisionObject::CF_NO_CONTACT_RESPONSE) return false;
                return Skip == entt::null || BodyOwner::Of(object) != Skip;
            }
        };
        const btVector3 a = PhysicsUtils::ToBullet(from), b = PhysicsUtils::ToBullet(to);
        Callback callback(a, b, static_cast<entt::entity>(ignore));
        m_DynamicsWorld->rayTest(a, b, callback);
        if (callback.hasHit())
        {
            result.Hit = true;
            result.HitPoint = PhysicsUtils::ToGLM(callback.m_hitPointWorld);
            result.HitNormal = PhysicsUtils::ToGLM(callback.m_hitNormalWorld);
            result.HitBody = const_cast<btRigidBody*>(btRigidBody::upcast(callback.m_collisionObject));
            result.HitFraction = callback.m_closestHitFraction;
            result.Triangle = callback.Triangle;
        }
        return result;
    }

    int PhysicsWorld::GetNumRigidBodies() const
    {
        return m_DynamicsWorld ? m_DynamicsWorld->getNumCollisionObjects() : 0;
    }

    int PhysicsWorld::GetNumManifolds() const
    {
        return m_DynamicsWorld ? m_DynamicsWorld->getDispatcher()->getNumManifolds() : 0;
    }

} // namespace Lunex
