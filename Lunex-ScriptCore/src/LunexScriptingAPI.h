#pragma once

#ifdef _WIN32
#ifdef LUNEX_SCRIPT_EXPORT
#define LUNEX_API __declspec(dllexport)
#else
#define LUNEX_API __declspec(dllimport)
#endif
#else
#define LUNEX_API __attribute__((visibility("default")))   // scripts build with -fvisibility=hidden
#endif

#include <cstdint>
#include <glm/glm.hpp>
#include <glm/gtc/constants.hpp>
#include <string>
#include <vector>
#include <functional>

namespace Lunex {

    // ========================================================================
    // AAA SCRIPTING API VERSION
    // ========================================================================

    // Versi�n de la API de scripting
    // Increment when making breaking changes to EngineContext
    constexpr uint32_t SCRIPTING_API_VERSION = 3;

    // Forward declarations
    class Entity;
    class Scene;

    // ========================================================================
    // KEY CODES - Input System
    // ========================================================================

    // Key codes for input (matching GLFW/engine key codes)
#define LNX_KEY_SPACE           32
#define LNX_KEY_APOSTROPHE      39  /* ' */
#define LNX_KEY_COMMA           44  /* , */
#define LNX_KEY_MINUS           45  /* - */
#define LNX_KEY_PERIOD          46  /* . */
#define LNX_KEY_SLASH           47  /* / */
#define LNX_KEY_0               48
#define LNX_KEY_1               49
#define LNX_KEY_2               50
#define LNX_KEY_3               51
#define LNX_KEY_4               52
#define LNX_KEY_5               53
#define LNX_KEY_6               54
#define LNX_KEY_7               55
#define LNX_KEY_8               56
#define LNX_KEY_9               57
#define LNX_KEY_SEMICOLON       59  /* ; */
#define LNX_KEY_EQUAL           61  /* = */
#define LNX_KEY_A               65
#define LNX_KEY_B               66
#define LNX_KEY_C               67
#define LNX_KEY_D               68
#define LNX_KEY_E               69
#define LNX_KEY_F               70
#define LNX_KEY_G               71
#define LNX_KEY_H               72
#define LNX_KEY_I               73
#define LNX_KEY_J               74
#define LNX_KEY_K               75
#define LNX_KEY_L               76
#define LNX_KEY_M               77
#define LNX_KEY_N               78
#define LNX_KEY_O               79
#define LNX_KEY_P               80
#define LNX_KEY_Q               81
#define LNX_KEY_R               82
#define LNX_KEY_S               83
#define LNX_KEY_T               84
#define LNX_KEY_U               85
#define LNX_KEY_V               86
#define LNX_KEY_W               87
#define LNX_KEY_X               88
#define LNX_KEY_Y               89
#define LNX_KEY_Z               90
#define LNX_KEY_LEFT_BRACKET    91  /* [ */
#define LNX_KEY_BACKSLASH       92  /* \ */
#define LNX_KEY_RIGHT_BRACKET   93  /* ] */
#define LNX_KEY_GRAVE_ACCENT    96  /* ` */

// Function keys
#define LNX_KEY_ESCAPE          256
#define LNX_KEY_ENTER           257
#define LNX_KEY_TAB             258
#define LNX_KEY_BACKSPACE       259
#define LNX_KEY_INSERT          260
#define LNX_KEY_DELETE          261
#define LNX_KEY_RIGHT           262
#define LNX_KEY_LEFT            263
#define LNX_KEY_DOWN            264
#define LNX_KEY_UP              265
#define LNX_KEY_PAGE_UP         266
#define LNX_KEY_PAGE_DOWN       267
#define LNX_KEY_HOME            268
#define LNX_KEY_END             269
#define LNX_KEY_CAPS_LOCK       280
#define LNX_KEY_SCROLL_LOCK     281
#define LNX_KEY_NUM_LOCK        282
#define LNX_KEY_PRINT_SCREEN    283
#define LNX_KEY_PAUSE           284
#define LNX_KEY_F1              290
#define LNX_KEY_F2              291
#define LNX_KEY_F3              292
#define LNX_KEY_F4              293
#define LNX_KEY_F5              294
#define LNX_KEY_F6              295
#define LNX_KEY_F7              296
#define LNX_KEY_F8              297
#define LNX_KEY_F9              298
#define LNX_KEY_F10             299
#define LNX_KEY_F11             300
#define LNX_KEY_F12             301

// Keypad
#define LNX_KEY_KP_0            320
#define LNX_KEY_KP_1            321
#define LNX_KEY_KP_2            322
#define LNX_KEY_KP_3            323
#define LNX_KEY_KP_4            324
#define LNX_KEY_KP_5            325
#define LNX_KEY_KP_6            326
#define LNX_KEY_KP_7            327
#define LNX_KEY_KP_8            328
#define LNX_KEY_KP_9            329
#define LNX_KEY_KP_DECIMAL      330
#define LNX_KEY_KP_DIVIDE       331
#define LNX_KEY_KP_MULTIPLY     332
#define LNX_KEY_KP_SUBTRACT     333
#define LNX_KEY_KP_ADD          334
#define LNX_KEY_KP_ENTER        335
#define LNX_KEY_KP_EQUAL        336

// Modifiers
#define LNX_KEY_LEFT_SHIFT      340
#define LNX_KEY_LEFT_CONTROL    341
#define LNX_KEY_LEFT_ALT        342
#define LNX_KEY_LEFT_SUPER      343
#define LNX_KEY_RIGHT_SHIFT     344
#define LNX_KEY_RIGHT_CONTROL   345
#define LNX_KEY_RIGHT_ALT       346
#define LNX_KEY_RIGHT_SUPER     347
#define LNX_KEY_MENU            348

// Mouse button codes
#define LNX_MOUSE_BUTTON_1      0
#define LNX_MOUSE_BUTTON_2      1
#define LNX_MOUSE_BUTTON_3      2
#define LNX_MOUSE_BUTTON_4      3
#define LNX_MOUSE_BUTTON_5      4
#define LNX_MOUSE_BUTTON_6      5
#define LNX_MOUSE_BUTTON_7      6
#define LNX_MOUSE_BUTTON_8      7
#define LNX_MOUSE_BUTTON_LEFT   LNX_MOUSE_BUTTON_1
#define LNX_MOUSE_BUTTON_RIGHT  LNX_MOUSE_BUTTON_2
#define LNX_MOUSE_BUTTON_MIDDLE LNX_MOUSE_BUTTON_3

// ========================================================================
// MATH UTILITIES - Thin wrappers around GLM for script API
// ========================================================================

// Lightweight Vec3 wrapper that can convert to/from glm::vec3
    struct Vec3 {
        float x, y, z;

        Vec3() : x(0), y(0), z(0) {}
        Vec3(float _x, float _y, float _z) : x(_x), y(_y), z(_z) {}
        Vec3(float scalar) : x(scalar), y(scalar), z(scalar) {}

        // GLM interop
        Vec3(const glm::vec3& v) : x(v.x), y(v.y), z(v.z) {}
        operator glm::vec3() const { return glm::vec3(x, y, z); }

        // Basic operators
        Vec3 operator+(const Vec3& other) const { return Vec3(x + other.x, y + other.y, z + other.z); }
        Vec3 operator-(const Vec3& other) const { return Vec3(x - other.x, y - other.y, z - other.z); }
        Vec3 operator*(float scalar) const { return Vec3(x * scalar, y * scalar, z * scalar); }
        Vec3 operator/(float scalar) const { return Vec3(x / scalar, y / scalar, z / scalar); }

        Vec3& operator+=(const Vec3& other) { x += other.x; y += other.y; z += other.z; return *this; }
        Vec3& operator-=(const Vec3& other) { x -= other.x; y -= other.y; z -= other.z; return *this; }
        Vec3& operator*=(float scalar) { x *= scalar; y *= scalar; z *= scalar; return *this; }
        Vec3& operator/=(float scalar) { x /= scalar; y /= scalar; z /= scalar; return *this; }

        Vec3 operator-() const { return Vec3(-x, -y, -z); }

        // Common vector operations (inline, using GLM)
        float Dot(const Vec3& other) const {
            return glm::dot(glm::vec3(*this), glm::vec3(other));
        }

        Vec3 Cross(const Vec3& other) const {
            glm::vec3 result = glm::cross(glm::vec3(*this), glm::vec3(other));
            return Vec3(result);
        }

        float Length() const {
            return glm::length(glm::vec3(*this));
        }

        float LengthSquared() const {
            return x * x + y * y + z * z;
        }

        Vec3 Normalized() const {
            glm::vec3 result = glm::normalize(glm::vec3(*this));
            return Vec3(result);
        }

        void Normalize() {
            glm::vec3 v = glm::normalize(glm::vec3(*this));
            x = v.x;
            y = v.y;
            z = v.z;
        }

        float Distance(const Vec3& other) const {
            return glm::distance(glm::vec3(*this), glm::vec3(other));
        }

        // Static helpers
        static Vec3 Lerp(const Vec3& a, const Vec3& b, float t) {
            glm::vec3 result = glm::mix(glm::vec3(a), glm::vec3(b), t);
            return Vec3(result);
        }

        Vec3 Reflect(const Vec3& normal) const {
            glm::vec3 result = glm::reflect(glm::vec3(*this), glm::vec3(normal));
            return Vec3(result);
        }

        // Predefined vectors
        static Vec3 Zero() { return Vec3(0, 0, 0); }
        static Vec3 One() { return Vec3(1, 1, 1); }
        static Vec3 Up() { return Vec3(0, 1, 0); }
        static Vec3 Down() { return Vec3(0, -1, 0); }
        static Vec3 Left() { return Vec3(-1, 0, 0); }
        static Vec3 Right() { return Vec3(1, 0, 0); }
        static Vec3 Forward() { return Vec3(0, 0, 1); }
        static Vec3 Back() { return Vec3(0, 0, -1); }
    };

    // Lightweight Vec2 wrapper
    struct Vec2 {
        float x, y;

        Vec2() : x(0), y(0) {}
        Vec2(float _x, float _y) : x(_x), y(_y) {}
        Vec2(float scalar) : x(scalar), y(scalar) {}

        // GLM interop
        Vec2(const glm::vec2& v) : x(v.x), y(v.y) {}
        operator glm::vec2() const { return glm::vec2(x, y); }

        Vec2 operator+(const Vec2& other) const { return Vec2(x + other.x, y + other.y); }
        Vec2 operator-(const Vec2& other) const { return Vec2(x - other.x, y - other.y); }
        Vec2 operator*(float scalar) const { return Vec2(x * scalar, y * scalar); }
        Vec2 operator/(float scalar) const { return Vec2(x / scalar, y / scalar); }

        Vec2& operator+=(const Vec2& other) { x += other.x; y += other.y; return *this; }
        Vec2& operator-=(const Vec2& other) { x -= other.x; y -= other.y; return *this; }
        Vec2& operator*=(float scalar) { x *= scalar; y *= scalar; return *this; }
        Vec2& operator/=(float scalar) { x /= scalar; y /= scalar; return *this; }

        float Dot(const Vec2& other) const {
            return glm::dot(glm::vec2(*this), glm::vec2(other));
        }

        float Length() const {
            return glm::length(glm::vec2(*this));
        }

        float LengthSquared() const {
            return x * x + y * y;
        }

        Vec2 Normalized() const {
            glm::vec2 result = glm::normalize(glm::vec2(*this));
            return Vec2(result);
        }

        static Vec2 Zero() { return Vec2(0, 0); }
        static Vec2 One() { return Vec2(1, 1); }
        static Vec2 Up() { return Vec2(0, 1); }
        static Vec2 Down() { return Vec2(0, -1); }
        static Vec2 Left() { return Vec2(-1, 0); }
        static Vec2 Right() { return Vec2(1, 0); }
    };

    // Math helpers - Thin wrappers around GLM functions (inline)
    namespace Math {
        constexpr float PI = 3.14159265358979323846f;
        constexpr float DEG2RAD = PI / 180.0f;
        constexpr float RAD2DEG = 180.0f / PI;

        inline float ToRadians(float degrees) { return glm::radians(degrees); }
        inline float ToDegrees(float radians) { return glm::degrees(radians); }
        inline float Clamp(float value, float min, float max) { return glm::clamp(value, min, max); }
        inline float Lerp(float a, float b, float t) { return glm::mix(a, b, t); }

        inline float Sin(float angle) { return glm::sin(angle); }
        inline float Cos(float angle) { return glm::cos(angle); }
        inline float Tan(float angle) { return glm::tan(angle); }
        inline float Asin(float value) { return glm::asin(value); }
        inline float Acos(float value) { return glm::acos(value); }
        inline float Atan(float value) { return glm::atan(value); }
        inline float Atan2(float y, float x) { return glm::atan(y, x); }

        inline float Sqrt(float value) { return glm::sqrt(value); }
        inline float Pow(float base, float exp) { return glm::pow(base, exp); }
        inline float Abs(float value) { return glm::abs(value); }
        inline float Min(float a, float b) { return glm::min(a, b); }
        inline float Max(float a, float b) { return glm::max(a, b); }
    }

}   // namespace Lunex (the services header opens its own: it needs the vector types above)
#include "LunexServices.h"
namespace Lunex {

    // ========================================================================
    // REFLECTION SYSTEM - Public Variable Exposure
    // ========================================================================

    enum class VarType {
        Float,
        Int,
        Bool,
        Vec2,
        Vec3,
        String
    };

    struct VarMetadata {
        std::string Name;
        VarType Type;
        void* DataPtr;

        // Range constraints (optional)
        bool HasRange = false;
        float MinValue = 0.0f;
        float MaxValue = 0.0f;

        // UI hints
        std::string Tooltip;

        VarMetadata(const std::string& name, VarType type, void* ptr)
            : Name(name), Type(type), DataPtr(ptr) {
        }
    };

    // ========================================================================
    // HELPER WRAPPERS - Simplified Script API
    // ========================================================================

    // Forward declaration
    struct EngineContext;

    // Game level services (EngineContext::services). Append only: Size tells how many a build has.
    struct GameServices
    {
        uint32_t Size;

        // === GAME UI (UIElementComponent, by entity name) ===
        bool (*UIWasClicked)(const char* element);
        bool (*UIWasChanged)(const char* element);
        bool (*UIIsHovered)(const char* element);
        void (*UISetText)(const char* element, const char* text);
        int  (*UIGetText)(const char* element, char* out, int outSize);
        void (*UISetValue)(const char* element, float value);
        float (*UIGetValue)(const char* element);
        void (*UISetChecked)(const char* element, bool checked);
        bool (*UIGetChecked)(const char* element);
        void (*UISetVisible)(const char* element, bool visible);
        bool (*UIIsVisible)(const char* element);
        void (*UISetInteractable)(const char* element, bool interactable);
        void (*UISetColor)(const char* element, const float* rgba, bool textColor);
        bool (*UIPointerOver)();

        // === SAVE GAMES ===
        bool (*SaveGame)(const char* slot);
        bool (*LoadGame)(const char* slot);          // at the end of the frame
        bool (*SaveExists)(const char* slot);
        bool (*DeleteSave)(const char* slot);
        void (*SetNumber)(const char* key, double value);
        double (*GetNumber)(const char* key, double fallback);
        void (*SetString)(const char* key, const char* value);
        int  (*GetString)(const char* key, char* out, int outSize, const char* fallback);
        bool (*HasKey)(const char* key);

        // === TIME / APPLICATION ===
        void (*SetTimeScale)(float scale);           // 0 = paused
        float (*GetTimeScale)();
        void (*QuitGame)();

        // === PHYSICS JOINTS / CLOTH ===
        bool (*JointIsBroken)(void* entity);
        bool (*JointBrokeThisFrame)(void* entity);
        void (*BreakJoint)(void* entity);
        void (*SetClothWind)(void* entity, const float* xyz);

        // === AUDIO (voice 0 = none) ===
        uint64_t (*AudioPlay)(const char* source, const float* position, float volume, float pitch, int loop, const char* bus);
        uint64_t (*AudioPostEvent)(const char* name, void* entity);
        void (*AudioStop)(uint64_t voice, float fade);
        void (*AudioStopAll)();
        void (*AudioSetPaused)(uint64_t voice, bool paused);
        void (*AudioSetVolume)(uint64_t voice, float volume);
        void (*AudioSetPitch)(uint64_t voice, float pitch);
        void (*AudioSeek)(uint64_t voice, float seconds);
        bool (*AudioIsPlaying)(uint64_t voice);
        float (*AudioGetTime)(uint64_t voice);
        float (*AudioGetDuration)(uint64_t voice);
        uint64_t (*AudioSourcePlay)(void* entity, const char* source);   // source null: the one of the component
        void (*AudioSourceStop)(void* entity, float fade);
        bool (*AudioSourceIsPlaying)(void* entity);
        void (*AudioSourceSetVolume)(void* entity, float volume);
        void (*AudioSourceSetPitch)(void* entity, float pitch);
        void (*AudioSetParameter)(const char* name, float value, void* entity);
        float (*AudioGetParameter)(const char* name);
        void (*AudioSetSwitch)(const char* group, const char* value, void* entity);
        void (*AudioSetState)(const char* group, const char* value);
        void (*AudioTrigger)(const char* name, void* entity);
        void (*AudioSetBusVolume)(const char* bus, float db);
        float (*AudioGetBusVolume)(const char* bus);
        void (*AudioSetBusMute)(const char* bus, bool mute);
        void (*AudioSetSnapshot)(const char* name, float seconds);
        bool (*AudioLoadBank)(const char* name);
        void (*AudioUnloadBank)(const char* name);

        // Characters (CharacterController3DComponent), mouse. (Scripts built before these were here do not see them)
        void (*CharacterMove)(void* entity, const float* xyz, float speed);
        void (*CharacterJump)(void* entity, float speed);
        bool (*CharacterIsGrounded)(void* entity);
        void (*CharacterGetVelocity)(void* entity, float* xyz);
        void (*LockMouse)(bool locked);
        bool (*IsMouseLocked)();
        void (*GetMouseDelta)(float* x, float* y);

        // The other parts of the engine, by name (LunexServices.h): null when this build has none
        const void* (*GetService)(const char* name);

        void (*GetMouseWheel)(float* x, float* y);
        // Kind 0 key, 1 mouse button. State 1 pressed, 0 released, since the last frame
        bool (*InputEdge)(int kind, int code, int state);
        bool (*CharacterSetHeight)(void* entity, float height);
        void (*CharacterSetVelocity)(void* entity, const float* xyz);
        void (*CharacterSetGravityScale)(void* entity, float scale);
    };

    // Materials of an entity: changes are local to that entity (the asset is untouched).
    // Example (wet look when a character enters water):
    //     material.SetRoughness(0.08f); material.SetColor(Vec3(0.35f, 0.3f, 0.28f));
    //     material.SetParameter("Wetness", 1.0f);   // node-graph material with a "Wetness" Value node
    class MaterialAPI {
    public:
        MaterialAPI() : m_Context(nullptr), m_Entity(nullptr) {}
        MaterialAPI(EngineContext* ctx, void* entity) : m_Context(ctx), m_Entity(entity) {}

        void SetColor(const Vec3& rgb, float alpha = 1.0f);
        Vec3 GetColor();
        void SetMetallic(float v)   { SetFloat("Metallic", v); }
        void SetRoughness(float v)  { SetFloat("Roughness", v); }
        void SetSpecular(float v)   { SetFloat("Specular", v); }
        float GetMetallic()         { return GetFloat("Metallic"); }
        float GetRoughness()        { return GetFloat("Roughness"); }
        void SetEmission(const Vec3& rgb, float intensity);
        void SetFloat(const char* property, float value);
        float GetFloat(const char* property);
        void SetParameter(const char* name, float value);
        void SetParameter(const char* name, const Vec3& rgb);
        void Reset();

    private:
        EngineContext* m_Context;
        void* m_Entity;
    };

    class ParticlesAPI {
    public:
        ParticlesAPI() : m_Context(nullptr), m_Entity(nullptr) {}
        ParticlesAPI(EngineContext* ctx, void* entity) : m_Context(ctx), m_Entity(entity) {}

        void Emit(int count);
        void Play();
        void Stop();
        void SetRate(float particlesPerSecond);

    private:
        EngineContext* m_Context;
        void* m_Entity;
    };

    class TransformAPI {
    public:
        TransformAPI() : m_Context(nullptr), m_Entity(nullptr) {}
        TransformAPI(EngineContext* ctx, void* entity) : m_Context(ctx), m_Entity(entity) {}

        Vec3 GetPosition();
        void SetPosition(const Vec3& pos);
        void Translate(const Vec3& delta);

        Vec3 GetRotation();
        void SetRotation(const Vec3& rot);
        void Rotate(const Vec3& delta);

        Vec3 GetScale();
        void SetScale(const Vec3& scale);

    private:
        EngineContext* m_Context;
        void* m_Entity;
    };

    class Rigidbody2DAPI {
    public:
        Rigidbody2DAPI() : m_Context(nullptr), m_Entity(nullptr) {}
        Rigidbody2DAPI(EngineContext* ctx, void* entity) : m_Context(ctx), m_Entity(entity) {}

        bool Exists();

        Vec2 GetVelocity();
        void SetVelocity(const Vec2& vel);
        void AddVelocity(const Vec2& delta);

        void ApplyImpulse(const Vec2& impulse);
        void ApplyForce(const Vec2& force);

        float GetMass();
        float GetGravityScale();
        void SetGravityScale(float scale);

    private:
        EngineContext* m_Context;
        void* m_Entity;
    };

    // NEW: Rigidbody3D API for Bullet3 physics
    class Rigidbody3DAPI {
    public:
        Rigidbody3DAPI() : m_Context(nullptr), m_Entity(nullptr) {}
        Rigidbody3DAPI(EngineContext* ctx, void* entity) : m_Context(ctx), m_Entity(entity) {}

        bool Exists();

        // Velocity
        Vec3 GetLinearVelocity();
        void SetLinearVelocity(const Vec3& vel);
        void AddLinearVelocity(const Vec3& delta);

        Vec3 GetAngularVelocity();
        void SetAngularVelocity(const Vec3& vel);

        // Forces
        void ApplyForce(const Vec3& force);
        void ApplyForceAtPoint(const Vec3& force, const Vec3& point);
        void ApplyImpulse(const Vec3& impulse);
        void ApplyImpulseAtPoint(const Vec3& impulse, const Vec3& point);
        void ApplyTorque(const Vec3& torque);
        void ApplyTorqueImpulse(const Vec3& torque);

        // Properties
        float GetMass();
        void SetMass(float mass);

        float GetFriction();
        void SetFriction(float friction);

        float GetRestitution();
        void SetRestitution(float restitution);

        float GetLinearDamping();
        void SetLinearDamping(float damping);

        float GetAngularDamping();
        void SetAngularDamping(float damping);

        // Constraints
        void SetLinearFactor(const Vec3& factor);
        Vec3 GetLinearFactor();

        void SetAngularFactor(const Vec3& factor);
        Vec3 GetAngularFactor();

        // State
        void SetKinematic(bool kinematic);
        bool IsKinematic();

        void ClearForces();
        void Activate();
        void Deactivate();
        bool IsActive();

    private:
        EngineContext* m_Context;
        void* m_Entity;
    };

    class InputAPI {
    public:
        InputAPI() : m_Context(nullptr) {}
        InputAPI(EngineContext* ctx) : m_Context(ctx) {}

        bool IsKeyPressed(int key);
        bool IsKeyDown(int key);
        bool IsKeyReleased(int key);

        bool IsMousePressed(int button);
        // Only in the frame it went down or up (the ones above: while it is held)
        bool WasKeyPressed(int key) const       { return Edge(0, key, 1); }
        bool WasKeyReleased(int key) const      { return Edge(0, key, 0); }
        bool WasMousePressed(int button) const  { return Edge(1, button, 1); }
        bool WasMouseReleased(int button) const { return Edge(1, button, 0); }
        Vec2 GetMousePosition();

    private:
        bool Edge(int kind, int code, int state) const;   // (EngineContext is defined below)
        EngineContext* m_Context;
    };

    class TimeAPI {
    public:
        TimeAPI() : m_Context(nullptr) {}
        TimeAPI(EngineContext* ctx) : m_Context(ctx) {}

        float DeltaTime();
        float GetTime();

    private:
        EngineContext* m_Context;
    };

    // In-game interface: elements are found by the name of their entity.
    //     if (ui.Clicked("PlayButton")) LoadScene("Scenes/Level1.lunex");
    //     ui.SetText("Score", "Score: " + std::to_string(score));
    class UIAPI {
    public:
        UIAPI() : m_Context(nullptr) {}
        UIAPI(EngineContext* ctx) : m_Context(ctx) {}

        bool Clicked(const std::string& e)      { return S() && S()->UIWasClicked(e.c_str()); }
        bool Changed(const std::string& e)      { return S() && S()->UIWasChanged(e.c_str()); }
        bool Hovered(const std::string& e)      { return S() && S()->UIIsHovered(e.c_str()); }
        void SetText(const std::string& e, const std::string& text) { if (S()) S()->UISetText(e.c_str(), text.c_str()); }
        std::string GetText(const std::string& e) { char buf[1024] = { 0 }; if (S()) S()->UIGetText(e.c_str(), buf, sizeof(buf)); return buf; }
        void SetValue(const std::string& e, float v) { if (S()) S()->UISetValue(e.c_str(), v); }
        float GetValue(const std::string& e)    { return S() ? S()->UIGetValue(e.c_str()) : 0.0f; }
        void SetChecked(const std::string& e, bool v) { if (S()) S()->UISetChecked(e.c_str(), v); }
        bool IsChecked(const std::string& e)    { return S() && S()->UIGetChecked(e.c_str()); }
        void Show(const std::string& e)         { if (S()) S()->UISetVisible(e.c_str(), true); }
        void Hide(const std::string& e)         { if (S()) S()->UISetVisible(e.c_str(), false); }
        void SetVisible(const std::string& e, bool v) { if (S()) S()->UISetVisible(e.c_str(), v); }
        bool IsVisible(const std::string& e)    { return S() && S()->UIIsVisible(e.c_str()); }
        void SetInteractable(const std::string& e, bool v) { if (S()) S()->UISetInteractable(e.c_str(), v); }
        void SetColor(const std::string& e, float r, float g, float b, float a = 1.0f) { const float c[4] = { r, g, b, a }; if (S()) S()->UISetColor(e.c_str(), c, false); }
        void SetTextColor(const std::string& e, float r, float g, float b, float a = 1.0f) { const float c[4] = { r, g, b, a }; if (S()) S()->UISetColor(e.c_str(), c, true); }
        // The pointer is over a widget: ignore the click for the game
        bool PointerOver()                      { return S() && S()->UIPointerOver(); }
        // A text is being typed or a list is open: ignore the keys for the game
        bool IsTyping()                         { return I() && I()->IsTyping(); }

        // ---- Events: what to do when something happens (set them in Start)
        //     ui.OnClick("Play", [this] { LoadScene("Scenes/Level1.lunex"); });
        void OnClick(const std::string& e, std::function<void()> fn)   { m_Events.push_back({ e, 0, std::move(fn) }); }
        void OnChange(const std::string& e, std::function<void()> fn)  { m_Events.push_back({ e, 1, std::move(fn) }); }
        void OnSubmit(const std::string& e, std::function<void()> fn)  { m_Events.push_back({ e, 2, std::move(fn) }); }   // Enter in an input field
        void OnDrop(const std::string& e, std::function<void(const std::string&)> fn) { m_Drops.push_back({ e, std::move(fn) }); }

        bool Pressed(const std::string& e)      { return I() && I()->IsPressed(e.c_str()); }
        bool Submitted(const std::string& e)    { return I() && I()->WasSubmitted(e.c_str()); }
        // Name of the element dropped on this one in this frame ("" = none)
        std::string Dropped(const std::string& e) { return I() ? ServiceText::Read([&](char* b, int n) { return I()->GetDropped(e.c_str(), b, n); }) : std::string(); }

        // ---- Variables: texts show them as {score}, bindings read them
        //     ui.Set("score", score);  ui.Set("player.name", "Ana");
        void Set(const std::string& name, double v)             { if (I()) I()->SetNumber(name.c_str(), v); }
        void Set(const std::string& name, const std::string& v) { if (I()) I()->SetText(name.c_str(), v.c_str()); }
        void Set(const std::string& name, const char* v)        { if (I()) I()->SetText(name.c_str(), v); }
        double GetNumber(const std::string& name, double fallback = 0.0) { return I() ? I()->GetNumber(name.c_str(), fallback) : fallback; }
        std::string GetVariable(const std::string& name) { return I() ? ServiceText::Read([&](char* b, int n) { return I()->GetText(name.c_str(), b, n); }) : std::string(); }

        // ---- Animation of X, Y, Width, Height, Opacity, Scale, Rotation, Offset X, Offset Y, Value, Font Size
        // or Scroll. Ease: Linear, In, Out, In Out, Back Out, Elastic Out, Bounce Out. Loops 0: forever
        //     ui.Animate("Title", "Scale", 1.2f, 0.5f, "Back Out");
        bool Animate(const std::string& e, const std::string& property, float to, float seconds, const std::string& ease = "Out", float delay = 0.0f, int loops = 1, bool pingPong = false) {
            return I() && I()->Animate(e.c_str(), property.c_str(), to, seconds, ease.c_str(), delay, loops, pingPong);
        }
        void StopAnimations(const std::string& e, const std::string& property = "") { if (I()) I()->StopAnimations(e.c_str(), property.c_str()); }
        bool IsAnimating(const std::string& e)  { return I() && I()->IsAnimating(e.c_str()); }

        // ---- Keyboard / gamepad focus
        void Focus(const std::string& e)        { if (I()) I()->Focus(e.c_str()); }
        std::string Focused()                   { return I() ? ServiceText::Read([&](char* b, int n) { return I()->GetFocused(b, n); }) : std::string(); }

        // ---- Dropdowns and images
        int GetSelected(const std::string& e)   { return I() ? I()->GetSelected(e.c_str()) : 0; }
        void SetSelected(const std::string& e, int option) { if (I()) I()->SetSelected(e.c_str(), option); }
        void SetOptions(const std::string& e, const std::vector<std::string>& options) {
            std::string text;
            for (const std::string& o : options) text += (text.empty() ? "" : "\n") + o;
            if (I()) I()->SetOptions(e.c_str(), text.c_str());
        }
        void SetImage(const std::string& e, const std::string& path) { if (I()) I()->SetImage(e.c_str(), path.c_str()); }

        // ---- Languages (Assets/Localization/*.csv)
        bool SetLanguage(const std::string& code) { return I() && I()->SetLanguage(code.c_str()); }
        std::string GetLanguage()               { return I() ? ServiceText::Read([&](char* b, int n) { return I()->GetLanguage(b, n); }) : std::string(); }
        std::vector<std::string> GetLanguages() {
            std::vector<std::string> list;
            for (int i = 0; I() && i < I()->LanguageCount(); i++) list.push_back(ServiceText::Read([&](char* b, int n) { return I()->GetLanguageName(i, b, n); }));
            return list;
        }
        std::string Translate(const std::string& key) { return I() ? ServiceText::Read([&](char* b, int n) { return I()->Translate(key.c_str(), b, n); }) : key; }

        // (called by Script before every Update)
        void ClearEvents() { m_Events.clear(); m_Drops.clear(); }
        void RunEvents() {
            for (size_t i = 0; i < m_Events.size(); i++) {
                const Event e = m_Events[i];   // (it may add others)
                if (e.What == 0 ? Clicked(e.Element) : e.What == 1 ? Changed(e.Element) : Submitted(e.Element)) e.Run();
            }
            for (size_t i = 0; i < m_Drops.size(); i++) {
                const auto drop = m_Drops[i];
                if (const std::string what = Dropped(drop.first); !what.empty()) drop.second(what);
            }
        }

    private:
        struct Event { std::string Element; int What; std::function<void()> Run; };
        std::vector<Event> m_Events;
        std::vector<std::pair<std::string, std::function<void(const std::string&)>>> m_Drops;
        const InterfaceService* I() const;
        const GameServices* S() const;   // (EngineContext is defined below)
        EngineContext* m_Context;
    };

    // Save slots. Values are saved with every slot and kept between scenes while playing.
    //     save.SetNumber("coins", coins);  save.Save("slot1");  ...  save.Load("slot1");
    class SaveAPI {
    public:
        SaveAPI() : m_Context(nullptr) {}
        SaveAPI(EngineContext* ctx) : m_Context(ctx) {}

        bool Save(const std::string& slot)      { return S() && S()->SaveGame(slot.c_str()); }
        bool Load(const std::string& slot)      { return S() && S()->LoadGame(slot.c_str()); }
        bool Exists(const std::string& slot)    { return S() && S()->SaveExists(slot.c_str()); }
        bool Delete(const std::string& slot)    { return S() && S()->DeleteSave(slot.c_str()); }
        void SetNumber(const std::string& key, double v) { if (S()) S()->SetNumber(key.c_str(), v); }
        double GetNumber(const std::string& key, double fallback = 0.0) { return S() ? S()->GetNumber(key.c_str(), fallback) : fallback; }
        void SetString(const std::string& key, const std::string& v) { if (S()) S()->SetString(key.c_str(), v.c_str()); }
        std::string GetString(const std::string& key, const std::string& fallback = "") { char buf[2048] = { 0 }; if (!S()) return fallback; S()->GetString(key.c_str(), buf, sizeof(buf), fallback.c_str()); return buf; }
        bool Has(const std::string& key)        { return S() && S()->HasKey(key.c_str()); }

    private:
        const GameServices* S() const;   // (EngineContext is defined below)
        EngineContext* m_Context;
    };

    // Sound. `source` is a .luaudio asset, an audio file (relative to the project assets) or an event name.
    //     audio.PlayAt("Audio/Hit.luaudio", transform.GetPosition());
    //     audio.PostEvent("Play_Footstep");            // .luaudio asset or Wwise event, on this entity
    //     audio.SetParameter("Health", health);        // game parameter (RTPC)
    //     audio.Play();  audio.Stop(0.5f);             // the Audio Source of this entity
    class AudioAPI {
    public:
        AudioAPI() : m_Context(nullptr), m_Entity(nullptr) {}
        AudioAPI(EngineContext* ctx, void* entity) : m_Context(ctx), m_Entity(entity) {}

        // ---- Audio Source component ----
        uint64_t Play()                         { return S() ? S()->AudioSourcePlay(m_Entity, nullptr) : 0; }
        uint64_t PlayOnSource(const std::string& source) { return S() ? S()->AudioSourcePlay(m_Entity, source.c_str()) : 0; }
        void Stop(float fade = -1.0f)           { if (S()) S()->AudioSourceStop(m_Entity, fade); }
        bool IsPlaying()                        { return S() && S()->AudioSourceIsPlaying(m_Entity); }
        void SetVolume(float v)                 { if (S()) S()->AudioSourceSetVolume(m_Entity, v); }
        void SetPitch(float v)                  { if (S()) S()->AudioSourceSetPitch(m_Entity, v); }

        // ---- Any sound ----
        uint64_t Play2D(const std::string& source, float volume = 1.0f, float pitch = 1.0f, const std::string& bus = "") { return S() ? S()->AudioPlay(source.c_str(), nullptr, volume, pitch, -1, bus.c_str()) : 0; }
        uint64_t PlayLoop(const std::string& source, float volume = 1.0f, const std::string& bus = "") { return S() ? S()->AudioPlay(source.c_str(), nullptr, volume, 1.0f, 1, bus.c_str()) : 0; }
        uint64_t PlayAt(const std::string& source, const Vec3& p, float volume = 1.0f, float pitch = 1.0f, const std::string& bus = "") { const float xyz[3] = { p.x, p.y, p.z }; return S() ? S()->AudioPlay(source.c_str(), xyz, volume, pitch, -1, bus.c_str()) : 0; }
        uint64_t PostEvent(const std::string& name) { return S() ? S()->AudioPostEvent(name.c_str(), m_Entity) : 0; }
        void StopVoice(uint64_t voice, float fade = -1.0f) { if (S()) S()->AudioStop(voice, fade); }
        void StopAll()                          { if (S()) S()->AudioStopAll(); }
        void SetPaused(uint64_t voice, bool v)  { if (S()) S()->AudioSetPaused(voice, v); }
        void SetVoiceVolume(uint64_t voice, float v) { if (S()) S()->AudioSetVolume(voice, v); }
        void SetVoicePitch(uint64_t voice, float v) { if (S()) S()->AudioSetPitch(voice, v); }
        void Seek(uint64_t voice, float seconds) { if (S()) S()->AudioSeek(voice, seconds); }
        bool IsVoicePlaying(uint64_t voice)     { return S() && S()->AudioIsPlaying(voice); }
        float GetTime(uint64_t voice)           { return S() ? S()->AudioGetTime(voice) : 0.0f; }
        float GetDuration(uint64_t voice)       { return S() ? S()->AudioGetDuration(voice) : 0.0f; }

        // ---- Game parameters, switches, states (mixer, music, .luaudio switches and Wwise; read them with audioInfo) ----
        void SetParameter(const std::string& name, float v) { if (S()) S()->AudioSetParameter(name.c_str(), v, nullptr); }
        void SetEntityParameter(const std::string& name, float v) { if (S()) S()->AudioSetParameter(name.c_str(), v, m_Entity); }
        float GetParameter(const std::string& name) { return S() ? S()->AudioGetParameter(name.c_str()) : 0.0f; }
        void SetSwitch(const std::string& group, const std::string& v) { if (S()) S()->AudioSetSwitch(group.c_str(), v.c_str(), m_Entity); }
        void SetState(const std::string& group, const std::string& v) { if (S()) S()->AudioSetState(group.c_str(), v.c_str()); }
        void Trigger(const std::string& name)   { if (S()) S()->AudioTrigger(name.c_str(), m_Entity); }

        // ---- Mixer ----
        void SetBusVolume(const std::string& bus, float db) { if (S()) S()->AudioSetBusVolume(bus.c_str(), db); }
        float GetBusVolume(const std::string& bus) { return S() ? S()->AudioGetBusVolume(bus.c_str()) : 0.0f; }
        void SetBusMute(const std::string& bus, bool mute) { if (S()) S()->AudioSetBusMute(bus.c_str(), mute); }
        void SetSnapshot(const std::string& name, float seconds = 0.5f) { if (S()) S()->AudioSetSnapshot(name.c_str(), seconds); }
        bool LoadBank(const std::string& name)  { return S() && S()->AudioLoadBank(name.c_str()); }
        void UnloadBank(const std::string& name) { if (S()) S()->AudioUnloadBank(name.c_str()); }

    private:
        const GameServices* S() const;   // (EngineContext is defined below)
        EngineContext* m_Context;
        void* m_Entity;
    };

    // ========================================================================
    // CHARACTER API - character.Move(direction) every frame, character.Jump()...
    // ========================================================================

    class CharacterAPI {
    public:
        CharacterAPI() : m_Context(nullptr), m_Entity(nullptr) {}
        CharacterAPI(EngineContext* ctx, void* entity) : m_Context(ctx), m_Entity(entity) {}

        // Horizontal direction in the world, every frame (speed 0: the one of the component)
        void Move(const Vec3& direction, float speed = 0.0f) { const float d[3] = { direction.x, direction.y, direction.z }; if (S()) S()->CharacterMove(m_Entity, d, speed); }
        void Jump(float speed = 0.0f)           { if (S()) S()->CharacterJump(m_Entity, speed); }
        bool IsGrounded()                       { return S() && S()->CharacterIsGrounded(m_Entity); }
        Vec3 GetVelocity()                      { float v[3] = { 0, 0, 0 }; if (S()) S()->CharacterGetVelocity(m_Entity, v); return Vec3(v[0], v[1], v[2]); }
        // A launch, a dash, a stop. Upwards it leaves the ground. Move goes on steering it from there
        void SetVelocity(const Vec3& v)         { const float d[3] = { v.x, v.y, v.z }; if (S()) S()->CharacterSetVelocity(m_Entity, d); }
        // 1 the gravity of the project, 0 none (gliding, running along a wall)
        void SetGravityScale(float scale)       { if (S()) S()->CharacterSetGravityScale(m_Entity, scale); }
        // Crouch and stand up: the feet stay where they are, so the entity (the center of the capsule) goes up or down
        // half of the change. False, and nothing changes, when something above leaves no room
        bool SetHeight(float height)            { return S() && S()->CharacterSetHeight(m_Entity, height); }

    private:
        const GameServices* S() const;   // (EngineContext is defined below)
        EngineContext* m_Context;
        void* m_Entity;
    };

    class DebugAPI {
    public:
        DebugAPI() : m_Context(nullptr) {}
        DebugAPI(EngineContext* ctx) : m_Context(ctx) {}

        void Log(const std::string& message);
        void LogWarning(const std::string& message);
        void LogError(const std::string& message);

    private:
        EngineContext* m_Context;
    };

    // ========================================================================
    // SCRIPTING API CONTEXT
    // ========================================================================

    // Estructura de contexto del engine que se pasa a los scripts
    struct EngineContext
    {
        // === LOGGING ===
        void (*LogInfo)(const char* message);
        void (*LogWarning)(const char* message);
        void (*LogError)(const char* message);

        // === TIME ===
        float (*GetDeltaTime)();
        float (*GetTime)();

        // === ENTITY MANAGEMENT ===
        void* (*CreateEntity)(const char* name);
        void (*DestroyEntity)(void* entity);

        // === TRANSFORM COMPONENT ===
        void (*GetEntityPosition)(void* entity, Vec3* outPosition);
        void (*SetEntityPosition)(void* entity, const Vec3* position);

        void (*GetEntityRotation)(void* entity, Vec3* outRotation);
        void (*SetEntityRotation)(void* entity, const Vec3* rotation);

        void (*GetEntityScale)(void* entity, Vec3* outScale);
        void (*SetEntityScale)(void* entity, const Vec3* scale);

        // === INPUT SYSTEM ===
        bool (*IsKeyPressed)(int keyCode);
        bool (*IsKeyDown)(int keyCode);
        bool (*IsKeyReleased)(int keyCode);

        bool (*IsMouseButtonPressed)(int button);
        bool (*IsMouseButtonDown)(int button);
        bool (*IsMouseButtonReleased)(int button);
        void (*GetMousePosition)(float* outX, float* outY);
        float (*GetMouseX)();
        float (*GetMouseY)();

        // === RIGIDBODY2D COMPONENT ===
        bool (*HasRigidbody2D)(void* entity);
        void (*GetLinearVelocity)(void* entity, Vec2* outVelocity);
        void (*SetLinearVelocity)(void* entity, const Vec2* velocity);
        void (*ApplyLinearImpulse)(void* entity, const Vec2* impulse, bool wake);
        void (*ApplyLinearImpulseToCenter)(void* entity, const Vec2* impulse, bool wake);
        void (*ApplyForce)(void* entity, const Vec2* force, const Vec2* point, bool wake);
        void (*ApplyForceToCenter)(void* entity, const Vec2* force, bool wake);
        float (*GetMass)(void* entity);
        float (*GetGravityScale)(void* entity);
        void (*SetGravityScale)(void* entity, float scale);

        // === RIGIDBODY3D COMPONENT (Bullet3) ===
        bool (*HasRigidbody3D)(void* entity);
        void (*GetLinearVelocity3D)(void* entity, Vec3* outVelocity);
        void (*SetLinearVelocity3D)(void* entity, const Vec3* velocity);
        void (*GetAngularVelocity3D)(void* entity, Vec3* outVelocity);
        void (*SetAngularVelocity3D)(void* entity, const Vec3* velocity);

        void (*ApplyForce3D)(void* entity, const Vec3* force);
        void (*ApplyForceAtPoint3D)(void* entity, const Vec3* force, const Vec3* point);
        void (*ApplyImpulse3D)(void* entity, const Vec3* impulse);
        void (*ApplyImpulseAtPoint3D)(void* entity, const Vec3* impulse, const Vec3* point);
        void (*ApplyTorque3D)(void* entity, const Vec3* torque);
        void (*ApplyTorqueImpulse3D)(void* entity, const Vec3* torque);

        float (*GetMass3D)(void* entity);
        void (*SetMass3D)(void* entity, float mass);
        float (*GetFriction3D)(void* entity);
        void (*SetFriction3D)(void* entity, float friction);
        float (*GetRestitution3D)(void* entity);
        void (*SetRestitution3D)(void* entity, float restitution);
        float (*GetLinearDamping3D)(void* entity);
        void (*SetLinearDamping3D)(void* entity, float damping);
        float (*GetAngularDamping3D)(void* entity);
        void (*SetAngularDamping3D)(void* entity, float damping);

        void (*SetLinearFactor3D)(void* entity, const Vec3* factor);
        void (*GetLinearFactor3D)(void* entity, Vec3* outFactor);
        void (*SetAngularFactor3D)(void* entity, const Vec3* factor);
        void (*GetAngularFactor3D)(void* entity, Vec3* outFactor);

        void (*ClearForces3D)(void* entity);
        void (*Activate3D)(void* entity);
        void (*Deactivate3D)(void* entity);
        bool (*IsActive3D)(void* entity);
        bool (*IsKinematic3D)(void* entity);
        void (*SetKinematic3D)(void* entity, bool kinematic);

        // === ENTITY HANDLE ===
        void* CurrentEntity;

        // === SCENE ACCESS ===
        // (These took two of the reserved slots, so the struct layout is unchanged.)
        // Returns the first entity whose Tag matches 'name', or nullptr.
        void* (*FindEntityByName)(const char* name);
        // Requests a scene change. Applied at the end of the frame. Path is relative
        // to the project's asset directory (e.g. "Scenes/Level2.lunex").
        void (*RequestLoadScene)(const char* scenePath);

        // === INSPECTOR OVERRIDES ===
        // Fills outNumbers[4] (and outString) with the value set in the editor for 'name'.
        // Returns false if the inspector has no override (keep the script's default).
        bool (*GetFieldOverride)(void* entity, const char* name, int type, float* outNumbers,
                                 char* outString, int outStringSize);

        // === ANIMATION (AnimatorComponent) ===
        void (*PlayAnimation)(void* entity, int clipIndex);   // clipIndex < 0 = keep current clip
        void (*StopAnimation)(void* entity);

        // === MATERIALS (per-entity overrides on the MaterialComponent instance) ===
        // Float properties: "Metallic", "Roughness", "Specular", "EmissionIntensity", "NormalIntensity"
        void (*SetMaterialColor)(void* entity, const float* rgba);
        void (*GetMaterialColor)(void* entity, float* outRgba);
        void (*SetMaterialFloat)(void* entity, const char* property, float value);
        float (*GetMaterialFloat)(void* entity, const char* property);
        void (*SetMaterialEmission)(void* entity, const float* rgb, float intensity);
        // Node-graph materials: named Value / RGB nodes (rgba; a Value node reads [0])
        void (*SetMaterialParameter)(void* entity, const char* name, const float* rgba);
        void (*ResetMaterial)(void* entity);

        // === PARTICLES (ParticleSystemComponent) ===
        void (*EmitParticles)(void* entity, int count);
        void (*SetParticlesPlaying)(void* entity, bool playing);
        void (*SetParticleRate)(void* entity, float particlesPerSecond);

        // === GAME SERVICES (UI, saves, time...) ===
        // (Took the last reserved slot: the layout is unchanged.)
        const GameServices* services;
    };

    inline const GameServices* UIAPI::S() const { return m_Context ? m_Context->services : nullptr; }
    inline const InterfaceService* UIAPI::I() const {
        const GameServices* s = S();
        if (!s || s->Size < sizeof(GameServices) || !s->GetService) return nullptr;
        const InterfaceService* table = static_cast<const InterfaceService*>(s->GetService("Lunex.Interface"));
        return table && table->Size >= sizeof(InterfaceService) ? table : nullptr;
    }
    inline const GameServices* AudioAPI::S() const {
        const GameServices* s = m_Context ? m_Context->services : nullptr;
        return s && s->Size >= sizeof(GameServices) ? s : nullptr;   // older engine: no audio
    }
    inline const GameServices* CharacterAPI::S() const {
        const GameServices* s = m_Context ? m_Context->services : nullptr;
        return s && s->Size >= sizeof(GameServices) ? s : nullptr;
    }
    inline bool InputAPI::Edge(int kind, int code, int state) const {
        const GameServices* s = m_Context ? m_Context->services : nullptr;
        return s && s->Size >= sizeof(GameServices) && s->InputEdge(kind, code, state);
    }
    inline const GameServices* SaveAPI::S() const { return m_Context ? m_Context->services : nullptr; }

    // ========================================================================
    // BASE SCRIPT CLASS - Simplified Interface
    // ========================================================================

    class IScriptModule
    {
    public:
        virtual ~IScriptModule() = default;

        // Engine callbacks (internal use)
        virtual void OnLoad(EngineContext* context) = 0;
        virtual void OnUnload() = 0;
        virtual void OnUpdate(float deltaTime) = 0;
        virtual void OnRender() {}
        virtual void OnPlayModeEnter() {}
        virtual void OnPlayModeExit() {}

        // Reflection system
        virtual std::vector<VarMetadata> GetPublicVariables() { return {}; }
    };

    // ========================================================================
    // SIMPLIFIED SCRIPT BASE CLASS - Inherit from this!
    // ========================================================================

    class Script : public IScriptModule {
    public:
        virtual ~Script() = default;

        // Internal engine callbacks (don't override these)
        void OnLoad(EngineContext* ctx) final {
            m_Context = ctx;
            m_Self = ctx->CurrentEntity;

            // Initialize helper objects
            transform = TransformAPI(ctx, ctx->CurrentEntity);
            rigidbody = Rigidbody2DAPI(ctx, ctx->CurrentEntity);
            rigidbody3d = Rigidbody3DAPI(ctx, ctx->CurrentEntity);
            material = MaterialAPI(ctx, ctx->CurrentEntity);
            particles = ParticlesAPI(ctx, ctx->CurrentEntity);
            input = InputAPI(ctx);
            time = TimeAPI(ctx);
            debug = DebugAPI(ctx);
            ui = UIAPI(ctx);
            save = SaveAPI(ctx);
            audio = AudioAPI(ctx, ctx ? ctx->CurrentEntity : nullptr);
            character = CharacterAPI(ctx, ctx ? ctx->CurrentEntity : nullptr);
            scene = SceneAPI(Service<SceneService>("Lunex.Scene"));
            world = WorldAPI(Service<WorldService>("Lunex.World"));
            settings = SettingsAPI(Service<SettingsService>("Lunex.Settings"));
            data = DataAPI(Service<DataService>("Lunex.Data"));
            profiler = ProfilerAPI(Service<ProfilerService>("Lunex.Profiler"));
            gamepad = GamepadAPI(Service<GamepadService>("Lunex.Gamepad"));
            m_Gameplay = Service<GameplayService>("Lunex.Gameplay");
            m_Reload = Service<ReloadService>("Lunex.Reload");
            physics = PhysicsAPI(m_Gameplay, m_Self);
            tags = TagsAPI(m_Gameplay, m_Self);
            interaction = InteractionAPI(m_Gameplay, m_Self);
            draw = DrawAPI(m_Gameplay);
            behavior = BehaviorAPI(Service<BehaviorService>("Lunex.Behavior"), m_Self);
            sequence = SequenceAPI(Service<SequenceService>("Lunex.Sequence"), m_Self);
            nav = NavigationAPI(Service<NavigationService>("Lunex.Navigation"), m_Self);
            route = RouteAPI(Service<RouteService>("Lunex.Route"), m_Self);
            perception = PerceptionAPI(Service<PerceptionService>("Lunex.Perception"), m_Self);
            music = MusicAPI(Service<MusicService>("Lunex.Music"));
            audioInfo = AudioInfoAPI(Service<AudioService>("Lunex.Audio"), m_Self);
            net = NetworkAPI(Service<NetworkService>("Lunex.Network"), m_Self);
            light = LightOf(m_Self);
            camera = CameraOf(m_Self);
            text = TextOf(m_Self);
            sprite = SpriteOf(m_Self);
            ragdoll = RagdollOf(m_Self);
            destructible = DestructibleOf(m_Self);
            softBody = SoftBodyOf(m_Self);
            cable = CableOf(m_Self);
            fire = FireOf(m_Self);
            forces = ForcesOf(m_Self);
            postZone = PostZoneOf(m_Self);
            terrain = TerrainAPI(Service<TerrainService>("Lunex.Terrain"));
            decals = DecalsAPI(Service<DecalService>("Lunex.Decals"), m_Self);
            looseGround = LooseGroundAPI(Service<LooseGroundService>("Lunex.LooseGround"), m_Self);
            water = WaterOf(m_Self);
            style = StyleOf(m_Self);
            rig = RigOf(m_Self);
            shapes = ShapeKeysOf(m_Self);
            animator = AnimatorOf(m_Self);

            // Those registered in the constructor, when there was no entity to ask
            for (const VarMetadata& meta : m_PublicVariables) TakeSavedValue(meta);

            // Start runs at load so RegisterVar() calls are visible in the inspector.
            // The m_Started guard makes sure it runs only once per play session
            // (the engine calls OnLoad and OnPlayModeEnter back to back).
            CallStart();
        }

        void OnUnload() final {
            CallDestroy();
        }

        void OnUpdate(float dt) final {
            deltaTime = dt;
            CallStart(); // no-op unless the script was stopped and resumed
            ui.RunEvents();
            RunGameplayEvents();
            Update();
        }

        void OnPlayModeEnter() final {
            CallStart();
        }

        void OnPlayModeExit() final {
            CallDestroy();
        }

        std::vector<VarMetadata> GetPublicVariables() final {
            return m_PublicVariables;
        }

    protected:
        // Helper objects (ready to use!)
        TransformAPI transform;
        Rigidbody2DAPI rigidbody;
        Rigidbody3DAPI rigidbody3d;
        MaterialAPI material;
        ParticlesAPI particles;
        InputAPI input;
        GamepadAPI gamepad;
        TimeAPI time;
        DebugAPI debug;
        UIAPI ui;
        SaveAPI save;
        AudioAPI audio;
        CharacterAPI character;
        SceneAPI scene;          // names, hierarchy, raycasts
        PhysicsAPI physics;      // raycasts, shape casts and overlaps with filters, collision layers
        TagsAPI tags;            // gameplay tags ("Enemy.Flying")
        InteractionAPI interaction;   // what the player uses
        DrawAPI draw;            // debug lines, shapes and texts in the world
        BehaviorAPI behavior;    // the behavior tree of the entity and its blackboard
        SequenceAPI sequence;    // cinematics
        NavigationAPI nav;       // paths on the navigation mesh, and the Nav Agent
        RouteAPI route;          // walking along a curve
        PerceptionAPI perception;   // what the Perception component sees and hears
        MusicAPI music;          // the game's dynamic music
        AudioInfoAPI audioInfo;  // audio states, switches, entity parameters and voices
        NetworkAPI net;          // multiplayer: host, join, spawn for everyone, network variables and events
        WorldAPI world;          // sky and fog
        SettingsAPI settings;    // any option of the project settings
        DataAPI data;            // the tables of the game (.ludata)
        ProfilerAPI profiler;    // what the frames cost
        LightAPI light;          // the components of this entity (do nothing when it has none)
        CameraAPI camera;
        TextAPI text;
        SpriteAPI sprite;
        RagdollAPI ragdoll;
        DestructibleAPI destructible;   // breaking it, and explosions
        SoftBodyAPI softBody;    // pushing it, blowing it up, attaching it
        CableAPI cable;          // tying it, cutting it, winding it in
        FireAPI fire;            // lighting it, putting it out, explosions of gas
        TerrainAPI terrain;      // the sculpted ground: its height at a point, holes, mounds
        DecalsAPI decals;        // marks on what is hit: bullet holes, blood, scorches; and the Decal of this entity
        LooseGroundAPI looseGround;   // snow, sand and mud: how deep it is, holes, heaps
        PostZoneAPI postZone;    // the Post Process Zone of this entity
        ForcesAPI forces;        // the Force Field of this entity, and the wind and the pushes at a point
        WaterAPI water;          // the water at a point, splashes, and the Water component of this entity
        StyleAPI style;          // the shaders of the image: the Render Style of this entity, or that of the scene
        RigAPI rig;              // drivers, constraints and custom properties of its skeleton
        ShapeKeysAPI shapes;     // shape keys of its model
        AnimatorAPI animator;    // parameters and states of its animation graph

        // Seconds since last frame (valid inside Update)
        float deltaTime = 0.0f;

        // Override these in your script
        virtual void Start() {}
        virtual void Update() {}
        virtual void OnDestroy() {}

        // What happened to this entity since the last Update (called just before it)
        struct Contact { void* Other = nullptr; Vec3 Point, Normal; };
        struct Message { std::string Name, Text; float Value = 0.0f; void* Sender = nullptr; };
        virtual void OnCollisionEnter(const Contact& /*contact*/) {}   // needs a Rigidbody 3D or a Character Controller
        virtual void OnCollisionExit(void* /*other*/) {}
        virtual void OnTriggerEnter(void* /*other*/) {}                // one of the two has Is Trigger
        virtual void OnTriggerExit(void* /*other*/) {}
        virtual void OnInteract(void* /*who*/) {}                      // used by an Interactor (this one has an Interactable)
        virtual void OnInteractFocus(void* /*who*/, bool /*focused*/) {}
        virtual void OnEvent(const Message& /*message*/) {}            // SendEvent, Broadcast, or Call Event of a blueprint
        virtual void OnBehaviorTask(const std::string& /*task*/) {}    // a Script Task of its behavior tree starts: end it with behavior.Finish(success)
        virtual void OnBehaviorTaskStopped(const std::string& /*task*/) {}   // the tree does something else now
        virtual void OnSequenceFinished(const std::string& /*name*/, void* /*who*/) {}   // a sequence got to its end, on any entity
        virtual void OnPerceived(void* /*who*/, const std::string& /*sense*/, const Vec3& /*where*/) {}   // its Perception sees or hears something new ("Sight", "Hearing")
        virtual void OnForgotten(void* /*who*/) {}                     // ...and after its Memory without perceiving it
        // Multiplayer (net): a network event, players coming and going, and the session
        // ("Hosting", "Connected", "InScene" once the server's objects arrived, "Disconnected", "Failed", "Rejected")
        struct NetworkMessage { std::string Name, Text; float Value = 0.0f; uint32_t Player = 0; };   // Player: who sent it
        virtual void OnNetworkEvent(const NetworkMessage& /*message*/) {}
        virtual void OnPlayerJoined(uint32_t /*player*/, const std::string& /*name*/) {}
        virtual void OnPlayerLeft(uint32_t /*player*/, const std::string& /*name*/) {}
        virtual void OnNetworkStatus(const std::string& /*status*/, const std::string& /*reason*/) {}
        // Lobby: a player's ready or properties changed (player 0: the session's properties)
        virtual void OnLobbyChanged(uint32_t /*player*/) {}

        // ---------------- Messages ----------------
        // To the scripts (OnEvent) and the blueprint (Custom Event) of an entity
        void SendEvent(void* entity, const std::string& name, float value = 0.0f, const std::string& text = "") {
            if (m_Gameplay) m_Gameplay->SendEvent(entity, name.c_str(), value, text.c_str(), m_Self);
        }
        // To all of them
        void Broadcast(const std::string& name, float value = 0.0f, const std::string& text = "") {
            if (m_Gameplay) m_Gameplay->Broadcast(name.c_str(), value, text.c_str(), m_Self);
        }

        // ---------------- Scene helpers ----------------

        // Find another entity by its name (Tag). Returns nullptr if not found.
        void* FindEntity(const std::string& name) {
            return (m_Context && m_Context->FindEntityByName) ? m_Context->FindEntityByName(name.c_str()) : nullptr;
        }

        // Access components of any entity (e.g. one returned by FindEntity)
        TransformAPI TransformOf(void* entity) { return TransformAPI(m_Context, entity); }
        Rigidbody2DAPI RigidbodyOf(void* entity) { return Rigidbody2DAPI(m_Context, entity); }
        Rigidbody3DAPI Rigidbody3DOf(void* entity) { return Rigidbody3DAPI(m_Context, entity); }
        MaterialAPI MaterialOf(void* entity) { return MaterialAPI(m_Context, entity); }
        CharacterAPI CharacterOf(void* entity) { return CharacterAPI(m_Context, entity); }
        ParticlesAPI ParticlesOf(void* entity) { return ParticlesAPI(m_Context, entity); }
        LightAPI LightOf(void* entity) { return LightAPI(Service<LightService>("Lunex.Lights"), entity); }
        CameraAPI CameraOf(void* entity) { return CameraAPI(Service<CameraService>("Lunex.Cameras"), entity); }
        TextAPI TextOf(void* entity) { return TextAPI(Service<TextService>("Lunex.Text"), entity); }
        SpriteAPI SpriteOf(void* entity) { return SpriteAPI(Service<SpriteService>("Lunex.Sprites"), entity); }
        DestructibleAPI DestructibleOf(void* entity) { return DestructibleAPI(Service<DestructionService>("Lunex.Destruction"), entity); }
        CableAPI CableOf(void* entity) { return CableAPI(Service<CableService>("Lunex.Cables"), entity); }
        SoftBodyAPI SoftBodyOf(void* entity) { return SoftBodyAPI(Service<SoftBodyService>("Lunex.SoftBodies"), entity); }
        FireAPI FireOf(void* entity) { return FireAPI(Service<FireService>("Lunex.Fire"), entity); }
        DecalsAPI DecalsOf(void* entity) { return DecalsAPI(Service<DecalService>("Lunex.Decals"), entity); }
        PostZoneAPI PostZoneOf(void* entity) { return PostZoneAPI(Service<PostZoneService>("Lunex.PostZones"), entity); }
        ForcesAPI ForcesOf(void* entity) { return ForcesAPI(Service<ForceService>("Lunex.Forces"), entity); }
        WaterAPI WaterOf(void* entity) { return WaterAPI(Service<WaterService>("Lunex.Water"), entity); }
        StyleAPI StyleOf(void* entity) { return StyleAPI(Service<StyleService>("Lunex.Style"), entity); }
        RagdollAPI RagdollOf(void* entity) { return RagdollAPI(Service<RagdollService>("Lunex.Ragdolls"), entity); }
        RigAPI RigOf(void* entity) { return RigAPI(Service<RigService>("Lunex.Rigs"), entity); }
        ShapeKeysAPI ShapeKeysOf(void* entity) { return ShapeKeysAPI(Service<ShapeKeyService>("Lunex.ShapeKeys"), entity); }
        AnimatorAPI AnimatorOf(void* entity) { return AnimatorAPI(Service<AnimatorService>("Lunex.Animators"), entity); }

        // A table of LunexServices.h by name; null when the engine is older than this header
        template<typename Table>
        const Table* Service(const char* name) const {
            const GameServices* s = m_Context ? m_Context->services : nullptr;
            if (!s || s->Size < sizeof(GameServices) || !s->GetService) return nullptr;
            const Table* table = static_cast<const Table*>(s->GetService(name));
            return table && table->Size >= sizeof(Table) ? table : nullptr;
        }

        // The entity this script is attached to
        void* Self() const { return m_Self; }

        // Skeletal animation on this entity (needs an Animator + rigged Mesh Renderer)
        void PlayAnimation(int clipIndex = -1) {
            if (m_Context && m_Context->PlayAnimation) m_Context->PlayAnimation(m_Self, clipIndex);
        }
        void StopAnimation() {
            if (m_Context && m_Context->StopAnimation) m_Context->StopAnimation(m_Self);
        }

        // Switch to another scene at the end of this frame (path relative to the asset folder)
        void LoadScene(const std::string& scenePath) {
            if (m_Context && m_Context->RequestLoadScene) m_Context->RequestLoadScene(scenePath.c_str());
        }

        // Gets another scene ready while this one goes on, a little every frame. LoadScene of the same path then changes to it
        // with most of the work done. One at a time: another path replaces it, an empty one forgets it
        //     PreloadScene("Scenes/Belfry.lunex");   ...   if (GetPreloadProgress() >= 1.0f) LoadScene("Scenes/Belfry.lunex");
        void PreloadScene(const std::string& scenePath) { scene.Preload(scenePath); }
        // 0 to 1 (ready); -1: none was asked for, or it could not be read
        float GetPreloadProgress() { return scene.GetPreloadProgress(); }

        // ---------------- Game flow ----------------
        void SetTimeScale(float scale) { if (m_Context && m_Context->services) m_Context->services->SetTimeScale(scale); }
        float GetTimeScale() { return m_Context && m_Context->services ? m_Context->services->GetTimeScale() : 1.0f; }
        void Pause()    { SetTimeScale(0.0f); }
        void Resume()   { SetTimeScale(1.0f); }
        void QuitGame() { if (m_Context && m_Context->services) m_Context->services->QuitGame(); }

        // ---------------- Mouse (first person cameras) ----------------
        void LockMouse(bool locked = true) { if (auto* s = Services()) s->LockMouse(locked); }
        bool IsMouseLocked()               { auto* s = Services(); return s && s->IsMouseLocked(); }
        Vec2 GetMouseDelta()               { Vec2 d(0, 0); if (auto* s = Services()) s->GetMouseDelta(&d.x, &d.y); return d; }
        // Notches the wheel turned this frame: y 1 away from the user, -1 towards them; x for wheels that tilt. 0 while it is still
        Vec2 GetMouseWheel()               { Vec2 w(0, 0); if (auto* s = Services()) s->GetMouseWheel(&w.x, &w.y); return w; }
        const GameServices* Services() const {
            const GameServices* s = m_Context ? m_Context->services : nullptr;
            return s && s->Size >= sizeof(GameServices) ? s : nullptr;
        }

        // ---------------- Joints / cloth of an entity ----------------
        bool IsJointBroken(void* entity = nullptr) { return m_Context && m_Context->services && m_Context->services->JointIsBroken(entity ? entity : m_Self); }
        bool JointBroke(void* entity = nullptr)    { return m_Context && m_Context->services && m_Context->services->JointBrokeThisFrame(entity ? entity : m_Self); }
        void BreakJoint(void* entity = nullptr)    { if (m_Context && m_Context->services) m_Context->services->BreakJoint(entity ? entity : m_Self); }
        void SetClothWind(const Vec3& wind, void* entity = nullptr) { const float w[3] = { wind.x, wind.y, wind.z }; if (m_Context && m_Context->services) m_Context->services->SetClothWind(entity ? entity : m_Self, w); }

        // Variable registration helpers
        void RegisterVar(const std::string& name, float* var) {
            AddVar(VarMetadata(name, VarType::Float, var));
        }

        void RegisterVar(const std::string& name, int* var) {
            AddVar(VarMetadata(name, VarType::Int, var));
        }

        void RegisterVar(const std::string& name, bool* var) {
            AddVar(VarMetadata(name, VarType::Bool, var));
        }

        void RegisterVar(const std::string& name, Vec2* var) {
            AddVar(VarMetadata(name, VarType::Vec2, var));
        }

        void RegisterVar(const std::string& name, Vec3* var) {
            AddVar(VarMetadata(name, VarType::Vec3, var));
        }

        void RegisterVar(const std::string& name, std::string* var) {
            AddVar(VarMetadata(name, VarType::String, var));
        }

        // Range-constrained registration
        void RegisterVarRange(const std::string& name, float* var, float min, float max) {
            VarMetadata meta(name, VarType::Float, var);
            meta.HasRange = true;
            meta.MinValue = min;
            meta.MaxValue = max;
            AddVar(meta);
        }

        // With tooltip
        void RegisterVarTooltip(const std::string& name, float* var, const std::string& tooltip) {
            VarMetadata meta(name, VarType::Float, var);
            meta.Tooltip = tooltip;
            AddVar(meta);
        }

        // Editor, script saved while the game runs: its new version replaces it without stopping. Start runs again,
        // public variables the game changed keep their value, and so do these. Call it in Start, like RegisterVar;
        // from then on the variable has the value the earlier version left
        void KeepVar(const std::string& name, float* var)       { Keep(name, VarType::Float, var); }
        void KeepVar(const std::string& name, int* var)         { Keep(name, VarType::Int, var); }
        void KeepVar(const std::string& name, bool* var)        { Keep(name, VarType::Bool, var); }
        void KeepVar(const std::string& name, Vec2* var)        { Keep(name, VarType::Vec2, var); }
        void KeepVar(const std::string& name, Vec3* var)        { Keep(name, VarType::Vec3, var); }
        void KeepVar(const std::string& name, std::string* var) { Keep(name, VarType::String, var); }

        // In Start and OnDestroy: the script is being replaced by its new version, the game goes on
        // (to leave alone what it already created)
        bool IsReloading() const { return m_Reload && m_Reload->IsReloading(); }

    private:
        void Keep(const std::string& name, VarType type, void* var) {
            if (!m_Reload) return;
            m_Reload->Restore(name.c_str(), static_cast<int>(type), var);
            m_Reload->Keep(name.c_str(), static_cast<int>(type), var);
        }

        void CallStart() {
            if (m_Started) return;
            m_Started = true;
            ui.ClearEvents();   // Start sets them again
            Start();
        }

        void RunGameplayEvents() {
            GameplayEvent e;
            for (int i = 0; i < 4096 && m_Gameplay && m_Gameplay->NextEvent(m_Self, &m_LastEvent, &e); i++) {
                const Contact contact = { e.Other, Vec3(e.Point[0], e.Point[1], e.Point[2]), Vec3(e.Normal[0], e.Normal[1], e.Normal[2]) };
                switch (e.Kind) {
                    case 0: OnEvent({ e.Name, e.Text, e.Value[0], e.Other }); break;
                    case 1: OnCollisionEnter(contact); break;
                    case 2: OnCollisionExit(e.Other); break;
                    case 3: OnTriggerEnter(e.Other); break;
                    case 4: OnTriggerExit(e.Other); break;
                    case 5: OnInteract(e.Other); break;
                    case 6: OnInteractFocus(e.Other, true); break;
                    case 7: OnInteractFocus(e.Other, false); break;
                    case 8: OnBehaviorTask(e.Name); break;
                    case 9: OnBehaviorTaskStopped(e.Name); break;
                    case 10: OnSequenceFinished(e.Name, e.Other); break;
                    case 11: OnPerceived(e.Other, e.Name, contact.Point); break;
                    case 12: OnForgotten(e.Other); break;
                    case 13: OnNetworkEvent({ e.Name, e.Text, e.Value[0], static_cast<uint32_t>(e.Value[1]) }); break;
                    case 14: OnPlayerJoined(static_cast<uint32_t>(e.Value[0]), e.Name); break;
                    case 15: OnPlayerLeft(static_cast<uint32_t>(e.Value[0]), e.Name); break;
                    case 16: OnNetworkStatus(e.Name, e.Text); break;
                    case 17: OnLobbyChanged(static_cast<uint32_t>(e.Value[0])); break;
                }
            }
        }

        void CallDestroy() {
            if (!m_Started) return;
            m_Started = false;
            OnDestroy();
        }

        // Re-registering a name (Start runs again on every Play) replaces the entry
        void AddVar(const VarMetadata& meta) {
            TakeSavedValue(meta);
            for (auto& existing : m_PublicVariables) {
                if (existing.Name == meta.Name) { existing = meta; return; }
            }
            m_PublicVariables.push_back(meta);
        }

        // The one of the version before (reloaded while the game runs), or the inspector's
        void TakeSavedValue(const VarMetadata& meta) {
            if (!m_Reload || !m_Reload->Restore(meta.Name.c_str(), static_cast<int>(meta.Type), meta.DataPtr)) ApplyInspectorOverride(meta);
        }

        // Value edited in the inspector wins over the default in code (applied at registration,
        // so the rest of Start() already sees it)
        void ApplyInspectorOverride(const VarMetadata& meta) {
            if (!m_Context || !m_Context->GetFieldOverride || !meta.DataPtr || !m_Self) return;
            float n[4] = { 0, 0, 0, 0 };
            char text[512] = { 0 };
            if (!m_Context->GetFieldOverride(m_Self, meta.Name.c_str(), static_cast<int>(meta.Type), n, text, sizeof(text)))
                return;
            switch (meta.Type) {
                case VarType::Float:  *static_cast<float*>(meta.DataPtr) = n[0]; break;
                case VarType::Int:    *static_cast<int*>(meta.DataPtr) = static_cast<int>(n[0]); break;
                case VarType::Bool:   *static_cast<bool*>(meta.DataPtr) = n[0] != 0.0f; break;
                case VarType::Vec2:   *static_cast<Vec2*>(meta.DataPtr) = Vec2(n[0], n[1]); break;
                case VarType::Vec3:   *static_cast<Vec3*>(meta.DataPtr) = Vec3(n[0], n[1], n[2]); break;
                case VarType::String: *static_cast<std::string*>(meta.DataPtr) = text; break;
            }
        }

        void* m_Self = nullptr;
        const GameplayService* m_Gameplay = nullptr;
        const ReloadService* m_Reload = nullptr;
        uint64_t m_LastEvent = 0;

        EngineContext* m_Context = nullptr;
        std::vector<VarMetadata> m_PublicVariables;
        bool m_Started = false;
    };

} // namespace Lunex

// Funciones que deben exportar los plugins
extern "C"
{
    LUNEX_API uint32_t Lunex_GetScriptingAPIVersion();
    LUNEX_API Lunex::IScriptModule* Lunex_CreateModule();
    LUNEX_API void Lunex_DestroyModule(Lunex::IScriptModule* module);
}

// ============================================================================
// SCRIPT REGISTRATION
// ============================================================================
// Put this once at the end of a script file instead of writing the three
// exported functions by hand:
//
//     class PlayerController : public Lunex::Script { ... };
//     LUNEX_REGISTER_SCRIPT(PlayerController)
//
#define LUNEX_REGISTER_SCRIPT(ClassName)                                              \
    extern "C" {                                                                      \
        LUNEX_API uint32_t Lunex_GetScriptingAPIVersion() {                           \
            return Lunex::SCRIPTING_API_VERSION;                                      \
        }                                                                             \
        LUNEX_API Lunex::IScriptModule* Lunex_CreateModule() {                        \
            return new ClassName();                                                   \
        }                                                                             \
        LUNEX_API void Lunex_DestroyModule(Lunex::IScriptModule* module) {            \
            delete module;                                                            \
        }                                                                             \
    }
